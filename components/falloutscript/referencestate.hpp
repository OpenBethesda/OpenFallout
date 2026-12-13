#ifndef OPENFALLOUT_COMPONENTS_FALLOUTSCRIPT_REFERENCESTATE_H
#define OPENFALLOUT_COMPONENTS_FALLOUTSCRIPT_REFERENCESTATE_H

#include <map>
#include <mutex>
#include <optional>
#include <set>

#include "saveaccess.hpp"
#include "script.hpp"

namespace FalloutScript
{
    class Interpreter;

    /// What the records of the game say about a reference before a script changes anything
    class ReferenceRecords
    {
    public:
        virtual ~ReferenceRecords() = default;

        /// The lock the reference has by its record: whether it is locked, and its lock level. False when the host can
        /// not tell (a reference that no record has).
        virtual bool initialLock(FormId reference, bool& locked, int& level) = 0;
    };

    /// What scripts do to a reference that nothing else in the game keeps yet: whether it is locked and how hard, and
    /// whether it is destroyed. It can be used from any thread. The lock starts as the record of the reference says and
    /// is kept as what scripts made it; nothing here makes a locked door stay shut, which the game does not have the
    /// activation of doors for yet.
    class ReferenceState
    {
        template <class T>
        friend struct SaveAccess;

    public:
        explicit ReferenceState(ReferenceRecords& records);

        /// Forgets everything, as for a new game
        void clear();

        bool isLocked(FormId reference);
        /// The lock level; 0 when the reference has none
        int lockLevel(FormId reference);
        /// Locks the reference; a level other than 0 is its new lock level as a byte (FalloutNV.exe 0x5CC08B), 0 keeps
        /// the level it had
        void lock(FormId reference, int level);
        void unlock(FormId reference);

        bool isDestroyed(FormId reference) const;
        void setDestroyed(FormId reference, bool destroyed);

        /// The condition of the item that a reference of the world is, in tenths of a percent (1000 is full health): a
        /// weapon or a piece of armor that was dropped keeps it, to be picked up again with it
        int condition(FormId reference) const;
        /// The mods installed in a weapon that was dropped (a mask of its slots; 0 for none)
        int mods(FormId reference) const;
        void setCondition(FormId reference, int condition, int mods = 0);

    private:
        /// What scripts made of the lock, as far as they said
        struct LockEdit
        {
            std::optional<bool> mLocked;
            std::optional<int> mLevel;
        };

        /// The lock of the reference, from the edits and for what they leave out the record
        void lockOf(FormId reference, bool& locked, int& level);

        ReferenceRecords& mRecords;
        mutable std::mutex mMutex;
        std::map<FormId, LockEdit> mLocks;
        std::set<FormId> mDestroyed;
        /// The references whose item is below full condition or has mods: the condition (0 to 1000) with the mods over its
        /// ten low bits
        std::map<FormId, int> mConditions;
    };

    /// Gives the commands GetLocked, GetLockLevel, Lock, UnLock, GetDestroyed and SetDestroyed to the interpreter.
    /// Those that the command table does not have are left out.
    void addReferenceStateCommands(Interpreter& interpreter, ReferenceState& state);
}

#endif
