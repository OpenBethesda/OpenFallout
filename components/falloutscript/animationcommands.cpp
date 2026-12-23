#include "animationcommands.hpp"

#include <algorithm>

#include "animgroups.hpp"
#include "arguments.hpp"

namespace FalloutScript
{
    std::string textureFileName(std::string_view texture)
    {
        std::string name(texture);
        // The last part of the name is the file: a dot in a folder name is not an extension
        const std::size_t dot = name.find_last_of("./\\");
        if (dot == std::string::npos || name[dot] != '.')
            name += ".dds";
        return name;
    }

    namespace
    {
        constexpr std::string_view openGroup = "Open";
        constexpr std::string_view closeGroup = "Close";
    }

    int OpenStates::stateOf(FormId reference, AnimationWorld& world) const
    {
        if (!world.hasOpenState(reference))
            return OpenState::none;
        // An object that does not animate being opened and closed only has the state it rests in
        if (world.hasGroup(reference, openGroup) && world.hasGroup(reference, closeGroup))
        {
            if (world.isGroupPlaying(reference, openGroup))
                return OpenState::opening;
            if (world.isGroupPlaying(reference, closeGroup))
                return OpenState::closing;
        }
        return restsOpen(reference) ? OpenState::open : OpenState::closed;
    }

    bool OpenStates::request(FormId reference, bool open, AnimationWorld& world)
    {
        const int state = stateOf(reference, world);
        // 0x5CED86 activates for Open above 2, 0x5CEDB6 for Close below 3, so Close activates a reference of state 0
        // too: that activation (0x573170 with no activator) is not done here
        if (state == OpenState::none || (open ? state <= OpenState::opening : state >= OpenState::closed))
            return false;
        rest(reference, open);
        world.playGroup(reference, open ? openGroup : closeGroup, true);
        return true;
    }

    bool OpenStates::toggle(FormId reference, AnimationWorld& world)
    {
        const int state = stateOf(reference, world);
        const bool open = state == OpenState::closed || state == OpenState::closing;
        request(reference, open, world);
        return open;
    }

    void OpenStates::turn(FormId reference, AnimationWorld& world, bool door)
    {
        const bool open = !restsOpen(reference);
        if (world.hasGroup(reference, openGroup) && world.hasGroup(reference, closeGroup))
        {
            // 0x47A640-0x47A659: nothing while either plays
            if (world.isGroupPlaying(reference, openGroup) || world.isGroupPlaying(reference, closeGroup))
                return;
            if (door)
                world.playOpenCloseSound(reference, open);
            rest(reference, open);
            world.playGroup(reference, open ? openGroup : closeGroup, true);
            return;
        }
        // 0x47A985-0x47AA22: bit 4 turns; the handlers of the base it calls then act only for an actor
        rest(reference, open);
    }

    bool OpenStates::activateWithoutActivator(FormId reference, AnimationWorld& world)
    {
        using Activation = AnimationWorld::Activation;
        // 0x573194-0x5731E8: an ash pile with a linked reference passes the activation on
        FormId linked = 0;
        const bool ashPile = world.isAshPile(reference, linked);
        if (ashPile && linked != 0)
            return activateWithoutActivator(linked, world);
        // The refusals that do not need an activator (0x573311-0x57333C returns true, 0x5733F5-0x573470 false)
        if (world.isDestroyedObject(reference))
            return true;
        if (world.refusesActivationWithoutActivator(reference))
            return false;
        // 0x5735E5-0x5735F9
        world.forgetActivationWatchers(reference);
        const Activation activation = world.activationOf(reference);
        if (activation == Activation::Static)
            return false;
        if (activation == Activation::IdleMarker)
            return true;
        // 0x56A290: the children, the one registered last first, with this reference as their activator (an ash
        // pile passes on none). One with a delay waits: after the loop the reference is queued on its cell once
        // (0x56A34B, 0x56A367-0x56A375), and the cell's tick activates it (tickDelayedChildren)
        bool delayed = false;
        for (const AnimationWorld::ActivationChild& child : world.activationChildren(reference))
        {
            if (child.mDelay > 0)
                delayed = true;
            else if (ashPile)
                activateWithoutActivator(child.mChild, world);
            else
                world.activateBy(child.mChild, reference);
        }
        if (delayed)
            queueDelayedChildren(reference, world);
        switch (activation)
        {
            case Activation::Activator:
            {
                // 0x5113F0. The water type (WNAM, [form+0x80]) refuses an activation with no activator (0x5805C0 ->
                // 0x580670) and its answer is not read (0x5117CC)
                world.playActivationSound(reference);
                turn(reference, world, false);
                const int state = stateOf(reference, world);
                world.switchRadioStation(reference, state == OpenState::open || state == OpenState::opening);
                return true;
            }
            case Activation::Terminal:
                // 0x501310. An open terminal goes to 0x5015F0, which without the player as activator does nothing
                // (0x501618-0x50162B -> 0x50172C), and is not turned (0x50135C-0x501379)
                if (world.interfaceSwitchingModes())
                    return false;
                if (stateOf(reference, world) == OpenState::open)
                    return true;
                world.chargeTerminalTheft(reference);
                turn(reference, world, false);
                return true;
            case Activation::Door:
                // 0x518AE3-0x518B48; no teleport and no lock test without an actor (0x5181A2-0x51871E)
                if (!world.linkRandomTeleport(reference))
                    return false;
                world.unlockDoor(reference);
                turn(reference, world, true);
                return true;
            default:
                // CONT 0x516E1C and the others: an activator that is no actor is refused
                return false;
        }
    }

