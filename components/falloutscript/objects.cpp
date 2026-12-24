#include "objects.hpp"

#include <algorithm>
#include <limits>
#include <vector>

#include "arguments.hpp"

namespace FalloutScript
{
    namespace
    {
        bool hasBlockOfType(const Script& script, std::uint16_t blockType, const BlockFilter& filter = {})
        {
            return std::any_of(script.blocks().begin(), script.blocks().end(),
                [&](const Block& block) { return block.mType == blockType && (!filter || filter(block)); });
        }

        /// Sets a number for the length of a scope and puts back what was there on every way out of it (a script that
        /// runs inside another's update must not leave the outer one with the seconds of its own)
        class ValueScope
        {
        public:
            ValueScope(double& value, double inside)
                : mValue(value)
                , mOutside(value)
            {
                mValue = inside;
            }
            ~ValueScope() { mValue = mOutside; }
            ValueScope(const ValueScope&) = delete;
            ValueScope& operator=(const ValueScope&) = delete;

        private:
            double& mValue;
            double mOutside;
        };
    }

    ObjectScripts::ObjectScripts(Interpreter& interpreter, ScriptFinder finder)
        : mInterpreter(interpreter)
        , mFinder(std::move(finder))
    {
    }

    std::shared_ptr<const Script> ObjectScripts::prepared(const ESM4::ScriptDefinition& definition, FormId form)
    {
        auto& script = mPrepared[&definition];
        if (!script)
            script = std::make_shared<const Script>(Script::prepare(definition, mInterpreter.commands(), form));
        return script;
    }

    bool ObjectScripts::make(Object& object, FormId owner, FormId script)
    {
        const ESM4::Script* record = script != 0 && mFinder ? mFinder(script) : nullptr;
        if (record == nullptr)
        {
            if (mReported.insert(script).second)
                mInterpreter.host().log("The script " + hex(script) + " of an object is not known");
            return false;
        }
        std::shared_ptr<const Script> prepared = this->prepared(record->mScript, script);
        if (!prepared->usable())
        {
            if (mReported.insert(script).second)
                mInterpreter.host().log(
                    "The script " + hex(script) + " of an object cannot be run: " + prepared->problemText());
            return false;
        }

        object.mHasGameMode = hasBlockOfType(*prepared, BlockType::GameMode);
        object.mHasMenuMode = hasBlockOfType(*prepared, BlockType::MenuMode);
        object.mInstance = std::make_shared<Instance>(std::move(prepared), owner);
        object.mScript = script;
        return true;
    }

    Instance* ObjectScripts::add(FormId reference, FormId script)
    {
        if (reference == 0)
            return nullptr;
        if (const auto found = mObjects.find(reference); found != mObjects.end())
            return found->second.mInstance.get();

        Object made;
        if (!make(made, reference, script))
            return nullptr;
        Object& object = mObjects[reference] = std::move(made);
        if (const auto saved = mSaved.find(reference); saved != mSaved.end())
        {
            applySaved(*object.mInstance, script, saved->second);
            mSaved.erase(saved);
        }
        return object.mInstance.get();
    }

    void ObjectScripts::applySaved(Instance& instance, FormId script, const SavedInstance& state)
    {
        // A script that was changed since the save (other variables) starts over, as the games do
        const std::vector<Variable>& variables = instance.script().variables();
        if (state.mScript != script || state.mVariables.size() + 1 != variables.size())
            return;
        for (std::size_t i = 0; i < state.mKinds.size(); ++i)
            if (variables[i + 1].mKind != state.mKinds[i])
                return;
        for (std::size_t i = 0; i < state.mVariables.size(); ++i)
            instance.setVariable(static_cast<std::uint32_t>(i + 1), state.mVariables[i]);
    }

    Instance* ObjectScripts::instance(FormId reference)
    {
        const auto found = mObjects.find(reference);
        return found != mObjects.end() ? found->second.mInstance.get() : nullptr;
    }

    bool ObjectScripts::hasBlock(FormId reference, std::uint16_t blockType, const BlockFilter& filter) const
    {
        const auto found = mObjects.find(reference);
        return found != mObjects.end() && hasBlockOfType(found->second.mInstance->script(), blockType, filter);
    }

    void ObjectScripts::setLoaded(FormId reference, bool loaded, bool runOnLoad)
    {
        const auto found = mObjects.find(reference);
        if (found == mObjects.end() || found->second.mLoaded == loaded)
            return;
        Object& object = found->second;
        object.mLoaded = loaded;
        if (!loaded)
        {
            mUpdating.erase(reference);
            mMenuUpdating.erase(reference);
            mLoaded.erase(reference);
            return;
        }
        mLoaded.insert(reference);
        if (object.mHasGameMode)
            mUpdating.insert(reference);
        if (object.mHasMenuMode)
            mMenuUpdating.insert(reference);
        if (runOnLoad)
            trigger(reference, BlockType::OnLoad);
    }

