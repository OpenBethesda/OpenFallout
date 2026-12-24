#ifndef OPENFALLOUT_COMPONENTS_FALLOUTSCRIPT_ANIMATIONCOMMANDS_H
#define OPENFALLOUT_COMPONENTS_FALLOUTSCRIPT_ANIMATIONCOMMANDS_H

#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "interpreter.hpp"
#include "saveaccess.hpp"
#include "vanillacommands.hpp"

namespace FalloutScript
{
    /// The animations that an object holds in its model, as scripts ask for them (PlayGroup, IsAnimPlaying and the
    /// open state of doors and switches)
    class AnimationWorld
    {
    public:
        virtual ~AnimationWorld() = default;

        /// Whether the model of the reference has the group (a name of the table of the executable, in any case; a
        /// group named `<name>_<variant>` counts for `name`)
        virtual bool hasGroup(FormId reference, std::string_view group) = 0;
        /// Plays the group on the model of the reference, once from its start. `flag` is the one of PlayGroup: every
        /// group but Idle ends, the group starts over even when it plays, and it eases in over a tenth of a second for
        /// each point of the flag (NV 0x5C0DF0 for an object that is not an actor). Without a flag (a door that opens
        /// or closes) the group starts over and the rest goes on. False when the model has no such group.
        virtual bool playGroup(FormId reference, std::string_view group, std::optional<int> flag) = 0;
        /// Whether a group plays on the model of the reference: the named one, or any when the name is empty
        virtual bool isGroupPlaying(FormId reference, std::string_view group) = 0;
        /// Has the character or creature play an idle record, named by its editor id (any case) or by the form (when
        /// the name is empty), once. False when the records or the files have no such idle for it.
        virtual bool playIdle(FormId reference, std::string_view name, FormId idle) = 0;
        /// Gives the shape of the model of the reference named so (the name of its node in the file, as
        /// "PipBoyCard01:0") the picture of the file under `textures`, written as the scripts write it: no folder of
        /// textures, no extension. Only the model the reference has now gets it, once: nothing is kept for a model
        /// that is made later (NV 0x5CF860). True for a known reference, also when it has no model or no such shape.
        virtual bool swapTexture(FormId reference, std::string_view shape, std::string_view texture) = 0;
        /// Whether the reference has an open state at all (0x47A490 from GetOpenState's 0x47B250): its base is an
        /// activator (form type 0x15), a terminal (0x17), a container (0x1B) or a door (0x1C); any other base has state
        /// 0. The host answers; the default keeps every reference in the open and closed states.
        virtual bool hasOpenState(FormId /*reference*/) { return true; }

        // ---- An activation that nothing does (SetOpenState: FalloutNV.exe 0x573170 with no activator, Fallout3.exe
        // 0x4EE000). The host answers; the defaults keep a plain activator that only turns open and closed. ----

