#include "referencestate.hpp"

#include <algorithm>

#include "arguments.hpp"
#include "itemcopy.hpp"

namespace FalloutScript
{
    ReferenceState::ReferenceState(ReferenceRecords& records)
        : mRecords(records)
    {
    }

    void ReferenceState::clear()
    {
        const std::lock_guard lock(mMutex);
        mLocks.clear();
        mDestroyed.clear();
        mConditions.clear();
    }

    int ReferenceState::condition(FormId reference) const
    {
        const std::lock_guard lock(mMutex);
        const auto found = mConditions.find(reference);
        return found == mConditions.end() ? 1000 : found->second & 1023;
    }

    int ReferenceState::mods(FormId reference) const
    {
        const std::lock_guard lock(mMutex);
        const auto found = mConditions.find(reference);
        return found == mConditions.end() ? 0 : found->second >> 10;
    }

    void ReferenceState::setCondition(FormId reference, int condition, int mods)
    {
        const std::lock_guard lock(mMutex);
        const int key = (condition == mendedCondition ? condition : std::clamp(condition, 0, 1000))
            | (std::clamp(mods, 0, 7) << 10);
        if (key == 1000)
            mConditions.erase(reference);
        else
            mConditions[reference] = key;
    }

    void ReferenceState::lockOf(FormId reference, bool& locked, int& level)
    {
        locked = false;
        level = 0;
        const auto found = mLocks.find(reference);
        const LockEdit edit = found != mLocks.end() ? found->second : LockEdit();
        if (!edit.mLocked || !edit.mLevel)
        {
            bool recordLocked = false;
            int recordLevel = 0;
            if (mRecords.initialLock(reference, recordLocked, recordLevel))
            {
                locked = recordLocked;
                level = recordLevel;
            }
        }
        if (edit.mLocked)
            locked = *edit.mLocked;
        if (edit.mLevel)
            level = *edit.mLevel;
    }

    bool ReferenceState::isLocked(FormId reference)
    {
        const std::lock_guard lock(mMutex);
        bool locked;
        int level;
        lockOf(reference, locked, level);
        return locked;
    }

    int ReferenceState::lockLevel(FormId reference)
    {
        const std::lock_guard lock(mMutex);
        bool locked;
        int level;
        lockOf(reference, locked, level);
        return level;
    }

    void ReferenceState::lock(FormId reference, int level)
    {
        const std::lock_guard lock(mMutex);
        LockEdit& edit = mLocks[reference];
        edit.mLocked = true;
        // 0x5CC08B-0x5CC093: a level other than 0 is written as a byte (a negative one wraps); 0 keeps the level
        if (level != 0)
            edit.mLevel = static_cast<std::uint8_t>(level);
    }

    void ReferenceState::unlock(FormId reference)
    {
        const std::lock_guard lock(mMutex);
        mLocks[reference].mLocked = false;
    }

    bool ReferenceState::isDestroyed(FormId reference) const
    {
        const std::lock_guard lock(mMutex);
        return mDestroyed.count(reference) != 0;
    }

    void ReferenceState::setDestroyed(FormId reference, bool destroyed)
    {
        const std::lock_guard lock(mMutex);
        if (destroyed)
            mDestroyed.insert(reference);
        else
            mDestroyed.erase(reference);
    }

    void addReferenceStateCommands(Interpreter& interpreter, ReferenceState& state)
    {
        interpreter.setHandler("GetLocked", [&state](CallContext& call) {
            return call.mReference != 0 && state.isLocked(call.mReference) ? 1.0 : 0.0;
        });
        interpreter.setHandler("GetLockLevel", [&state](CallContext& call) {
            return call.mReference != 0 ? static_cast<double>(state.lockLevel(call.mReference)) : 0.0;
        });
        // The level is the first argument and optional (0 when not given, 0x5CBF93); the second refreshes the door on
        // the other side (0x43A210), which nothing here has
        interpreter.setHandler("Lock", [&state](CallContext& call) {
            if (call.mReference != 0)
                state.lock(call.mReference, call.mArguments.empty() ? 0 : intArgument(call, 0));
            return 0.0;
        });
        interpreter.setHandler("UnLock", [&state](CallContext& call) {
            if (call.mReference != 0)
                state.unlock(call.mReference);
            return 0.0;
        });
        interpreter.setHandler("GetDestroyed", [&state](CallContext& call) {
            return call.mReference != 0 && state.isDestroyed(call.mReference) ? 1.0 : 0.0;
        });
        interpreter.setHandler("SetDestroyed", [&state](CallContext& call) {
            if (call.mReference != 0)
                state.setDestroyed(call.mReference, intArgument(call, 0) != 0);
            return 0.0;
        });
    }
}