    bool ObjectScripts::loaded(FormId reference) const
    {
        const auto found = mObjects.find(reference);
        return found != mObjects.end() && found->second.mLoaded;
    }

    bool ObjectScripts::trigger(
        FormId reference, std::uint16_t blockType, FormId actionReference, const BlockFilter& filter)
    {
        // Activation (0x573541), going into a trigger (EnterTrigger, 0x5D8D8B) and the trigger volume's enter and leave
        // events store the action reference on the object, whether it has a block for them or not; setting none takes
        // it away (0x41B4C6). The volume writes it at 0x62D2C8 for the event 0x20000000 (an entry in state 1) or
        // 0x40000000 (0x62D216-0x62D228) and at 0x62C955 for 0x40000000; the 0x10000000 events of those who stay
        // (0x62CFB4, 0x62D1D5) write nothing, so OnTrigger reads the last one stored
        if (blockType == BlockType::OnActivate || blockType == BlockType::OnTriggerEnter
            || blockType == BlockType::OnTriggerLeave)
        {
            if (actionReference != 0)
                mActionRefs[reference] = actionReference;
            else
                mActionRefs.erase(reference);
        }
        const auto found = mObjects.find(reference);
        if (found == mObjects.end() || !hasBlockOfType(found->second.mInstance->script(), blockType, filter))
            return false;
        // The script keeps living while it runs, even if a command it calls makes the object forget it
        const std::shared_ptr<Instance> instance = found->second.mInstance;
        const ActionScope scope(mActionReference, actionReference);
        const ActionScope running(mRunningCopy, 0);
        mInterpreter.run(*instance, blockType, filter);
        return true;
    }

    ObjectScripts::CopyRun ObjectScripts::runCopy(std::uint32_t copy, FormId item, FormId script,
        std::uint16_t blockType, FormId actionReference, const BlockFilter& filter)
    {
        if (copy == 0 || item == 0)
            return {};
        auto found = mCopies.find(copy);
        if (found == mCopies.end())
        {
            Object made;
            if (!make(made, item, script))
                return {};
            found = mCopies.emplace(copy, std::move(made)).first;
            if (const auto saved = mSavedCopies.find(copy); saved != mSavedCopies.end())
            {
                applySaved(*found->second.mInstance, script, saved->second);
                mSavedCopies.erase(saved);
            }
        }
        const std::shared_ptr<Instance> instance = found->second.mInstance;
        if (!hasBlockOfType(instance->script(), blockType, filter))
            return {};
        const ActionScope action(mActionReference, actionReference);
        const ActionScope running(mRunningCopy, copy);
        return { true, mInterpreter.run(*instance, blockType, filter).mStirred };
    }

    void ObjectScripts::forgetCopy(std::uint32_t copy)
    {
        mCopies.erase(copy);
        mSavedCopies.erase(copy);
    }

    void ObjectScripts::copyToReference(std::uint32_t copy, FormId reference)
    {
        if (reference == 0)
            return;
        if (const auto saved = mSavedCopies.find(copy); saved != mSavedCopies.end())
        {
            mSaved[reference] = std::move(saved->second);
            mSavedCopies.erase(saved);
        }
        const auto found = mCopies.find(copy);
        if (found == mCopies.end() || mObjects.contains(reference))
            return;
        found->second.mInstance->setOwner(reference);
        mObjects[reference] = std::move(found->second);
        mCopies.erase(found);
    }

    void ObjectScripts::referenceToCopy(FormId reference, std::uint32_t copy, FormId item)
    {
        if (copy == 0)
            return;
        if (const auto saved = mSaved.find(reference); saved != mSaved.end())
        {
            mSavedCopies[copy] = std::move(saved->second);
            mSaved.erase(saved);
        }
        const auto found = mObjects.find(reference);
        if (found == mObjects.end())
            return;
        setLoaded(reference, false);
        found->second.mInstance->setOwner(item);
        mCopies[copy] = std::move(found->second);
        mObjects.erase(found);
    }

