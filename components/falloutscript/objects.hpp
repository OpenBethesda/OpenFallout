#ifndef OPENFALLOUT_COMPONENTS_FALLOUTSCRIPT_OBJECTS_H
#define OPENFALLOUT_COMPONENTS_FALLOUTSCRIPT_OBJECTS_H

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <tuple>
#include <utility>
#include <vector>

#include <components/esm4/loadscpt.hpp>

#include "interpreter.hpp"
#include "saveaccess.hpp"

namespace FalloutScript
{
    /// The scripts of objects (the SCRI of a base record, run for each reference placed in a cell): one instance per
    /// reference, with the variables of its own, and the events they run on. A reference keeps its instance, and so
    /// its variables, when its cell is unloaded and loaded again.
    ///
    /// A reference that is loaded (its cell is) runs the blocks of GameMode every frame, and OnLoad each time it
    /// becomes loaded. The other events are triggered from outside (OnActivate, OnAdd ...).
    class ObjectScripts
    {
        template <class T>
        friend struct SaveAccess;

    public:
        /// Finds the record of a script by its form id, null for one that is not known
        using ScriptFinder = std::function<const ESM4::Script*(FormId)>;

        ObjectScripts(Interpreter& interpreter, ScriptFinder finder);

        /// Gives the reference the script. Returns its instance: the one it has already when it has been given a
        /// script before, null when the script is not known or can not be run (that is reported, once for each).
        Instance* add(FormId reference, FormId script);

        Instance* instance(FormId reference);
        bool has(FormId reference) const { return mObjects.count(reference) != 0; }
        std::size_t size() const { return mObjects.size(); }

        /// Whether the script of the reference has a block for the event (one the filter accepts, when it is given)
        bool hasBlock(FormId reference, std::uint16_t blockType, const BlockFilter& filter = {}) const;

        /// A reference is loaded or not loaded. Loading it runs its OnLoad blocks, unless it was loaded already or
        /// `runOnLoad` is false (the caller runs them later, with trigger()): its GameMode and MenuMode blocks run in
        /// either case. Nothing happens for a reference that has no script.
        void setLoaded(FormId reference, bool loaded, bool runOnLoad = true);
        bool loaded(FormId reference) const;
        /// All the references that are loaded, whatever blocks their scripts have
        std::vector<FormId> loadedReferences() const { return std::vector<FormId>(mLoaded.begin(), mLoaded.end()); }

        /// Runs the blocks of the event on the script of the reference. The action reference is the object that caused
        /// the event (the one that activates), which GetActionRef tells while it runs. Returns whether the script has
        /// such a block. The filter picks among the blocks of the event by what they name (a SayToDone block names the
        /// topic that was said): the blocks it refuses are not run, and do not count as blocks of the script.
        bool trigger(
            FormId reference, std::uint16_t blockType, FormId actionReference = 0, const BlockFilter& filter = {});

        /// What runCopy did: whether the script has such a block, and whether it stirred the world
        struct CopyRun
        {
            bool mHasBlock = false;
            bool mStirred = false;
        };
        /// Runs the blocks of the event on the script of a copy of an item that someone carries (ActorState::Stack). It
        /// has an instance of its own under the number of the copy, and the object of its commands is the item.
        CopyRun runCopy(std::uint32_t copy, FormId item, FormId script, std::uint16_t blockType, FormId actionReference,
            const BlockFilter& filter = {});
        /// The number of the copy whose script runs now, 0 for none
        std::uint32_t runningCopy() const { return mRunningCopy; }
        void forgetCopy(std::uint32_t copy);
        /// The copy is put into the world as that reference, or the reference is picked up as that copy: the instance
        /// goes with it
        void copyToReference(std::uint32_t copy, FormId reference);
        void referenceToCopy(FormId reference, std::uint32_t copy, FormId item);

        /// Runs a block of the script of a magic effect that works on the character: ScriptEffectStart when the effect
        /// begins (the script starts over, with its variables), ScriptEffectUpdate while it runs, and ScriptEffectFinish
        /// when it ends (the script is forgotten after it). The character is the object of the script, which the
        /// commands in it that name none act on. Returns whether the script has such a block. A saved game holds the
        /// variables of the scripts that run, and an effect that runs on after a load takes them with its first block.
        /// The effect number tells apart effects of one script on one character: each has its own script instance, which
        /// the end of another does not forget.
        bool runEffect(FormId character, FormId script, std::uint16_t blockType, std::uint64_t effect = 0);
        /// Runs the ScriptEffectStart block of a script once for the character and forgets the script at once, with no
        /// finish block: what the games do for the script of a challenge that was completed (FalloutNV.exe 0x5F5B8D).
        /// Returns whether the script has such a block.
        bool runEffectOnce(FormId character, FormId script);

        /// Runs a script that is a list of statements, such as the one a package runs when it begins, ends or changes,
        /// with the reference as its object: the commands in it that name none act on the reference. Returns whether
        /// the script has code to run (one that can not be run is reported, once for each). The definition must remain
        /// alive and unchanged until clear(), because prepared scripts are cached by definition address.
        bool runResult(const ESM4::ScriptDefinition& definition, FormId reference);

