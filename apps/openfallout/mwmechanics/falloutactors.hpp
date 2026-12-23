#ifndef OPENFALLOUT_MWMECHANICS_FALLOUTACTORS_H
#define OPENFALLOUT_MWMECHANICS_FALLOUTACTORS_H

#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <random>
#include <vector>

#include <components/esm/formid.hpp>
#include <components/esm/position.hpp>
#include <components/esm/refid.hpp>
#include <components/esm3/refnum.hpp>

#include <osg/Vec3f>

#include "../mwworld/ptr.hpp"
#include "falloutnavmeshes.hpp"
namespace OFWorld
{
    class CellStore;
}

namespace OFMechanics
{
    class ProcessLists;

    /// What the characters and creatures of Fallout 3 and New Vegas do while they are in the world: each follows the AI
    /// package of its list that its schedule says is on at the time of the game (ESM4::choosePackage) and goes where
    /// the package sends it. The game has no mechanics for them yet, so this moves them itself: it asks the navigator
    /// for a path, follows it at the speed of the walking animation (which the animation turns into walking, as it
    /// does for anything that is moved), and keeps their feet on the ground.
    ///
    /// What it does for a package is in ESM4::packageBehaviour: a character goes to the place (Travel, Guard, Eat,
    /// Sleep: it stands near the reference the package names), goes about around it, stopping now and then (Sandbox,
    /// Wander, Patrol) or keeps near another character, walking after it when it goes and running when far behind
    /// (Follow, Accompany: the target is a reference, the player among them). A package with conditions is followed
    /// when the scripts say that they hold (FalloutScripts::packageConditionsHold); the other kinds of package and
    /// places and targets in a cell that is not loaded are left for the next package in the list. The packages that a
    /// script gave the character (AddScriptPackage) come before all of them.
    ///
    /// A script can also tell a character to follow another one, as a companion does (follow): that takes the place
    /// of the packages until it is told to stop: that lasts while its cell is unloaded and loaded again, but is not
    /// kept in a save game.
    class FalloutActors
    {
    public:
        FalloutActors();
        ~FalloutActors();

        /// Whether the reference is a character or creature of Fallout, which this takes care of
        static bool handles(const OFWorld::Ptr& ptr);

        /// Starts to follow the packages of an actor (one that has none is not looked at again)
        void add(const OFWorld::Ptr& ptr);
        void remove(const OFWorld::Ptr& ptr);
        /// An actor that moved to another cell is another reference
        void updatePtr(const OFWorld::Ptr& old, const OFWorld::Ptr& ptr);
        void drop(const OFWorld::CellStore* cell);
        /// Forgets everything, the commands of scripts too: a game was loaded or ended (the cells are unloaded by then)
        void clear();

        /// Makes the actor follow the target (a character or the player), keeping within `distance` units of it (0:
        /// the usual distance). Whatever the packages say, until stopFollowing.
        void follow(const OFWorld::Ptr& ptr, const OFWorld::Ptr& target, float distance);
        void stopFollowing(const OFWorld::Ptr& ptr);
        /// Forgets the follow command that outlives the cell (ResurrectActor: it went with the old process)
        void forgetCommand(const ESM::RefNum& actor) { mCommands.erase(actor); }

        /// StartConversation (NV 0x8B2170): the speaker walks up to the target (empty for the player) and talks of
        /// `topic` (0 for the greeting); a target that is a character waits for it, and faces the speaker when
        /// `headTrack`
        void startConversation(
            const OFWorld::Ptr& speaker, const OFWorld::Ptr& target, std::uint32_t topic, bool headTrack);

        /// A blow throws the character back: it goes along the ground at `velocity` (units a second), which falls to
        /// nothing over `seconds`, is stopped by what is in its way, and falls (and is hurt by the fall) when the ground
        /// ends under it
        void knock(const OFWorld::Ptr& ptr, const osg::Vec3f& velocity, float seconds);

        /// Looks at the packages again at the next update: the package that a script gave the actor is read anew, and
        /// so are the conditions of its own
        void evaluate(const OFWorld::Ptr& ptr);
        /// See OFBase::MechanicsManager::restartFalloutPackages
        void restart(const OFWorld::Ptr& ptr, bool tell);

        /// PlaceAtMe made the actor (NV 0x5C4F9A, 0x8BCD20): it is unseen, and fades in over
        /// fActorTeleportFadeSeconds while its process is High (0x8FE8F0 with 0; the ramp of 0x8FEC10)
        void fadeIn(const OFWorld::Ptr& ptr, const ProcessLists& tiers);
        /// MoveToMarkerWithFade (NV 0x8FE9E0): an actor with a High process stops walking, and `move` runs when the
        /// fade timer (1 s, kept when one runs already) has run down by the frame time (0x8FED76). False for any other
        /// actor, for which `move` is not kept.
        bool moveAfterFade(const OFWorld::Ptr& ptr, const ProcessLists& tiers, std::function<void()> move);