    bool ObjectScripts::runEffect(FormId character, FormId script, std::uint16_t blockType, std::uint64_t effect)
    {
        if (character == 0 || script == 0)
            return false;
        const std::tuple<FormId, FormId, std::uint64_t> key(character, script, effect);
        std::shared_ptr<Instance> instance;
        if (const auto found = mEffects.find(key); found != mEffects.end() && blockType != BlockType::ScriptEffectStart)
            instance = found->second;
        else
        {
            const ESM4::Script* record = mFinder ? mFinder(script) : nullptr;
            if (record == nullptr)
            {
                if (mReported.insert(script).second)
                    mInterpreter.host().log("The script " + hex(script) + " of a magic effect is not known");
                return false;
            }
            std::shared_ptr<const Script> prepared = this->prepared(record->mScript, script);
            if (!prepared->usable())
            {
                if (mReported.insert(script).second)
                    mInterpreter.host().log(
                        "The script " + hex(script) + " of a magic effect cannot be run: " + prepared->problemText());
                return false;
            }
            instance = std::make_shared<Instance>(std::move(prepared), character);
            mEffects[key] = instance;
            // An effect that runs on from a saved game takes the variables its script had
            if (const auto saved = mSavedEffects.find(key); saved != mSavedEffects.end())
            {
                applySaved(*instance, script, saved->second);
                mSavedEffects.erase(saved);
            }
        }
        const bool has = hasBlockOfType(instance->script(), blockType);
        if (has)
        {
            // Only the update of an effect that is running has seconds to tell (the host sets them for it); the start and
            // the end, and a script that has no effect to ask, tell 0 (0x5C43A0)
            const bool updates = blockType == BlockType::ScriptEffectUpdate && effect != 0;
            const ValueScope seconds(mEffectSeconds, updates ? mEffectSeconds : 0.0);
            const ActionScope scope(mActionReference, 0);
            mInterpreter.run(*instance, blockType);
        }
        // The script lives as long as its effect; one without such blocks has nothing to keep
        if (blockType == BlockType::ScriptEffectFinish)
        {
            mEffects.erase(key);
            mSavedEffects.erase(key);
        }
        return has;
    }

    bool ObjectScripts::runEffectOnce(FormId character, FormId script)
    {
        // The effect number that no magic effect has (they count up from 1), so that a running effect of the same script
        // is not taken for this one
        constexpr std::uint64_t once = std::numeric_limits<std::uint64_t>::max();
        const bool has = runEffect(character, script, BlockType::ScriptEffectStart, once);
        mEffects.erase(std::tuple<FormId, FormId, std::uint64_t>(character, script, once));
        return has;
    }

    bool ObjectScripts::runResult(const ESM4::ScriptDefinition& definition, FormId reference)
    {
        if (reference == 0 || definition.compiledScript.empty())
            return false;
        std::shared_ptr<const Script> script = prepared(definition);
        if (!script->usable())
        {
            if (mReportedDefinitions.insert(&definition).second)
                mInterpreter.host().log(
                    "A script that runs on an event of a package cannot be run: " + script->problemText());
            return false;
        }
        // A script with blocks is not a list of statements: there is nothing to run
        if (!script->isResult())
            return false;
        Instance instance(std::move(script), reference);
        const ActionScope scope(mActionReference, 0);
        mInterpreter.runResult(instance);
        return true;
    }

    bool ObjectScripts::update(const std::vector<FormId>& order, bool stops)
    {
        return run(order, mUpdating, BlockType::GameMode, {}, stops);
    }

    bool ObjectScripts::updateMenu(const std::vector<FormId>& order, const BlockFilter& filter, bool stops)
    {
        return run(order, mMenuUpdating, BlockType::MenuMode, filter, stops);
    }

    bool ObjectScripts::run(const std::vector<FormId>& order, const std::set<FormId>& references,
        std::uint16_t blockType, const BlockFilter& filter, bool stops)
    {
        // What runs can load and unload references, so each is checked before its turn
        for (const FormId reference : order)
        {
            if (references.count(reference) == 0)
                continue;
            const auto found = mObjects.find(reference);
            if (found == mObjects.end())
                continue;
            const std::shared_ptr<Instance> instance = found->second.mInstance;
            if (mInterpreter.run(*instance, blockType, filter).mStirred && stops)
                return true;
        }
        return false;
    }

    void ObjectScripts::clear()
    {
        mObjects.clear();
        mEffects.clear();
        mSavedEffects.clear();
        mSaved.clear();
        mCopies.clear();
        mSavedCopies.clear();
        mUpdating.clear();
        mMenuUpdating.clear();
        mLoaded.clear();
        mPrepared.clear();
        mReported.clear();
        mReportedDefinitions.clear();
        mSeconds = 0;
        mActionReference = 0;
        mActionRefs.clear();
    }

    FormId ObjectScripts::actionRefOf(FormId object) const
    {
        const auto found = mActionRefs.find(object);
        return found == mActionRefs.end() ? 0 : found->second;
    }
}