    void OpenStates::queueDelayedChildren(FormId reference, AnimationWorld& world)
    {
        const FormId cell = world.queueCellOf(reference);
        if (cell == 0)
            return;
        const std::lock_guard lock(mMutex);
        std::vector<FormId>& queue = mQueues[cell];
        // 0x5455DD-0x545626: a parent queued already stays where it is, its sum going on
        if (std::find(queue.begin(), queue.end(), reference) != queue.end())
            return;
        mDelays[reference].mFlagged = true;
        // 0x5AE3D0 puts the new one at the head
        queue.insert(queue.begin(), reference);
    }

    void OpenStates::tickDelayedChildren(FormId cell, float seconds, AnimationWorld& world)
    {
        // The walk goes from the head on (0x54C834-0x54C89F); a parent that a child's activation queues goes in at
        // the head, behind the walk, and waits for the next tick
        std::size_t index = 0;
        while (true)
        {
            FormId parent = 0;
            float before = 0;
            {
                const std::lock_guard lock(mMutex);
                const auto queue = mQueues.find(cell);
                if (queue == mQueues.end() || index >= queue->second.size())
                    return;
                parent = queue->second[index];
                before = mDelays[parent].mElapsed;
            }
            // 0x56A3BB-0x56A3C4: the sum goes up by the frame's time
            const float after = before + seconds;
            bool waiting = false;
            for (const AnimationWorld::ActivationChild& child : world.activationChildren(parent))
            {
                // 0x56A3EC-0x56A3F9: a delay not above the old sum is done (or was none)
                if (!(before < child.mDelay))
                    continue;
                // 0x56A3FE-0x56A41C: the new sum reaches it, else it waits (0x56A423)
                if (after < child.mDelay)
                    waiting = true;
                else
                    world.activateBy(child.mChild, parent);
            }
            const std::lock_guard lock(mMutex);
            if (waiting)
                mDelays[parent].mElapsed = after;
            else
                mDelays.erase(parent); // 0x56A43C-0x56A450: unflagged, its sum 0
            const auto queue = mQueues.find(cell);
            if (queue == mQueues.end())
                return;
            const auto at = std::find(queue->second.begin(), queue->second.end(), parent);
            if (at == queue->second.end())
                continue; // the activations took it out: what was after it is at `index` now
            index = static_cast<std::size_t>(at - queue->second.begin());
            // 0x54C861-0x54C887: done, it leaves the queue
            if (waiting)
                ++index;
            else
                queue->second.erase(at);
        }
    }

    void OpenStates::releaseCell(FormId cell)
    {
        const std::lock_guard lock(mMutex);
        mQueues.erase(cell);
    }

    void OpenStates::leaveCell(FormId reference, FormId cell)
    {
        const std::lock_guard lock(mMutex);
        const auto delay = mDelays.find(reference);
        // 0x56A250: only a sum above 0 (one that the cell ticked) takes it out
        if (delay == mDelays.end() || !(delay->second.mElapsed > 0))
            return;
        // 0x545670: out of the cell's queue if the cell has one, and unflagged in any case
        const auto queue = mQueues.find(cell);
        if (queue != mQueues.end())
            queue->second.erase(
                std::remove(queue->second.begin(), queue->second.end(), reference), queue->second.end());
        delay->second.mFlagged = false;
    }

