#include "magic.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>

#include "actorvalues.hpp"
#include "arguments.hpp"

namespace FalloutScript
{
    namespace
    {
        constexpr int typeDisease = 1;
        constexpr int typeAbility = 4;
        constexpr int typeAddiction = 10;

        /// The types of spell that are put on the character when it is given the spell
        bool appliedWhenAdded(int type)
        {
            return type == typeDisease || type == typeAbility || type == typeAddiction;
        }
    }

    Magic::Magic(MagicRecords& records)
        : mRecords(records)
    {
    }

    void Magic::setModifier(Modifier modifier)
    {
        const std::lock_guard lock(mMutex);
        mModifier = std::move(modifier);
    }

    void Magic::setCaster(Caster caster)
    {
        const std::lock_guard lock(mMutex);
        mCaster = std::move(caster);
    }

    void Magic::setConditions(ConditionCheck check)
    {
        const std::lock_guard lock(mMutex);
        mConditions = std::move(check);
    }

    void Magic::setScriptRunner(ScriptRunner runner)
    {
        const std::lock_guard lock(mMutex);
        mScripts = std::move(runner);
    }

    void Magic::setEnder(Ender ender)
    {
        const std::lock_guard lock(mMutex);
        mEnder = std::move(ender);
    }

    void Magic::setConditionInterval(double seconds)
    {
        const std::lock_guard lock(mMutex);
        mConditionInterval = seconds > 0 ? seconds : 1.0;
    }

    bool Magic::holds(FormId actor, const SpellEffect& effect)
    {
        if (effect.mConditions.empty())
            return true;
        ConditionCheck check;
        {
            const std::lock_guard lock(mMutex);
            check = mConditions;
        }
        // The conditions are asked outside the lock: they call back into the host
        ConditionContext context;
        context.mSubject = actor;
        return check && check(effect.mConditions, context);
    }

    void Magic::dropFailing(FormId actor, SpellInfo& info)
    {
        ConditionCheck check;
        {
            const std::lock_guard lock(mMutex);
            check = mConditions;
        }
        // The conditions are asked outside the lock: they call back into the host
        info.mEffects.erase(std::remove_if(info.mEffects.begin(), info.mEffects.end(),
                                [&](const SpellEffect& effect) {
                                    if (effect.mConditions.empty())
                                        return false;
                                    ConditionContext context;
                                    context.mSubject = actor;
                                    return !check || !check(effect.mConditions, context);
                                }),
            info.mEffects.end());
    }

    void Magic::clear()
    {
        const std::lock_guard lock(mMutex);
        mSpells.clear();
        mRunning.clear();
        mSelected = 0;
    }

    std::set<FormId>& Magic::changedList(FormId list, const std::vector<FormId>& records)
    {
        return mSpells.try_emplace(list, records.begin(), records.end()).first->second;
    }

    bool Magic::addSpell(FormId actor, FormId spell)
    {
        SpellInfo info;
        if (actor == 0 || !mRecords.spell(spell, info))
            return false;
        const FormId list = mRecords.spellListOf(actor);
        const std::vector<FormId> records = mRecords.recordSpells(actor);
        bool added = false;
        {
            const std::lock_guard lock(mMutex);
            // The base's list gets the spell once (0x48D170); the effects start on this reference only
            const auto found = mSpells.find(list);
            added = found != mSpells.end() ? found->second.count(spell) == 0
                                           : std::find(records.begin(), records.end(), spell) == records.end();
            if (added)
                changedList(list, records).insert(spell);
        }
        if (!appliedWhenAdded(info.mType))
            return added;
        // One listed already goes on again when it is kept for good and none of its effects but the usage monitor's
        // runs on this reference, enabled or not (0x8C3334-0x8C33E6)
        return start(actor, spell, info, added);
    }

