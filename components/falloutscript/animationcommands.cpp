#include "animationcommands.hpp"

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
        // Open (UNREAD, G40): 0x4213C0 hands extra 0x7C to process vfunc 0x60C and removes it
        const Activation activation = world.activationOf(reference);
        if (activation == Activation::Static)
            return false;
        if (activation == Activation::IdleMarker)
            return true;
        // 0x56A290: the children, the one registered last first, with this reference as their activator (an ash
        // pile passes on none). Missing feature: a child with a delay is queued on the cell (0x5455C0) and activated
        // when the time the cell counts passes it (0x56A380); whether that time is game or real time is G45's
        for (const AnimationWorld::ActivationChild& child : world.activationChildren(reference))
        {
            if (child.mDelay > 0)
                continue;
            if (ashPile)
                activateWithoutActivator(child.mChild, world);
            else
                world.activateBy(child.mChild, reference);
        }
        switch (activation)
        {
            case Activation::Activator:
                // 0x5113F0. Open (UNREAD, G40): what [form+0x80] (WNAM) and [form+0x84] (RNAM, 0x8325B0) do
                world.playActivationSound(reference);
                turn(reference, world, false);
                return true;
            case Activation::Terminal:
                // 0x501310. Open (UNREAD, G40): the global test 0x709BC0 that refuses first, and the open terminal's
                // 0x5015F0 -> 0x50172C, which does not turn it (0x50135C-0x501379)
                if (stateOf(reference, world) == OpenState::open)
                    return true;
                world.chargeTerminalTheft(reference);
                turn(reference, world, false);
                return true;
            case Activation::Door:
                // 0x518AE3-0x518B48; no teleport and no lock test without an actor (0x5181A2-0x51871E). Open (UNREAD,
                // G42): a door with a random teleport list (0x5195E0, 0x519810)
                world.unlockDoor(reference);
                turn(reference, world, true);
                return true;
            default:
                // CONT 0x516E1C and the others: an activator that is no actor is refused
                return false;
        }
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