        /// What the base of the reference does then: the switch on its form type (0x573632-0x573655, table 0x5737B4)
        /// and the activation of the base (vfunc 0x124)
        enum class Activation
        {
            /// ACTI 0x5113F0: its activation sound, then it turns
            Activator,
            /// TERM 0x501310
            Terminal,
            /// CONT 0x516DC0: nothing without an actor
            Container,
            /// DOOR 0x5180B0: unlocked, then it turns with its sounds
            Door,
            /// STAT, SCOL, MSTT and TREE: refused before anything (0x57365C)
            Static,
            /// IDLM: done before anything (0x573661)
            IdleMarker,
            /// Any other base: its activation needs an actor, so only the children are activated (the pick-up family
            /// 0x50F670, FURN 0x5095B0, NOTE 0x5E9360, CREA 0x5FA330; NPC_ 0x607990, whose exits give false with no
            /// effect and whose other cases read the missing activator, 0x607A7D, so they get the same)
            Other,
        };
        virtual Activation activationOf(FormId /*reference*/) { return Activation::Activator; }
        /// Whether the reference is no actor and destroyed (form flag 0x800000: its record or SetDestroyed, 0x477BA0;
        /// 0x573311-0x57333C)
        virtual bool isDestroyedObject(FormId /*reference*/) { return false; }
        /// Whether the reference refuses an activation with no activator: a door with record flag 0x100 (0x57B460) or a
        /// reference that only its activation parents activate (XAPD bit 0, 0x41EB60; a missing activator is never one
        /// of them, 0x4336F0)
        virtual bool refusesActivationWithoutActivator(FormId /*reference*/) { return false; }
        /// An ash pile (DefaultAshPile1 or 2) with its linked reference (extra 0x89) in `linked`, 0 for none
        virtual bool isAshPile(FormId /*reference*/, FormId& linked)
        {
            linked = 0;
            return false;
        }
        struct ActivationChild
        {
            FormId mChild = 0;
            /// The delay of the XAPR/XACR entry of the child that names this parent, in seconds
            float mDelay = 0;
        };
        /// The references whose XAPR or XACR names this one as their activation parent, the one registered last first
        /// (extra 0x54, built by 0x41EDD0 with each new one at the head)
        virtual std::vector<ActivationChild> activationChildren(FormId /*reference*/) { return {}; }
        /// The activator activates the target as any activation does (its OnActivate block included)
        virtual void activateBy(FormId /*target*/, FormId /*activator*/) {}
        /// The activation sound of an activator (VNAM, [form+0x78]), once at the reference (0x511609-0x51178A)
        virtual void playActivationSound(FormId /*reference*/) {}
        /// The open (true) or close sound of a door ([door+0x78] / [door+0x7C], 0x47A688-0x47A6D3)
        virtual void playOpenCloseSound(FormId /*reference*/, bool /*open*/) {}
        /// A door with a lock (its own extra 0x2A, else that of the door on the other side, 0x5691F0) loses the locked
        /// flag and its +0xC count; the level and the key stay (0x517360 -> 0x430A90, 0x518AE3-0x518B05)
        virtual void unlockDoor(FormId /*reference*/) {}
        /// The cell whose runtime data holds the reference's queue of delayed children ([cell+0xC4], made when the cell
        /// gets its data at 0x544D14-0x544D55 and freed at 0x5451B2), or 0 when its cell has none: then 0x5455C0 queues
        /// nothing and flags nothing (0x5455CC-0x5455D3)
        virtual FormId queueCellOf(FormId /*reference*/) { return 0; }
        /// The actors that packages set on the reference (extra 0x7C, added by process slot +0x7F4, 0x902290 /
        /// 0x912B00 -> 0x421310) are told of the activation and the list goes (0x5735E5-0x5735F9). Told of one with no
        /// activator, a high process reads the missing activator (0x904000, 0x904010) and the others do nothing
        /// (0x8D05E0): only the list goes.
        virtual void forgetActivationWatchers(FormId /*reference*/) {}
        /// Whether the interface is between modes: [[0x11D8A80]+0x4BC] == 2 (0x709BC0), the state that the request
        /// 0x70F4E0 starts and 0x70EE80 moves on. A terminal refuses then, before anything (0x501338-0x501346).
        virtual bool interfaceSwitchingModes() { return false; }
        /// An activator with a radio station (RNAM, a talking activator) starts it at the reference when it is open or
        /// opening after the turn, and stops it otherwise (0x5117E1-0x511816 -> 0x8325B0); one without does nothing
        virtual void switchRadioStation(FormId /*reference*/, bool /*open*/) {}
        /// A door with no teleport of its own whose base has a random teleport list (0x5194D0) picks a destination
        /// door (0x5195E0) and both are linked (0x519810). False when the pick finds none: the host shows the message
        /// of setting 0x11C9384 and the door refuses (0x51812F-0x518175). True for any other door.
        virtual bool linkRandomTeleport(FormId /*reference*/) { return true; }
        /// The owned-terminal rule (0x5014C0-0x5015A4): an owner (0x567790), a base without "unlocked by default"
        /// ([form+0xA5] bit 2), and an owning faction without [faction+0x34] bit 2 or an owner whose karma is neither
        /// evil nor very evil (0x47E040): the player takes fKarmaModStealing (-5.0) as RewardKarma does (0x94FD30)
        virtual void chargeTerminalTheft(FormId /*reference*/) {}
    };

    /// The file of the picture that a script names: a name with no extension (as scripts write them) is a DDS file,
    /// a name with one is kept
    std::string textureFileName(std::string_view texture);

    /// What GetOpenState gives
    namespace OpenState
    {
        /// A reference whose base has no open state (and no reference)
        constexpr int none = 0;
        constexpr int open = 1;
        constexpr int opening = 2;
        constexpr int closed = 3;
        constexpr int closing = 4;
    }

    /// Whether the doors, the switches and the other objects with an Open and a Close animation are open. An object
    /// rests open or closed (closed until something opens it), and while its Open or Close animation plays it is on
    /// the way. An object whose model has not both of those never is: it only rests.
    class OpenStates
    {
        template <class T>
        friend struct SaveAccess;