    void Magic::startListed(FormId actor)
    {
        if (actor == 0)
            return;
        std::vector<FormId> listed = spells(actor);
        const std::vector<FormId> race = mRecords.raceSpells(actor);
        listed.insert(listed.end(), race.begin(), race.end());
        const auto kept = [this](FormId spell, SpellInfo& info) {
            return spell != 0 && mRecords.spell(spell, info)
                && (info.mType == typeAbility || info.mType == typeDisease);
        };
        for (const FormId spell : listed)
            if (SpellInfo info; kept(spell, info))
            {
                dispel(actor, spell);
                start(actor, spell, info, true);
            }
        // 0x822B90 at the end of 0x8C26E0
        const FormId every = mRecords.everyActorAbility();
        if (SpellInfo info; kept(every, info))
            start(actor, every, info, false);
    }

    void Magic::resetList(FormId list)
    {
        const std::lock_guard lock(mMutex);
        mSpells.erase(list);
    }

    bool Magic::start(FormId actor, FormId spell, const SpellInfo& info, bool again)
    {
        // The effects that an ability or a disease keeps are all on the list; those whose conditions do not hold do
        // nothing until the conditions are asked again and hold (0x8043F0), and are asked again while the spell lasts
        std::vector<bool> enabled;
        for (const SpellEffect& effect : info.mEffects)
            enabled.push_back(holds(actor, effect));
        Modifier modifier;
        ScriptRunner scripts;
        std::vector<std::pair<int, double>> changes;
        std::vector<std::pair<FormId, EffectId>> started;
        {
            const std::lock_guard lock(mMutex);
            if (!again && std::any_of(mRunning.begin(), mRunning.end(), [&](const Running& running) {
                    return running.mActor == actor && running.mSource == spell && running.mEffect != usageMonitorEffect;
                }))
                return false;
            modifier = mModifier;
            scripts = mScripts;
            for (std::size_t i = 0; i < info.mEffects.size(); ++i)
            {
                const SpellEffect& effect = info.mEffects[i];
                Running running;
                running.mActor = actor;
                running.mEffect = effect.mEffect;
                running.mSource = spell;
                running.mMagnitude = effect.mMagnitude;
                running.mConditions = effect.mConditions;
                running.mEnabled = enabled[i];
                running.mHolds = running.mEnabled;
                running.mScript = mRecords.effectScript(effect.mEffect);
                running.mId = ++mLastId;
                if (effect.mArchetype == 0 && ActorValues::isValid(effect.mActorValue))
                {
                    running.mActorValue = effect.mActorValue;
                    running.mDelta = effect.mDetrimental ? -effect.mMagnitude : effect.mMagnitude;
                }
                if (running.mEnabled)
                {
                    if (running.mScript != 0)
                        started.emplace_back(running.mScript, running.mId);
                    if (running.mActorValue >= 0)
                        changes.emplace_back(running.mActorValue, running.mDelta);
                }
                mRunning.push_back(std::move(running));
            }
        }
        if (modifier)
            for (const auto& [actorValue, amount] : changes)
                modifier(actor, actorValue, amount);
        if (scripts)
            for (const auto& [script, id] : started)
            {
                // A script that an earlier start took away with its spell has ended already: it does not begin
                if (still(id))
                    scripts(actor, script, ScriptStage::Start, id, 0.0);
            }
        return true;
    }

    bool Magic::removeSpell(FormId actor, FormId spell)
    {
        Modifier modifier;
        ScriptRunner scripts;
        std::vector<std::pair<int, double>> changes;
        std::vector<std::pair<FormId, EffectId>> finished;
        const FormId list = mRecords.spellListOf(actor);
        const std::vector<FormId> records = mRecords.recordSpells(actor);
        bool removed = false;
        {
            const std::lock_guard lock(mMutex);
            // Off the base's list if it is there (0x48D830 -> 0x48D8D0); what runs on this reference goes either way,
            // so one whose base lost the spell through another reference still loses its effects (0x8C3460-0x8C34DB).
            // Other references of the base keep theirs.
            if (mSpells.contains(list) || std::find(records.begin(), records.end(), spell) != records.end())
                removed = changedList(list, records).erase(spell) != 0;
            modifier = mModifier;
            scripts = mScripts;
            for (auto it = mRunning.begin(); it != mRunning.end();)
            {
                // What a cast of the spell started runs out on its own; only what the spell itself keeps goes now
                if (it->mActor == actor && it->mSource == spell && it->mRemaining <= 0)
                {
                    // An effect whose conditions do not hold has done nothing that is to be undone
                    if (it->mEnabled)
                    {
                        if (it->mActorValue >= 0)
                            changes.emplace_back(it->mActorValue, -it->mDelta);
                        if (it->mScript != 0)
                            finished.emplace_back(it->mScript, it->mId);
                    }
                    it = mRunning.erase(it);
                    removed = true;
                }
                else
                    ++it;
            }
        }
        if (modifier)
            for (const auto& [actorValue, amount] : changes)
                modifier(actor, actorValue, amount);
        if (scripts)
            for (const auto& [script, id] : finished)
                scripts(actor, script, ScriptStage::Finish, id, 0.0);
        return removed;
    }