        /// The package the actor follows now: the id of the record, unset for an actor that follows none (or has no
        /// mind)
        ESM::FormId currentPackage(const OFWorld::Ptr& ptr) const;
        /// Whether a blow threw the actor and it is not on its feet again (it is moved by the force of the blow, not by
        /// its character controller)
        bool isThrown(const OFWorld::Ptr& ptr) const;
        /// SetPackDuration: the package that the actor follows is done once this many hundredths of a game hour have gone
        /// (0 for no limit), counted from now; nothing happens for an actor that follows none
        void setPackageDuration(const OFWorld::Ptr& ptr, double hundredths);

        /// One frame of the actors whose tier is High or Middle High (rule A.T4: the tiers below keep only what an
        /// actor that is not near needs, and are not moved)
        void update(float duration, const ProcessLists& tiers);
        /// The character that the player talks with turns to the player (the minds are not updated while a
        /// conversation pauses the world, so this is done for that one in each frame, paused or not)
        void faceSpeaker(float duration);

        std::size_t size() const { return mMinds.size(); }

        /// The characters it follows, and those that are loaded and have no mind (nothing to do and no one to fight, such as
        /// a character that stands by and sees what the player does), that are within `radius` units of `position` (the same
        /// space is for the caller to check)
        void getObjectsInRange(const osg::Vec3f& position, float radius, std::vector<OFWorld::Ptr>& objects) const;

        /// The player goes through a load door (before its load): the actors that may come out with it are taken
        void playerUsesDoor(const OFWorld::Ptr& player, ESM::RefId cell, const ESM::Position& destination);
        /// When the player's load has ended, those actors are put where the player is (NV 0x973DE0)
        void placeDoorFollowers();
        /// The actors that got a High process are put on the navmesh and out of the player's way (NV 0x881860)
        void place(const std::vector<OFWorld::Ptr>& actors);
        /// The player's update (NV 0x93F3F8 to 0x93F448): standing on the Havok material ELEVATOR puts its followers by
        /// it, once each time it steps on
        void playerOnElevator();

        /// What the game keeps of one actor
        struct Mind;

    private:
        /// What a script told a character to do, kept for as long as it is not told to stop, in a cell that is loaded
        /// or not
        struct Command
        {
            bool mPlayer = false;
            ESM::RefNum mTarget;
            float mDistance = 0.f;
        };

        Mind& makeMind(const OFWorld::Ptr& ptr);
        /// The fade in of the actors with no mind (those with one fade in their Mind), by their alpha
        std::map<const OFWorld::LiveCellRefBase*, float> mFadingIn;
        void fadeInUnminded(float duration, const ProcessLists& tiers);
        /// The moves of MoveToMarkerWithFade for the actors with no mind (those with one keep it in their Mind)
        struct MoveLater
        {
            float mTimer = 0.f;
            std::function<void()> mMove;
        };
        std::map<const OFWorld::LiveCellRefBase*, MoveLater> mMovingLater;
        void moveUnmindedLater(float duration, const ProcessLists& tiers);
        /// NV 0x8AD1C0 for the actors behind `leader`, put at `base` with `heading`
        void placeLine(
            const OFWorld::Ptr& leader, const std::vector<ESM::RefNum>& line, osg::Vec3f base, float heading);
        static void obey(Mind& mind, const Command& command);

        std::map<const OFWorld::LiveCellRefBase*, std::unique_ptr<Mind>> mMinds;
        /// The characters of the cells that are loaded and that have no mind: they are there to be seen, and to see
        std::map<const OFWorld::LiveCellRefBase*, OFWorld::Ptr> mUnminded;
        std::map<ESM::RefNum, Command> mCommands;
        /// The navmeshes of the cells that are loaded, with what the actors marked on them
        FalloutNavMeshes mNavMeshes;
        std::mt19937 mPlaceRandom{ std::random_device{}() };

        /// The actors taken when the player went through a load door, and the cell it left
        struct DoorFollower
        {
            ESM::RefNum mRef;
            bool mTeammate = false;
            /// Its followers, and theirs, in the order 0x8AD1C0 lines them up behind it
            std::vector<ESM::RefNum> mLine;
        };
        std::vector<DoorFollower> mDoorFollowers;
        const OFWorld::CellStore* mDoorFrom = nullptr;
        /// NV 0x973DE0's choice of the actors that go with the player, each with its line
        std::vector<DoorFollower> takeFollowers() const;
        /// NV 0x973DE0's move of them to the player; `door` for the pass after a load door (0x93C07C)
        void placeFollowers(const std::vector<DoorFollower>& followers, bool door);
        /// The controller's flag 0x20000 (a contact on ELEVATOR) and [player+0x205] (the pass ran for it)
        bool mElevatorFlag = false;
        bool mElevatorPlaced = false;
    };
}

#endif
