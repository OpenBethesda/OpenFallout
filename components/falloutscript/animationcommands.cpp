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
        if (open ? (state == OpenState::open || state == OpenState::opening)
                 : (state == OpenState::closed || state == OpenState::closing))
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
        // runs (a form is accepted too). It gives no value to scripts.
        interpreter.setHandler("PlayIdle", [&world](CallContext& call) {
            if (call.mReference == 0 || call.mArguments.empty())
                return 0.0;
            const Value& idle = call.mArguments[0];
            if (idle.mIsText)
                world.playIdle(call.mReference, idle.mText, 0);
            else if (const FormId form = formArgument(call, 0); form != 0)
                world.playIdle(call.mReference, {}, form);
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
        // FalloutNV.exe 0x5CED30: the rest state turns only when it is the other one (Open when the state is above 2,
        // Close when it is below 3; with no argument it closes), and the group is asked for every time
        // (0x5CED9B, 0x5CEDCB). Missing feature: the state 0 of a base that is no ACTI, TERM, CONT or DOOR (0x47A490)
        interpreter.setHandler("SetOpenState", [&states, &world](CallContext& call) {
            if (call.mReference == 0)
                return 0.0;
            const bool open = intArgument(call, 0) != 0;
            const int state = states.stateOf(call.mReference, world);
            const bool turns = open ? state > OpenState::opening : state < OpenState::closed;
            if (turns)
                states.rest(call.mReference, open);
            // (whether the pending name restarts a group that plays already is not read: 0x55F9C2, 0x5638E5)
            world.playGroup(call.mReference, open ? openGroup : closeGroup, turns);
            return 0.0;
        });
    }
}