    bool Magic::hasSpell(FormId actor, FormId spell)
    {
        const std::vector<FormId> listed = spells(actor);
        return std::find(listed.begin(), listed.end(), spell) != listed.end();
    }

    std::vector<FormId> Magic::spells(FormId actor)
    {
        const FormId list = mRecords.spellListOf(actor);
        {
            const std::lock_guard lock(mMutex);
            if (const auto found = mSpells.find(list); found != mSpells.end())
                return std::vector<FormId>(found->second.begin(), found->second.end());
        }
        return mRecords.recordSpells(actor);
    }

    void Magic::castOnSelf(FormId actor, FormId spell, double magnitudeScale)
    {
        SpellInfo info;
        if (actor == 0 || !mRecords.spell(spell, info) || info.mType == typeAbility)
            return;
        // An effect whose conditions do not hold is not on the character, and the caster leaves it out as well
        dropFailing(actor, info);
        if (magnitudeScale != 1.0)
            for (SpellEffect& effect : info.mEffects)
                effect.mMagnitude *= magnitudeScale;
        Caster caster;
        ScriptRunner scripts;
        struct Started
        {
            FormId mScript;
            EffectId mId;
            bool mAtOnce;
        };
        std::vector<Started> started;
        std::vector<std::pair<FormId, EffectId>> replaced;
        {
            const std::lock_guard lock(mMutex);
            caster = mCaster;
            scripts = mScripts;
            for (const SpellEffect& effect : info.mEffects)
            {
                const FormId script = mRecords.effectScript(effect.mEffect);
                // An effect that happens at once is over as it is cast (a script of one is run from its start to its
                // end: not traced in the executables)
                if (effect.mDuration <= 0)
                {
                    if (script != 0)
                        started.push_back({ script, ++mLastId, true });
                    continue;
                }
                if (script != 0)
                {
                    // A spell cast again while it runs renews its script effect: the earlier one ends before the new
                    // one begins, so that its end does not undo what the new start did (the bed takes the perk away at
                    // the end of the effect that gave it)
                    for (auto it = mRunning.begin(); it != mRunning.end();)
                    {
                        if (it->mActor == actor && it->mSource == spell && it->mEffect == effect.mEffect
                            && it->mScript != 0 && it->mRemaining > 0)
                        {
                            replaced.emplace_back(it->mScript, it->mId);
                            it = mRunning.erase(it);
                        }
                        else
                            ++it;
                    }
                }
                Running running;
                running.mActor = actor;
                running.mEffect = effect.mEffect;
                running.mSource = spell;
                running.mRemaining = effect.mDuration;
                running.mMagnitude = effect.mMagnitude;
                running.mScript = script;
                running.mId = ++mLastId;
                mRunning.push_back(running);
                if (script != 0)
                    started.push_back({ script, running.mId, false });
            }
        }
        if (caster)
            caster(actor, spell, info.mEffects);
        if (scripts)
        {
            for (const auto& [script, id] : replaced)
                scripts(actor, script, ScriptStage::Finish, id, 0.0);
            for (const Started& one : started)
            {
                // The effect of a script that an earlier start took away or renewed (a cast of the same spell from it)
                // has ended already: it does not begin
                if (!one.mAtOnce && !still(one.mId))
                    continue;
                scripts(actor, one.mScript, ScriptStage::Start, one.mId, 0.0);
                if (one.mAtOnce)
                    scripts(actor, one.mScript, ScriptStage::Finish, one.mId, 0.0);
            }
        }
    }