    public:
        /// The state of the object, one of OpenState
        int stateOf(FormId reference, AnimationWorld& world) const;

        /// SetOpenState: opens the object, or closes it, unless it is so or on the way (open or opening to open,
        /// closed or closing to close). The object rests in the new state at once, and the animation takes its
        /// time. Returns whether anything was done.
        bool request(FormId reference, bool open, AnimationWorld& world);

        /// Opens a closed object and closes an open one, as the activation of a door does. Returns whether it is open.
        bool toggle(FormId reference, AnimationWorld& world);

        /// The turn of an activation (0x47A560): with both the Open and the Close animation, nothing while either
        /// plays, else the object rests the other way and plays the animation (and a door its sound); without them it
        /// only rests the other way
        void turn(FormId reference, AnimationWorld& world, bool door);

        /// An activation that nothing does (0x573170 with no activator), which SetOpenState makes. Returns what
        /// 0x573170 returns.
        bool activateWithoutActivator(FormId reference, AnimationWorld& world);

        // ---- The children activated after a delay (the queue of the cell, FalloutNV.exe 0x5455C0 / 0x54C740 /
        // 0x56A380, Fallout3.exe 0x4DA6C0 / 0x4DE740 / 0x4F2970). The host drives it. ----

        /// One cell's tick of its queue (0x54C821-0x54C89F), with the frame's game time (the frame timer's +0xC: the
        /// frame's milliseconds held to 10..166, times 0.001, times the time scale, 0 while the timer is paused;
        /// 0xAA4EE0, Fallout3.exe 0x86C280). The host calls it for the current interior, or for each cell of the
        /// exterior grid whose load state is 6 (0x455490, 0x450FF0), and not while a menu holds the game (0x702360;
        /// Fallout3.exe 0x619160). From the parent queued last on, each adds the time; a child whose delay is above the
        /// old sum and not above the new one is activated with the parent as its activator; once no delay is ahead
        /// the parent leaves the queue, unflagged, its sum back to 0.
        void tickDelayedChildren(FormId cell, float seconds, AnimationWorld& world);
        /// The cell's runtime data is freed (0x5451B2): its queue goes; the flags and the sums of the parents stay
        void releaseCell(FormId cell);
        /// The reference leaves the cell (0x54CBAA-0x54CBBD): with a sum above 0 it leaves the cell's queue and loses
        /// its flag (0x545670); the sum stays
        void leaveCell(FormId reference, FormId cell);
        /// The saved changes of the reference are applied: a flagged one starts its sum over (0x42DBB4) and is queued
        /// again (REFR vfunc +0x84, 0x5627C0 -> 0x5455C0)
        void referenceLoaded(FormId reference, AnimationWorld& world);
        /// Whether the reference waits on delayed children (its change flag 0x4000000, which saves keep)
        bool waitsOnDelayedChildren(FormId reference) const;

        /// The object rests open or closed without an animation (how a loaded object starts)
        void rest(FormId reference, bool open);
        bool restsOpen(FormId reference) const;
        /// Whether the state of the object was set (by rest or a request), so that the state it is loaded in, which a
        /// record may give, does not take the place of it
        bool knows(FormId reference) const;
        /// Forgets all states (a game is loaded or begun)
        void clear();

    private:
        // A script that Lua starts sets the state on the thread of Lua while the thread of the frame reads it
        mutable std::mutex mMutex;
        std::unordered_map<FormId, bool> mOpen;

        struct DelayedChildren
        {
            /// The time summed since the activation ([extra 0x54 + 0x14]); never saved
            float mElapsed = 0;
            /// Change flag 0x4000000
            bool mFlagged = false;
        };
        std::unordered_map<FormId, DelayedChildren> mDelays;
        /// The queues of the cells that have runtime data, each with the parent queued last first (0x5AE3D0)
        std::unordered_map<FormId, std::vector<FormId>> mQueues;

        /// 0x5455C0: appends the parent to its cell's queue, flagged, unless it is there
        void queueDelayedChildren(FormId reference, AnimationWorld& world);
    };

    /// Gives the commands of animations to the interpreter: PlayGroup, IsAnimPlaying, PlayIdle, GetOpenState,
    /// SetOpenState
    /// and SwapTextureOnRef.
    /// The groups scripts name by number are the ones of the table of the game.
    void addAnimationCommands(Interpreter& interpreter, OpenStates& states, AnimationWorld& world, Game game);
}

#endif
