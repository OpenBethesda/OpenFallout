#ifndef OPENFALLOUT_COMPONENTS_FALLOUTSCRIPT_ANIMATIONCOMMANDS_H
#define OPENFALLOUT_COMPONENTS_FALLOUTSCRIPT_ANIMATIONCOMMANDS_H

#include <mutex>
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
        /// Plays the group on the model of the reference, once from its start. A group that plays already goes on
        /// where it is, unless `restart` (the flag of PlayGroup). False when the model has no such group.
        virtual bool playGroup(FormId reference, std::string_view group, bool restart) = 0;
        /// Whether a group plays on the model of the reference: the named one, or any when the name is empty
        virtual bool isGroupPlaying(FormId reference, std::string_view group) = 0;
        /// Has the character or creature play an idle record, named by its editor id (any case) or by the form (when
        /// the name is empty), once. False when the records or the files have no such idle for it.
        virtual bool playIdle(FormId reference, std::string_view name, FormId idle) = 0;
        /// Gives the shape of the model of the reference named so (the name of its node in the file, as
        /// "PipBoyCard01:0") the picture of the file under `textures`, written as the scripts write it: no folder of
        /// textures, no extension. The model keeps it for as long as the reference does, also when the reference is not
        /// in the world yet (a card that is switched on afterwards) or its model is made again. Always true for a
        /// reference that is known: the model may not be there to show it yet.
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
            /// 0x50F670, FURN 0x5095B0, NOTE 0x5E9360, CREA 0x5FA330; NPC_ 0x607990 is G43's)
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
    };

    /// Gives the commands of animations to the interpreter: PlayGroup, IsAnimPlaying, PlayIdle, GetOpenState,
    /// SetOpenState
    /// and SwapTextureOnRef.
    /// The groups scripts name by number are the ones of the table of the game.
    void addAnimationCommands(Interpreter& interpreter, OpenStates& states, AnimationWorld& world, Game game);
}

#endif