    void Magic::noteEffect(FormId actor, FormId effect, FormId source, double seconds, double magnitude)
    {
        if (actor == 0 || effect == 0 || seconds <= 0)
            return;
        Running running;
        running.mActor = actor;
        running.mEffect = effect;
        running.mSource = source;
        running.mRemaining = seconds;
        running.mMagnitude = magnitude;
        running.mScript = mRecords.effectScript(effect);
        ScriptRunner scripts;
        {
            const std::lock_guard lock(mMutex);
            running.mId = ++mLastId;
            mRunning.push_back(running);
            scripts = mScripts;
        }
        if (scripts && running.mScript != 0)
            scripts(actor, running.mScript, ScriptStage::Start, running.mId, 0.0);
    }

    bool Magic::hasEffect(FormId actor, FormId effect, bool onlyActive)
    {
        const std::lock_guard lock(mMutex);
        return std::any_of(mRunning.begin(), mRunning.end(), [&](const Running& running) {
            // FalloutNV.exe 0x822DD5 and 0x822BD6 look at every active effect, whether it is on or not; the search by
            // archetype (0x822CF0) asks for one that is on (0x822D4D)
            return running.mActor == actor && running.mEffect == effect && (!onlyActive || running.mEnabled);
        });
    }

    bool Magic::isSpellTarget(FormId actor, FormId spell)
    {
        const std::lock_guard lock(mMutex);
        return std::any_of(mRunning.begin(), mRunning.end(),
            [&](const Running& running) { return running.mActor == actor && running.mSource == spell; });
    }

    void Magic::update(double seconds)
    {
        // FalloutNV.exe 0x804560, for each active effect: the conditions are asked first (0x804590; here once each
        // interval), then an effect whose conditions hold starts, only in a step that takes time (0x804595-0x8045A3),
        // and one whose conditions stopped holding finishes in any step (0x804AC6)
        std::vector<EffectId> due;
        {
            const std::lock_guard lock(mMutex);
            for (Running& running : mRunning)
            {
                if (running.mConditions.empty())
                    continue;
                running.mSinceAsked += seconds;
                if (running.mSinceAsked >= mConditionInterval)
                {
                    running.mSinceAsked = std::fmod(running.mSinceAsked, mConditionInterval);
                    due.push_back(running.mId);
                }
            }
        }
        askAgain(due);
        // What the Start of a script casts in this step is new: the step's time has passed before it (the host has
        // already counted it for ItemUse), so it is not aged or updated until the next step
        std::set<EffectId> before;
        {
            const std::lock_guard lock(mMutex);
            for (const Running& running : mRunning)
                before.insert(running.mId);
        }
        settle(seconds > 0);
        ScriptRunner scripts;
        struct Scripted
        {
            FormId mActor;
            FormId mScript;
            EffectId mId;
            /// The seconds of the step that the effect was still running for
            double mSeconds;
        };
        std::vector<Scripted> running;
        std::vector<Scripted> finished;
        {
            const std::lock_guard lock(mMutex);
            scripts = mScripts;
            for (auto it = mRunning.begin(); it != mRunning.end();)
            {
                if (!before.contains(it->mId))
                {
                    ++it;
                    continue;
                }
                // An effect that lasts until its spell is removed has no seconds left to count
                const double left = it->mRemaining;
                // The script of an effect whose conditions do not hold is not running: it has not begun, or it has
                // finished; the entry stays so that the conditions are asked again
                if (it->mRemaining > 0 && (it->mRemaining -= seconds) <= 0)
                {
                    if (it->mScript != 0 && it->mEnabled)
                        finished.push_back({ it->mActor, it->mScript, it->mId, std::min(left, seconds) });
                    it = mRunning.erase(it);
                }
                else
                {
                    if (it->mScript != 0 && it->mEnabled)
                        running.push_back({ it->mActor, it->mScript, it->mId, seconds });
                    ++it;
                }
            }
        }
        // The scripts run outside the lock: they cast, give and take away like any other
        if (scripts)
        {
            for (const Scripted& one : running)
            {
                // The script of an effect that an earlier one took away in this frame has ended: it is not run again
                if (still(one.mId))
                    scripts(one.mActor, one.mScript, ScriptStage::Update, one.mId, one.mSeconds);
            }
            for (const Scripted& one : finished)
            {
                // The step in which an effect runs out runs its update for the seconds it was still running (a rest
                // passes an hour in one step), and then finishes it
                scripts(one.mActor, one.mScript, ScriptStage::Update, one.mId, one.mSeconds);
                scripts(one.mActor, one.mScript, ScriptStage::Finish, one.mId, 0.0);
            }
        }
    }