        /// Lets a frame pass: the GameMode blocks of these references run, in this order, those that are loaded. When
        /// `stops`, one whose script stirs the world (Interpreter::Result::mStirred) is the last of them in this frame,
        /// which is told (NV 0x54C740).
        bool update(const std::vector<FormId>& order, bool stops = false);
        /// Lets a frame pass while a menu is open: the MenuMode blocks run instead (those the filter accepts: a block
        /// that names a menu is for that menu)
        bool updateMenu(const std::vector<FormId>& order, const BlockFilter& filter = {}, bool stops = false);
        /// The references that run GameMode now
        std::vector<FormId> updating() const { return std::vector<FormId>(mUpdating.begin(), mUpdating.end()); }
        /// The references that run MenuMode while a menu is open
        std::vector<FormId> menuUpdating() const
        {
            return std::vector<FormId>(mMenuUpdating.begin(), mMenuUpdating.end());
        }

        /// The seconds the last frame took, which GetSecondsPassed tells (set before any script runs in the frame)
        void setSecondsPassed(float seconds) { mSeconds = seconds; }
        float secondsPassed() const { return mSeconds; }
        /// The seconds that the update of a script effect that runs now covers, which ScriptEffectElapsedSeconds tells
        /// (0 when the script runs for the start or the end of an effect, or for no effect: 0x5C43A0 gives 0 when
        /// the script has no effect to ask)
        void setEffectSeconds(double seconds) { mEffectSeconds = seconds; }
        double effectSeconds() const { return mEffectSeconds; }
        /// The object that caused the event that runs now, 0 outside of one
        FormId actionReference() const { return mActionReference; }
        /// The action reference the object keeps (GetActionRef, FalloutNV.exe 0x572E30: extra data 0x0E at +0x10): the
        /// one that activated it last or went into it as a trigger, kept after the event; 0 for none
        FormId actionRefOf(FormId object) const;

        /// Forgets all the instances, as for a new game
        void clear();

    private:
        struct Object
        {
            std::shared_ptr<Instance> mInstance;
            /// The script the instance was made from
            FormId mScript = 0;
            bool mLoaded = false;
            bool mHasGameMode = false;
            bool mHasMenuMode = false;
        };

        /// Makes the object that caused the event the one GetActionRef tells, and gives back the one of the event
        /// outside when it ends, however it ends
        struct ActionScope
        {
            ActionScope(FormId& target, FormId value)
                : mTarget(target)
                , mPrevious(target)
            {
                mTarget = value;
            }
            ~ActionScope() { mTarget = mPrevious; }
            ActionScope(const ActionScope&) = delete;
            ActionScope& operator=(const ActionScope&) = delete;

        private:
            FormId& mTarget;
            FormId mPrevious;
        };

        std::shared_ptr<const Script> prepared(const ESM4::ScriptDefinition& definition, FormId form = 0);
        /// Makes the instance of a script for a reference or an item; false (and told, once) when it can not be run
        bool make(Object& object, FormId owner, FormId script);
        bool run(const std::vector<FormId>& order, const std::set<FormId>& references, std::uint16_t blockType,
            const BlockFilter& filter, bool stops);

        /// The variables that a saved game held for the script of a reference whose script has not been given to it yet
        /// (its cell is not loaded): the script takes them when it is given
        struct SavedInstance
        {
            FormId mScript = 0;
            /// The kind and the value of each variable, from the first
            std::vector<VariableKind> mKinds;
            std::vector<double> mVariables;
        };

        /// Gives the instance of a script the variables that a save held for it, unless the script has others now (one
        /// that was changed since the save starts over, as the games do)
        static void applySaved(Instance& instance, FormId script, const SavedInstance& state);

        Interpreter& mInterpreter;
        ScriptFinder mFinder;
        std::map<FormId, Object> mObjects;
        std::map<FormId, SavedInstance> mSaved;
        std::map<std::uint32_t, Object> mCopies;
        std::map<std::uint32_t, SavedInstance> mSavedCopies;
        std::uint32_t mRunningCopy = 0;
        /// The references that run GameMode: the loaded ones whose script has such a block
        std::set<FormId> mUpdating;
        /// The references that run MenuMode while a menu is open: the loaded ones whose script has such a block
        std::set<FormId> mMenuUpdating;
        /// The references that are loaded
        std::set<FormId> mLoaded;
        /// The scripts of the magic effects that work on a character: by the character, the script and the effect
        std::map<std::tuple<FormId, FormId, std::uint64_t>, std::shared_ptr<Instance>> mEffects;
        /// The variables that a save held for the script of an effect that runs, taken when the first block of the
        /// effect runs after the load (the effect number is the one the save gave the effect)
        std::map<std::tuple<FormId, FormId, std::uint64_t>, SavedInstance> mSavedEffects;
        std::map<const ESM4::ScriptDefinition*, std::shared_ptr<const Script>> mPrepared;
        /// The scripts that were reported as not runnable, so that they are reported once
        std::set<FormId> mReported;
        std::set<const ESM4::ScriptDefinition*> mReportedDefinitions;
        float mSeconds = 0;
        double mEffectSeconds = 0;
        FormId mActionReference = 0;
        /// What each object keeps as its action reference (activation and going into a trigger write it: 0x573541,
        /// 0x5D8D8B)
        std::map<FormId, FormId> mActionRefs;
    };
}

#endif