    void OpenStates::referenceLoaded(FormId reference, AnimationWorld& world)
    {
        {
            const std::lock_guard lock(mMutex);
            const auto delay = mDelays.find(reference);
            if (delay == mDelays.end() || !delay->second.mFlagged)
                return;
            delay->second.mElapsed = 0;
        }
        queueDelayedChildren(reference, world);
    }

    bool OpenStates::waitsOnDelayedChildren(FormId reference) const
    {
        const std::lock_guard lock(mMutex);
        const auto delay = mDelays.find(reference);
        return delay != mDelays.end() && delay->second.mFlagged;
    }

    void OpenStates::rest(FormId reference, bool open)
    {
        const std::lock_guard lock(mMutex);
        mOpen[reference] = open;
    }

    bool OpenStates::restsOpen(FormId reference) const
    {
        const std::lock_guard lock(mMutex);
        const auto found = mOpen.find(reference);
        return found != mOpen.end() && found->second;
    }

    bool OpenStates::knows(FormId reference) const
    {
        const std::lock_guard lock(mMutex);
        return mOpen.find(reference) != mOpen.end();
    }

    void OpenStates::clear()
    {
        const std::lock_guard lock(mMutex);
        mOpen.clear();
        mDelays.clear();
        mQueues.clear();
    }

    void addAnimationCommands(Interpreter& interpreter, OpenStates& states, AnimationWorld& world, Game game)
    {
        interpreter.setHandler("PlayGroup", [&world, game](CallContext& call) {
            // The group is a number of the table of the executable. The flag that follows it starts the group over when
            // it plays already (and the executable eases it in over a tenth of a second for each point of it, which
            // this does not)
            const std::string_view group = animationGroupName(game, intArgument(call, 0));
            if (call.mReference != 0 && !group.empty())
                world.playGroup(call.mReference, group, intArgument(call, 1) != 0);
            return 0.0;
        });
        interpreter.setHandler("IsAnimPlaying", [&world, game](CallContext& call) {
            if (call.mReference == 0)
                return 0.0;
            // With no group, any animation counts
            std::string_view group;
            if (!call.mArguments.empty())
            {
                group = animationGroupName(game, intArgument(call, 0));
                if (group.empty())
                    return 0.0;
            }
            return world.isGroupPlaying(call.mReference, group) ? 1.0 : 0.0;
        });
        // The compiled call holds the editor id of the idle as a string, which the executable looks up when the command
        // runs (0x483A00 at 0x5CB35A); it takes no form. It gives no value to scripts.
        interpreter.setHandler("PlayIdle", [&world](CallContext& call) {
            if (call.mReference != 0 && !call.mArguments.empty() && call.mArguments[0].mIsText)
                world.playIdle(call.mReference, call.mArguments[0].mText, 0);
            return 0.0;
        });
        // SwapTexture reference "shape" "texture": the reference is the first argument, not the one the command is
        // called on, and both names are strings; an empty name stops the script (0x5CF96B returns false)
        interpreter.setHandler("SwapTextureOnRef", [&world](CallContext& call) {
            if (call.mArguments.size() < 3 || !call.mArguments[1].mIsText || !call.mArguments[2].mIsText
                || call.mArguments[1].mText.empty() || call.mArguments[2].mText.empty())
            {
                call.mFailed = true;
                return 0.0;
            }
            if (const FormId target = formArgument(call, 0); target != 0)
                world.swapTexture(target, call.mArguments[1].mText, call.mArguments[2].mText);
            return 0.0;
        });
        interpreter.setHandler("GetOpenState", [&states, &world](CallContext& call) {
            return call.mReference != 0 ? static_cast<double>(states.stateOf(call.mReference, world)) : 0.0;
        });
        // FalloutNV.exe 0x5CED30 (Fallout3.exe 0x52A0F0): Open activates the object with no activator when its state
        // is above 2 (0x5CED86), Close when below 3 (0x5CEDB6), so Close also activates a reference of state 0, and
        // with no argument it closes. The name it stores after (0x578A30: 0x47C850 is a stub, so only extra 0x41) is
        // read when the 3D is built (0x55F970), so an object at rest is not played again
        interpreter.setHandler("SetOpenState", [&states, &world](CallContext& call) {
            if (call.mReference == 0)
                return 0.0;
            const bool open = intArgument(call, 0) != 0;
            const int state = states.stateOf(call.mReference, world);
            if (open ? state > OpenState::opening : state < OpenState::closed)
                states.activateWithoutActivator(call.mReference, world);
            return 0.0;
        });
    }
}