    void Magic::askAgain(const std::vector<EffectId>& ids)
    {
        struct Check
        {
            EffectId mId;
            FormId mActor;
            std::vector<ESM4::TargetCondition> mConditions;
            bool mWas;
        };
        std::vector<Check> checks;
        ConditionCheck check;
        {
            const std::lock_guard lock(mMutex);
            check = mConditions;
            for (const EffectId id : ids)
                for (const Running& running : mRunning)
                    if (running.mId == id)
                        checks.push_back({ id, running.mActor, running.mConditions, running.mHolds });
        }
        for (const Check& one : checks)
        {
            ConditionContext context;
            context.mSubject = one.mActor;
            const bool now = check && check(one.mConditions, context);
            if (now == one.mWas)
                continue;
            const std::lock_guard lock(mMutex);
            for (Running& running : mRunning)
                if (running.mId == one.mId)
                    running.mHolds = now;
        }
    }

    void Magic::settle(bool mayStart)
    {
        struct Change
        {
            FormId mActor;
            FormId mScript;
            EffectId mId;
            int mActorValue;
            double mDelta;
            bool mNowEnabled;
        };
        std::vector<Change> changed;
        {
            const std::lock_guard lock(mMutex);
            for (Running& running : mRunning)
                if (running.mHolds != running.mEnabled && (mayStart || !running.mHolds))
                {
                    running.mEnabled = running.mHolds;
                    changed.push_back({ running.mActor, running.mScript, running.mId, running.mActorValue,
                        running.mDelta, running.mEnabled });
                }
        }
        Modifier modifier;
        ScriptRunner scripts;
        {
            const std::lock_guard lock(mMutex);
            modifier = mModifier;
            scripts = mScripts;
        }
        // An effect whose conditions hold again begins as it did when it was put on, and one whose conditions stopped
        // holding ends: what it changed is changed back and its script finishes
        for (const Change& one : changed)
        {
            if (one.mNowEnabled)
            {
                if (modifier && one.mActorValue >= 0)
                    modifier(one.mActor, one.mActorValue, one.mDelta);
                if (scripts && one.mScript != 0 && still(one.mId))
                    scripts(one.mActor, one.mScript, ScriptStage::Start, one.mId, 0.0);
            }
            else
            {
                if (modifier && one.mActorValue >= 0)
                    modifier(one.mActor, one.mActorValue, -one.mDelta);
                if (scripts && one.mScript != 0)
                    scripts(one.mActor, one.mScript, ScriptStage::Finish, one.mId, 0.0);
            }
        }
    }

    void Magic::evaluateConditions(FormId actor)
    {
        std::vector<EffectId> ids;
        {
            const std::lock_guard lock(mMutex);
            for (Running& running : mRunning)
                if (running.mActor == actor && !running.mConditions.empty())
                {
                    running.mSinceAsked = 0;
                    ids.push_back(running.mId);
                }
        }
        askAgain(ids);
    }

