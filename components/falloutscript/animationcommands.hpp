#ifndef OPENFALLOUT_COMPONENTS_FALLOUTSCRIPT_ANIMATIONCOMMANDS_H
#define OPENFALLOUT_COMPONENTS_FALLOUTSCRIPT_ANIMATIONCOMMANDS_H

#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>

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