    int Magic::endEntries(FormId actor, const std::function<bool(const Running&)>& chosen)
    {
        struct Ended
        {
            FormId mSource;
            FormId mEffect;
            FormId mScript;
            EffectId mId;
            int mActorValue;
            double mDelta;
            bool mEnabled;
        };
        std::vector<Ended> ended;
        Modifier modifier;
        ScriptRunner scripts;
        Ender ender;
        {
            const std::lock_guard lock(mMutex);
            modifier = mModifier;
            scripts = mScripts;
            ender = mEnder;
            for (auto it = mRunning.begin(); it != mRunning.end();)
            {
                if (it->mActor == actor && chosen(*it))
                {
                    ended.push_back(
                        { it->mSource, it->mEffect, it->mScript, it->mId, it->mActorValue, it->mDelta, it->mEnabled });
                    it = mRunning.erase(it);
                }
                else
                    ++it;
            }
        }
        // What the effects did is undone and whoever kept what they changed is told, for all of them, and then their scripts
        // finish: all outside the lock, since they call back into the host. A script that finishes may cast the spell
        // again, and the end of an earlier entry (which takes away every entry of the source) must not take that cast away.
        for (const Ended& one : ended)
        {
            if (one.mEnabled && modifier && one.mActorValue >= 0 && one.mDelta != 0)
                modifier(actor, one.mActorValue, -one.mDelta);
            if (ender)
                ender(actor, one.mSource, one.mEffect);
        }
        if (scripts)
            for (const Ended& one : ended)
                if (one.mEnabled && one.mScript != 0)
                    scripts(actor, one.mScript, ScriptStage::Finish, one.mId, 0.0);
        return static_cast<int>(ended.size());
    }

    int Magic::dispel(FormId actor, FormId source, FormId effect)
    {
        if (actor == 0 || source == 0)
            return 0;
        return endEntries(actor, [&](const Running& running) {
            return running.mSource == source && (effect == 0 || running.mEffect == effect);
        });
    }

    int Magic::dispelAll(FormId actor)
    {
        if (actor == 0)
            return 0;
        return endEntries(actor, [this](const Running& running) {
            // Spells (0), powers (2), lesser powers (3), aid items (7) and ingredients (8) are ended; diseases (1),
            // abilities (4), poisons (5) and addictions (10) are not, and neither are enchantments (6)
            SpellInfo info;
            const int kind = mRecords.spell(running.mSource, info) ? info.mType : mRecords.itemKind(running.mSource);
            return kind == 0 || kind == 2 || kind == 3 || kind == 7 || kind == 8;
        });
    }

    int Magic::endAllEffects(FormId actor)
    {
        if (actor == 0)
            return 0;
        return endEntries(actor, [](const Running&) { return true; });
    }

    double Magic::usage(FormId actor, FormId source)
    {
        const std::lock_guard lock(mMutex);
        double sum = 0;
        bool other = false;
        for (const Running& running : mRunning)
            if (running.mActor == actor && running.mSource == source)
            {
                if (running.mEffect == usageMonitorEffect)
                    sum += running.mMagnitude;
                else
                    other = true;
            }
        return other ? sum : 0.0;
    }

    void Magic::selectSpell(FormId spell)
    {
        const std::lock_guard lock(mMutex);
        mSelected = spell;
    }

    FormId Magic::selectedSpell()
    {
        const std::lock_guard lock(mMutex);
        return mSelected;
    }

    bool Magic::still(EffectId id)
    {
        const std::lock_guard lock(mMutex);
        return std::any_of(
            mRunning.begin(), mRunning.end(), [id](const Running& running) { return running.mId == id; });
    }

    template <>
    struct SaveAccess<Magic>
    {
        static void write(Magic& magic, SaveWriter& out)
        {
            const std::lock_guard lock(magic.mMutex);
            out.count(magic.mSpells.size());
            for (const auto& [actor, spells] : magic.mSpells)
            {
                out.form(actor);
                out.count(spells.size());
                for (const FormId spell : spells)
                    out.form(spell);
            }
            out.count(magic.mRunning.size());
            for (const Magic::Running& running : magic.mRunning)
            {
                out.form(running.mActor);
                out.form(running.mEffect);
                out.form(running.mSource);
                out.f64(running.mRemaining);
                out.i32(running.mActorValue);
                out.f64(running.mDelta);
                // The number the effect has, which the scripts that run for it are kept by (the objects section)
                out.u64(running.mId);
                // Version 3: the magnitude and whether the conditions hold
                out.f64(running.mMagnitude);
                out.boolean(running.mEnabled);
            }
            out.form(magic.mSelected);
        }

        static void read(Magic& magic, SaveReader& in, std::uint32_t version)
        {
            std::map<FormId, std::set<FormId>> spells;
            const std::size_t actors = in.count(8);
            for (std::size_t i = 0; i < actors; ++i)
            {
                const std::optional<FormId> actor = in.form();
                const std::size_t count = in.count(4);
                std::set<FormId> held;
                for (std::size_t j = 0; j < count; ++j)
                    if (const std::optional<FormId> spell = in.form())
                        held.insert(*spell);
                // A list goes to the base that holds it, joined with what is there: before version 4 the lists were the
                // references', and so they were in version 4 until the host told the bases. A base is its own holder
                if (!actor)
                    continue;
                std::set<FormId>& list = spells[magic.mRecords.spellListOf(*actor)];
                list.insert(held.begin(), held.end());
                // Before version 5 a list had only what scripts added; now it is whole once a script changed it
                if (version < 5)
                {
                    const std::vector<FormId> records = magic.mRecords.recordSpells(*actor);
                    list.insert(records.begin(), records.end());
                }
            }
            std::vector<Magic::Running> running;
            // The effects of one source that are the same magic effect (an ability can have two, with conditions of their
            // own) were written in the order of the spell's list, together: the first that was read takes the conditions of
            // the first of them, the second those of the second
            std::map<std::tuple<FormId, FormId, FormId>, std::size_t> sameEffect;
            const std::size_t count = in.count(32);
            for (std::size_t i = 0; i < count; ++i)
            {
                const std::optional<FormId> actor = in.form();
                const std::optional<FormId> effect = in.form();
                const std::optional<FormId> source = in.form();
                Magic::Running entry;
                entry.mRemaining = in.f64();
                entry.mActorValue = in.i32();
                entry.mDelta = in.f64();
                if (version >= 2)
                    entry.mId = in.u64();
                if (version >= 3)
                {
                    entry.mMagnitude = in.f64();
                    entry.mEnabled = in.boolean();
                    entry.mHolds = entry.mEnabled;
                }
                // What comes from a plugin that is gone is left out
                if (actor && effect && source)
                {
                    entry.mActor = *actor;
                    entry.mEffect = *effect;
                    entry.mSource = *source;
                    entry.mScript = magic.mRecords.effectScript(*effect);
                    // What an ability or a disease keeps its effect by is asked of the records again
                    SpellInfo info;
                    if (entry.mRemaining <= 0 && magic.mRecords.spell(*source, info) && appliedWhenAdded(info.mType))
                    {
                        std::size_t skip = sameEffect[std::make_tuple(*actor, *source, *effect)]++;
                        const SpellEffect* chosen = nullptr;
                        for (const SpellEffect& candidate : info.mEffects)
                            if (candidate.mEffect == *effect)
                            {
                                if (chosen == nullptr)
                                    chosen = &candidate;
                                if (skip-- == 0)
                                {
                                    chosen = &candidate;
                                    break;
                                }
                            }
                        if (chosen != nullptr)
                            entry.mConditions = chosen->mConditions;
                    }
                    running.push_back(entry);
                }
            }
            const std::lock_guard lock(magic.mMutex);
            // A game saved before the effects were numbered in it (version 1) is given numbers now. The others keep
            // theirs, which the saved variables of their scripts are held by, and what runs next gets a number above.
            for (Magic::Running& entry : running)
            {
                if (version < 2 || entry.mId == 0)
                    entry.mId = ++magic.mLastId;
                else
                    magic.mLastId = std::max(magic.mLastId, entry.mId);
            }
            magic.mSpells = std::move(spells);
            magic.mRunning = std::move(running);
            magic.mSelected = 0;
            if (version >= 3)
                magic.mSelected = in.form().value_or(0);
        }
    };

    void writeMagic(Magic& magic, SaveWriter& out)
    {
        SaveAccess<Magic>::write(magic, out);
    }

    void readMagic(Magic& magic, SaveReader& in, std::uint32_t version)
    {
        SaveAccess<Magic>::read(magic, in, version);
    }

    void addMagicCommands(Interpreter& interpreter, Magic& magic, MagicRecords& records)
    {
        interpreter.setHandler("AddSpell", [&magic, &records](CallContext& call) {
            // 1 when the spell was added (0x5C1DF5), 1 when removed (0x5C1F8E)
            return call.mReference != 0 && records.isActor(call.mReference)
                    && magic.addSpell(call.mReference, formArgument(call, 0))
                ? 1.0
                : 0.0;
        });
        interpreter.setHandler("RemoveSpell", [&magic, &records](CallContext& call) {
            return call.mReference != 0 && records.isActor(call.mReference)
                    && magic.removeSpell(call.mReference, formArgument(call, 0))
                ? 1.0
                : 0.0;
        });
        interpreter.setHandler("CastImmediateOnSelf", [&magic, &records](CallContext& call) {
            if (call.mReference != 0 && records.isActor(call.mReference))
                magic.castOnSelf(call.mReference, formArgument(call, 0));
            return 0.0;
        });
        // The command does nothing in the executables
        interpreter.setHandler("Cast", [](CallContext&) { return 1.0; });
        // The effects the magic item (a spell, an aid item) has running on the character end (0x5C20E0)
        interpreter.setHandler("Dispel", [&magic, &records](CallContext& call) {
            if (call.mReference == 0 || !records.isActor(call.mReference))
                return 0.0;
            const FormId source = formArgument(call, 0);
            magic.dispel(call.mReference, source);
            // A script that dispels the spell whose script effect it is stops, unless the magic effect has flag
            // 0x400000 (0x5C216A-0x5C2182, 0x405E80)
            SpellInfo info;
            const FormId script = call.mInstance.script().form();
            if (script != 0 && records.spell(source, info))
                for (const SpellEffect& effect : info.mEffects)
                    if (effect.mEffectFlags && (*effect.mEffectFlags & 0x400000) == 0
                        && records.effectScript(effect.mEffect) == script)
                        call.mFailed = true;
            return 0.0;
        });
        interpreter.setHandler("DispelAllSpells", [&magic, &records](CallContext& call) {
            if (call.mReference != 0 && records.isActor(call.mReference))
                magic.dispelAll(call.mReference);
            return 1.0;
        });
        interpreter.setHandler("EvaluateSpellConditions", [&magic, &records](CallContext& call) {
            if (call.mReference != 0 && records.isActor(call.mReference))
                magic.evaluateConditions(call.mReference);
            return 1.0;
        });
        interpreter.setHandler("GetSpellUsageNum", [&magic, &records](CallContext& call) {
            return call.mReference != 0 && records.isActor(call.mReference)
                ? magic.usage(call.mReference, formArgument(call, 0))
                : 0.0;
        });
        // No form does nothing; a form that is no spell and no book clears the choice (0x5CD793, 0x5CD7DD). A book
        // (0x94C950, its list at +0x74) is a missing feature: the records cannot tell one, so it clears the choice too
        interpreter.setHandler("SelectPlayerSpell", [&magic, &records](CallContext& call) {
            const FormId form = formArgument(call, 0);
            if (form == 0)
                return 0.0;
            SpellInfo info;
            magic.selectSpell(records.spell(form, info) ? form : 0);
            return 0.0;
        });
        interpreter.setHandler("HasMagicEffect", [&magic, &records](CallContext& call) {
            const FormId effect = formArgument(call, 0);
            return call.mReference != 0 && effect != 0 && records.isActor(call.mReference)
                    && magic.hasEffect(call.mReference, effect)
                ? 1.0
                : 0.0;
        });
        // An actor only (0x5A2468); the usage monitor effect of addictions (0x822BFA, made at 0x409051) is no running
        // effect here
        interpreter.setHandler("IsSpellTarget", [&magic, &records](CallContext& call) {
            const FormId spell = formArgument(call, 0);
            return call.mReference != 0 && spell != 0 && records.isActor(call.mReference)
                    && magic.isSpellTarget(call.mReference, spell)
                ? 1.0
                : 0.0;
        });
    }
}
