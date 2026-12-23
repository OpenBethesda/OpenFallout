#include "falloutactors.hpp"
#include "processlists.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <tuple>
#include <utility>
#include <vector>

#include <components/debug/debuglog.hpp>
#include <components/esm/util.hpp>
#include <components/esm4/loadachr.hpp>
#include <components/esm4/loadacti.hpp>
#include <components/esm4/loadalch.hpp>
#include <components/esm4/loadammo.hpp>
#include <components/esm4/loadarmo.hpp>
#include <components/esm4/loadbook.hpp>
#include <components/esm4/loadcell.hpp>
#include <components/esm4/loadcont.hpp>
#include <components/esm4/loadcrea.hpp>
#include <components/esm4/loaddoor.hpp>
#include <components/esm4/loadflor.hpp>
#include <components/esm4/loadfurn.hpp>
#include <components/esm4/loadimod.hpp>
#include <components/esm4/loadingr.hpp>
#include <components/esm4/loadligh.hpp>
#include <components/esm4/loadmgef.hpp>
#include <components/esm4/loadmisc.hpp>
#include <components/esm4/loadmstt.hpp>
#include <components/esm4/loadnpc.hpp>
#include <components/esm4/loadpack.hpp>
#include <components/esm4/loadscol.hpp>
#include <components/esm4/loadstat.hpp>
#include <components/esm4/loadtact.hpp>
#include <components/esm4/loadterm.hpp>
#include <components/esm4/loadtree.hpp>
#include <components/esm4/loadweap.hpp>
#include <components/esm4/packageschedule.hpp>
#include <components/falloutscript/actorstatus.hpp>
#include <components/falloutscript/aimemory.hpp>
#include <components/falloutscript/animationcommands.hpp>
#include <components/falloutscript/fightai.hpp>
#include <components/falloutscript/pathfollower.hpp>
#include <components/falloutscript/worldrules.hpp>
#include <components/misc/constants.hpp>
#include <components/misc/convert.hpp>
#include <components/misc/mathutil.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/nifbullet/havokshape.hpp>
#include <components/resource/niffilemanager.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/sceneutil/positionattitudetransform.hpp>

#include <osg/Quat>

#include "../mwbase/environment.hpp"
#include "../mwbase/luamanager.hpp"
#include "../mwbase/world.hpp"
#include "../mwclass/esm4base.hpp"
#include "../mwclass/esm4creature.hpp"
#include "../mwclass/esm4npc.hpp"
#include "../mwphysics/collisiontype.hpp"
#include "../mwphysics/raycasting.hpp"
#include "../mwrender/camera.hpp"
#include "../mwrender/falloutactoranimation.hpp"
#include "../mwscript/falloutscripts.hpp"
#include "../mwworld/cellstore.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/timestamp.hpp"
#include "../mwworld/worldmodel.hpp"

#include "falloutnavmeshes.hpp"
#include "falloutpackages.hpp"

namespace OFMechanics
{
    namespace
    {
        /// The game time as hours since the start (days times 24 plus the hour of the day)
        double gameHours(const OFWorld::TimeStamp& stamp)
        {
            return stamp.getDay() * 24.0 + stamp.getHour();
        }
    }

    namespace
    {
        // How often the packages of an actor are looked at again, in seconds: the time of the game goes by slowly, and
        // an actor that changes its mind twice in a second looks lost
        constexpr float reviewInterval = 1.f;
        // A frame that took longer than this is a pause of the game or a load, not time in which people walk
        constexpr float longestStep = 0.25f;
        // Within this distance (across the ground) of a point of its path an actor goes on to the next
        constexpr float waypointDistance = 20.f;
        // Two places that are further apart in height than this are not on the same floor, however near they are on the
        // map: a character below a bed in a loft has not reached it
        constexpr float floorReach = 128.f;
        // A path is followed from the navigator's points on the surface; the feet are put on the ground that a ray
        // finds from this far above them to this far below them
        constexpr float groundProbeUp = 48.f;
        constexpr float groundProbeDown = 160.f;
        // How long it waits before it asks for a path again, after there was none, and before it tries again to go
        // where it could not
        constexpr float pathRetryTime = 1.f;
        /// fINIDetectDoorsForPathingTime:Pathing (NV 0x11E029C, an INI setting): the door probe runs every 0.8 to 1.2
        /// times it
        constexpr float doorProbeTime = 0.5f;
        constexpr float giveUpTime = 10.f;
        // A package that scripts wait for and has had no path for this long is logged once (the navigator makes its
        // mesh as the player goes about, and a character in a cell that it does not make one for waits for ever)
        constexpr float pathWaitingReport = 10.f;
        // A thrown actor looks for what it meets from this far above its feet
        constexpr float straightKneeHeight = 35.f;
        // A follower asks for a new path when the one it follows has gone this far from where its path ends
        constexpr float repathDistance = 150.f;
        // How often a character at peace looks for the player to go for, in seconds
        constexpr float sightInterval = 0.5f;
        // Characters see each other from this far above their feet
        constexpr float eyeHeight = 110.f;
        // A character that goes for its target stops at this share of the distance it attacks from, so that it does not
        // start again at once when the target steps back
        constexpr float engageShare = 0.9f;
        // A character that goes for its target asks for a new path when the target has gone this far from the end of
        // the path
        constexpr float fightRepathDistance = 60.f;
        // A character that runs away goes this far at a time, in the direction away from the one it runs from
        constexpr float fleeStep = 600.f;
        // A shot or a throw is shown with the weapon that made it: when it used the weapon up and the character took
        // another, the next weapon is drawn this many seconds later
        constexpr float shotShownFor = 0.8f;
        /// Real seconds a character in range of its target may go without firing before it says why
        constexpr float holdFireReportAfter = 5.f;
        /// A character in a fight that has not shot and has not gone this far in holdFireReportAfter seconds says where
        /// it stands and why (round 10O: a raider stood idle 113 and 402 units from the player and no line said why)
        constexpr float idleReportMove = 30.f;
        /// How near to the place it was told to shoot from a character has to be to shoot
        constexpr float scriptedPlaceReach = 64.f;
        // A character that a blow throws back is stopped by what it would run into within this distance of its middle,
        // at knee height
        constexpr float thrownBodyRadius = 24.f;
        // ... steps up onto ground that is this much higher than it stands, and steps off ground that falls away by
        // more than this (and falls)
        constexpr float thrownStepUp = 36.f;
        constexpr float thrownStepDown = 40.f;
        // A fall looks for the floor this far below, and a character that has fallen further than this with none below
        // it is left where it is
        constexpr float fallProbeDown = 8000.f;
        constexpr float fallGiveUp = 20000.f;

        enum class Walk
        {
            Moving, // it moved, or waits for the player to get out of its way
            Waiting, // there is no path yet; ask again soon
            Arrived,
            Failed, // there is no way, or it did not get on
        };

        float distanceAcross(const osg::Vec3f& a, const osg::Vec3f& b)
        {
            return (osg::Vec2f(a.x(), a.y()) - osg::Vec2f(b.x(), b.y())).length();
        }

        bool onSameFloor(const osg::Vec3f& a, const osg::Vec3f& b)
        {
            return std::abs(a.z() - b.z()) <= floorReach;
        }

        /// Whether `a` is within `reach` of `b` on the map and on the same floor
        bool isNear(const osg::Vec3f& a, const osg::Vec3f& b, float reach)
        {
            return onSameFloor(a, b) && distanceAcross(a, b) <= reach;
        }

        /// How far `a` is from `b` on the map; on another floor, too far for any distance to be near
        float distanceByFloor(const osg::Vec3f& a, const osg::Vec3f& b)
        {
            return onSameFloor(a, b) ? distanceAcross(a, b) : std::numeric_limits<float>::max();
        }

        /// A Follow package of row 7, TRAVEL, WAIT, FOLLOW (see falloutFollowTravels)
        bool followTravels(const ESM4::AIPackage& package)
        {
            return package.mData.type == ESM4::Package_Follow
                && falloutFollowTravels(package.mLocation2.has_value(),
                    package.mLocation2 ? package.mLocation2->type : 0,
                    package.mLocation2 ? package.mLocation2->location : 0);
        }
    }

    struct FalloutActors::Mind
    {
        OFWorld::Ptr mPtr;
        std::vector<const ESM4::AIPackage*> mPackages;
        /// The package that a script gave it, which comes before its own whatever the time and the conditions say,
        /// until it is done
        const ESM4::AIPackage* mScripted = nullptr;
        bool mRestart = false; // what it chooses next begins, even when it is what it follows
        ESM4::LevelledRandom mRandom;

        /// Whom it follows: the player, or a reference
        struct Following
        {
            bool mPlayer = false;
            ESM::RefNum mRef;
            float mDistance = 0.f;
        };

        const ESM4::AIPackage* mPackage = nullptr; // the one that it follows now
        /// Where it stood when it took that package (extra 0x18, written at every switch, NV 0x90AAEB): the place of
        /// a package with no place (no PLDT) or one at its current place (kind 2)
        osg::Vec3f mPackageStart;
        /// The step of its row that it is at (holder +0xC): 0 when the package is set, and only then (0x8C6080, which
        /// leaves it when the package is the same). Only a Follow package has more than one here.
        int mStep = 0;
        /// The packages it has done (a Travel package whose place it got to) and has not begun again since. They come
        /// after the packages that are not done, and it stays with the one it follows if that is the only one left.
        std::set<const ESM4::AIPackage*> mDone;
        FalloutGoal mGoal;
        Following mFollowing;
        bool mCommanded = false; // a script told it to follow, which the packages do not change
        bool mHasFacing = false;
        float mFacing = 0.f; // which way it faces when it gets there

        float mSight = 0.f; // seconds until it looks for the player to go for
        bool mFighting = false; // it was in a fight the last time it was looked at
        FalloutScript::FormId mDrawn = 0; // the weapon whose animations it was last given in a fight
        float mShowAfter = 0.f; // seconds until the weapon it holds is drawn, after a shot that used the last one up
        float mWatch = 0.f; // seconds until it looks for the player again, for the sneak meter
        float mHeld = 0.f; // seconds it has stood in range of its target without firing (it says why now and then)
        float mOutOfSight = 0.f; // seconds since it last had a line of sight to its target in a fight
        float mIdle = 0.f; // seconds a character in a fight has neither shot nor moved far (it says where it stands)
        osg::Vec3f mIdleAt; // where it stood when that began
        bool mOrdered = false; // a script told it to shoot (UseWeapon) the last time it was looked at
        bool mPlaceAbandoned = false; // it could not get to the place of the order: it shoots from where it stands
        unsigned mOrderSerial = 0; // which order of the script that is (a new order has another number)
        bool mSeenAlive = false; // it was alive when it was looked at
        bool mFell = false; // it is dead and its body has fallen
        float mReview = 0.f; // seconds until the packages are looked at again
        bool mExplain = false; // a script asked for the packages to be looked at again: the next review says why
        float mWait = 0.f; // seconds to stand still before it does anything else
        bool mWalking = false; // it goes to mDestination
        bool mFleeing = false; // mDestination is a place to run to from the target of its fight, not the target
        bool mPartial = false; // the path it follows stops short of mDestination
        std::vector<std::uint32_t> mPathDoors; // the doors on the triangles of that path (path +0x30)
        std::uint32_t mEndDoor = 0; // the teleport door its last point has (fine point +0x38, 0x6E22F0)
        // The fade of a High process (+0x3E8 state: 0 none, 3 in, 4 out to go through the door +0x3F0, 7 wait for the
        // move of MoveToMarkerWithFade +0x3F4; +0x3EC alpha, and the timer of state 7)
        int mFade = 0;
        float mAlpha = 1.f;
        std::uint32_t mFadeDoor = 0;
        std::function<void()> mFadeMove;
        bool mHigh = false; // its process is High this frame
        // The door probe: its timer (process +0x438, first the setting, 0x8E507A) and the door it found last
        // (ActorMover +0x2C)
        float mDoorProbeTime = doorProbeTime;
        std::uint32_t mProbedDoor = 0;
        std::uint32_t mMove = 0; // the movement word the follower published last (0x8846E0)
        // What the mover passed on of the handler's plan (ActorMover +0x10, 0x9DDF28): its movement this frame
        FalloutScript::PathFollower::Point mMoved{};
        /// For the log of a walker that does not get on: where it last did, for how long it has not, when that is told
        /// next, and how many paths it began since and how many of them went round others
        osg::Vec3f mHaltAt;
        float mHaltTime = 0.f;
        float mHaltTell = 2.f;
        int mHaltPaths = 0;
        int mHaltRepaths = 0;
        std::string mPathStatus; // why the last path asked for was not one (said when a package cannot be walked)
        bool mAtGoal = false; // a goal that stays is reached
        bool mSpoke = false; // a Dialogue package: it has said what it came to say, and is done when the lines are over
        /// StartConversation's package (NV 0x8B2170: a DialoguePackage of type 0x1C, flow 0xA), put over its own
        /// packages on the speaker and on a target that is not the player
        struct Conversation
        {
            bool mOn = false;
            bool mSpeaker = false; // it walks up and talks (else it is the one talked to)
            bool mPlayer = false; // the speaker's target is the player
            ESM::RefNum mOther; // the speaker's target, or the target's speaker
            std::uint32_t mTopic = 0; // [P+0x8C] (0x8B23F3)
            float mRadius = 90.f; // [[P+0x30]+8]: 200 for a speaker that sat when it was given (0x8B2628 to 0x8B264F)
            std::uint32_t mFlags = 0; // [P+0x1C], those of the package it had (0x8B21C9, 0x67A1B0)
            int mStep = 1; // the step of flow 0xA (0x11A3E38: 1 0x8E8600, 2 0x8EEEC0, 3 0x8EC460)
            bool mRequested = false;
            osg::Vec3f mRequestedAt; // [proc+0xFC]: where the target was at the last path asked for (0x8EA305)
            bool mEnded = false; // [mover+0x70]: the request ended, walked or failed (0x9DE490)
            bool mTalked = false; // step 3: the lines were started
            bool mHeadTrack = true; // StartConversation's 5th argument; off sets [P+0x1C] 0x100000 (0x8B246C)
        };
        Conversation mConversation;
        /// A package that is done and has nothing after it is over for the actor, and its Change script has been told
        bool mChangeTold = false;
        /// SetPackDuration: how long the package it follows may last, in hundredths of a game hour (0 for no limit), and
        /// the game hour (days times 24 plus the hour) at which it began
        double mDurationHundredths = 0;
        double mStartedHours = 0;
        /// The package it follows is done because its duration ran out and not because it did what it came to do: a character
        /// in a piece of furniture does not stay there for it
        bool mExpired = false;
        /// The package was kept in a saved game: its goal is made when the packages are looked at first, without the
        /// character beginning it again
        bool mNeedsGoal = false;
        int mWaitingFor = 0; // why a Dialogue package stands still (a waitFor constant), once told in the log
        /// The Dialogue packages that are on and that are left out because the one to talk to is not around, once told
        /// in the log
        mutable std::set<const ESM4::AIPackage*> mSkipTold;
        /// How often the character went from one package to another, for the log: a pair that comes back is told
        std::map<std::pair<const ESM4::AIPackage*, const ESM4::AIPackage*>, int> mSwitches;
        /// The failures of its mover's searches (NV 0x9DE490): how many in a row ([mover+0x84]), and when the last
        /// was and the run began ([+0x7C], [+0x80]), in real milliseconds (GetTickCount, 0x825C00)
        int mMoverFailures = 0;
        std::int64_t mMoverLast = 0;
        std::int64_t mMoverStart = 0;
        osg::Vec3f mRestPlace; // where it stood when it reached it
        osg::Vec3f mDestination;
        /// How it walks its path (NV DetailedActorPathHandler)
        FalloutScript::PathFollower::Follower mFollower;

        // What the scripts were last told of its package (GetCurrentAIProcedure, IsWaiting, GetPackageTarget): told when
        // it changes, for the reference mReported
        FalloutScript::FormId mReported = 0;
        int mToldType = -2;
        int mToldStage = 0;
        std::uint32_t mToldFlags = 0;
        FalloutScript::FormId mToldTarget = 0;

        float mPathWaiting = 0.f; // how long the navigator has had no mesh to make a path on
        bool mPathWaitingReported = false;

        // A blow threw it back: it goes along the ground by mKnock (units a second), which falls to nothing over
        // mKnockTotal seconds, and falls when the ground ends
        bool mThrown = false;
        osg::Vec3f mKnock;
        float mKnockLeft = 0.f;
        float mKnockTotal = 0.f;
        bool mAirborne = false;
        float mFallSpeed = 0.f; // units a second, down is negative
        float mFallFrom = 0.f; // the height where the fall began
        osg::Vec3f mDrift; // how fast it goes along the ground while it is in the air

        Mind(const OFWorld::Ptr& ptr, std::vector<const ESM4::AIPackage*> packages, std::uint64_t seed)
            : mPtr(ptr)
            , mPackages(std::move(packages))
            , mRandom(seed)
        {
            // Actors that load together do not all look at their packages in the same frame
            mReview = reviewInterval * static_cast<float>(mRandom.below(1000)) / 1000.f;
            mSight = sightInterval * static_cast<float>((seed >> 20) % 1000) / 1000.f;
        }

        osg::Vec3f position() const { return mPtr.getRefData().getPosition().asVec3(); }
    };

    namespace
    {
        /// The number a saved game knows a record or reference by, 0 for one that has none
        FalloutScript::FormId savedNumber(const ESM::FormId& form)
        {
            if (form.isZeroOrUnset() || !form.hasContentFile() || form.mContentFile > 0xfe)
                return 0;
            return form.toUint32();
        }

        /// What a saved game keeps of the mind of a character
        FalloutScript::AiState stateOf(const FalloutActors::Mind& mind)
        {
            FalloutScript::AiState state;
            for (const ESM4::AIPackage* package : mind.mDone)
                if (const FalloutScript::FormId id = savedNumber(package->mId); id != 0)
                    state.mDone.push_back(id);
            std::sort(state.mDone.begin(), state.mDone.end());
            if (mind.mPackage != nullptr)
                state.mPackage = savedNumber(mind.mPackage->mId);
            state.mChangeTold = mind.mChangeTold;
            // The duration that a script gave the package belongs to the package that is followed
            if (mind.mPackage != nullptr && mind.mDurationHundredths > 0)
            {
                state.mDurationHundredths = mind.mDurationHundredths;
                state.mStartedHours = mind.mStartedHours;
            }
            // So does why it is done: a package that ran out does not keep a character in its furniture
            state.mExpired = mind.mPackage != nullptr && mind.mExpired;
            // and that a Dialogue package has spoken: after a load it waits for the lines the save kept, and does not
            // say them again
            state.mSpoke = mind.mPackage != nullptr && mind.mSpoke;
            if (mind.mCommanded)
            {
                state.mFollows = true;
                state.mFollowsPlayer = mind.mFollowing.mPlayer;
                state.mFollowTarget = savedNumber(mind.mFollowing.mRef);
                state.mFollowDistance = mind.mFollowing.mDistance;
                // The one it follows has no number a save can name: it follows nobody after a load
                if (!state.mFollowsPlayer && state.mFollowTarget == 0)
                    state.mFollows = false;
            }
            return state;
        }

        /// Gives the saved game what the mind of the character holds now
        void keepState(const FalloutActors::Mind& mind)
        {
            if (OFScript::FalloutScripts* scripts = OFBase::Environment::get().getFalloutScripts())
                scripts->rememberAi(mind.mPtr, stateOf(mind));
        }

        /// Takes back what a saved game kept of the character, or what it held before its cell was unloaded: the
        /// packages that were done are still done, and the one that it followed is followed without being begun again
        void restoreState(FalloutActors::Mind& mind)
        {
            OFScript::FalloutScripts* scripts = OFBase::Environment::get().getFalloutScripts();
            if (scripts == nullptr)
                return;
            const std::optional<FalloutScript::AiState> saved = scripts->savedAi(mind.mPtr);
            if (!saved)
                return;
            const auto find = [&mind](FalloutScript::FormId id) -> const ESM4::AIPackage* {
                if (mind.mScripted != nullptr && savedNumber(mind.mScripted->mId) == id)
                    return mind.mScripted;
                for (const ESM4::AIPackage* package : mind.mPackages)
                    if (savedNumber(package->mId) == id)
                        return package;
                return nullptr;
            };
            for (const FalloutScript::FormId id : saved->mDone)
                if (const ESM4::AIPackage* package = find(id))
                    mind.mDone.insert(package);
            if (saved->mPackage != 0)
                if (const ESM4::AIPackage* package = find(saved->mPackage))
                {
                    mind.mPackage = package;
                    // shortcut: the start place is not saved, so a loaded game starts from where it stands; save it
                    // if a package of kind 2 is seen to drift after a load
                    mind.mPackageStart = mind.position();
                    mind.mNeedsGoal = true;
                    mind.mChangeTold = saved->mChangeTold;
                    // The package goes on with the time it had (a cell that was unloaded, a game that was loaded)
                    mind.mDurationHundredths = saved->mDurationHundredths;
                    mind.mStartedHours = saved->mStartedHours;
                    mind.mExpired = saved->mExpired;
                    mind.mSpoke = saved->mSpoke;
                }
        }

        /// Tells the scripts which package the actor follows and at which stage of it (the type of the package, its flags
        /// and the reference it names as its target), when that is not what they were told last. The stage is chosen,
        /// not read: the first while it goes to the place of the package, the last of the executable's list for that type
        /// of package while it is there, and past the list (the end of the package) when it is done.
        void publishMind(OFScript::FalloutScripts* scripts, FalloutActors::Mind& mind, bool dead)
        {
            if (scripts == nullptr)
                return;
            int type = -1;
            std::uint32_t flags = 0;
            FalloutScript::FormId target = 0;
            int stage = 0;
            if (!dead)
            {
                // The package that a script gave it to shoot with is a package of the type Use Weapon (16)
                if (mind.mOrdered)
                    type = 16;
                else if (mind.mPackage != nullptr)
                {
                    type = mind.mPackage->mData.type;
                    flags = mind.mPackage->mData.flags;
                    // A reference is the target when its kind is 0; an object kind or an object id names no one
                    if (mind.mPackage->mTarget.type == 0)
                        target = savedNumber(ESM::FormId::fromUint32(mind.mPackage->mTarget.target));
                }
                if (type >= 0)
                {
                    const int stages = FalloutScript::procedureStageCount(type);
                    if (mind.mPackage != nullptr && !mind.mOrdered && mind.mDone.count(mind.mPackage) != 0)
                        stage = stages;
                    else if (stages > 1 && mind.mAtGoal && !mind.mWalking)
                        stage = stages - 1;
                }
            }
            if (mind.mReported != 0 && type == mind.mToldType && stage == mind.mToldStage && flags == mind.mToldFlags
                && target == mind.mToldTarget)
                return;
            const FalloutScript::FormId reported
                = scripts->noteActivity(mind.mPtr, [=](FalloutScript::ActorActivity& activity) {
                      activity.mPackageType = type;
                      activity.mStage = stage;
                      activity.mPackageFlags = flags;
                      activity.mPackageTarget = target;
                  });
            mind.mReported = reported;
            mind.mToldType = type;
            mind.mToldStage = stage;
            mind.mToldFlags = flags;
            mind.mToldTarget = target;
        }

        struct PendingEvent
        {
            OFWorld::Ptr mActor;
            const ESM4::AIPackage* mPackage = nullptr;
            OFScript::FalloutScripts::PackageEvent mEvent = OFScript::FalloutScripts::PackageEvent::Start;
        };

        // The things of the game that all the actors use in a frame
        struct Frame
        {
            OFBase::World& mWorld;
            ESM4::PackageClock mClock;
            osg::Vec3f mPlayer;
            /// The navmeshes of the cells that are loaded, which the paths are made on
            FalloutNavMeshes* mNavMeshes = nullptr;
            /// What decides the conditions of the packages: null when there are no scripts
            OFScript::FalloutScripts* mScripts = nullptr;
            /// What the packages of the actors do that scripts are told of, which they are after all the actors have
            /// had their turn: a script that runs in the middle of it can give an actor a package or move it
            std::vector<PendingEvent>* mEvents = nullptr;
            /// Every actor that has a mind, for the pieces of furniture that others are on their way to
            const std::map<const OFWorld::LiveCellRefBase*, std::unique_ptr<FalloutActors::Mind>>* mMinds = nullptr;
            /// The loaded actors that have no mind (nothing to do), which stand where others walk
            const std::map<const OFWorld::LiveCellRefBase*, OFWorld::Ptr>* mUnminded = nullptr;
        };

        /// Whether the form is the one that the games know by its number in their first plugin
        bool isFixedForm(ESM::FormId form, std::uint32_t number, const Frame& frame)
        {
            return form.mIndex == number && form.mContentFile == falloutFirstPlugin(frame.mWorld.getContentFiles());
        }

        const std::vector<const ESM4::AIPackage*>& packagesOf(const OFWorld::Ptr& ptr)
        {
            if (ptr.getType() == ESM4::Creature::sRecordId)
                return OFClass::ESM4Creature::getPackages(ptr);
            return OFClass::ESM4Npc::getPackages(ptr);
        }

        /// The packages that scripts gave the actor, the last first, as records
        const ESM4::AIPackage* scriptPackageOf(const OFWorld::Ptr& ptr)
        {
            OFScript::FalloutScripts* scripts = OFBase::Environment::get().getFalloutScripts();
            return scripts != nullptr ? scripts->scriptPackage(ptr) : nullptr;
        }

        /// Whether a character needs a mind though it has no package: it goes for the player when it sees it, or
        /// fights already (a blow or a script started a fight with one that never starts one), or it is dead, and the
        /// mind is what makes its body fall
        bool needsMind(const OFWorld::Ptr& ptr)
        {
            OFScript::FalloutScripts* scripts = OFBase::Environment::get().getFalloutScripts();
            return scripts != nullptr && ptr != OFBase::Environment::get().getWorld()->getPlayerPtr()
                && (scripts->isAggressive(ptr) || scripts->fighting(ptr) || scripts->isDead(ptr)
                    || scripts->hasScriptedAttack(ptr));
        }

        /// Whether the place is in a cell of the game that is loaded, so that an actor that goes there stays in the
        /// scene
        bool isLoaded(const Frame& frame, const OFWorld::Ptr& ptr, const osg::Vec3f& position)
        {
            const OFWorld::CellStore* cell = ptr.getCell();
            if (cell == nullptr)
                return false;
            if (!cell->isExterior())
                return true;
            const ESM::ExteriorCellLocation index
                = ESM::positionToExteriorCellLocation(position.x(), position.y(), cell->getCell()->getWorldSpace());
            for (const OFWorld::CellStore* active : frame.mWorld.getActiveCells())
                if (active->isExterior() && active->getCell()->getExteriorCellLocation() == index)
                    return true;
            return false;
        }

        /// The animation of the actor that tells how it walks, null when it has none or cannot walk
        OFRender::FalloutActorAnimation* walker(OFBase::World& world, const OFWorld::Ptr& ptr)
        {
            auto* animation = dynamic_cast<OFRender::FalloutActorAnimation*>(world.getAnimation(ptr));
            return animation != nullptr && animation->canWalk() ? animation : nullptr;
        }

        // NV 0x8D4EB0 and 0x8D4F10 with 0x8D4F70: the whole units of the length of the movement of its walk (group 3)
        // or run (group 7) animation, 0 with none; no limit (the share of SpeedMult is the caller's)
        float walkSpeed(const OFRender::FalloutActorAnimation& animation)
        {
            return std::trunc(std::max(animation.getWalkVelocity(), 0.f));
        }

        float runSpeed(const OFRender::FalloutActorAnimation& animation)
        {
            return std::trunc(std::max(animation.getRunVelocity(), 0.f));
        }

        /// Whether the other reference is somewhere the actor can walk to from where it is: in the same cell, or in an
        /// exterior cell of the same worldspace (an interior is a cell of its own)
        bool sharesSpace(const OFWorld::Ptr& actor, const OFWorld::Ptr& other)
        {
            if (other.isEmpty() || !other.isInCell() || !actor.isInCell())
                return false;
            const OFWorld::CellStore* cell = actor.getCell();
            const OFWorld::CellStore* otherCell = other.getCell();
            return otherCell == cell
                || (otherCell->isExterior() && cell->isExterior()
                    && otherCell->getCell()->getWorldSpace() == cell->getCell()->getWorldSpace());
        }

        /// Where the actor is sent to follow, false when the one it follows is not around
        bool followPosition(const Frame& frame, const OFWorld::Ptr& actor,
            const FalloutActors::Mind::Following& following, osg::Vec3f& position)
        {
            if (following.mPlayer)
            {
                if (!sharesSpace(actor, frame.mWorld.getPlayerPtr()))
                    return false;
                position = frame.mPlayer;
                return true;
            }
            const OFWorld::Ptr target = OFBase::Environment::get().getWorldModel()->getPtr(following.mRef);
            if (!sharesSpace(actor, target) || !target.getRefData().isEnabled())
                return false;
            position = target.getRefData().getPosition().asVec3();
            return isLoaded(frame, actor, position);
        }

        /// Where the feet should be: on the ground that a ray finds under the place, else at the height given
        float groundHeight(OFBase::World& world, const osg::Vec3f& place)
        {
            const osg::Vec3f from(place.x(), place.y(), place.z() + groundProbeUp);
            const float maxDistance = groundProbeUp + groundProbeDown;
            const float distance = world.getDistToNearestRayHit(from, osg::Vec3f(0.f, 0.f, -1.f), maxDistance);
            return distance < maxDistance ? from.z() - distance : place.z();
        }

        /// Whether the actor's character controller moves it (Actor::updateBody)
        bool onController(const OFWorld::Ptr& ptr)
        {
            const Actor* actor = findActor(ptr);
            return actor != nullptr && actor->hasCharacterController();
        }

        /// Gives an actor on its character controller a speed in this frame, in units a second along the ground (the
        /// solver takes it in the frame of the actor: turned by its heading)
        void queueVelocity(OFBase::World& world, const OFWorld::Ptr& ptr, osg::Vec3f velocity)
        {
            velocity.z() = 0.f;
            const float heading = ptr.getRefData().getPosition().rot[2];
            world.queueMovement(ptr, osg::Quat(heading, osg::Vec3f(0.f, 0.f, 1.f)) * velocity);
        }

        const char* behaviourName(ESM4::PackageBehaviour behaviour)
        {
            switch (behaviour)
            {
                case ESM4::PackageBehaviour::Stay:
                    return "stays";
                case ESM4::PackageBehaviour::Roam:
                    return "goes about";
                case ESM4::PackageBehaviour::Talk:
                    return "goes and talks";
                case ESM4::PackageBehaviour::Use:
                    return "goes and uses furniture";
                case ESM4::PackageBehaviour::Escort:
                    return "escorts";
                default:
                    return "does nothing";
            }
        }

        /// Whether the package runs scripts when it begins, is done or is changed
        bool hasEvents(const ESM4::AIPackage& package)
        {
            return package.mBegin.mPresent || package.mEnd.mPresent || package.mChange.mPresent;
        }

        void raise(const Frame& frame, const OFWorld::Ptr& actor, const ESM4::AIPackage& package,
            OFScript::FalloutScripts::PackageEvent event)
        {
            if (frame.mEvents != nullptr)
                frame.mEvents->push_back({ actor, &package, event });
        }
    }

    namespace
    {
        void stopWalking(FalloutActors::Mind& mind)
        {
            mind.mWalking = false;
            mind.mFleeing = false;
            mind.mFollower.stop();
            mind.mPathWaiting = 0.f;
            mind.mPathWaitingReported = false;
        }

        /// The body of an actor that died falls: its ragdoll moves it from then on (NV 0x89F780 makes the bodies
        /// dynamic at 0x89F916), and it is no longer its controller that the living meet but the bodies of the ragdoll
        void fall(Frame& frame, FalloutActors::Mind& mind)
        {
            auto* animation = dynamic_cast<OFRender::FalloutActorAnimation*>(frame.mWorld.getAnimation(mind.mPtr));
            // (round 14A: the bodies of two characters that were shot dead stood upright with their weapons out)
            Log(Debug::Info) << mind.mPtr.getCellRef().getRefId() << " dies: "
                             << (animation != nullptr ? "its body falls" : "it has no body of Fallout to fall")
                             << (mind.mSeenAlive ? "" : " (it was dead when it came into view)");
            if (animation != nullptr)
            {
                animation->die();
                if (!frame.mWorld.startRagdoll(mind.mPtr))
                    Log(Debug::Info) << mind.mPtr.getCellRef().getRefId() << " has no ragdoll: its body stays as it is";
            }
            frame.mWorld.setObjectCollision(mind.mPtr, false);
        }
    }

    namespace
    {
        /// The height of the floor under a place, looked for from `up` above it to `down` below it
        std::optional<float> floorBelow(OFBase::World& world, const osg::Vec3f& place, float up, float down)
        {
            const osg::Vec3f from(place.x(), place.y(), place.z() + up);
            const float distance = world.getDistToNearestRayHit(from, osg::Vec3f(0.f, 0.f, -1.f), up + down);
            if (distance >= up + down)
                return std::nullopt;
            return from.z() - distance;
        }

        /// A character that a blow threw back moves on by the force of it, and one that comes to the end of the ground
        /// falls and is hurt by the fall (the executables' rule for a fall, as the player's). True while it is thrown or
        /// in the air: it does nothing else then.
        bool thrownStep(const Frame& frame, FalloutActors::Mind& mind, float duration)
        {
            OFBase::World& world = frame.mWorld;
            const osg::Vec3f position = mind.position();
            osg::Vec3f push;
            if (mind.mAirborne)
                push = mind.mDrift * duration;
            else if (mind.mKnockLeft > 0.f)
            {
                // The force goes down to nothing over its time
                const float share = mind.mKnockTotal > 0.f ? mind.mKnockLeft / mind.mKnockTotal : 0.f;
                push = mind.mKnock * (share * duration);
                mind.mKnockLeft = std::max(0.f, mind.mKnockLeft - duration);
            }
            push.z() = 0.f;

            // It is stopped by what is in its way
            const float length = push.length();
            if (length > 1e-3f)
            {
                const osg::Vec3f from(position.x(), position.y(), position.z() + straightKneeHeight);
                const float reach = length + thrownBodyRadius;
                if (world.getDistToNearestRayHit(from, push / length, reach) < reach)
                {
                    push = osg::Vec3f();
                    mind.mKnockLeft = 0.f;
                    mind.mDrift = osg::Vec3f();
                }
            }

            osg::Vec3f place = position + push;
            bool landed = false;
            if (mind.mAirborne)
            {
                mind.mFallSpeed -= Constants::GravityConst * Constants::UnitsPerMeter * duration;
                const float height = position.z() + mind.mFallSpeed * duration;
                const std::optional<float> floor = floorBelow(world, osg::Vec3f(place.x(), place.y(), position.z()),
                    groundProbeUp, fallProbeDown);
                if (floor && height <= *floor)
                {
                    place.z() = *floor;
                    landed = true;
                }
                else if (!floor && mind.mFallFrom - height > fallGiveUp)
                {
                    // No floor at all below it: it is left where it is
                    mind.mAirborne = false;
                    mind.mThrown = false;
                    return false;
                }
                else
                    place.z() = height;
            }
            else
            {
                std::optional<float> floor = floorBelow(world, place, groundProbeUp, groundProbeDown);
                // None within the usual reach: the ground may end in a drop, which it looks for further down
                if (!floor)
                    floor = floorBelow(world, place, groundProbeUp, fallProbeDown);
                if (!floor || *floor > position.z() + thrownStepUp)
                {
                    // Ground it cannot step onto, or none: the push is over
                    place = position;
                    mind.mKnockLeft = 0.f;
                }
                else if (position.z() - *floor > thrownStepDown)
                {
                    // The ground ends: it goes on in the air with the speed it had
                    mind.mAirborne = true;
                    mind.mFallSpeed = 0.f;
                    mind.mFallFrom = position.z();
                    mind.mDrift = length > 1e-3f && duration > 0.f ? push / duration : osg::Vec3f();
                    place.z() = position.z();
                    Log(Debug::Info) << mind.mPtr.getCellRef().getRefId() << " goes off the edge: the ground is "
                                     << static_cast<int>(position.z() - *floor) << " units below";
                }
                else
                    place.z() = *floor;
            }

            if ((place - position).length2() > 1e-6f && isLoaded(frame, mind.mPtr, place))
                world.moveObject(mind.mPtr, place);

            if (landed)
            {
                const float heightLost = mind.mFallFrom - place.z();
                mind.mAirborne = false;
                mind.mFallSpeed = 0.f;
                mind.mDrift = osg::Vec3f();
                mind.mKnockLeft = 0.f;
                if (frame.mScripts != nullptr)
                    frame.mScripts->fell(mind.mPtr, heightLost);
            }
            if (mind.mAirborne || mind.mKnockLeft > 0.f)
                return true;

            // It is on its feet again: the packages and the fight take it up from where it is
            mind.mThrown = false;
            stopWalking(mind);
            mind.mAtGoal = false;
            mind.mWait = 0.f;
            mind.mReview = 0.f;
            return false;
        }

        /// The same, and the body is told whether it is in the air (it plays the animation of a jump, and the landing)
        bool thrown(const Frame& frame, FalloutActors::Mind& mind, float duration)
        {
            const bool result = thrownStep(frame, mind, duration);
            if (auto* animation = dynamic_cast<OFRender::FalloutActorAnimation*>(frame.mWorld.getAnimation(mind.mPtr)))
                animation->setAirborne(mind.mAirborne);
            return result;
        }
    }

    void FalloutActors::getObjectsInRange(
        const osg::Vec3f& position, float radius, std::vector<OFWorld::Ptr>& objects) const
    {
        const float squared = radius * radius;
        for (const auto& entry : mMinds)
        {
            const OFWorld::Ptr& ptr = entry.second->mPtr;
            if (ptr.isEmpty() || !ptr.isInCell())
                continue;
            if ((ptr.getRefData().getPosition().asVec3() - position).length2() <= squared)
                objects.push_back(ptr);
        }
        for (const auto& entry : mUnminded)
        {
            const OFWorld::Ptr& ptr = entry.second;
            if (ptr.isEmpty() || !ptr.isInCell())
                continue;
            if ((ptr.getRefData().getPosition().asVec3() - position).length2() <= squared)
                objects.push_back(ptr);
        }
    }

    FalloutActors::FalloutActors() = default;
    FalloutActors::~FalloutActors() = default;

    bool FalloutActors::handles(const OFWorld::Ptr& ptr)
    {
        // Only the records of Fallout 3 and New Vegas: the packages of the other games are laid out differently
        if (ptr.getType() == ESM4::Npc::sRecordId)
            return ptr.get<ESM4::Npc>()->mBase->mIsFONV;
        if (ptr.getType() == ESM4::Creature::sRecordId)
            return ptr.get<ESM4::Creature>()->mBase->mIsFONV;
        return false;
    }

    void FalloutActors::add(const OFWorld::Ptr& ptr)
    {
        remove(ptr);
        if (!handles(ptr))
            return;
        // A command from a script outlives the cell: the character takes it up again when the cell is loaded, and
        // when the game is loaded, from what the saved game kept of it
        const ESM::RefNum refNum = ptr.getCellRef().getRefNum();
        if (mCommands.count(refNum) == 0)
            if (OFScript::FalloutScripts* scripts = OFBase::Environment::get().getFalloutScripts())
                if (const std::optional<FalloutScript::AiState> saved = scripts->savedAi(ptr); saved && saved->mFollows)
                {
                    Command command;
                    command.mPlayer = saved->mFollowsPlayer;
                    command.mTarget = ESM::FormId::fromUint32(saved->mFollowTarget);
                    command.mDistance = saved->mFollowDistance;
                    mCommands[refNum] = command;
                }
        const auto command = mCommands.find(refNum);
        if (command == mCommands.end() && packagesOf(ptr).empty() && scriptPackageOf(ptr) == nullptr && !needsMind(ptr))
        {
            // No mind, but it is there: whoever looks for those that see a thing finds it
            mUnminded[ptr.mRef] = ptr;
            return;
        }
        Mind& mind = makeMind(ptr);
        if (command != mCommands.end())
            obey(mind, command->second);
    }

    FalloutActors::Mind& FalloutActors::makeMind(const OFWorld::Ptr& ptr)
    {
        const ESM::RefNum refNum = ptr.getCellRef().getRefNum();
        const std::uint64_t seed = (static_cast<std::uint64_t>(static_cast<std::uint32_t>(refNum.mContentFile)) << 32)
            ^ refNum.mIndex ^ 0x9E3779B97F4A7C15ull;
        mUnminded.erase(ptr.mRef);
        Mind& mind = *mMinds.emplace(ptr.mRef, std::make_unique<Mind>(ptr, packagesOf(ptr), seed)).first->second;
        mind.mScripted = scriptPackageOf(ptr);
        restoreState(mind);
        return mind;
    }

    void FalloutActors::evaluate(const OFWorld::Ptr& ptr)
    {
        if (!handles(ptr))
            return;
        const auto found = mMinds.find(ptr.mRef);
        if (found == mMinds.end())
        {
            // A character with no packages of its own has no mind until a script gives it one, or it has to fight
            if (scriptPackageOf(ptr) == nullptr && !needsMind(ptr))
                return;
            makeMind(ptr).mReview = 0.f;
            return;
        }
        found->second->mScripted = scriptPackageOf(ptr);
        found->second->mReview = 0.f;
        found->second->mExplain = true;
    }

    void FalloutActors::restart(const OFWorld::Ptr& ptr, bool tell)
    {
        evaluate(ptr);
        const auto found = mMinds.find(ptr.mRef);
        if (found == mMinds.end())
            return;
        Mind& mind = *found->second;
        mind.mRestart = true;
        mind.mChangeTold = mind.mChangeTold || !tell;
        mind.mDone.erase(mind.mPackage);
        mind.mDone.erase(mind.mScripted);
    }

    void FalloutActors::knock(const OFWorld::Ptr& ptr, const osg::Vec3f& velocity, float seconds)
    {
        if (!handles(ptr) || seconds <= 0.f || velocity.length2() < 1e-6f)
            return;
        const auto found = mMinds.find(ptr.mRef);
        Mind& mind = found == mMinds.end() ? makeMind(ptr) : *found->second;
        mind.mThrown = true;
        osg::Vec3f push = velocity;
        push.z() = 0.f;
        if (mind.mAirborne)
        {
            // Already in the air, where it goes by what it had: the blow adds to that (a throw's force is spent over its time,
            // and the share of it that is the average speed is what the body takes on)
            mind.mDrift += push * 0.5f;
            mind.mKnockLeft = 0.f;
        }
        else
        {
            mind.mKnock = push;
            mind.mKnockTotal = seconds;
            mind.mKnockLeft = seconds;
        }
        stopWalking(mind);
        Log(Debug::Info) << ptr.getCellRef().getRefId() << " is thrown back by a blow: " << static_cast<int>(velocity.length())
                         << " units a second for " << seconds << " s";
    }

    void FalloutActors::setPackageDuration(const OFWorld::Ptr& ptr, double hundredths)
    {
        const auto found = mMinds.find(ptr.mRef);
        if (found == mMinds.end() || found->second->mPackage == nullptr)
            return;
        found->second->mDurationHundredths = hundredths;
        // (the package begins again from now, as the duration counts from when the call is made; one that had run out
        // runs again, and runs out again at the end of the new duration)
        found->second->mStartedHours = gameHours(OFBase::Environment::get().getWorld()->getTimeStamp());
        if (found->second->mExpired)
        {
            // (it is not done any more: a Dialogue package says its line again, and runs out again with the new duration,
            // or with none when the duration is 0)
            found->second->mExpired = false;
            found->second->mDone.erase(found->second->mPackage);
            found->second->mChangeTold = false;
        }
        keepState(*found->second);
    }

    void FalloutActors::playerMoves(const OFWorld::Ptr& player, PlayerMoveKind kind)
    {
        if (player.isEmpty() || !player.isInCell())
            return;
        // NV 0x973DE0 runs over every actor with a process when the player's load ends (0x93CCA7). The actors of the
        // cell the player leaves lose their minds when it is unloaded, so the ones the pass can move are taken now.
        // Every move of the player ends in 0x93C200 (an exterior's 0x93CCE0 calls it at 0x93CDD7), so the pass runs
        // after every door, MoveTo (0x5CCB20 to 0x93BE30) and fast travel (0x93D418), inside one cell too.
        mPlayerMove.begin(takeFollowers(kind == PlayerMoveKind::FastTravel), kind);
    }

    void FalloutActors::playerOnElevator()
    {
        // NV 0x93F3F8 to 0x93F448 in the player's update (0x93DF50): when the controller's flag 0x20000 is set (a
        // contact on the Havok material ELEVATOR, 0xC6EA84) and [player+0x205] is not, 0x973DE0 runs once and
        // [player+0x205] is set; while the flag is clear it is cleared. The flag changes only on a step with contacts:
        // the support pass (0x10000, every step of the player's controller as S+0x24 is 1, 0x92FD2B) leaves it set
        // when one of them is ELEVATOR and clears it otherwise
        OFBase::World& world = *OFBase::Environment::get().getWorld();
        const OFWorld::Ptr player = world.getPlayerPtr();
        if (player.isEmpty() || !player.isInCell())
            return;
        if (const std::optional<bool> touches = world.touchesElevator(player))
            mElevatorFlag = *touches;
        if (!mElevatorFlag)
        {
            mElevatorPlaced = false;
            return;
        }
        if (mElevatorPlaced)
            return;
        mElevatorPlaced = true;
        Log(Debug::Info) << "The player stands on an elevator: its followers are put by it";
        placeFollowers(takeFollowers(), PlayerMoveKind::Script);
    }

    std::vector<PlayerFollower> FalloutActors::takeFollowers(bool waiting) const
    {
        std::vector<PlayerFollower> followers;
        OFScript::FalloutScripts* scripts = OFBase::Environment::get().getFalloutScripts();
        for (const auto& [key, mind] : mMinds)
        {
            const OFWorld::Ptr& ptr = mind->mPtr;
            if (!ptr.isInCell() || !ptr.getCellRef().getRefNum().isSet())
                continue;
            // 0x9549A0: it is not paralyzed (vfunc 0x234 = 0x8BE4F0, actor value 0x2F above 0, 0x8B9D29) nor
            // restrained (0x437BF0, life state 5), and its current package is of the type 1 or 7 at the player
            // (0x881510, [process+0x128]); or it is a teammate of the player ([actor+0x18D], SetPlayerTeammate
            // 0x8BCAF4)
            // The last test, 0x8A6210: not when the package's row of steps ([TESPackage+0x18], 0x6777B0) is set and
            // its PKDT flag 0x10000 is (0x8A6290, PKDT at +0x1C: 0x6738DB) or its current step is 13 (WAIT).
            // Accompany has the row 0x1B, [14, 27]; a Follow package has row 7 [0, 13, 6] or 0x2D [6]: its row is -1
            // only without the target block [+0x30] (0x677B0D), which the type setter makes for every Follow package
            // (0x670FC0) and PTDT fills (0x672FC0)
            // A script's follow command (Lua) has no package, so no row
            const ESM4::AIPackage* package = mind->mPackage;
            const bool waits = package != nullptr && followTravels(*package) && mind->mStep == 1;
            const bool followPackage = mind->mCommanded
                || (package != nullptr
                    && (package->mData.type == ESM4::Package_Follow || package->mData.type == ESM4::Package_Accompany)
                    && (package->mData.flags & 0x10000) == 0 && (waiting || !waits));
            const bool follows = followPackage && mind->mFollowing.mPlayer && scripts != nullptr
                && !scripts->isParalyzed(ptr) && !scripts->isRestrained(ptr);
            const bool teammate = scripts != nullptr && scripts->isPlayerTeammate(ptr);
            if (follows || teammate)
                followers.push_back({ ptr.getCellRef().getRefNum(), teammate, {} });
        }
        // 0x973DE0 runs over every actor with a process: a teammate with no package to run has no mind here
        if (scripts != nullptr)
            for (const auto& [key, ptr] : mUnminded)
                if (ptr.isInCell() && ptr.getCellRef().getRefNum().isSet() && scripts->isPlayerTeammate(ptr))
                    followers.push_back({ ptr.getCellRef().getRefNum(), true, {} });
        // 0x8AD27F to 0x8AD318: the line behind each one, its ExtraFollower (0x1D) and theirs; a Follow or Accompany
        // package lists its actor with its target (0x67846D), and the entry goes with that package (0x8BC860)
        for (PlayerFollower& leader : followers)
        {
            std::vector<ESM::RefNum> line{ leader.mRef };
            for (std::size_t i = 0; i < line.size(); ++i)
                for (const auto& [key, mind] : mMinds)
                {
                    const ESM4::AIPackage* package = mind->mPackage;
                    const OFWorld::Ptr& ptr = mind->mPtr;
                    const bool followPackage = mind->mCommanded
                        || (package != nullptr
                            && (package->mData.type == ESM4::Package_Follow
                                || package->mData.type == ESM4::Package_Accompany));
                    if (!followPackage || mind->mFollowing.mPlayer || !(mind->mFollowing.mRef == line[i])
                        || !ptr.isInCell() || !ptr.getCellRef().getRefNum().isSet())
                        continue;
                    const ESM::RefNum ref = ptr.getCellRef().getRefNum();
                    if (std::find(line.begin(), line.end(), ref) == line.end())
                        line.push_back(ref);
                }
            leader.mLine.assign(line.begin() + 1, line.end());
        }
        return followers;
    }

    void FalloutActors::placeArrivedFollowers()
    {
        const OFWorld::Ptr player = OFBase::Environment::get().getWorld()->getPlayerPtr();
        if (player.isEmpty() || !player.isInCell())
            return;
        if (const std::optional<PlayerMove::Arrival> arrival = mPlayerMove.take())
            placeFollowers(arrival->mFollowers, arrival->mKind);
    }

    void FalloutActors::placeFollowers(const std::vector<PlayerFollower>& followers, PlayerMoveKind kind)
    {
        OFBase::World& world = *OFBase::Environment::get().getWorld();
        const OFWorld::Ptr player = world.getPlayerPtr();
        OFWorld::WorldModel& model = *OFBase::Environment::get().getWorldModel();
        OFScript::FalloutScripts* scripts = OFBase::Environment::get().getFalloutScripts();
        const ESM::Position& at = player.getRefData().getPosition();
        for (const PlayerFollower& follower : followers)
        {
            const OFWorld::Ptr ptr = model.getPtr(follower.mRef);
            // 0x973E58: an actor that is alive (vfunc 0x22C), and 0x9549A0 tests that it is enabled
            if (ptr.isEmpty() || !ptr.isInCell() || !ptr.getRefData().isEnabled()
                || (scripts != nullptr && scripts->isDead(ptr)))
                continue;
            // 0x5723B0: the distance, FLT_MAX across two cells one of which is an interior or across world spaces;
            // a follower more than 350 away (0x102C188, 0x973EA5) is moved, a teammate always (0x566950)
            const OFWorld::CellStore* here = ptr.getCell();
            OFWorld::CellStore* there = player.getCell();
            const bool sameSpace = here == there
                || (here->isExterior() && there->isExterior()
                    && here->getCell()->getWorldSpace() == there->getCell()->getWorldSpace());
            // (0x973EE0 has no test of the distance)
            if (!follower.mTeammate && kind != PlayerMoveKind::FastTravel && sameSpace
                && !((ptr.getRefData().getPosition().asVec3() - at.asVec3()).length() > 350.f))
            {
                // 0x93C07C: then the door's callback 0x519290 drops the path of each follower that stays (0x8B3AD0,
                // 0x9DD0C0), so it asks for a new one
                if (kind == PlayerMoveKind::Door)
                    if (const auto mind = mMinds.find(ptr.mRef); mind != mMinds.end())
                        stopWalking(*mind->second);
                continue;
            }
            // 0x8AD910 with 0x8AD1C0: the actor is put where the player is, with the player's heading, X turned to 0
            // in a loaded cell (0x5757D0, 0x575770), in the player's cell (0x573800)
            Log(Debug::Info) << ptr.getCellRef().getRefId()
                             << (kind == PlayerMoveKind::Door ? " comes through the door with the player"
                                                              : " is put by the player");
            const OFWorld::Ptr moved = world.moveObject(ptr, there, at.asVec3(), true, true);
            world.rotateObject(
                moved, osg::Vec3f(0.f, moved.getRefData().getPosition().rot[1], at.rot[2]), OFBase::RotationFlag_none);
            placeLine(moved, follower.mLine, at.asVec3(), at.rot[2]);
        }
    }

    bool FalloutActors::isThrown(const OFWorld::Ptr& ptr) const
    {
        const auto found = mMinds.find(ptr.mRef);
        return found != mMinds.end() && found->second->mThrown;
    }

    ESM::FormId FalloutActors::currentPackage(const OFWorld::Ptr& ptr) const
    {
        const auto found = mMinds.find(ptr.mRef);
        if (found == mMinds.end() || found->second->mPackage == nullptr)
            return ESM::FormId();
        return found->second->mPackage->mId;
    }

    void FalloutActors::follow(const OFWorld::Ptr& ptr, const OFWorld::Ptr& target, float distance)
    {
        if (!handles(ptr) || target.isEmpty() || target == ptr)
            return;
        const auto found = mMinds.find(ptr.mRef);
        Mind& mind = found != mMinds.end() ? *found->second : makeMind(ptr);
        // A character in a piece of furniture gets up when it is told to follow, which no package change tells
        if (OFScript::FalloutScripts* scripts = OFBase::Environment::get().getFalloutScripts())
            scripts->leaveFurniture(ptr);
        Command command;
        command.mPlayer = target == OFBase::Environment::get().getWorld()->getPlayerPtr();
        command.mTarget = target.getCellRef().getRefNum();
        command.mDistance = falloutScriptFollowDistance(distance);
        obey(mind, command);
        if (const ESM::RefNum refNum = ptr.getCellRef().getRefNum(); refNum.isSet())
            mCommands[refNum] = command;
        keepState(mind);
    }

    void FalloutActors::obey(Mind& mind, const Command& command)
    {
        mind.mCommanded = true;
        mind.mPackage = nullptr;
        mind.mGoal = FalloutGoal();
        mind.mGoal.mBehaviour = ESM4::PackageBehaviour::Follow;
        mind.mHasFacing = false;
        mind.mFollowing.mPlayer = command.mPlayer;
        mind.mFollowing.mRef = command.mTarget;
        mind.mFollowing.mDistance = command.mDistance;
        mind.mWait = 0.f;
        stopWalking(mind);
    }

    void FalloutActors::startConversation(
        const OFWorld::Ptr& speaker, const OFWorld::Ptr& target, std::uint32_t topic, bool headTrack)
    {
        if (!handles(speaker) || speaker == target)
            return;
        OFScript::FalloutScripts* scripts = OFBase::Environment::get().getFalloutScripts();
        const auto found = mMinds.find(speaker.mRef);
        Mind& mind = found != mMinds.end() ? *found->second : makeMind(speaker);
        Mind::Conversation conversation;
        conversation.mOn = true;
        conversation.mSpeaker = true;
        conversation.mPlayer = target.isEmpty();
        if (!target.isEmpty())
            conversation.mOther = target.getCellRef().getRefNum();
        conversation.mTopic = topic;
        conversation.mHeadTrack = headTrack;
        // 0x8B2628 to 0x8B264F: 200 when the speaker sits (furniture state 4), else 90
        const int kind = scripts != nullptr ? scripts->furnitureKindOf(speaker) : 0;
        conversation.mRadius = kind >= 10 && kind <= 20 ? 200.f : 90.f;
        // 0x8B21C9, 0x67A1B0: the flags of the package it had
        if (mind.mPackage != nullptr)
            conversation.mFlags = mind.mPackage->mData.flags;
        mind.mConversation = conversation;
        stopWalking(mind);
        // The target gets the package too, at step 1 (0x2F4(P, 1, 1) and 0x288(T, 1), 0x8B2799 to 0x8B27F0)
        if (!target.isEmpty() && handles(target))
        {
            const auto other = mMinds.find(target.mRef);
            Mind& listener = other != mMinds.end() ? *other->second : makeMind(target);
            Mind::Conversation heard = conversation;
            heard.mSpeaker = false;
            heard.mPlayer = false;
            heard.mOther = speaker.getCellRef().getRefNum();
            listener.mConversation = heard;
            stopWalking(listener);
        }
    }

    void FalloutActors::stopFollowing(const OFWorld::Ptr& ptr)
    {
        mCommands.erase(ptr.getCellRef().getRefNum());
        const auto found = mMinds.find(ptr.mRef);
        if (found == mMinds.end() || !found->second->mCommanded)
        {
            // A character whose cell is not loaded is told to stop in the saved game
            if (OFScript::FalloutScripts* scripts = OFBase::Environment::get().getFalloutScripts())
                if (std::optional<FalloutScript::AiState> saved = scripts->savedAi(ptr); saved && saved->mFollows)
                {
                    saved->mFollows = false;
                    scripts->rememberAi(ptr, *saved);
                }
            return;
        }
        Mind& mind = *found->second;
        mind.mCommanded = false;
        mind.mFollowing = Mind::Following();
        mind.mPackage = nullptr;
        mind.mGoal = FalloutGoal();
        mind.mReview = 0.f;
        stopWalking(mind);
        keepState(mind);
    }

    void FalloutActors::fadeIn(const OFWorld::Ptr& ptr, const ProcessLists& tiers)
    {
        // 0x8BCD20 and vfunc 0x41C act on a High process only (0x931850)
        if (!handles(ptr) || tiers.levelOf(ptr) != ProcessLevel::High)
            return;
        // 0x5C4F9A: the opacity is 0 from the start (vfunc 0x41C with 0)
        if (OFRender::Animation* animation = OFBase::Environment::get().getWorld()->getAnimation(ptr))
            animation->setAlpha(0.f, 1.f);
        // A move that waited for its fade waits no more: the state is not 7 now
        mMovingLater.erase(ptr.mRef);
        if (const auto found = mMinds.find(ptr.mRef); found != mMinds.end())
        {
            // 0x8FE8F0 with 0 (state 1, the same ramp as the 3 of a door, 0x8FECAC)
            found->second->mFade = 3;
            found->second->mFadeDoor = 0;
            found->second->mAlpha = 0.f;
            return;
        }
        mFadingIn[ptr.mRef] = 0.f;
    }

    void FalloutActors::fadeInUnminded(float duration, const ProcessLists& tiers)
    {
        if (mFadingIn.empty())
            return;
        OFScript::FalloutScripts* scripts = OFBase::Environment::get().getFalloutScripts();
        const double seconds
            = scripts != nullptr ? scripts->gameSetting("fActorTeleportFadeSeconds").value_or(0.5) : 0.5; // 0x11CDAB8
        for (auto it = mFadingIn.begin(); it != mFadingIn.end();)
        {
            const auto unminded = mUnminded.find(it->first);
            if (unminded == mUnminded.end())
            {
                // It has a mind now, which goes on with the fade; or it is gone
                if (const auto found = mMinds.find(it->first); found != mMinds.end() && found->second->mFade == 0)
                {
                    found->second->mFade = 3;
                    found->second->mAlpha = it->second;
                }
                it = mFadingIn.erase(it);
                continue;
            }
            const OFWorld::Ptr& ptr = unminded->second;
            // 0x8BCD20: only a High process fades (0x931850); the 3D of another keeps the alpha it has (as a Mind's)
            if (tiers.levelOf(ptr) != ProcessLevel::High)
            {
                it = mFadingIn.erase(it);
                continue;
            }
            float& alpha = it->second;
            alpha += duration / static_cast<float>(std::max(seconds, 1e-3));
            const bool done = alpha > 1.f;
            if (done)
                alpha = 1.f;
            if (OFRender::Animation* animation = OFBase::Environment::get().getWorld()->getAnimation(ptr))
                animation->setAlpha(alpha, 1.f);
            it = done ? mFadingIn.erase(it) : std::next(it);
        }
    }

    bool FalloutActors::moveAfterFade(const OFWorld::Ptr& ptr, const ProcessLists& tiers, std::function<void()> move)
    {
        if (!handles(ptr) || tiers.levelOf(ptr) != ProcessLevel::High)
            return false;
        // 0x8FE9E0: the state is 7 and the move is the new one; the timer is 1 s unless one runs already. The mover
        // stops (0x8B3AB0), and the animations are picked anew (0x895110), which the engine does every frame.
        if (const auto found = mMinds.find(ptr.mRef); found != mMinds.end())
        {
            Mind& mind = *found->second;
            mind.mFade = 7;
            mind.mFadeMove = std::move(move);
            if (mind.mAlpha <= 0.f)
                mind.mAlpha = 1.f;
            stopWalking(mind);
            return true;
        }
        mFadingIn.erase(ptr.mRef);
        MoveLater& later = mMovingLater[ptr.mRef];
        later.mMove = std::move(move);
        if (later.mTimer <= 0.f)
            later.mTimer = 1.f;
        return true;
    }

    void FalloutActors::moveUnmindedLater(float duration, const ProcessLists& tiers)
    {
        for (auto it = mMovingLater.begin(); it != mMovingLater.end();)
        {
            const auto unminded = mUnminded.find(it->first);
            // Gone, given a mind, or no longer High: a new process level loses the High process's move (0x9320E0)
            if (unminded == mUnminded.end() || tiers.levelOf(unminded->second) != ProcessLevel::High)
            {
                it = mMovingLater.erase(it);
                continue;
            }
            it->second.mTimer -= duration;
            if (it->second.mTimer > 0.f)
            {
                ++it;
                continue;
            }
            const std::function<void()> move = std::move(it->second.mMove);
            it = mMovingLater.erase(it);
            if (move)
                move();
        }
    }

    void FalloutActors::remove(const OFWorld::Ptr& ptr)
    {
        mFadingIn.erase(ptr.mRef);
        mMovingLater.erase(ptr.mRef);
        mUnminded.erase(ptr.mRef);
        const auto found = mMinds.find(ptr.mRef);
        if (found == mMinds.end())
            return;
        // The scripts are not told any more of what the actor does
        if (found->second->mReported != 0)
            if (OFScript::FalloutScripts* scripts = OFBase::Environment::get().getFalloutScripts())
                scripts->forgetMind(found->second->mReported);
        mMinds.erase(found);
    }

    void FalloutActors::updatePtr(const OFWorld::Ptr& old, const OFWorld::Ptr& ptr)
    {
        if (const auto fading = mFadingIn.find(old.mRef); fading != mFadingIn.end())
        {
            const float alpha = fading->second;
            mFadingIn.erase(fading);
            mFadingIn[ptr.mRef] = alpha;
        }
        if (const auto later = mMovingLater.find(old.mRef); later != mMovingLater.end())
        {
            MoveLater moving = std::move(later->second);
            mMovingLater.erase(later);
            mMovingLater[ptr.mRef] = std::move(moving);
        }
        if (mUnminded.erase(old.mRef) > 0)
            mUnminded[ptr.mRef] = ptr;
        const auto found = mMinds.find(old.mRef);
        if (found == mMinds.end())
            return;
        std::unique_ptr<Mind> mind = std::move(found->second);
        mMinds.erase(found);
        mind->mPtr = ptr;
        mMinds.emplace(ptr.mRef, std::move(mind));
    }

    void FalloutActors::drop(const OFWorld::CellStore* cell)
    {
        // The actors without a mind of an unloaded cell are forgotten too, or the scans would go through every
        // character that was ever near
        for (auto it = mUnminded.begin(); it != mUnminded.end();)
        {
            if (it->second.getCell() == cell)
                it = mUnminded.erase(it);
            else
                ++it;
        }
        for (auto it = mMinds.begin(); it != mMinds.end();)
        {
            if (it->second->mPtr.getCell() == cell)
            {
                if (it->second->mReported != 0)
                    if (OFScript::FalloutScripts* scripts = OFBase::Environment::get().getFalloutScripts())
                        scripts->forgetMind(it->second->mReported);
                it = mMinds.erase(it);
            }
            else
                ++it;
        }
    }

    void FalloutActors::clear()
    {
        // The cells are unloaded before this, so there are no minds left to give their agents back
        mMinds.clear();
        mUnminded.clear();
        mFadingIn.clear();
        mMovingLater.clear();
        mPlayerMove.clear();
        mCommands.clear();
    }

    namespace
    {
        /// How many characters other than `mind` are on their way to use the furniture
        int claimsOn(const Frame& frame, const FalloutActors::Mind& mind, const ESM::RefNum& furniture)
        {
            int claims = 0;
            if (frame.mMinds != nullptr)
                for (const auto& [key, other] : *frame.mMinds)
                    if (other.get() != &mind && other->mPackage != nullptr && !other->mAtGoal && !other->mExpired
                        && other->mGoal.mBehaviour == ESM4::PackageBehaviour::Use && other->mGoal.mTarget == furniture)
                        ++claims;
            return claims;
        }

        /// Tells once that a package is left out, as the packages that run scripts are the ones a quest waits for
        bool leftOut(const FalloutActors::Mind& mind, const ESM4::AIPackage& package, const std::string& why)
        {
            if (mind.mSkipTold.insert(&package).second)
                Log(hasEvents(package) ? Debug::Info : Debug::Verbose)
                    << "Package " << package.mEditorId << " of " << mind.mPtr.getCellRef().getRefId() << ": left out, "
                    << why;
            return false;
        }

        /// The furniture a Find or Use Item At package takes, and where the character goes to use it: the one the
        /// package names, or the nearest in the cell that has room and is within the radius of the place of the
        /// package. A piece that a character is on its way to has one place less. False when there is none (the
        /// package is not on then), or the package names something that is not furniture.
        std::optional<osg::Vec3f> placePoint(
            const Frame& frame, const FalloutActors::Mind& mind, const ESM4::AIPackage& package);

        bool findFurniture(const Frame& frame, const FalloutActors::Mind& mind, const ESM4::AIPackage& package,
            FalloutGoal& goal, bool& hasFacing, float& facing)
        {
            if (frame.mScripts == nullptr)
                return false;
            const int kind = package.mTarget.type;
            if (kind != 0 && kind != 1 && kind != 2)
                return leftOut(mind, package, "it names nothing to take");
            if (kind == 2 && package.mTarget.target != static_cast<std::uint32_t>(falloutFurnitureObjectType))
                return leftOut(mind, package,
                    "it takes an object of type " + std::to_string(package.mTarget.target)
                        + ", of which only furniture (11) is done");

            // Where it looks: the point of its place (0x675DE0)
            const std::optional<osg::Vec3f> point = placePoint(frame, mind, package);
            if (!point)
                return false;
            const osg::Vec3f center = *point;
            const float radius
                = package.mLocation.radius > 0 ? static_cast<float>(package.mLocation.radius) : falloutDefaultSearch;

            std::vector<OFWorld::Ptr> furniture;
            if (kind == 0)
            {
                const OFWorld::Ptr named = OFBase::Environment::get().getWorldModel()->getPtr(
                    ESM::RefNum(ESM::FormId::fromUint32(package.mTarget.target)));
                if (named.isEmpty() || !named.getRefData().isEnabled() || !sharesSpace(mind.mPtr, named))
                    return false;
                if (named.getType() != ESM4::Furniture::sRecordId)
                    return leftOut(mind, package, "it uses something that is not furniture");
                furniture.push_back(named);
            }
            else
            {
                OFWorld::CellStore* cell = mind.mPtr.getCell();
                if (cell == nullptr)
                    return false;
                const ESM::FormId wanted = ESM::FormId::fromUint32(package.mTarget.target);
                cell->forEachType<ESM4::Furniture>([&](const OFWorld::Ptr& ptr) {
                    if (!ptr.getRefData().isEnabled() || ptr.getCellRef().getCount() <= 0)
                        return true;
                    if (kind == 1 && ptr.get<ESM4::Furniture>()->mBase->mId != wanted)
                        return true;
                    // A piece out of reach, or on another floor, is no candidate
                    if (!isNear(ptr.getRefData().getPosition().asVec3(), center, radius))
                        return true;
                    furniture.push_back(ptr);
                    return true;
                });
            }

            std::vector<FalloutCandidate> candidates;
            candidates.reserve(furniture.size());
            for (const OFWorld::Ptr& piece : furniture)
            {
                FalloutCandidate candidate;
                candidate.mOrigin = piece.getRefData().getPosition().asVec3();
                candidate.mPlace = candidate.mOrigin;
                float heading = 0.f;
                frame.mScripts->furnitureSeat(mind.mPtr, piece, candidate.mPlace, heading);
                candidate.mFree = frame.mScripts->freeFurniturePlaces(piece)
                    + (frame.mScripts->usesFurniture(mind.mPtr, piece) ? 1 : 0)
                    - claimsOn(frame, mind, piece.getCellRef().getRefNum());
                candidates.push_back(candidate);
            }

            int chosen = -1;
            if (mind.mPackage == &package)
            {
                // The one it is on its way to, or sits in, stays its choice for as long as it can have it
                for (std::size_t i = 0; i < furniture.size(); ++i)
                    if (candidates[i].mFree > 0 && furniture[i].getCellRef().getRefNum() == mind.mGoal.mTarget)
                        chosen = static_cast<int>(i);
            }
            // The package names the piece: it goes to it whatever the radius
            if (chosen < 0)
                chosen = falloutChooseCandidate(candidates, center, kind == 0 ? 0.f : radius, mind.position());
            if (chosen < 0)
                return false;

            goal.mCenter = candidates[chosen].mPlace;
            goal.mTarget = furniture[chosen].getCellRef().getRefNum();
            hasFacing = false;
            facing = 0.f;
            return true;
        }

        template <class... T>
        const ESM4::ObjectBounds* boundsAmong(const OFWorld::Ptr& ptr)
        {
            const ESM4::ObjectBounds* found = nullptr;
            ((ptr.getType() == T::sRecordId ? (found = &ptr.get<T>()->mBase->mBounds, true) : false) || ...);
            return found;
        }

        /// What the TRAVEL done test reads of the reference a package goes to (FalloutNV.exe 0x676140, 0x6768D0 step
        /// I)
        FalloutTravelTarget travelTargetOf(const Frame& frame, const OFWorld::Ptr& ref)
        {
            using Kind = FalloutTravelTarget::Kind;
            FalloutTravelTarget target;
            if (ref.isEmpty())
                return target;
            // 0x571600: half the largest size of the base's bounds (OBND)
            if (const ESM4::ObjectBounds* b
                = boundsAmong<ESM4::Static, ESM4::Light, ESM4::Activator, ESM4::Potion, ESM4::Ammunition, ESM4::Armor,
                    ESM4::Book, ESM4::Container, ESM4::Door, ESM4::Flora, ESM4::Ingredient, ESM4::ItemMod,
                    ESM4::TalkingActivator, ESM4::Terminal, ESM4::Tree, ESM4::MiscItem, ESM4::MovableStatic,
                    ESM4::Weapon, ESM4::Furniture, ESM4::Creature, ESM4::Npc, ESM4::StaticCollection>(ref))
                target.mHalfSize
                    = 0.5f * static_cast<float>(std::max({ b->mX2 - b->mX1, b->mY2 - b->mY1, b->mZ2 - b->mZ1 }));
            const unsigned type = ref.getType();
            if (type == ESM4::Npc::sRecordId || type == ESM4::Creature::sRecordId)
            {
                target.mKind = Kind::Actor;
                // [actor+0x1AC] 9: asleep (the kinds of entry 1 to 9 lie)
                const int kind = frame.mScripts != nullptr ? frame.mScripts->furnitureKindOf(ref) : 0;
                target.mAsleep = kind >= 1 && kind <= 9;
            }
            else if (type == ESM4::Furniture::sRecordId)
                target.mKind = Kind::Furniture;
            else if (type == ESM4::Static::sRecordId
                && (isFixedForm(ref.get<ESM4::Static>()->mBase->mId, 0x34, frame)
                    || isFixedForm(ref.get<ESM4::Static>()->mBase->mId, 0x3B, frame)))
                target.mKind = Kind::Marker; // 0x11CA248, 0x11CA244 (0x46B63F, 0x46B53A)
            else
            {
                target.mKind = Kind::Other;
                target.mNoMargin = type == ESM4::Activator::sRecordId || type == ESM4::Container::sRecordId
                    || type == ESM4::Static::sRecordId || type == ESM4::StaticCollection::sRecordId;
            }
            return target;
        }

        /// The package types whose row of steps goes to the package's place first (TRAVEL), by the rows that NV
        /// 0x6777B0 gives them in 0x11A3FF0: Find (rows 0 to 3, 0x16, 0x1A), Eat (5), Sleep (4), Wander (1), Travel
        /// (0), Use Item At (0x1C, after ACQUIRE), Ambush (0x1E), Sandbox (0x25), Dialogue (10) and Use Weapon (0x2C,
        /// after ACQUIRE). Escort (8, 9) and Accompany (0x1B) go to their target, Patrol (0x26) and Guard (0x29) have
        /// no TRAVEL, Flee Not Combat (0x20) flees; Follow is `followTravels`.
        bool travelsFirst(std::uint8_t type)
        {
            switch (type)
            {
                case ESM4::Package_Find:
                case ESM4::Package_Eat:
                case ESM4::Package_Sleep:
                case ESM4::Package_Wander:
                case ESM4::Package_Travel:
                case ESM4::Package_UseItemAt:
                case ESM4::Package_Ambush:
                case ESM4::Package_Sandbox:
                case ESM4::Package_Dialogue:
                case ESM4::Package_UseWeapon:
                    return true;
                default:
                    return false;
            }
        }

        /// Where the package sends the actor: false when it cannot be done here (the reference it names is not in a
        /// cell that is loaded, or is not where the actor can go)
        /// The references the files put in a cell, of the three kinds: its form, its header flags and its place
        template <class Visitor>
        void forEachReference(const OFWorld::ESMStore& store, const ESM::RefId& cell, Visitor&& visitor)
        {
            for (const ESM4::Reference* ref : store.get<ESM4::Reference>().getByCell(cell))
                visitor(ref->mId, ref->mFlags, ref->mPos);
            for (const ESM4::ActorCharacter* ref : store.get<ESM4::ActorCharacter>().getByCell(cell))
                visitor(ref->mId, ref->mFlags, ref->mPos);
            for (const ESM4::ActorCreature* ref : store.get<ESM4::ActorCreature>().getByCell(cell))
                visitor(ref->mId, ref->mFlags, ref->mPos);
        }

        /// The persistent references of a world space as the start-up load (0x467780) lists them in its persistent
        /// cell, the front first: the files' order backwards, with where the files put each
        const std::vector<std::tuple<std::uint64_t, ESM::RefNum, osg::Vec3f>>& persistentOfWorld(
            const OFWorld::ESMStore& store, const ESM::RefId& worldSpace)
        {
            static std::map<ESM::RefId, std::vector<std::tuple<std::uint64_t, ESM::RefNum, osg::Vec3f>>> cache;
            const auto [it, added] = cache.try_emplace(worldSpace);
            if (!added)
                return it->second;
            const OFWorld::Store<ESM4::Cell>& cells = store.get<ESM4::Cell>();
            const auto take = [&](const auto& refs) {
                refs.forEachPlaced([&](const auto& ref) {
                    if ((ref.mFlags & ESM4::Rec_Persistent) == 0)
                        return;
                    const ESM4::Cell* cell = cells.search(ref.mParent);
                    if (cell != nullptr && cell->isExterior() && cell->mParent == worldSpace)
                        it->second.emplace_back(refs.fileOrder(ref.mId), ESM::RefNum(ref.mId), ref.mPos.asVec3());
                });
            };
            take(store.get<ESM4::Reference>());
            take(store.get<ESM4::ActorCharacter>());
            take(store.get<ESM4::ActorCreature>());
            std::sort(it->second.begin(), it->second.end(),
                [](const auto& a, const auto& b) { return std::get<0>(a) > std::get<0>(b); });
            return it->second;
        }

        /// What the object-type codes (NV 0x679E00) look at in a base object
        FalloutObjectFacts objectFacts(const OFWorld::ESMStore& store, const ESM::RefId& base)
        {
            FalloutObjectFacts facts;
            const int type = store.find(base);
            if (type == 0)
                return facts;
            facts.mFormType = FalloutScript::World::formTypeNumber(
                FalloutScript::World::signatureOfRecordType(static_cast<std::uint32_t>(type)));
            if (type == ESM4::Ingredient::sRecordId)
            {
                // 0x409A10: ENIT flag 0x2 ([base+0xA0])
                if (const ESM4::Ingredient* record = store.get<ESM4::Ingredient>().search(base))
                    facts.mFood = (record->mEnchantment.flags & 0x2) != 0;
            }
            else if (type == ESM4::Potion::sRecordId)
            {
                // 0x402A90: ENIT flag 0x2 ([base+0xBC]) and not every effect hostile (MGEF flag 0x1, 0x404710) or
                // flagged 0x400000 (0x405E40) (0x405DA0)
                if (const ESM4::Potion* record = store.get<ESM4::Potion>().search(base);
                    record != nullptr && (record->mItem.flags & 0x2) != 0)
                    for (const ESM4::EffectEntry& effect : record->mEffects)
                    {
                        const ESM4::MagicEffect* magic
                            = store.get<ESM4::MagicEffect>().search(ESM::RefId(effect.mBaseEffect));
                        if (magic != nullptr && (magic->mData.mEffectFlags & 0x400001u) == 0)
                            facts.mFood = true;
                    }
            }
            else if (type == ESM4::Weapon::sRecordId)
            {
                if (const ESM4::Weapon* record = store.get<ESM4::Weapon>().search(base);
                    record != nullptr && record->mHasGameData)
                    facts.mWeaponType = record->mGame.mAnimationType;
            }
            // a spell (0x14) is never the base of a reference or an item that is carried, so its ranges stay empty
            return facts;
        }

        /// Kinds 4 and 5, an object or a type of object (NV 0x923E40 and its callback 0x90E660): the last reference
        /// that the scan around the actor finds, none when it finds none
        OFWorld::Ptr searchObject(const Frame& frame, const FalloutActors::Mind& mind, const ESM4::AIPackage& package)
        {
            OFWorld::CellStore* here = mind.mPtr.getCell();
            if (here == nullptr || frame.mScripts == nullptr)
                return {};
            const OFWorld::ESMStore& store = *OFBase::Environment::get().getESMStore();
            const bool byType = package.mLocation.type == ESM4::Location_ObjectType;
            const std::uint32_t code = byType ? package.mLocation.location : 0;
            // 0x67F760: a kind 4 form that is not there leaves no key, and then every reference is a candidate
            const ESM::RefId wanted
                = byType ? ESM::RefId() : ESM::RefId(ESM::FormId::fromUint32(package.mLocation.location));
            const bool anything = !byType && store.find(wanted) == 0;
            // 0x6728A0: a Sandbox has the PLDT radius (0 too); another the float after its PTDT when above 0; else
            // fAIAcquireObjectDistance (0x11CDEBC)
            float radius = static_cast<float>(frame.mScripts->gameSetting("fAIAcquireObjectDistance").value_or(4000.0));
            if (package.mData.type == ESM4::Package_Sandbox)
                radius = static_cast<float>(package.mLocation.radius);
            else if (package.mTargetRadius > 0.f)
                radius = package.mTargetRadius;
            const osg::Vec3f center = mind.position();
            // 0x8D40E0: a child (by its race or the height of its 3D, actorTraitsOf) leaves activators, furniture and
            // idle markers (which the engine does not place) without base flag 0x20000000 alone (0x8859E0)
            FalloutScript::ActorTraits traits;
            const bool child
                = frame.mScripts->actorTraitsOf(frame.mScripts->formOfReference(mind.mPtr), traits) && traits.mChild;
            const auto baseFlags = [&store](const ESM::RefId& base, int type) -> std::uint32_t {
                if (type == ESM4::Activator::sRecordId)
                    if (const ESM4::Activator* record = store.get<ESM4::Activator>().search(base))
                        return record->mFlags;
                if (type == ESM4::Furniture::sRecordId)
                    if (const ESM4::Furniture* record = store.get<ESM4::Furniture>().search(base))
                        return record->mFlags;
                return 0;
            };
            const auto matches = [&](const ESM::RefId& base) {
                if (anything)
                    return true;
                if (!byType)
                    return base == wanted;
                return falloutObjectTypeMatches(objectFacts(store, base), code);
            };
            OFWorld::Ptr found;
            const auto visit = [&](const OFWorld::Ptr& ptr) {
                // 0x90E672: what is deleted, disabled or flagged 0x4000 is no candidate
                if (ptr.getCellRef().getCount() <= 0 || ptr.getRefData().isDeletedByContentFile()
                    || !ptr.getRefData().isEnabled())
                    return true;
                if (const ESM4::Reference* record = store.get<ESM4::Reference>().search(ptr.getCellRef().getRefNum());
                    record != nullptr && (record->mFlags & 0x4000) != 0)
                    return true;
                // 0x54DAB4: strictly inside the radius
                if ((ptr.getRefData().getPosition().asVec3() - center).length2() >= radius * radius)
                    return true;
                const ESM::RefId& base = ptr.getCellRef().getRefId();
                const int type = ptr.getType();
                if (child && (type == ESM4::Activator::sRecordId || type == ESM4::Furniture::sRecordId)
                    && (baseFlags(base, type) & 0x20000000) == 0)
                    return true;
                const bool actor = type == ESM4::Npc::sRecordId || type == ESM4::Creature::sRecordId;
                // 0x90E76F: not dead (an actor) or destroyed (anything else, 0x5722C0)
                const bool gone = actor ? frame.mScripts->isDead(ptr)
                                        : frame.mScripts->isDestroyedReference(frame.mScripts->formOfReference(ptr));
                if (matches(base) && !gone)
                    found = ptr;
                // 0x90E820: an actor other than the player, or a container, that carries an item that matches and does
                // not wear it is one too (with no test of death)
                if ((actor && ptr != frame.mWorld.getPlayerPtr()) || type == ESM4::Container::sRecordId)
                {
                    const FalloutScript::FormId holder = frame.mScripts->formOfReference(ptr);
                    std::vector<std::pair<FalloutScript::FormId, int>> items;
                    frame.mScripts->actors().items(holder, items);
                    for (const auto& [item, count] : items)
                        if (count > (frame.mScripts->equipment().isEquipped(holder, item) ? 1 : 0)
                            && matches(ESM::RefId(ESM::FormId::fromUint32(item))))
                            found = ptr;
                }
                return true;
            };
            // 0x54DA20: a cell's list from its front (newest first), each reference strictly inside the radius (3D)
            const OFWorld::WorldModel& model = *OFBase::Environment::get().getWorldModel();
            const auto walk = [&](OFWorld::CellStore& cell) {
                std::vector<std::pair<std::uint64_t, OFWorld::Ptr>> list;
                // a square let go keeps only what 0x5508B0 did not drop
                const bool active = frame.mWorld.getActiveCells().contains(&cell);
                cell.forEach([&](const OFWorld::Ptr& ptr) {
                    const ESM::RefNum ref = ptr.getCellRef().getRefNum();
                    if (ref.isSet() && (active || model.keptOnUnload(ref)))
                        list.emplace_back(model.listKey(ref, !cell.isExterior()), ptr);
                    return true;
                });
                // the player is in the list of its cell too (0x93C544), where the engine keeps it apart
                const OFWorld::Ptr player = frame.mWorld.getPlayerPtr();
                if (player.getCell() == &cell)
                    list.emplace_back((std::uint64_t(3) << 60) + model.playerPushStamp(), player);
                std::stable_sort(
                    list.begin(), list.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
                for (const auto& [key, ptr] : list)
                    visit(ptr);
            };
            // 0x46F280: an interior is its own cell only (0x46F2DF)
            if (!here->isExterior())
            {
                walk(*here);
                return found;
            }
            // 0x5885F0: outside, the square under the actor (trunc(x) >> 12) with no test of distance, then rings
            // round it from 1 on: from the corner (x - r, y - r) the bottom row x up, the right column y up, the top
            // row x down, the left column y down (8 r squares). A square is walked when it is in the world space's map
            // (loaded) and its 2D distance to the point (0x54FB70: 0 inside, else to its edge or corner) is below the
            // radius; a ring that walks none ends it. Then the world space's persistent cell (0x5F36F0, [ws+0x34])
            const ESM::RefId worldSpace = here->getCell()->getWorldSpace();
            // the world space's map has the squares loaded now and those of files that are no masters loaded before
            // (0x585E00 destroys the others)
            std::map<std::pair<int, int>, OFWorld::CellStore*> squares;
            for (const ESM::RefId& id : model.loadedCells())
                if (OFWorld::CellStore* cell = model.findCell(id, false); cell != nullptr && cell->isExterior()
                    && cell->getCell()->getWorldSpace() == worldSpace
                    && cell->getState() == OFWorld::CellStore::State_Loaded)
                {
                    const ESM::ExteriorCellLocation index = cell->getCell()->getExteriorCellLocation();
                    squares[{ index.mX, index.mY }] = cell;
                }
            const int cx = static_cast<int>(center.x()) >> 12;
            const int cy = static_cast<int>(center.y()) >> 12;
            const auto distance = [&](int x, int y) {
                const float x0 = static_cast<float>(x) * 4096.f;
                const float y0 = static_cast<float>(y) * 4096.f;
                const float dx = std::max({ x0 - center.x(), 0.f, center.x() - (x0 + 4096.f) });
                const float dy = std::max({ y0 - center.y(), 0.f, center.y() - (y0 + 4096.f) });
                return std::sqrt(dx * dx + dy * dy);
            };
            if (const auto start = squares.find({ cx, cy }); start != squares.end())
                walk(*start->second);
            for (int r = 1;; ++r)
            {
                int walked = 0;
                const auto square = [&](int x, int y) {
                    const auto it = squares.find({ x, y });
                    if (it != squares.end() && distance(x, y) < radius)
                    {
                        walk(*it->second);
                        ++walked;
                    }
                };
                for (int x = cx - r; x < cx + r; ++x)
                    square(x, cy - r);
                for (int y = cy - r; y < cy + r; ++y)
                    square(cx + r, y);
                for (int x = cx + r; x > cx - r; --x)
                    square(x, cy + r);
                for (int y = cy + r; y > cy - r; --y)
                    square(cx - r, y);
                if (walked == 0)
                    break;
            }
            // the persistent cell: every persistent reference of the world space, in the order the start-up load put
            // them in (0x467780), newest first. One whose square the engine never loaded is where its file put it; the
            // engine loads that square's references (not the scene) to look at it when it is within the radius.
            OFWorld::WorldModel& models = *OFBase::Environment::get().getWorldModel();
            for (const auto& [order, ref, at] : persistentOfWorld(store, worldSpace))
            {
                OFWorld::Ptr ptr = models.getPtr(ref);
                if (ptr.isEmpty())
                {
                    if ((at - center).length2() >= radius * radius)
                        continue;
                    models.getExterior(ESM::positionToExteriorCellLocation(at.x(), at.y(), worldSpace));
                    ptr = models.getPtr(ref);
                    if (ptr.isEmpty())
                        continue;
                }
                visit(ptr);
            }
            return found;
        }

        /// NV 0x6768D0 for a Stay goal: the done test's radius from what the place names (0x676140: a reference, the
        /// actor itself, or none), and the request's goal radius the same (0x678670)
        void stayDone(const Frame& frame, const ESM4::AIPackage& package, FalloutGoal& goal,
            const std::optional<OFWorld::Ptr>& reference, std::int32_t locationRadius)
        {
            if (goal.mBehaviour != ESM4::PackageBehaviour::Stay)
                return;
            const FalloutTravelTarget target = reference ? travelTargetOf(frame, *reference) : FalloutTravelTarget{};
            const double minimum = frame.mScripts != nullptr
                ? frame.mScripts->gameSetting("iAIDistanceRadiusMinLocation").value_or(100.0)
                : 100.0;
            goal.mTravel = true;
            goal.mFurnitureTarget = false;
            goal.mDoneRadius
                = falloutTravelRadius(locationRadius, target, static_cast<std::int32_t>(minimum), goal.mPlain);
            goal.mRadius = static_cast<float>(goal.mDoneRadius);
        }

        /// The player as the place a cell names: its reference's form ID, which the pather takes to its space
        ESM::RefNum playerPlace(const Frame& frame)
        {
            const FalloutScript::FormId form = frame.mScripts != nullptr
                ? frame.mScripts->formOfReference(frame.mWorld.getPlayerPtr())
                : FalloutScript::playerReference;
            return ESM::RefNum(ESM::FormId::fromUint32(form));
        }

        /// Kind 1, a cell (NV 0x675E48): the first of the cell's list at +0xAC, which every reference added to the
        /// cell goes to the front of (0x548230, 0x548740), so the last one loaded; an exterior cell with none has the
        /// corner of its square (0x675EAB), an interior one the zero vector. The PLDT radius is 0 (0x67F0A7), so the
        /// done test takes iAIDistanceRadiusMinLocation, and in that interior cell it is done at once (0x676A1E)
        /// The point of a cell (0x675E48): see cellPlace; the reference it is the place of, if any
        std::optional<ESM::RefNum> cellPoint(const Frame& frame, const ESM4::Cell& cell, osg::Vec3f& point)
        {
            const OFWorld::ESMStore& store = *OFBase::Environment::get().getESMStore();
            const OFWorld::WorldModel& model = *OFBase::Environment::get().getWorldModel();
            const bool interior = !cell.isExterior();
            std::optional<ESM::RefNum> first;
            std::uint64_t firstKey = 0;
            point = osg::Vec3f();
            const auto consider = [&](ESM::RefNum ref, const osg::Vec3f& at) {
                const std::uint64_t key = model.listKey(ref, interior);
                if (!first || key > firstKey)
                {
                    first = ref;
                    firstKey = key;
                    point = at;
                }
            };
            // a loaded cell: its references as they are now, the ones moved in or made there too
            for (OFWorld::CellStore* active : frame.mWorld.getActiveCells())
                if (active->getCell()->getId() == ESM::RefId(cell.mId))
                {
                    active->forEach([&](const OFWorld::Ptr& ptr) {
                        if (ptr.getCellRef().getRefNum().isSet())
                            consider(ptr.getCellRef().getRefNum(), ptr.getRefData().getPosition().asVec3());
                        return true;
                    });
                    // the player went to the front of its cell's list when it came in (0x93C544); the engine keeps it
                    // out of the cell's own lists
                    const OFWorld::Ptr player = frame.mWorld.getPlayerPtr();
                    if (player.getCell() == active
                        && (!first || (std::uint64_t(3) << 60) + model.playerPushStamp() > firstKey))
                    {
                        first = playerPlace(frame);
                        firstKey = (std::uint64_t(3) << 60) + model.playerPushStamp();
                        point = player.getRefData().getPosition().asVec3();
                    }
                    if (!first && cell.isExterior()) // 0x675EAB: the corner of an empty square
                        point = osg::Vec3f(
                            static_cast<float>(cell.mX) * 4096.f, static_cast<float>(cell.mY) * 4096.f, 0.f);
                    return first;
                }
            // a cell loaded before and let go keeps what 0x5508B0 did not drop (persistent references and those of
            // files that are no masters), in its order; an exterior square of a master file was destroyed (0x585E00)
            if (model.wasLoaded(ESM::RefId(cell.mId)))
                if (OFWorld::CellStore* kept = model.findCell(ESM::RefId(cell.mId), false);
                    kept != nullptr && kept->getState() == OFWorld::CellStore::State_Loaded)
                {
                    kept->forEach([&](const OFWorld::Ptr& ptr) {
                        const ESM::RefNum ref = ptr.getCellRef().getRefNum();
                        if (ref.isSet() && model.keptOnUnload(ref))
                            consider(ref, ptr.getRefData().getPosition().asVec3());
                        return true;
                    });
                    if (!first && cell.isExterior())
                        point = osg::Vec3f(
                            static_cast<float>(cell.mX) * 4096.f, static_cast<float>(cell.mY) * 4096.f, 0.f);
                    return first;
                }
            // a cell never loaded: an interior has the persistent references the start-up load put in it (0x467780);
            // an exterior square's list fills only when it loads (0x585B30, 0x588150)
            if (interior)
                forEachReference(
                    store, ESM::RefId(cell.mId), [&](ESM::FormId id, std::uint32_t flags, const ESM::Position& pos) {
                        if ((flags & ESM4::Rec_Deleted) == 0 && (flags & ESM4::Rec_Persistent) != 0)
                            consider(ESM::RefNum(id), pos.asVec3());
                    });
            if (!first && cell.isExterior())
                point = osg::Vec3f(static_cast<float>(cell.mX) * 4096.f, static_cast<float>(cell.mY) * 4096.f, 0.f);
            return first;
        }

        /// NV 0x675DE0, the point of a package's place by its kind ([pkg+0x2C], 0x678CA0); none when the reference it
        /// names is not in the actor's space
        std::optional<osg::Vec3f> placePoint(
            const Frame& frame, const FalloutActors::Mind& mind, const ESM4::AIPackage& package)
        {
            const osg::Vec3f stored = mind.mPtr.getCellRef().getPosition().asVec3(); // 0x87D600, [actor+0x160]
            std::optional<ESM::RefNum> named;
            switch (package.mLocation.type)
            {
                case ESM4::Location_NearReference: // 0x675EDC
                    named = ESM::RefNum(ESM::FormId::fromUint32(package.mLocation.location));
                    break;
                case ESM4::Location_InCell: // 0x675E48
                {
                    osg::Vec3f point;
                    if (const ESM4::Cell* cell = OFBase::Environment::get().getESMStore()->get<ESM4::Cell>().search(
                            ESM::RefId(ESM::FormId::fromUint32(package.mLocation.location))))
                        cellPoint(frame, *cell, point);
                    return point;
                }
                case ESM4::Location_None: // 0x675E0E, 0x56ADD0
                case ESM4::Location_NearCurrent:
                    return &package == mind.mPackage ? mind.mPackageStart : mind.position();
                case ESM4::Location_NearEditorLocation: // 0x675FF2
                    return stored;
                case ESM4::Location_ObjectId:
                case ESM4::Location_ObjectType:
                {
                    const OFWorld::Ptr found = searchObject(frame, mind, package);
                    return found.isEmpty() ? mind.position() : found.getRefData().getPosition().asVec3();
                }
                case ESM4::Location_NearLinkedReference: // 0x675F64, 0x675F95
                {
                    const FalloutScript::FormId linked = frame.mScripts != nullptr
                        ? frame.mScripts->linkedReferenceOf(frame.mScripts->formOfReference(mind.mPtr))
                        : 0;
                    if (linked == 0)
                        return stored;
                    named = ESM::RefNum(ESM::FormId::fromUint32(linked));
                    break;
                }
                default: // 0x675DF4
                    return osg::Vec3f();
            }
            const OFWorld::Ptr place = OFBase::Environment::get().getWorldModel()->getPtr(*named);
            if (place.isEmpty() || !place.getRefData().isEnabled() || !sharesSpace(mind.mPtr, place))
                return std::nullopt;
            return place.getRefData().getPosition().asVec3();
        }

        bool cellPlace(
            const Frame& frame, const FalloutActors::Mind& mind, const ESM4::AIPackage& package, FalloutGoal& goal)
        {
            const ESM::FormId form = ESM::FormId::fromUint32(package.mLocation.location);
            const OFWorld::ESMStore& store = *OFBase::Environment::get().getESMStore();
            const ESM4::Cell* cell = store.get<ESM4::Cell>().search(ESM::RefId(form));
            goal.mCenter = osg::Vec3f();
            if (cell == nullptr)
                return true;
            const OFWorld::CellStore* here = mind.mPtr.getCell();
            if (!cell->isExterior() && here != nullptr && here->getCell()->getId() == ESM::RefId(form))
            {
                goal.mCenter = mind.position();
                stayDone(frame, package, goal, std::nullopt, 0);
                return true;
            }
            const std::optional<ESM::RefNum> last = cellPoint(frame, *cell, goal.mCenter);
            if (last)
            {
                const OFWorld::Ptr reference = *last == playerPlace(frame)
                    ? frame.mWorld.getPlayerPtr()
                    : OFBase::Environment::get().getWorldModel()->getPtr(*last);
                {
                    // the pather routes a place in another space through its doors (0x6C9B20)
                    if (reference.isEmpty() || !sharesSpace(mind.mPtr, reference))
                    {
                        if (!travelsFirst(package.mData.type) || frame.mScripts == nullptr
                            || !frame.mScripts->spaceOfReference(
                                frame.mScripts->formOfReference(*last), goal.mCenter, goal.mThroughInterior, goal.mThroughWorld))
                            return false;
                        goal.mBehaviour = ESM4::PackageBehaviour::Stay;
                        goal.mThrough = *last;
                        goal.mRadius = falloutGoalRadius(0, goal.mBehaviour);
                        return true;
                    }
                }
            }
            stayDone(frame, package, goal, std::nullopt, 0);
            return true;
        }

        bool makeGoal(const Frame& frame, const FalloutActors::Mind& mind, const ESM4::AIPackage& package,
            FalloutGoal& goal, bool& hasFacing, float& facing, FalloutActors::Mind::Following& following)
        {
            goal = FalloutGoal();
            hasFacing = false;
            following = FalloutActors::Mind::Following();
            goal.mBehaviour = ESM4::packageBehaviour(package.mData.type);
            goal.mRadius = falloutGoalRadius(package.mLocation.radius, goal.mBehaviour);

            if (goal.mBehaviour == ESM4::PackageBehaviour::Follow)
            {
                // Only a reference can be followed: an object of a kind or a linked reference can not be told yet
                if (package.mTarget.type != 0)
                    return false;
                const ESM::RefNum target = ESM::FormId::fromUint32(package.mTarget.target);
                following.mPlayer
                    = falloutIsPlayerReference(target, falloutFirstPlugin(frame.mWorld.getContentFiles()));
                following.mRef = target;
                following.mDistance = falloutFollowDistance(package.mTarget.distance);
                // Row 7 travels to the package's place first, as a Travel package would (0x8F4020 TRAVEL, 0x6768D0)
                if (followTravels(package))
                {
                    ESM4::AIPackage travel = package;
                    travel.mData.type = ESM4::Package_Travel;
                    FalloutActors::Mind::Following none;
                    if (!makeGoal(frame, mind, travel, goal, hasFacing, facing, none))
                        return false;
                    goal.mBehaviour = ESM4::PackageBehaviour::Follow;
                    return true;
                }
                osg::Vec3f position;
                return followPosition(frame, mind.mPtr, following, position);
            }

            if (goal.mBehaviour == ESM4::PackageBehaviour::Talk)
            {
                // Only a reference can be talked to; it has to be around, or the package is not on
                if (package.mTarget.type != 0)
                    return false;
                const ESM::RefNum target = ESM::FormId::fromUint32(package.mTarget.target);
                following.mPlayer
                    = falloutIsPlayerReference(target, falloutFirstPlugin(frame.mWorld.getContentFiles()));
                following.mRef = target;
                following.mDistance = falloutTalkDistance(package.mTarget.distance);
                osg::Vec3f position;
                if (!followPosition(frame, mind.mPtr, following, position))
                {
                    // A package that is on and is left out says so, once: a quest can wait for it
                    if (mind.mSkipTold.insert(&package).second)
                        Log(hasEvents(package) ? Debug::Info : Debug::Verbose)
                            << "Package " << package.mEditorId << " of " << mind.mPtr.getCellRef().getRefId()
                            << ": left out, the one it talks to ("
                            << ESM::RefId(ESM::FormId::fromUint32(package.mTarget.target)) << ") is not around";
                    return false;
                }
            }

            if (goal.mBehaviour == ESM4::PackageBehaviour::Use)
                return findFurniture(frame, mind, package, goal, hasFacing, facing);

            if (goal.mBehaviour == ESM4::PackageBehaviour::Escort && package.mTarget.type == 0)
            {
                // The one it escorts has to be around, or the package is not on. A package that names no one to
                // escort (an object of a kind) goes to its place alone.
                const ESM::RefNum target = ESM::FormId::fromUint32(package.mTarget.target);
                following.mPlayer
                    = falloutIsPlayerReference(target, falloutFirstPlugin(frame.mWorld.getContentFiles()));
                following.mRef = target;
                following.mDistance = falloutEscortWait(package.mTarget.distance);
                osg::Vec3f position;
                if (!followPosition(frame, mind.mPtr, following, position))
                {
                    if (mind.mSkipTold.insert(&package).second)
                        Log(hasEvents(package) ? Debug::Info : Debug::Verbose)
                            << "Package " << package.mEditorId << " of " << mind.mPtr.getCellRef().getRefId()
                            << ": left out, the one it escorts (" << target << ") is not around";
                    return false;
                }
            }

            // NV 0x675DE0 (the point) and 0x676140 (the reference) by the kind of the package's place ([pkg+0x2C]
            // type, 0x678CA0; tables 0x676124, 0x676260); a package without one (no PLDT) has the start position
            const auto startPosition = [&] {
                // 0x56ADD0: extra 0x18, rewritten with where it stands at every switch of package (0x90AAEB)
                return &package == mind.mPackage ? mind.mPackageStart : mind.position();
            };
            // 0x87D600: [actor+0x160], where it was made in this run: its place in the file
            const osg::Vec3f stored = mind.mPtr.getCellRef().getPosition().asVec3();
            std::optional<ESM::RefNum> named;
            bool self = false;
            switch (package.mLocation.type)
            {
                case ESM4::Location_NearReference: // 0x675EDC: [loc+8]
                    named = ESM::RefNum(ESM::FormId::fromUint32(package.mLocation.location));
                    break;
                case ESM4::Location_NearLinkedReference: // 0x675F64: the linked reference (extra 0x51, 0x569B80)
                {
                    const FalloutScript::FormId linked = frame.mScripts != nullptr
                        ? frame.mScripts->linkedReferenceOf(frame.mScripts->formOfReference(mind.mPtr))
                        : 0;
                    if (linked != 0)
                        named = ESM::RefNum(ESM::FormId::fromUint32(linked));
                    else
                    {
                        // 0x675F95: an error (string 0x10686D0), and its stored place; the done test has no target
                        // and takes iAIDistanceRadiusMinLocation (0x676D06)
                        if (mind.mSkipTold.insert(&package).second)
                            Log(Debug::Warning)
                                << "Package " << package.mEditorId << " of " << mind.mPtr.getCellRef().getRefId()
                                << ": its place is its linked reference, and it has none";
                        goal.mCenter = stored;
                        stayDone(frame, package, goal, std::nullopt, package.mLocation.radius);
                        return true;
                    }
                    break;
                }
                case ESM4::Location_InCell:
                    return cellPlace(frame, mind, package, goal);
                case ESM4::Location_NearEditorLocation: // 0x675FF2: the stored place; 0x6761D5: the actor itself
                    goal.mCenter = stored;
                    self = true;
                    break;
                case ESM4::Location_ObjectId:
                case ESM4::Location_ObjectType:
                {
                    // 0x675DE0 / 0x676140 kinds 4 and 5: the reference the search found ([proc+0x44]); none, the actor
                    const OFWorld::Ptr found = searchObject(frame, mind, package);
                    if (found.isEmpty())
                    {
                        goal.mCenter = mind.position();
                        self = true;
                    }
                    else
                        named = found.getCellRef().getRefNum();
                    break;
                }
                case ESM4::Location_None: // 0x675E0E: no place, the start position; 0x676249: the actor itself
                case ESM4::Location_NearCurrent:
                    goal.mCenter = startPosition();
                    self = true;
                    break;
                default: // 0x675DF4: a kind past 6 has the zero vector and no reference (0x6768D0 is never done)
                    goal.mCenter = osg::Vec3f();
                    return true;
            }
            if (self)
            {
                stayDone(frame, package, goal, mind.mPtr, package.mLocation.radius);
                return true;
            }
            {
                const ESM::RefNum place = *named;
                const OFWorld::Ptr reference = OFBase::Environment::get().getWorldModel()->getPtr(place);
                if (!reference.isEmpty() && !reference.getRefData().isEnabled())
                    return false;
                // A place in another space (a building and the world outside it, the place may be in a cell that
                // is not loaded) is gone to on a path through the doors that lead there (NV 0x6C9B20), by the
                // TRAVEL step that the package's row begins with (0x8F4375). Once there the goal of its own
                // procedure is made (the review takes it when the space changes).
                if (reference.isEmpty() || !sharesSpace(mind.mPtr, reference))
                {
                    if (!travelsFirst(package.mData.type) || frame.mScripts == nullptr
                        || !frame.mScripts->spaceOfReference(
                            frame.mScripts->formOfReference(place), goal.mCenter, goal.mThroughInterior, goal.mThroughWorld))
                        return false;
                    goal.mBehaviour = ESM4::PackageBehaviour::Stay;
                    goal.mThrough = place;
                    goal.mRadius = falloutGoalRadius(package.mLocation.radius, goal.mBehaviour);
                    return true;
                }
                goal.mCenter = reference.getRefData().getPosition().asVec3();
                if (goal.mBehaviour == ESM4::PackageBehaviour::Stay)
                {
                    // NV 0x6768D0 for the done test, and the same chain for the request's goal radius (0x678670,
                    // 0x8E76B9); a request to furniture has fAIFurnitureDestinationRadius (0x11CDD0C, 0x8E65C2)
                    const FalloutTravelTarget target = travelTargetOf(frame, reference);
                    const double minimum = frame.mScripts != nullptr
                        ? frame.mScripts->gameSetting("iAIDistanceRadiusMinLocation").value_or(100.0)
                        : 100.0;
                    goal.mTravel = true;
                    goal.mFurnitureTarget = target.mKind == FalloutTravelTarget::Kind::Furniture;
                    goal.mDoneRadius = falloutTravelRadius(
                        package.mLocation.radius, target, static_cast<std::int32_t>(minimum), goal.mPlain);
                    goal.mRadius = goal.mFurnitureTarget ? static_cast<float>(frame.mScripts != nullptr
                                           ? frame.mScripts->gameSetting("fAIFurnitureDestinationRadius").value_or(5.0)
                                           : 5.0)
                                                         : static_cast<float>(goal.mDoneRadius);
                }
                // A character that goes to a piece of furniture goes to the place of its marker where it sits down,
                // which is beside the furniture, not to the middle of it
                if (frame.mScripts != nullptr && reference.getType() == ESM4::Furniture::sRecordId)
                {
                    float heading = 0.f;
                    frame.mScripts->furnitureSeat(mind.mPtr, reference, goal.mCenter, heading);
                }
                if (!isLoaded(frame, mind.mPtr, goal.mCenter))
                    return false;
                hasFacing = goal.mBehaviour == ESM4::PackageBehaviour::Stay;
                facing = reference.getRefData().getPosition().rot[2];
            }
            return true;
        }

        namespace NavMeshSearch = FalloutScript::NavMeshSearch;
        namespace PathFollower = FalloutScript::PathFollower;

        NavMeshSearch::Point toPoint(const osg::Vec3f& v)
        {
            return { v.x(), v.y(), v.z() };
        }

        namespace NavMeshPather = FalloutScript::NavMeshPather;

        /// A place at a point (NV PathingLocation 0x6DD280): in the cell of the place `near` when that is an interior,
        /// outside in the loaded exterior cell under the point of its world space
        NavMeshPather::Spot spotAt(
            const Frame& frame, const NavMeshSearch::Point& point, const NavMeshPather::Spot& near)
        {
            NavMeshPather::Spot spot;
            spot.mPoint = point;
            spot.mWorld = near.mWorld;
            if (near.mWorld == 0)
            {
                // an interior is its cell, which the place has only while it is loaded
                spot.mInterior = near.mInterior;
                for (const OFWorld::CellStore* active : frame.mWorld.getActiveCells())
                    if (const ESM::FormId* id = active->getCell()->getId().getIf<ESM::FormId>();
                        !active->isExterior() && id != nullptr && id->toUint32() == near.mInterior)
                        spot.mCell = near.mInterior;
                return spot;
            }
            for (const OFWorld::CellStore* active : frame.mWorld.getActiveCells())
            {
                const OFWorld::Cell& cell = *active->getCell();
                const ESM::FormId* world = cell.getWorldSpace().getIf<ESM::FormId>();
                if (!active->isExterior() || world == nullptr || world->toUint32() != near.mWorld)
                    continue;
                if (cell.getExteriorCellLocation()
                    == ESM::positionToExteriorCellLocation(point[0], point[1], cell.getWorldSpace()))
                    if (const ESM::FormId* id = cell.getId().getIf<ESM::FormId>())
                        spot.mCell = id->toUint32();
            }
            return spot;
        }

        /// The place of an actor's point: its own cell inside, outside the exterior cell under the point
        NavMeshPather::Spot spotOf(const Frame& frame, const OFWorld::Ptr& ptr, const osg::Vec3f& position)
        {
            NavMeshPather::Spot near;
            if (const OFWorld::CellStore* cell = ptr.getCell())
            {
                if (const ESM::FormId* id = cell->getCell()->getId().getIf<ESM::FormId>())
                {
                    near.mCell = id->toUint32();
                    if (!cell->isExterior())
                        near.mInterior = near.mCell;
                }
                if (cell->isExterior())
                    if (const ESM::FormId* world = cell->getCell()->getWorldSpace().getIf<ESM::FormId>())
                        near.mWorld = world->toUint32();
            }
            return spotAt(frame, toPoint(position), near);
        }

        osg::Vec3f toVec(const NavMeshSearch::Point& p)
        {
            return { p[0], p[1], p[2] };
        }

        /// What the pather reads of the loaded world for an actor (NV 0x6C8D30)
        NavMeshPather::World patherWorld(const Frame& frame, const OFWorld::Ptr& actor)
        {
            FalloutNavMeshes& meshes = *frame.mNavMeshes;
            const OFPhysics::RayCastingInterface* rays = frame.mWorld.getRayCasting();
            // NV 0x6E6C00 casts in the layer 38 (PATHPICK), which hits the static world, the land, doors and water and
            // not clutter, bipeds or character controllers
            // shortcut: the engine keeps clutter in its World group, so these rays hit it; split clutter off into its
            // own group when the physics has one
            constexpr int mask = OFPhysics::CollisionType_World | OFPhysics::CollisionType_HeightMap
                | OFPhysics::CollisionType_Door | OFPhysics::CollisionType_Water;
            NavMeshPather::World world;
            world.mMeshes = meshes.meshes();
            world.mInfos = meshes.infos();
            world.mCandidates
                = [&meshes](std::uint32_t cell) { return meshes.candidates(ESM::FormId::fromUint32(cell)); };
            world.mListed = [&meshes](const NavMeshPather::Spot& spot) { return meshes.listed(spot); };
            world.mSpotAt = [&frame](const NavMeshSearch::Point& point, const NavMeshPather::Spot& near) {
                return spotAt(frame, point, near);
            };
            world.mSpotOfMesh = [&meshes](std::uint32_t mesh) { return meshes.placeOf(mesh); };
            world.mNear
                = [&meshes](const NavMeshPather::Spot& spot, float distance) { return meshes.near(spot, distance); };
            world.mLoaded = [&meshes] { return meshes.loadedMeshes(); };
            world.mWater = [&meshes](std::uint32_t cell, const NavMeshSearch::Point& point) {
                return meshes.waterAt(ESM::FormId::fromUint32(cell), point);
            };
            world.mClear = [rays](const NavMeshSearch::Point& from, const NavMeshSearch::Point& to) {
                return !rays->castRay(toVec(from), toVec(to), mask).mHit;
            };
            world.mDown
                = [rays](const NavMeshSearch::Point& from, float length) -> std::optional<NavMeshSearch::Point> {
                const osg::Vec3f start = toVec(from);
                const OFPhysics::RayCastingResult hit
                    = rays->castRay(start, start - osg::Vec3f(0.f, 0.f, length), mask);
                if (!hit.mHit)
                    return std::nullopt;
                return toPoint(hit.mHitPos);
            };
            // NV 0x6A71A8 to 0x6A7299, for the actor the request is for (0x6C9900)
            world.mDoors = [&frame, actor](std::uint32_t door) {
                return frame.mScripts != nullptr ? frame.mScripts->doorRule(actor, door) : NavMeshSearch::Door::Open;
            };
            // NV 0x6B88B9 to 0x6B8B31 and 0x6F36D0, for the same actor
            world.mRouteDoors = [&frame, actor](std::uint32_t door) {
                return frame.mScripts != nullptr ? frame.mScripts->routeDoor(actor, door)
                                                 : std::optional<FalloutScript::NavMeshRoute::Door>{};
            };
            world.mSpaceDoors = [&frame, actor](const FalloutScript::NavMeshRoute::Space& space) {
                return frame.mScripts != nullptr ? frame.mScripts->spaceDoors(actor, space)
                                                 : std::vector<FalloutScript::NavMeshRoute::SpaceDoor>{};
            };
            return world;
        }

        /// The bounds of an actor by its size (0x567400), as its path and those who go round it take them: the widths
        /// across (x) and along (y), and in z how far they reach ahead. They are the BSBound of its skeleton (NV
        /// 0x933630 and 0x933700, process vfunc 0x5F0), not the body of its controller, which is round.
        osg::Vec3f boundsOf(const Frame& frame, const OFWorld::Ptr& ptr)
        {
            const auto bound = OFClass::ESM4Impl::skeletonBound(ptr);
            if (!bound || frame.mScripts == nullptr)
            {
                const osg::Vec3f half = frame.mWorld.getHalfExtents(ptr);
                return { 2.f * half.x(), 2.f * half.y(), half.y() };
            }
            const double size = frame.mScripts->sizeOf(ptr);
            return { static_cast<float>(2.0 * bound->mHalfExtents.mX * size),
                static_cast<float>(2.0 * bound->mHalfExtents.mY * size),
                static_cast<float>((bound->mCentre.mY + bound->mHalfExtents.mY) * size) };
        }

        /// The path request of an actor (NV 0x6E2420 and 0x6E29F0): 0.6 of the width of its bounds by its scale
        /// (0x885140)
        NavMeshSearch::Request requestOf(const Frame& frame, const OFWorld::Ptr& actor, float arrival)
        {
            NavMeshSearch::Request request;
            request.mRadius = 0.6f * boundsOf(frame, actor).x();
            // 0x6E2AE4: the start heading is the actor's heading (0x6E2BB0)
            request.mHasStartHeading = true;
            request.mStartHeading = actor.getRefData().getPosition().rot[2];
            if (arrival > 0.f)
                request.mGoalRadius = arrival;
            return request;
        }

        /// The way from where the actor is to the place, by the pather (NV 0x6C8E10)
        std::optional<PathFollower::Path> findPath(const Frame& frame, FalloutActors::Mind& mind,
            const NavMeshSearch::Request& request, const osg::Vec3f& destination,
            const NavMeshPather::Spot* space = nullptr)
        {
            mind.mPartial = false;
            mind.mPathStatus.clear();
            const NavMeshPather::World world = patherWorld(frame, mind.mPtr);
            NavMeshPather::Spot start = spotOf(frame, mind.mPtr, mind.position());
            // NV 0x8E1A37: a package puts the start of its path on the nearest triangle and keeps the point moved
            // there (0x6DDC00)
            if (start.mCell != 0)
                if (const auto nearest = NavMeshSearch::locateNearest(
                        world.mCandidates(start.mCell), start.mPoint, world.mWater(start.mCell, start.mPoint)))
                    start.mPoint = nearest->second;
            std::optional<NavMeshPather::Path> path = NavMeshPather::findPath(
                world, request, start, spotAt(frame, toPoint(destination), space ? *space : start));
            if (!path || path->mPoints.empty())
            {
                mind.mPathStatus = start.mCell == 0 ? "the actor is in no loaded cell" : "the pather found no way";
                return std::nullopt;
            }
            mind.mPartial = path->mPartial;
            mind.mPathDoors = std::move(path->mDoorRefs);
            mind.mEndDoor = path->mDoors.empty() ? 0 : path->mDoors.back();
            return std::move(path->mPoints);
        }

        /// The boxes of the bodies of a door's model that the obstacle manager reads (NV 0x6C2210: a body in the layer
        /// 2, 4, 0xA, 0x14 or 0x1C; 0x6C2650)
        // shortcut: the bodies at rest (the door closed), where the exe reads their Havok pose when the task runs; the
        // engine's doors have no moving Havok bodies to read
        std::vector<FalloutScript::NavMeshDoors::Shape> doorShapes(const OFWorld::Ptr& door)
        {
            std::vector<FalloutScript::NavMeshDoors::Shape> shapes;
            const VFS::Path::NormalizedView model = door.getClass().getModel(door);
            if (model.value().empty())
                return shapes;
            Nif::NIFFilePtr file;
            try
            {
                file = OFBase::Environment::get().getResourceSystem()->getNifFileManager()->get(
                    Misc::ResourceHelpers::correctMeshPath(model));
            }
            catch (const std::exception& e)
            {
                Log(Debug::Warning) << "The door " << model.value() << " can not be read for its bodies: " << e.what();
                return shapes;
            }
            const ESM::Position& position = door.getRefData().getPosition();
            const osg::Matrixf placed = osg::Matrixf::scale(osg::Vec3f(1.f, 1.f, 1.f) * door.getCellRef().getScale())
                * osg::Matrixf::rotate(Misc::Convert::makeOsgQuat(position))
                * osg::Matrixf::translate(position.asVec3());
            for (const NifBullet::HavokBodyBox& box : NifBullet::havokBodyBoxes(*file))
            {
                const std::uint8_t layer = box.mLayer;
                if (layer != 2 && layer != 4 && layer != 0xA && layer != 0x14 && layer != 0x1C) // 0x6C227A
                    continue;
                const osg::Matrixf world = box.mTransform * placed;
                FalloutScript::NavMeshDoors::Axes axes;
                float scale = 1.f;
                for (int i = 0; i < 3; ++i)
                {
                    osg::Vec3f axis(world(i, 0), world(i, 1), world(i, 2));
                    scale = axis.normalize();
                    axes[i] = { axis.x(), axis.y(), axis.z() };
                }
                const osg::Vec3f origin = world.getTrans();
                const osg::Vec3f low = box.mMin * scale;
                const osg::Vec3f high = box.mMax * scale;
                shapes.push_back(FalloutScript::NavMeshDoors::shapeOf(axes, { origin.x(), origin.y(), origin.z() },
                    { low.x(), low.y(), low.z() }, { high.x(), high.y(), high.z() }));
            }
            return shapes;
        }

        /// The in-cell doors of the loaded cells on their meshes (NV 0x6C3640): with bCutDoors (on by default), every
        /// door without a teleport that has its 3D; at a cell's attach one that is not open is marked (0x5575D0), and
        /// later as it opens and closes (0x47AC70, 0x47AEC0)
        void markDoors(OFBase::World& world, FalloutNavMeshes& navMeshes, OFScript::FalloutScripts& scripts)
        {
            for (OFWorld::CellStore* cellStore : world.getActiveCells())
            {
                const ESM::FormId* id = cellStore->getCell()->getId().getIf<ESM::FormId>();
                if (id == nullptr)
                    continue;
                const ESM::RefId space = cellStore->isExterior() ? cellStore->getCell()->getWorldSpace() : ESM::RefId();
                cellStore->forEachType<ESM4::Door>([&](const OFWorld::Ptr& door) {
                    if (door.getCellRef().getTeleport())
                        return true;
                    // A door that loses its 3D (disabled, deleted) is no obstacle any more (vfunc 0x1CC 0x5702E0 and
                    // the removal 0x55A430 call 0x6C0C80 and 0x6C1060)
                    if (!door.getRefData().isEnabled() || door.getRefData().isDeletedByContentFile()
                        || door.getRefData().getBaseNode() == nullptr)
                    {
                        const std::uint32_t reference = scripts.formOfReference(door);
                        if (reference != 0)
                            navMeshes.setDoor(reference, *id, space, {}, false);
                        return true;
                    }
                    const int state = scripts.doorOpenState(door);
                    if (state == 0)
                        return true;
                    const bool closed = state != FalloutScript::OpenState::open;
                    const std::uint32_t reference = scripts.formOfReference(door);
                    if (reference == 0 || closed == navMeshes.doorMarked(reference))
                        return true;
                    navMeshes.setDoor(reference, *id, space,
                        closed ? doorShapes(door) : std::vector<FalloutScript::NavMeshDoors::Shape>(), closed);
                    return true;
                });
            }
            navMeshes.doorsMarked();
        }

        /// NV 0x8E51B0: the door probe of a High actor, every 0.4 to 0.6 seconds: a box ahead of it in the way it moves
        /// finds the in-cell door it is about to walk into, the last one the box touches (0x8E5539 to 0x8E55FC)
        void probeDoors(const Frame& frame, FalloutActors::Mind& mind, float duration)
        {
            mind.mDoorProbeTime -= duration;
            if (mind.mDoorProbeTime > 0.f) // 0x8E5216
                return;
            // 0x476B70 with 0.8 and 1.2
            const float factor = 0.8f + 0.4f * static_cast<float>(mind.mRandom.below(1u << 20)) / (1u << 20);
            mind.mDoorProbeTime = factor * doorProbeTime;
            osg::Vec3f half;
            const SceneUtil::PositionAttitudeTransform* root = mind.mPtr.getRefData().getBaseNode();
            if (frame.mScripts == nullptr || root == nullptr || !frame.mWorld.getDoorProbe(mind.mPtr, half))
                return; // 0x8E5260 to 0x8E52D7: no BSBound, no 3D
            // 0x8E534E to 0x8E547C: the box's near face at the actor, on its feet, its length along the way it moves
            float yaw = 0.f;
            osg::Vec3f offset(0.f, half.y(), half.z());
            if ((mind.mMove & 2u) != 0)
            {
                yaw = osg::PI;
                offset = osg::Vec3f(0.f, -half.y(), half.z());
            }
            else if ((mind.mMove & 4u) != 0)
            {
                yaw = osg::PI_2;
                offset = osg::Vec3f(-half.y(), 0.f, half.z());
            }
            else if ((mind.mMove & 8u) != 0)
            {
                yaw = -osg::PI_2;
                offset = osg::Vec3f(half.y(), 0.f, half.z());
            }
            // 0x62C250: with the world transform of its 3D, whose scale moves the box again
            const osg::Quat& attitude = root->getAttitude();
            const osg::Vec3f centre = root->getPosition()
                + attitude
                    * osg::Vec3f(offset.x() * root->getScale().x(), offset.y() * root->getScale().y(),
                        offset.z() * root->getScale().z());
            // 0x8E5100: the box shape has a convex radius of 0.1 Havok units (0x10C72BC) around its half extents
            constexpr float convexRadius = 0.1f * 6.999125f;
            std::uint32_t found = 0;
            // Fallout doors are World bodies (ESM4Impl::insertObjectPhysics), so the record type picks them out
            for (const OFWorld::Ptr& object :
                frame.mWorld.getObjectsInBox(centre, osg::Quat(yaw, osg::Vec3f(0.f, 0.f, 1.f)) * attitude,
                    half + osg::Vec3f(convexRadius, convexRadius, convexRadius), OFPhysics::CollisionType_World))
                // shortcut: Bullet lists the bodies it touches in its own order, not Havok's, which only matters when
                // the box touches two doors at once
                if (object.getType() == ESM4::Door::sRecordId && !object.getCellRef().getTeleport())
                    found = frame.mScripts->formOfReference(object);
            mind.mProbedDoor = found; // 0x8B3CB0
        }

        /// NV 0x8BE1B0 (0x885020): half the larger of its widths on the map, or of 32
        float avoidRadius(const Frame& frame, const OFWorld::Ptr& ptr)
        {
            const osg::Vec3f bounds = boundsOf(frame, ptr);
            return 0.5f * std::max({ bounds.x(), bounds.y(), 32.f });
        }

        /// An actor as the avoidance of others reads it (NV 0x9E5690, 0x9E5AE0)
        PathFollower::Other otherOf(const Frame& frame, const FalloutActors::Mind& other, const OFWorld::Ptr& me)
        {
            PathFollower::Other out;
            out.mId = frame.mScripts->formOfReference(other.mPtr);
            out.mPosition = toPoint(other.position());
            out.mHeading = other.mPtr.getRefData().getPosition().rot[2];
            out.mRadius = avoidRadius(frame, other.mPtr);
            const bool walking = other.mWalking && other.mFollower.active();
            out.mMoving = walking && (other.mMove & 0xFu) != 0; // a finished mover has no way bits (0x9DDB70)
            out.mRunning = walking && (other.mMove & 0x200u) != 0;
            out.mStill = !walking || other.mFollower.path().size() < 2 || other.mFollower.waiting(); // 0x9DCB30
            if (!out.mStill)
                out.mDestination = other.mFollower.path().back().mLocation.mPoint;
            out.mMoved = walking ? other.mMoved : PathFollower::Point{};
            out.mInFurniture = frame.mScripts->usesFurniture(other.mPtr); // [actor+0x1AC] 4 (sits) or 9 (sleeps)
            // ExtraFollower (0x8BC790): it follows me
            out.mFollowsMe = !other.mFollowing.mPlayer && other.mFollowing.mRef.isSet()
                && other.mFollowing.mRef == me.getCellRef().getRefNum();
            return out;
        }

        /// An actor with no mover of its own (the player, PlayerMover 0x9E9E50, or one with nothing to do): still, with
        /// no plan
        PathFollower::Other stillOther(const Frame& frame, const OFWorld::Ptr& ptr)
        {
            PathFollower::Other out;
            out.mId = frame.mScripts->formOfReference(ptr);
            out.mPosition = toPoint(ptr.getRefData().getPosition().asVec3());
            out.mHeading = ptr.getRefData().getPosition().rot[2];
            out.mRadius = avoidRadius(frame, ptr);
            out.mInFurniture = frame.mScripts->usesFurniture(ptr);
            return out;
        }

        /// The actors near enough to matter to one that walks: the others of its space, and the player (0x9E5A4E)
        /// NV 0x9E5570 to 0x9E55A2 and 0x9E5B55 to 0x9E5B8A: its 3D has the culled flag 0x100000 and it is more than
        /// fLODActorAvoidanceDistance (INI, 500) from the eye, measured from the edge of its 3D's bound
        /// ([controller+0x5FC], 0xC6D6B0). The flag is HighActorCuller's (0x8D6D40, from its occluder test 0xC47150);
        /// here it is the renderer's own cull of the actor's skeleton in the last frame
        bool culledFar(const Frame& frame, const OFWorld::Ptr& ptr)
        {
            const OFRender::Animation* animation = frame.mWorld.getAnimation(ptr);
            const osg::Node* node = ptr.getRefData().getBaseNode();
            if (animation == nullptr || node == nullptr || !animation->wasCulled())
                return false;
            const osg::BoundingSphere& bound = node->getBound();
            const osg::Vec3f eye = frame.mWorld.getCamera()->getPosition();
            return std::max(0.f, (eye - bound.center()).length() - bound.radius()) > 500.f;
        }

        void othersOf(const Frame& frame, const FalloutActors::Mind& mind, PathFollower::Actor& actor)
        {
            if (frame.mScripts == nullptr || frame.mMinds == nullptr)
                return;
            const OFWorld::CellStore* cell = mind.mPtr.getCell();
            const auto sameSpace = [&](const OFWorld::Ptr& ptr) {
                const OFWorld::CellStore* other = ptr.getCell();
                if (cell == nullptr || other == nullptr)
                    return false;
                if (!cell->isExterior() || !other->isExterior())
                    return cell == other;
                return cell->getCell()->getWorldSpace() == other->getCell()->getWorldSpace();
            };
            for (const auto& [key, other] : *frame.mMinds)
                if (other->mPtr != mind.mPtr && other->mPtr.isInCell() && other->mPtr.getRefData().isEnabled()
                    && !frame.mScripts->isDead(other->mPtr) && sameSpace(other->mPtr) && !culledFar(frame, other->mPtr))
                    actor.mOthers.push_back(otherOf(frame, *other, mind.mPtr));
            if (frame.mUnminded != nullptr)
                for (const auto& [key, other] : *frame.mUnminded)
                    if (!other.isEmpty() && other != mind.mPtr && other.isInCell() && other.getRefData().isEnabled()
                        && !frame.mScripts->isDead(other) && sameSpace(other) && !culledFar(frame, other))
                        actor.mOthers.push_back(stillOther(frame, other));
            const OFWorld::Ptr player = frame.mWorld.getPlayerPtr();
            if (!player.isEmpty() && sameSpace(player))
                actor.mPlayer = stillOther(frame, player);
            actor.mHalfLength = boundsOf(frame, mind.mPtr).z(); // 0x8852E0
            // 0x9E5B3D: no 3D, or culled far away, no avoidance
            actor.mNoAvoidance = mind.mPtr.getRefData().getBaseNode() == nullptr || culledFar(frame, mind.mPtr);
            // 0x9E6A05: its package's target, avoided only on a package of the type 1 (Follow)
            if (mind.mFollowing.mRef.isSet() && !mind.mFollowing.mPlayer)
            {
                if (const OFWorld::Ptr target
                    = OFBase::Environment::get().getWorldModel()->getPtr(mind.mFollowing.mRef);
                    !target.isEmpty())
                    actor.mPackageTarget = frame.mScripts->formOfReference(target);
                actor.mPackageFollows = true;
            }
            else if (mind.mFollowing.mPlayer && !player.isEmpty())
            {
                actor.mPackageTarget = frame.mScripts->formOfReference(player);
                actor.mPackageFollows = true;
            }
            else if (mind.mPackage != nullptr && mind.mPackage->mTarget.type == 0)
            {
                actor.mPackageTarget = mind.mPackage->mTarget.target;
                actor.mPackageFollows = mind.mPackage->mData.type == 1;
            }
            // 0x9E55E0 to 0x9E563F: the partner is the target while the package's current step is 6 (FOLLOW; the table
            // 0x11A3FF0 by the row [TESPackage+0x18] that 0x6777B0 gives its type). Travel's row 0 [0] and Accompany's
            // row 0x1B [14, 27] have no 6; Follow's rows end in it (0x2D [6], 7 [0, 13, 6]).
            if (mind.mPackage != nullptr && mind.mPackage->mData.type == ESM4::Package_Follow
                && mind.mFollowing.mRef.isSet() && mind.mStep == (followTravels(*mind.mPackage) ? 2 : 0))
                actor.mPartner = actor.mPackageTarget;
        }

        /// What the path follower reads of the actor (NV DetailedActorPathHandler, 0x9E0A00)
        PathFollower::Actor followerActor(const Frame& frame, const FalloutActors::Mind& mind,
            const OFRender::FalloutActorAnimation& animation, float walk, float run, bool running)
        {
            PathFollower::Actor actor;
            const ESM::Position& position = mind.mPtr.getRefData().getPosition();
            actor.mPosition = toPoint(position.asVec3());
            actor.mHeading = position.rot[2];
            actor.mSpeed = walk;
            actor.mRunSpeed = run;
            // NV 0x8DA950 and its callers: a walk forward, or a run forward (0x201); one that cannot run walks
            // (0x9DDDDF, 0x884750)
            actor.mRequested = running ? 0x201u : 0x101u;
            // Without the root of a movement animation to move it, it has no 3D as far as the handler goes: its step
            // is forward at its gait (0x9E3520), and so it goes forward
            if (animation.hasRootMotion())
            {
                actor.mHasBackward = animation.hasPlainMove(OFRender::FalloutDirection::Backward);
                actor.mHasLeft = animation.hasPlainMove(OFRender::FalloutDirection::Left);
                actor.mHasRight = animation.hasPlainMove(OFRender::FalloutDirection::Right);
            }
            actor.mForwardEnd = animation.forwardEnd();
            // NV 0x9E4E59 to 0x9E4EF6: what its controller ran into in the last step is another actor ([ctrl+0x638])
            actor.mBlockedByActor = frame.mWorld.touchedActor(mind.mPtr);
            if (frame.mScripts != nullptr)
            {
                actor.mHeld = frame.mScripts->heldStill(mind.mPtr);
                actor.mCanAct = !actor.mHeld; // NV 0x8843A0: 0x437BD0 unconscious, 0x437BF0 restrained
                if (const std::optional<osg::Vec3f> point = frame.mScripts->facingPoint(mind.mPtr))
                    actor.mGoalPoint = toPoint(*point);
                // NV 0x9A8050: the weapon is the one it holds (0x8A1710; a rider's package weapon, 0x8A02D0, never
                // applies, as nothing rides)
                if (actor.mGoalPoint)
                {
                    const OFScript::FalloutScripts::HeldWeapon held = frame.mScripts->heldWeapon(mind.mPtr);
                    for (const std::string& node : PathFollower::eyeNodes(
                             held.mWeapon != 0, held.mAnimationType, held.mEmbedded, held.mEmbeddedNode))
                        if (const std::optional<osg::Vec3f> eye = animation.namedPoint(node))
                        {
                            actor.mEye = toPoint(*eye);
                            break;
                        }
                }
            }
            // NV 0x8B7100: what its movement animation moved it, by its size (0x567400, the update at 0x493260); the
            // height is left out (0x494640 to 0x494682)
            if (animation.hasRootMotion())
            {
                const double size = frame.mScripts != nullptr ? frame.mScripts->sizeOf(mind.mPtr) : 1.0;
                const osg::Vec3f moved = animation.rootMotion() * static_cast<float>(size);
                actor.mRootMotion = PathFollower::Point{ moved.x(), moved.y(), 0.f };
            }
            actor.mRadius = avoidRadius(frame, mind.mPtr);
            actor.mCreature = mind.mPtr.getType() == ESM4::Creature::sRecordId; // vfunc 0x21C
            if (actor.mCreature)
            {
                // NV 0x8D47F0: the creature's own, else fCreatureDefaultTurningSpeed
                const float own = mind.mPtr.get<ESM4::Creature>()->mBase->mTurningSpeed;
                actor.mTurnSpeed = own != 0.f ? own : 45.f;
            }
            // (byte +0x104, riding: there are no mounts)
            actor.mMoving = animation.movementLeads();
            // The door the probe found, for the door machine (0x9E20C0)
            actor.mDoor = mind.mProbedDoor;
            if (frame.mScripts != nullptr && mind.mProbedDoor != 0)
            {
                OFScript::FalloutScripts* scripts = frame.mScripts;
                const OFWorld::Ptr ptr = mind.mPtr;
                actor.mDoorState = [scripts](std::uint32_t door) { return scripts->doorOpenStateOf(door); };
                actor.mCrossesDoor = [&frame, ptr](const PathFollower::Point& from, const PathFollower::Point& to,
                                         std::uint32_t door) {
                    return NavMeshPather::crossesDoor(
                        patherWorld(frame, ptr), spotOf(frame, ptr, osg::Vec3f(from[0], from[1], from[2])), to, door);
                };
                actor.mOpenDoor = [scripts, ptr](std::uint32_t door) { return scripts->npcOpensDoor(ptr, door); };
            }
            return actor;
        }

        /// NV 0x9E7D70: the turn of the path handler, its vfunc 0x354 in degrees a second
        /// (fCharacterDefaultTurningSpeed 90 for a character, 0x8D3290; for a creature its TNAM, else
        /// fCreatureDefaultTurningSpeed 45, 0x8D47F0) by fAITurnSpeedScale 1.5, or fCreatureTurnSpeedScale 1.25
        /// (0x9E7E8D to 0x9E7F0C; no one rides here); within a degree it is there (R44 Q2)
        void faceToward(const Frame& frame, FalloutActors::Mind& mind, float target, float duration)
        {
            const ESM::Position& position = mind.mPtr.getRefData().getPosition();
            const bool creature = mind.mPtr.getType() == ESM4::Creature::sRecordId;
            float degrees = 90.f;
            if (creature)
            {
                const float own = mind.mPtr.get<ESM4::Creature>()->mBase->mTurningSpeed;
                degrees = own != 0.f ? own : 45.f;
            }
            constexpr float degree = 0.0174533f;
            // within a degree it is there (0x9E7E42); else it turns at its rate, and is there when that covers what
            // is left (0x9E7F1E)
            const float rate = degrees * degree * duration * (creature ? 1.25f : 1.5f);
            const bool within = std::abs(Misc::normalizeAngle(static_cast<double>(target) - position.rot[2])) <= degree;
            const float turned = falloutTurnToward(position.rot[2], target, within ? degree : rate);
            if (std::abs(turned - position.rot[2]) > 1e-4f)
                frame.mWorld.rotateObject(
                    mind.mPtr, osg::Vec3f(position.rot[0], position.rot[1], turned), OFBase::RotationFlag_none);
        }

        /// Its current package is a Follow package at the player (NV 0x8842C0: the type 1 without the package flag
        /// 0x800; the process target 0x8D6F30 is the player)
        bool followsPlayer(const FalloutActors::Mind& mind)
        {
            return mind.mPackage != nullptr && mind.mPackage->mData.type == ESM4::Package_Follow
                && (mind.mPackage->mData.flags & 0x800u) == 0 && mind.mFollowing.mPlayer;
        }

        /// NV 0x9DC980 with 0x6E22F0: at the end of a path whose last point has a teleport door, the actor activates
        /// the door. Nothing when there is none; else the walk is over (the package asks again, 0x9DD150) unless the
        /// door does not let it through (state 7)
        std::optional<Walk> useEndDoor(const Frame& frame, FalloutActors::Mind& mind)
        {
            const std::uint32_t door = std::exchange(mind.mEndDoor, 0);
            if (door == 0 || frame.mScripts == nullptr)
                return std::nullopt;
            mind.mFollower.stop();
            using NpcDoor = OFScript::FalloutScripts::NpcDoor;
            switch (frame.mScripts->npcUsesDoor(mind.mPtr, door, followsPlayer(mind), mind.mHigh && mind.mFade != 4))
            {
                case NpcDoor::Refused:
                    mind.mPathStatus = "the load door at the end of the path does not let it through";
                    return Walk::Failed;
                case NpcDoor::Fading:
                    // 0x8FE960: the fade of the door, from where the alpha is
                    mind.mFade = 4;
                    mind.mFadeDoor = door;
                    if (!(mind.mAlpha > 0.f))
                        mind.mAlpha = 1.f;
                    return Walk::Moving;
                default:
                    return Walk::Moving;
            }
        }

        /// NV 0x8FEC10 for a High process that is not the player: the fade out to a door, which is activated again at
        /// the end (0x8FEF34), then the fade in (0x8FE8F0 with state 3)
        void fadeThroughDoor(const Frame& frame, FalloutActors::Mind& mind, float duration)
        {
            if (mind.mFade == 7)
            {
                // 0x8FED76: the timer runs down by the frame time, and at 0 the stored move is made (0x5CCB20), which
                // fades the actor in where it arrives; the 3D keeps its alpha meanwhile. The state stays 7.
                if (mind.mAlpha <= 0.f)
                    return;
                mind.mAlpha -= duration;
                if (mind.mAlpha > 0.f)
                    return;
                mind.mAlpha = 0.f;
                if (const std::function<void()> move = std::exchange(mind.mFadeMove, {}))
                    move();
                return;
            }
            if (mind.mFade != 3 && mind.mFade != 4)
                return;
            const double seconds = frame.mScripts != nullptr
                ? frame.mScripts->gameSetting("fActorTeleportFadeSeconds").value_or(0.5)
                : 0.5; // 0x11CDAB8
            const float step = duration / static_cast<float>(std::max(seconds, 1e-3));
            if (mind.mFade == 4)
            {
                mind.mAlpha -= step;
                if (mind.mAlpha < 0.f)
                {
                    mind.mAlpha = 0.f;
                    const std::uint32_t door = std::exchange(mind.mFadeDoor, 0);
                    if (frame.mScripts != nullptr && door != 0)
                        frame.mScripts->npcUsesDoor(mind.mPtr, door, followsPlayer(mind), false);
                    // 0x8FEF3C: it fades in where its process stays High (0x9334B0); an actor put in a cell that is not
                    // loaded has no 3D to show
                    mind.mFade = 3;
                }
            }
            else
            {
                mind.mAlpha += step;
                if (mind.mAlpha > 1.f)
                {
                    mind.mAlpha = 1.f;
                    mind.mFade = 0;
                }
            }
            if (OFRender::Animation* animation = frame.mWorld.getAnimation(mind.mPtr))
                animation->setAlpha(mind.mAlpha, 1.f);
        }

        /// The water of a point is over it (NV 0x9DE6D8, 0x9DEB14: z at or below the height of 0x45CBC0); never with
        /// no cell
        bool underWater(const Frame& frame, const OFWorld::Ptr& ptr, const osg::Vec3f& point)
        {
            const NavMeshPather::Spot spot = spotOf(frame, ptr, point);
            return spot.mCell != 0
                && point.z() <= frame.mNavMeshes->waterAt(ESM::FormId::fromUint32(spot.mCell), toPoint(point));
        }

        /// NV 0x9DEDB4 to 0x9DEF11: where the nudge puts it on the path of the new search. A search that found its way
        /// gives the point a margin short of its end by the length of the curve (0x6E8790 from 0 at L - margin, L the
        /// straight length 0x6E78D0; the margin 128, or 256 when half its width is above 100; half of L when L is
        /// shorter); a search that failed gives the last point it made, none when it made none
        std::optional<osg::Vec3f> nudgePoint(const PathFollower::Path& points, bool complete, float width)
        {
            if (!complete)
                return points.empty() ? std::nullopt : std::optional<osg::Vec3f>(toVec(points.back().mLocation.mPoint));
            if (points.size() < 2) // 0x9DEDC5
                return std::nullopt;
            const float length = PathFollower::lengthOf(points);
            const float margin = 0.5f * width > 100.f ? 256.f : 128.f; // 0x9DEDE3: 0x1032ADC, else 0x101E704
            float distance = length - margin;
            if (distance < 0.f) // 0x9DEE2A
                distance = 0.5f * length;
            return toVec(PathFollower::alongArc(points, 0.f, distance));
        }

        /// NV 0x9DE8B0: a mover that keeps failing moves its actor, when it follows the player and is far from it, or
        /// its way crosses the surface of water, or it stands off the navmesh
        void nudge(const Frame& frame, FalloutActors::Mind& mind, const NavMeshSearch::Request& failed,
            const osg::Vec3f& start, const osg::Vec3f& goal)
        {
            // 0x9DE8E5: a handler that still has its path puts the actor on its waypoint itself when it may (0x9E8800;
            // 0x8BE350 is the second figure of the same bound as 0x8BE280's width, 0x6B05D0 the partial byte)
            {
                const NavMeshPather::World world = patherWorld(frame, mind.mPtr);
                const NavMeshPather::Spot here = spotOf(frame, mind.mPtr, mind.position());
                const float margin = mind.mPartial ? 0.6f * boundsOf(frame, mind.mPtr).y() : 0.f;
                if (const std::optional<NavMeshSearch::Point> waypoint
                    = mind.mFollower.jumpPoint(toPoint(mind.position()), margin,
                        [&](const NavMeshSearch::Point& to) { return NavMeshPather::crossesDoor(world, here, to, 0); }))
                {
                    Log(Debug::Info) << mind.mPtr.getCellRef().getRefId()
                                     << " cannot get on: its path handler puts it on its waypoint";
                    frame.mWorld.moveObject(mind.mPtr, toVec(*waypoint)); // 0x9DF010
                    return;
                }
            }
            const OFWorld::Ptr player = frame.mWorld.getPlayerPtr();
            // 0x8BC7F0: its package is a Follow or Accompany (type 1 or 7) of the player ([process+0x40])
            const ESM4::AIPackage* package = mind.mPackage;
            const bool follower = package != nullptr && mind.mFollowing.mPlayer
                && (package->mData.type == ESM4::Package_Follow || package->mData.type == ESM4::Package_Accompany);
            bool move = false;
            // 0x9DE96B: the branch to 0x8985D0 needs a Virtual handler (vfunc 0x34 false); a walker here has the
            // Detailed one (level 0, 0x9DBDC0), so a follower moves when it is at least twice its goal radius from the
            // player on the map (0x9DEA16 to 0x9DEA4A)
            if (follower && !player.isEmpty())
            {
                const osg::Vec3f across = player.getRefData().getPosition().asVec3() - mind.position();
                move = 2.f * failed.mGoalRadius <= std::hypot(across.x(), across.y());
            }
            // 0x9DEA59: a High process (every walker here): the start and goal on either side of the water
            // (0x9DEA66 to 0x9DEBDA), or no triangle under it on a loaded navmesh (0x6DD6A0, 0x9DEC04)
            if (!move)
                move = underWater(frame, mind.mPtr, start) != underWater(frame, mind.mPtr, goal);
            if (!move)
            {
                NavMeshPather::Spot here = spotOf(frame, mind.mPtr, mind.position());
                move = !NavMeshPather::resolve(patherWorld(frame, mind.mPtr), here) || !here.mTriangle;
            }
            if (!move)
                return;
            // 0x9DEC30: a search from the failed request's goal to where it stands, goal radius 10 (0x1017B78), its
            // radius 0.6 of its width (0x10290B8), run at once (0x6D0900, 0x9DEDA7)
            NavMeshSearch::Request request = requestOf(frame, mind.mPtr, 10.f);
            request.mHasStartHeading = false;
            const NavMeshPather::Spot standing = spotOf(frame, mind.mPtr, mind.position());
            bool complete = false;
            const std::optional<NavMeshPather::Path> path = NavMeshPather::findPath(
                patherWorld(frame, mind.mPtr), request, spotAt(frame, toPoint(goal), standing), standing, &complete);
            const float width = boundsOf(frame, mind.mPtr).x(); // 0x8BE280 (0x885140)
            const std::optional<osg::Vec3f> point = path ? nudgePoint(path->mPoints, complete, width) : std::nullopt;
            if (!point)
                return;
            Log(Debug::Info) << mind.mPtr.getCellRef().getRefId() << " cannot get on: its mover moves it to "
                             << static_cast<int>(point->x()) << "," << static_cast<int>(point->y()) << ","
                             << static_cast<int>(point->z()) << (follower ? " (it follows the player)" : "");
            // 0x9DEF14 to 0x9DEFAF: a follower in another cell than the player's is put in the player's cell first
            if (follower && !player.isEmpty() && player.getCell() != mind.mPtr.getCell())
                frame.mWorld.moveObject(mind.mPtr, player.getCell(), *point);
            else
                frame.mWorld.moveObject(mind.mPtr, *point); // 0x9DF010: its position, then the cell under it
            stopWalking(mind);
        }

        /// NV 0x9DE490(1), on every failed search (the mover's state 7, 0x9DC60C): failures less than a window apart
        /// are counted, and the fourth or later of a run that has lasted the window nudges the actor
        void moverFailed(const Frame& frame, FalloutActors::Mind& mind, const NavMeshSearch::Request& request,
            const osg::Vec3f& goal)
        {
            // (0x9DE4CA to 0x9DE5F6 is for an actor of process level 3, which does not walk here)
            const osg::Vec3f start = mind.position(); // the request starts where it stands (+0xC)
            // 0x9DE5FB: 3 s while it is drawn ([actor+0x11C] & 7, 0x4939D0: not hidden by its occlusion query and not
            // faded out; here the renderer's cull of the last frame and the fade of a door), else 1.5 s; 1 s when the
            // start and the goal are on either side of the water (0x9DE774)
            const OFRender::Animation* animation = frame.mWorld.getAnimation(mind.mPtr);
            const bool drawn = animation != nullptr && !animation->wasCulled()
                && ((mind.mFade != 3 && mind.mFade != 4) || mind.mAlpha > 1e-5f);
            float window = drawn ? 3.f : 1.5f;
            if (underWater(frame, mind.mPtr, start) != underWater(frame, mind.mPtr, goal))
                window = 1.f;
            const std::int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch())
                                         .count();
            const float sinceLast = static_cast<float>(static_cast<double>(now - mind.mMoverLast) * 0.001);
            const float sinceStart = static_cast<float>(static_cast<double>(now - mind.mMoverStart) * 0.001);
            if (!(window > sinceLast)) // 0x9DE7DB: not consecutive, a new run
            {
                mind.mMoverFailures = 0;
                mind.mMoverLast = now;
                mind.mMoverStart = now;
            }
            else if (!(window > sinceStart) && mind.mMoverFailures >= 2) // 0x9DE81C, 0x9DE82E
            {
                nudge(frame, mind, request, start, goal);
                mind.mMoverFailures = 0;
                mind.mMoverLast = now;
                mind.mMoverStart = now;
            }
            else
            {
                ++mind.mMoverFailures;
                mind.mMoverLast = now;
            }
        }

        /// Tells every 2 seconds why a walker that stays within 16 units does not get on
        void tellHalt(FalloutActors::Mind& mind, const PathFollower::Actor& actor, const PathFollower::Frame& out,
            PathFollower::Result result, float duration)
        {
            const osg::Vec3f here = mind.position();
            if ((here - mind.mHaltAt).length2() > 16.f * 16.f)
            {
                mind.mHaltAt = here;
                mind.mHaltTime = 0.f;
                mind.mHaltTell = 2.f;
                mind.mHaltPaths = 0;
                mind.mHaltRepaths = 0;
                return;
            }
            mind.mHaltTime += duration;
            if (mind.mHaltTime < mind.mHaltTell)
                return;
            mind.mHaltTell += 2.f;
            std::string others;
            const auto add = [&](const PathFollower::Other& other) {
                const float x = other.mPosition[0] - here.x();
                const float y = other.mPosition[1] - here.y();
                if (x * x + y * y < 150.f * 150.f)
                    others
                        += std::format("; {:X} at {:.0f},{:.0f} away {:.0f} radius {:.0f} moving {} still {} seated {}",
                            other.mId, other.mPosition[0], other.mPosition[1], std::sqrt(x * x + y * y), other.mRadius,
                            other.mMoving, other.mStill, other.mInFurniture);
            };
            for (const PathFollower::Other& other : actor.mOthers)
                add(other);
            if (actor.mPlayer)
                add(*actor.mPlayer);
            Log(Debug::Info) << "Halt " << mind.mPtr.getCellRef().getRefId()
                             << std::format(
                                    " {:.1f}s at {:.1f},{:.1f},{:.1f} heading {:.2f} result {} step {:.2f},{:.2f} "
                                    "paths {} round {} partial {} touches {} leads {} radius {:.0f} speed {:.0f}: ",
                                    mind.mHaltTime, here.x(), here.y(), here.z(), out.mHeading,
                                    static_cast<int>(result), out.mMovement[0], out.mMovement[1], mind.mHaltPaths,
                                    mind.mHaltRepaths, mind.mPartial, actor.mBlockedByActor, actor.mMoving,
                                    actor.mRadius, actor.mSpeed)
                             << std::format("goal {} at {:.0f},{:.0f} radius {:.0f} ", mind.mGoal.mTarget.toString(),
                                    mind.mGoal.mCenter.x(), mind.mGoal.mCenter.y(), mind.mGoal.mRadius)
                             << mind.mFollower.describe() << others;
        }

        /// One frame of walking to the place, as the path handler of the executables walks it (NV 0x9E0470, 0x9E0A00).
        /// The actor is there within `arrival` units of the place (0: the request's goal radius) and may run.
        Walk walkTo(const Frame& frame, FalloutActors::Mind& mind, const osg::Vec3f& destination, float duration,
            float arrival = 0.f, bool run = false, bool nearEnough = true, const NavMeshPather::Spot* space = nullptr)
        {
            // A character that is there already has arrived, whether it could walk or not
            if (nearEnough && arrival > 0.f && space == nullptr && isNear(mind.position(), destination, arrival))
            {
                mind.mFollower.stop();
                return Walk::Arrived;
            }

            OFRender::FalloutActorAnimation* animation = walker(frame.mWorld, mind.mPtr);
            if (animation == nullptr)
                return Walk::Failed;

            if (!mind.mWalking)
            {
                mind.mWalking = true;
                mind.mFollower.stop();
            }

            // A script may force it to run (SetForceRun), or to sneak, which is slower than a run (the speed is then
            // scaled in moveSpeedMultiplier)
            if (frame.mScripts != nullptr)
                run = (run || frame.mScripts->actorForcesRun(mind.mPtr))
                    && !frame.mScripts->actorForcesSneak(mind.mPtr);
            const bool running = run && animation->canRun();
            // A character goes at the speed of the movement rules, the player's own (fMoveBaseSpeed by its SpeedMult,
            // the legs, the armor, the weapon, a forced sneak); a creature at the speed of its animation by its
            // SpeedMult and its legs (fallout-rules.md B). The handler takes the walk or the run by its word.
            const auto speedOf = [&](bool fast) {
                float speed = fast ? runSpeed(*animation) : walkSpeed(*animation);
                if (frame.mScripts != nullptr)
                {
                    if (const std::optional<double> ruled = frame.mScripts->characterMoveSpeed(mind.mPtr, fast))
                        speed = static_cast<float>(*ruled);
                    else
                        speed *= static_cast<float>(frame.mScripts->creatureSpeedShare(mind.mPtr));
                }
                return speed;
            };
            const float walk = speedOf(false);
            const float runs = running ? speedOf(true) : walk;

            PathFollower::Actor actor = followerActor(frame, mind, *animation, walk, runs, running);
            othersOf(frame, mind, actor);
            if (!mind.mFollower.active())
            {
                ++mind.mHaltPaths;
                NavMeshSearch::Request request = requestOf(frame, mind.mPtr, arrival);
                // 0x9DB740 / 0x9DB793: the actors around it go in the request as circles (0x9E71B0)
                request.mAvoidObjects = mind.mFollower.avoidAround(actor, duration, request.mRadius);
                std::optional<PathFollower::Path> path = findPath(frame, mind, request, destination, space);
                if (!path)
                {
                    moverFailed(frame, mind, request, destination);
                    return Walk::Failed;
                }
                PathFollower::Start start;
                start.mRadius = request.mRadius;
                start.mGoalRadius = request.mGoalRadius;
                start.mPartial = mind.mPartial; // path byte +0x40: it ends 40 short (0x9E063D)
                start.mDoors = mind.mPathDoors;
                if (mind.mFollower.start(std::move(*path), start, actor) == PathFollower::Result::Arrived)
                {
                    if (const std::optional<Walk> door = useEndDoor(frame, mind))
                        return *door;
                    return mind.mPartial || space != nullptr ? Walk::Waiting : Walk::Arrived;
                }
            }

            PathFollower::Frame out;
            PathFollower::Result result = mind.mFollower.update(actor, duration, out);
            if (result == PathFollower::Result::Repath)
            {
                ++mind.mHaltRepaths;
                // 0x9E1052 to 0x9E1220: a new request from where it stands to the same end, round the circles; the
                // search answers at once here (0x6EB9D0 without bBackgroundPathing), so the new handler takes over in
                // state 4 and moves in the same frame (0x9DC0F1)
                NavMeshSearch::Request request = requestOf(frame, mind.mPtr, arrival);
                request.mHasStartHeading = false; // 0x9E11F9 (0x9E16C0 clears +0xA0)
                request.mAvoidObjects = std::move(out.mAvoid);
                // 0x9E112F: the end of the path; on one that stops short, the old request's goal
                // 0x9E1190: a goal with the location flag 2 ([goal+0x26], set by 0x8DF000) takes the end of the old
                // path instead. It is set for a Flee package (type 0x16, 0x10931E4) whose actor [+0xA4] is null, which
                // nothing writes in play, and by the combat's Evade and Search (R42 Q3, R46 Q3).
                // shortcut: the fight here flees without a Flee package and has no Evade or Search (#293), so no
                // request sets it
                const osg::Vec3f end
                    = mind.mPartial ? destination : toVec(mind.mFollower.path().back().mLocation.mPoint);
                std::optional<PathFollower::Path> path = findPath(frame, mind, request, end, space);
                if (!path)
                {
                    // 0x9DC3F6 before 0x9DC47C: the failure is counted while the old handler still has its path
                    moverFailed(frame, mind, request, end);
                    mind.mFollower.stop();
                    return Walk::Failed;
                }
                PathFollower::Start start;
                start.mRadius = request.mRadius;
                start.mGoalRadius = request.mGoalRadius;
                start.mPartial = mind.mPartial;
                start.mDoors = mind.mPathDoors;
                if (mind.mFollower.start(std::move(*path), start, actor) == PathFollower::Result::Arrived)
                {
                    if (const std::optional<Walk> door = useEndDoor(frame, mind))
                        return *door;
                    return mind.mPartial || space != nullptr ? Walk::Waiting : Walk::Arrived;
                }
                out = PathFollower::Frame{};
                result = mind.mFollower.update(actor, duration, out);
            }
            mind.mMoved = mind.mFollower.planned();
            tellHalt(mind, actor, out, result, duration);
            // NV 0x9DDC00 publishes the word for the animation (0x895110), which plays the group of it at the speed of
            // the rules for the gait of the word
            animation->setPathMovement(out.mMove, (out.mMove & 0x200u) != 0 ? runs : walk);
            mind.mMove = out.mMove;
            const ESM::Position& position = mind.mPtr.getRefData().getPosition();
            if (std::abs(out.mHeading - position.rot[2]) > 1e-6f)
                frame.mWorld.rotateObject(
                    mind.mPtr, osg::Vec3f(position.rot[0], position.rot[1], out.mHeading), OFBase::RotationFlag_none);
            const osg::Vec3f movement(out.mMovement[0], out.mMovement[1], out.mMovement[2]);
            const osg::Vec3f here = mind.position();
            if (!isLoaded(frame, mind.mPtr, here + movement))
                return Walk::Failed;
            // On the character controller it is given the speed of the plan and the solver moves it, up steps and
            // slopes and against walls; without one it is put there, on the ground
            if (onController(mind.mPtr))
                queueVelocity(frame.mWorld, mind.mPtr, duration > 0.f ? movement / duration : osg::Vec3f());
            else if (movement.length2() > 0.f)
            {
                osg::Vec3f place = here + movement;
                place.z() = groundHeight(frame.mWorld, place);
                frame.mWorld.moveObject(mind.mPtr, place);
            }

            switch (result)
            {
                case PathFollower::Result::Moving:
                    return Walk::Moving;
                case PathFollower::Result::Arrived:
                    // 0x9DC62D: the door at the end comes first (0x9DC980)
                    if (const std::optional<Walk> door = useEndDoor(frame, mind))
                        return *door;
                    // the end of a path that stops short is no arrival: the mover is finished and the package asks
                    // for a new path from where the actor stands (NV 0x9DCD40, 0x8ED9F2); nor is the end of one that
                    // is still in another space than its place
                    if (mind.mPartial || space != nullptr)
                    {
                        mind.mFollower.stop();
                        return Walk::Waiting;
                    }
                    return Walk::Arrived;
                case PathFollower::Result::Stuck:
                    // NV 0x9E5282 to 0x9E540D: the waypoint is marked on its triangle, and the path is made again (the
                    // search costs the marked triangles more)
                    if (out.mMarkStuck)
                    {
                        // (0x9E520F: the triangle under the waypoint, 0x6DD6F0, or no mark)
                        NavMeshPather::Spot at = spotOf(frame, mind.mPtr, toVec(out.mStuckAt));
                        if (NavMeshPather::resolve(patherWorld(frame, mind.mPtr), at) && at.mTriangle)
                            if (NavMeshSearch::Mesh* mesh = frame.mNavMeshes->find(at.mMesh))
                                NavMeshSearch::markStuck(
                                    *mesh, *at.mTriangle, out.mStuckAt, requestOf(frame, mind.mPtr, arrival).mRadius);
                        Log(Debug::Info) << mind.mPtr.getCellRef().getRefId() << " is stuck on its way at "
                                         << out.mStuckAt[0] << "," << out.mStuckAt[1] << "," << out.mStuckAt[2]
                                         << ": the place is marked and the path is made again";
                    }
                    mind.mFollower.stop();
                    return Walk::Moving;
                case PathFollower::Result::Repath:
                    // the new path met others at once: the next frame asks for one from scratch
                    mind.mFollower.stop();
                    return Walk::Moving;
                default:
                    mind.mPathStatus = result == PathFollower::Result::TooHigh
                        ? "the end of the path is too far above or below it"
                        : "a door on the way does not open";
                    mind.mFollower.stop();
                    return Walk::Failed;
            }
        }

        /// One frame of an actor whose AI a Lua script switched off (`self:enableAI(false)`): the controls the script
        /// sets
        /// (`self.controls`) turn it and move it on its character controller, as the player's controls move the player
        /// (forward and side from -1 to 1, run, a turn in radians for this frame). The speed is the one it walks or
        /// runs at by the movement rules.
        void driveByControls(const Frame& frame, FalloutActors::Mind& mind, OFBase::LuaManager::ActorControls& controls)
        {
            if (controls.mYawChange != 0.f)
            {
                const ESM::Position& position = mind.mPtr.getRefData().getPosition();
                frame.mWorld.rotateObject(mind.mPtr,
                    osg::Vec3f(position.rot[0], position.rot[1], position.rot[2] + controls.mYawChange),
                    OFBase::RotationFlag_none);
                controls.mYawChange = 0.f;
            }
            const OFRender::FalloutActorAnimation* animation = walker(frame.mWorld, mind.mPtr);
            if (!onController(mind.mPtr) || animation == nullptr
                || (controls.mMovement == 0.f && controls.mSideMovement == 0.f))
            {
                queueVelocity(frame.mWorld, mind.mPtr, osg::Vec3f());
                return;
            }
            const bool running = controls.mRun && animation->canRun();
            float speed = running ? runSpeed(*animation) : walkSpeed(*animation);
            if (frame.mScripts != nullptr)
            {
                if (const std::optional<double> ruled = frame.mScripts->characterMoveSpeed(mind.mPtr, running))
                    speed = static_cast<float>(*ruled);
                else
                    speed *= static_cast<float>(frame.mScripts->creatureSpeedShare(mind.mPtr));
            }
            queueVelocity(frame.mWorld, mind.mPtr,
                falloutControlVelocity(
                    mind.mPtr.getRefData().getPosition().rot[2], controls.mMovement, controls.mSideMovement, speed));
        }

        /// What the actor does for a package that is on
        struct Choice
        {
            const ESM4::AIPackage* mPackage = nullptr;
            FalloutGoal mGoal;
            FalloutActors::Mind::Following mFollowing;
            bool mHasFacing = false;
            float mFacing = 0.f;
        };

        /// Looks at the packages and starts to follow the first that is on, if it is not the one that is followed. A
        /// package that is done comes after the others that are on, and the actor goes on with another package when
        /// there is one; when there is none it stays with the one it follows if that is done, else it goes back to the
        /// first that is done (a character does the Travel package of the day again once the night is over).
        void review(const Frame& frame, FalloutActors::Mind& mind)
        {
            // SetPackDuration: a package that has run for its duration is done (FalloutNV.exe 0x8F4020), as one that has
            // got to its goal is. A package that is done already (a character that got to the furniture of a Find or Use
            // Item At package) still runs out, which lets the character leave the furniture; it is not told as done twice.
            if (mind.mPackage != nullptr && !mind.mExpired && !mind.mOrdered
                && FalloutScript::World::packageTimeIsUp(
                    mind.mDurationHundredths, gameHours(frame.mWorld.getTimeStamp()), mind.mStartedHours))
            {
                const bool wasDone = !mind.mDone.insert(mind.mPackage).second;
                mind.mDurationHundredths = 0;
                mind.mExpired = true;
                keepState(mind);
                if (!wasDone)
                    raise(frame, mind.mPtr, *mind.mPackage, OFScript::FalloutScripts::PackageEvent::Done);
            }
            Choice fresh; // the first that is on and not done
            Choice current; // the one that is followed, when it is done and still on
            Choice done; // the first of the others that are done and on
            Choice over; // the one of a script, when it is done
            // Why the package that is followed is not the one to follow, for the log
            std::string followedIs = "on";
            // What a review that a script asked for found of each package (EvaluatePackage), for the log
            std::string explained;
            const auto explain = [&](const ESM4::AIPackage& package, const char* what) {
                if (mind.mExplain)
                    explained += (explained.empty() ? "" : "; ") + package.mEditorId + " " + what;
            };
            const auto consider = [&](const ESM4::AIPackage* package, bool scripted) {
                if (package == nullptr)
                    return;
                const bool followed = package == mind.mPackage;
                if (fresh.mPackage != nullptr)
                {
                    if (followed)
                        followedIs = "behind " + fresh.mPackage->mEditorId;
                    explain(*package, "comes after");
                    return;
                }
                if (scripted)
                {
                    // What a script gave it is on whatever the time and the conditions are
                    if (ESM4::packageBehaviour(package->mData.type) == ESM4::PackageBehaviour::None)
                    {
                        if (followed)
                            followedIs = "of a kind that does nothing";
                        explain(*package, "does nothing");
                        return;
                    }
                }
                else
                {
                    ESM4::PackageSkip skip = ESM4::packageSkip(*package, frame.mClock);
                    // The time and the kind are right: it is on if its conditions hold
                    if (skip == ESM4::PackageSkip::Conditions && frame.mScripts != nullptr
                        && frame.mScripts->packageConditionsHold(*package, mind.mPtr))
                        skip = ESM4::PackageSkip::None;
                    if (skip != ESM4::PackageSkip::None)
                    {
                        const char* why = skip == ESM4::PackageSkip::Schedule ? "not for this time"
                            : skip == ESM4::PackageSkip::Conditions           ? "not on, its conditions do not hold"
                                                                              : "of a kind that does nothing";
                        if (followed)
                            followedIs = why;
                        explain(*package, why);
                        return;
                    }
                }
                Choice choice;
                choice.mPackage = package;
                if (!makeGoal(
                        frame, mind, *package, choice.mGoal, choice.mHasFacing, choice.mFacing, choice.mFollowing))
                {
                    if (followed)
                        followedIs = "without a place or a target to go to";
                    explain(*package, "has no place or target to go to");
                    return;
                }
                explain(*package, mind.mDone.count(package) == 0 ? "on" : "on, done");
                // One of a script that is done gives way to the actor's own, done before or not (NV 0x8DA670: no choice
                // while its step is not DONE, then the normal one); an actor in its furniture is still at it
                if (scripted && mind.mDone.count(package) != 0
                    && (package != mind.mPackage || mind.mExpired || frame.mScripts == nullptr
                        || !frame.mScripts->usesFurniture(mind.mPtr)))
                {
                    over = std::move(choice);
                    return;
                }
                if (mind.mDone.count(package) == 0)
                    fresh = std::move(choice);
                else if (package == mind.mPackage)
                    current = std::move(choice);
                else if (done.mPackage == nullptr)
                    done = std::move(choice);
            };
            consider(mind.mScripted, true);
            for (const ESM4::AIPackage* package : mind.mPackages)
                consider(package, false);
            // An actor sitting in the furniture that its package led it to stays there while that package is on and
            // no package that comes before it is: the games take it from the chair when a package asks, not because
            // another one has become possible
            const bool seated = current.mPackage != nullptr && !mind.mExpired && frame.mScripts != nullptr
                && frame.mScripts->usesFurniture(mind.mPtr);
            const Choice& chosen = seated     ? current
                : fresh.mPackage != nullptr   ? fresh
                : current.mPackage != nullptr ? current
                : done.mPackage != nullptr    ? done
                                              : over;
            if (mind.mExplain)
            {
                mind.mExplain = false;
                Log(Debug::Info) << "EvaluatePackage of " << mind.mPtr.getCellRef().getRefId() << ": " << explained
                                 << (seated ? " (it stays in its furniture)" : "") << " -> "
                                 << (chosen.mPackage != nullptr ? chosen.mPackage->mEditorId : std::string("none"));
            }

            const bool restart = std::exchange(mind.mRestart, false);
            if (chosen.mPackage == mind.mPackage && !restart)
            {
                // The package that a saved game kept goes on from where the character is, without a new beginning
                if (mind.mNeedsGoal && chosen.mPackage != nullptr)
                {
                    mind.mGoal = chosen.mGoal;
                    mind.mFollowing = chosen.mFollowing;
                    mind.mHasFacing = chosen.mHasFacing;
                    mind.mFacing = chosen.mFacing;
                }
                mind.mNeedsGoal = false;
                // A place that is a reference (kinds 0, 4, 5, 6) or a cell's newest one (kind 1) goes with it when
                // something moves it (0x675DE0 reads it at every update), and a package that looks for furniture
                // follows its choice
                const int kind = chosen.mPackage != nullptr ? chosen.mPackage->mLocation.type : -1;
                if (chosen.mPackage != nullptr
                    && (kind == ESM4::Location_NearReference || kind == ESM4::Location_InCell
                        || kind == ESM4::Location_ObjectId || kind == ESM4::Location_ObjectType
                        || kind == ESM4::Location_NearLinkedReference
                        || chosen.mGoal.mBehaviour == ESM4::PackageBehaviour::Use))
                {
                    mind.mHasFacing = chosen.mHasFacing;
                    mind.mFacing = chosen.mFacing;
                    // It got to the space of the place, or left it: the TRAVEL to another space gives way to the goal
                    // of the package's own procedure there, or back
                    if (!(chosen.mGoal.mThrough == mind.mGoal.mThrough)
                        && chosen.mGoal.mBehaviour != mind.mGoal.mBehaviour)
                    {
                        mind.mGoal = chosen.mGoal;
                        mind.mFollowing = chosen.mFollowing;
                        mind.mAtGoal = false;
                        stopWalking(mind);
                    }
                    else if (!(chosen.mGoal.mTarget == mind.mGoal.mTarget)
                        || !(chosen.mGoal.mThrough == mind.mGoal.mThrough)
                        || (chosen.mGoal.mCenter - mind.mGoal.mCenter).length() > waypointDistance)
                    {
                        mind.mGoal.mTarget = chosen.mGoal.mTarget;
                        mind.mGoal.mThrough = chosen.mGoal.mThrough;
                        mind.mGoal.mThroughInterior = chosen.mGoal.mThroughInterior;
                        mind.mGoal.mThroughWorld = chosen.mGoal.mThroughWorld;
                        mind.mGoal.mCenter = chosen.mGoal.mCenter;
                        mind.mGoal.mRadius = chosen.mGoal.mRadius;
                        mind.mAtGoal = false;
                        stopWalking(mind);
                    }
                }
                // A package that is done and that nothing follows (the character stays where it did it) is over: the
                // games take it from the character, and its Change script is told, once. A character in a piece of
                // furniture is still at what the package led it to.
                if (chosen.mPackage != nullptr && !seated && !mind.mChangeTold
                    && mind.mDone.count(chosen.mPackage) != 0)
                {
                    mind.mChangeTold = true;
                    keepState(mind);
                    raise(frame, mind.mPtr, *chosen.mPackage, OFScript::FalloutScripts::PackageEvent::Change);
                }
                return;
            }

            // One slot: another package takes the place of the one of a script
            if (mind.mScripted != nullptr && chosen.mPackage != mind.mScripted)
            {
                if (frame.mScripts != nullptr)
                    frame.mScripts->scriptPackageOver(mind.mPtr);
                mind.mDone.erase(mind.mScripted);
                mind.mScripted = nullptr;
            }

            // A character that goes back and forth between the same two packages is told once, and again later
            if (mind.mPackage != nullptr && chosen.mPackage != nullptr)
            {
                const int times = ++mind.mSwitches[{ mind.mPackage, chosen.mPackage }];
                if (times == 2 || times == 20)
                    Log(Debug::Info) << "Package of " << mind.mPtr.getCellRef().getRefId() << ": goes from "
                                     << mind.mPackage->mEditorId << " to " << chosen.mPackage->mEditorId << " again ("
                                     << times << " times; " << mind.mPackage->mEditorId << " is " << followedIs
                                     << (mind.mDone.count(mind.mPackage) != 0 ? ", done" : ", not done") << "; "
                                     << chosen.mPackage->mEditorId
                                     << (mind.mDone.count(chosen.mPackage) != 0 ? " was done" : " is not done") << ")";
            }

            // The package it followed is changed, done or not, unless it was told so already, and the one it follows
            // begins
            if (mind.mPackage != nullptr && !mind.mChangeTold)
                raise(frame, mind.mPtr, *mind.mPackage, OFScript::FalloutScripts::PackageEvent::Change);
            // A character in a piece of furniture gets up when it is given another package (the games ask it to leave)
            if (frame.mScripts != nullptr)
                frame.mScripts->leaveFurniture(mind.mPtr);
            if (chosen.mPackage != nullptr)
            {
                mind.mDone.erase(chosen.mPackage);
                raise(frame, mind.mPtr, *chosen.mPackage, OFScript::FalloutScripts::PackageEvent::Start);
            }

            mind.mPackage = chosen.mPackage;
            mind.mPackageStart = mind.position();
            mind.mStep = 0;
            // (a duration that a script set belongs to the package that was followed)
            mind.mDurationHundredths = 0;
            mind.mExpired = false;
            mind.mStartedHours = gameHours(frame.mWorld.getTimeStamp());
            mind.mGoal = chosen.mPackage != nullptr ? chosen.mGoal : FalloutGoal();
            mind.mFollowing = chosen.mPackage != nullptr ? chosen.mFollowing : FalloutActors::Mind::Following();
            mind.mHasFacing = chosen.mPackage != nullptr && chosen.mHasFacing;
            mind.mFacing = chosen.mFacing;
            mind.mAtGoal = false;
            mind.mSpoke = false;
            mind.mChangeTold = false;
            mind.mWaitingFor = 0;
            mind.mWait = 0.f;
            mind.mNeedsGoal = false;
            stopWalking(mind);
            keepState(mind);
            // The packages that run scripts are the ones a quest waits for: they are told even if the log is not
            Log(chosen.mPackage != nullptr && hasEvents(*chosen.mPackage) ? Debug::Info : Debug::Verbose)
                << "Package of " << mind.mPtr.getCellRef().getRefId() << " at " << frame.mClock.mHour
                << " o'clock: " << (chosen.mPackage != nullptr ? chosen.mPackage->mEditorId : std::string("none"))
                << " ("
                << behaviourName(chosen.mPackage != nullptr ? ESM4::packageBehaviour(chosen.mPackage->mData.type)
                                                            : ESM4::PackageBehaviour::None)
                << ")";
        }

        /// The package is done (its step is DONE, 54): the scripts are told and the packages are looked at again at
        /// once, so the next one is followed
        void markDone(const Frame& frame, FalloutActors::Mind& mind, const ESM4::AIPackage& package)
        {
            mind.mDone.insert(&package);
            keepState(mind);
            raise(frame, mind.mPtr, package, OFScript::FalloutScripts::PackageEvent::Done);
            mind.mReview = 0.f;
        }

        /// NV 0x962620: the followers of the player, the actors whose package is a Follow (type 1) whose target is the
        /// player and who are not in a fight (their target is then their foe, actor vfunc 0x2C8). Each one is listed
        /// with the player when its target is found (0x67846D), so one that waits counts itself.
        int followersOfPlayer(const Frame& frame)
        {
            int count = 0;
            if (frame.mMinds != nullptr)
                for (const auto& [key, other] : *frame.mMinds)
                    if (other->mPackage != nullptr && other->mPackage->mData.type == ESM4::Package_Follow
                        && other->mFollowing.mPlayer && !other->mFighting)
                        ++count;
            return count;
        }

        /// The one a Follow package follows is no more: there is none ([process+0x40] stays null after vfunc 0x8C), or
        /// it is deleted (form flag 0x20, 0x440D80) or disabled (0x800, 0x440DA0)
        bool followedGone(const Frame& frame, const FalloutActors::Mind& mind)
        {
            if (mind.mFollowing.mPlayer)
                return false;
            const OFWorld::Ptr target = OFBase::Environment::get().getWorldModel()->getPtr(mind.mFollowing.mRef);
            if (!target.isEmpty())
                return target.getRefData().isDeletedByContentFile() || !target.getRefData().isEnabled();
            // one in a cell that is not loaded is still there while the scripts know where it is
            if (frame.mScripts == nullptr)
                return false;
            const FalloutScript::FormId id = frame.mScripts->formOfReference(mind.mFollowing.mRef);
            osg::Vec3f position;
            std::uint32_t interior = 0;
            std::uint32_t world = 0;
            return !frame.mScripts->spaceOfReference(id, position, interior, world)
                || frame.mScripts->referenceDisabled(id);
        }

        /// A character has got to the place of its Travel, Find, Use Item At or Escort package: the package is done,
        /// once. One that was done already (its cell was unloaded and loaded again, so it stands where it sat) takes
        /// the furniture again, and nobody is told.
        void finishTravel(const Frame& frame, FalloutActors::Mind& mind)
        {
            const ESM4::AIPackage* package = mind.mPackage;
            if (package == nullptr)
                return;
            const bool done = mind.mDone.count(package) != 0;
            // the TRAVEL to another space is the first step of a package whose own procedure comes after it
            if (!mind.mGoal.mThrough.isZeroOrUnset() && package->mData.type != ESM4::Package_Travel)
                return;
            const bool uses = mind.mGoal.mBehaviour == ESM4::PackageBehaviour::Use;
            // Eating and sleeping are done on furniture: they are never done as such, the character stays on it
            const bool beds = package->mData.type == ESM4::Package_Eat || package->mData.type == ESM4::Package_Sleep;
            if (package->mData.type != ESM4::Package_Travel && !uses && !beds
                && mind.mGoal.mBehaviour != ESM4::PackageBehaviour::Escort)
                return;
            // A character that has got to a piece of furniture uses it, and the script of the package is told after
            // that, as the games tell it when the character is in place
            if (uses && frame.mScripts != nullptr)
            {
                const OFWorld::Ptr place = OFBase::Environment::get().getWorldModel()->getPtr(mind.mGoal.mTarget);
                if (place.isEmpty()
                    || (!frame.mScripts->usesFurniture(mind.mPtr, place)
                        && !frame.mScripts->useFurniture(mind.mPtr, place, true)))
                {
                    // Someone else got there first: it looks for another piece, soon
                    mind.mAtGoal = false;
                    mind.mGoal.mTarget = ESM::RefNum();
                    mind.mWait = pathRetryTime;
                    mind.mReview = 0.f;
                    return;
                }
            }
            else if (package->mLocation.type == ESM4::Location_NearReference && frame.mScripts != nullptr)
            {
                const OFWorld::Ptr place = OFBase::Environment::get().getWorldModel()->getPtr(
                    ESM::RefNum(ESM::FormId::fromUint32(package->mLocation.location)));
                if (!place.isEmpty() && place.getType() == ESM4::Furniture::sRecordId
                    && !frame.mScripts->usesFurniture(mind.mPtr, place)
                    && !frame.mScripts->useFurniture(mind.mPtr, place, true))
                {
                    // Every place of it is taken: the package is not done, and the character tries again later
                    mind.mAtGoal = false;
                    mind.mWait = giveUpTime;
                    return;
                }
            }
            if (beds || done)
                return;
            markDone(frame, mind, *package);
        }

        /// NV 0x972D30, which the loads of the player's move and of a new game end with (0x4541D8, 0x454889; Fallout 3
        /// 0x790720): a High character that is alive and does not move, and whose package has a furniture in its cell,
        /// is put on it at once (0x88D2F0), however far it is. The furniture is the package's target, else the
        /// reference of its place (kinds 0 and 6). shortcut: a target that is a kind of object and not a reference is
        /// walked to, and the choice of any free bed or seat of the cell for Sleep and Eat is not done; when those
        /// packages are ported.
        void seatAtLoadEnd(const Frame& frame, FalloutActors::Mind& mind)
        {
            OFScript::FalloutScripts* scripts = frame.mScripts;
            if (scripts == nullptr || mind.mPtr.getType() != ESM4::Npc::sRecordId || scripts->isDead(mind.mPtr)
                || scripts->actorAiOff(mind.mPtr) || scripts->usesFurniture(mind.mPtr) || mind.mWalking
                || mind.mFighting || mind.mCommanded)
                return;
            // 0x881D30 chose its package as it got its High process
            if (mind.mPackage == nullptr || mind.mNeedsGoal)
                review(frame, mind);
            const ESM4::AIPackage* package = mind.mPackage;
            if (package == nullptr || mind.mExpired || package->mTarget.type == 1 || package->mTarget.type == 2
                || (mind.mGoal.mBehaviour != ESM4::PackageBehaviour::Use
                    && mind.mGoal.mBehaviour != ESM4::PackageBehaviour::Stay))
                return;
            const auto furnitureAt = [&](std::uint32_t form) {
                const OFWorld::Ptr ptr = form == 0
                    ? OFWorld::Ptr()
                    : OFBase::Environment::get().getWorldModel()->getPtr(ESM::RefNum(ESM::FormId::fromUint32(form)));
                return !ptr.isEmpty() && ptr.isInCell() && ptr.getType() == ESM4::Furniture::sRecordId
                        && ptr.getCell() == mind.mPtr.getCell() && ptr.getRefData().isEnabled()
                    ? ptr
                    : OFWorld::Ptr();
            };
            OFWorld::Ptr furniture;
            if (package->mTarget.type == 0)
                furniture = furnitureAt(package->mTarget.target);
            if (furniture.isEmpty() && package->mLocation.type == ESM4::Location_NearReference)
                furniture = furnitureAt(package->mLocation.location);
            if (furniture.isEmpty() && package->mLocation.type == ESM4::Location_NearLinkedReference)
                furniture = furnitureAt(scripts->linkedReferenceOf(scripts->formOfReference(mind.mPtr)));
            if (furniture.isEmpty() || !scripts->useFurniture(mind.mPtr, furniture, true, true))
                return;
            Log(Debug::Info) << mind.mPtr.getCellRef().getRefId() << " is put on its furniture as the load ends";
            if (mind.mGoal.mBehaviour == ESM4::PackageBehaviour::Use)
                mind.mGoal.mTarget = furniture.getCellRef().getRefNum();
            mind.mAtGoal = true;
            mind.mRestPlace = mind.position();
            finishTravel(frame, mind);
        }
    }

    namespace
    {
        /// NV 0x6777B0 for a Find package (type 0): row 0, TRAVEL alone, when it has no target (PTDT) and its PLDT
        /// radius is 0 (else row 1), or when its target names nothing (a reference or object that is not there, the
        /// code 0, a kind past 2: the row stays -1, and 0x6777B0's caller makes it 0); every other row has a step after
        /// TRAVEL
        bool findRowIsTravelOnly(const ESM4::AIPackage& package)
        {
            if (package.mData.type != ESM4::Package_Find)
                return false;
            const int kind = package.mTarget.type;
            if (kind == 0xff)
                return package.mLocation.radius == 0;
            const ESM::FormId form = ESM::FormId::fromUint32(package.mTarget.target);
            const OFWorld::ESMStore& store = *OFBase::Environment::get().getESMStore();
            if (kind == 0) // a reference
                return form.isZeroOrUnset()
                    || (store.get<ESM4::Reference>().search(form) == nullptr
                        && store.get<ESM4::ActorCharacter>().search(form) == nullptr
                        && store.get<ESM4::ActorCreature>().search(form) == nullptr);
            if (kind == 1) // an object
                return form.isZeroOrUnset() || store.find(ESM::RefId(form)) == 0;
            if (kind == 2)
                return package.mTarget.target == 0;
            return true;
        }

        /// NV 0x8E5E90 at 0x8E6B49 to 0x8E6F1C: the TRAVEL step of a package whose mover failed ([mover+0x70],
        /// 0x915EF0) stops the mover and goes on to the next step of its row (0x288 = 0x91ECF0 adds 1), unless the
        /// package has the PKDT flag 0x2, or 0x4 with the type Travel ([pkg+0x1C] 0x8B1FF0, 0x67EFD0; [pkg+0x20] 6):
        /// then it keeps the step and asks again. Travel's row 0 has only TRAVEL, so the next step is its end (DONE);
        /// every other row goes on with its next step where the actor stands. True when it goes on.
        bool travelFailed(const Frame& frame, FalloutActors::Mind& mind)
        {
            const ESM4::AIPackage* package = mind.mPackage;
            if (package == nullptr)
                return false;
            const bool travel = package->mData.type == ESM4::Package_Travel || findRowIsTravelOnly(*package);
            const bool keeps = (package->mData.flags & 0x2u) != 0 || ((package->mData.flags & 0x4u) != 0 && travel);
            Log(hasEvents(*package) ? Debug::Info : Debug::Verbose)
                << "Package " << package->mEditorId << " of " << mind.mPtr.getCellRef().getRefId()
                << ": no way to get there ("
                << (walker(frame.mWorld, mind.mPtr) == nullptr ? "it cannot walk" : "the navigator has no path")
                << (mind.mPathStatus.empty() ? "" : ": " + mind.mPathStatus) << "; from "
                << static_cast<int>(mind.position().x()) << "," << static_cast<int>(mind.position().y()) << ","
                << static_cast<int>(mind.position().z()) << " to " << static_cast<int>(mind.mGoal.mCenter.x()) << ","
                << static_cast<int>(mind.mGoal.mCenter.y()) << "," << static_cast<int>(mind.mGoal.mCenter.z()) << ")"
                << (keeps           ? ", it asks again"
                           : travel ? ", the package is done"
                                    : ", it goes on from here");
            if (keeps)
                return false;
            if (travel)
            {
                markDone(frame, mind, *package);
                return false;
            }
            return true;
        }

        /// NV 0x6768D0, the done test of a TRAVEL package, for a Stay goal near a reference (the dispatcher 0x90B029
        /// asks it on every update)
        bool travelDone(const Frame& frame, const FalloutActors::Mind& mind, const FalloutGoal& goal)
        {
            const osg::Vec3f feet = mind.position();
            // steps B, H and L: an actor that sits (4) or sleeps (9, the kinds 1 to 9) going with no radius of its own
            // to furniture is there asleep, or seated within 100 across (0x676D9B to 0x676DC0)
            const int kind = frame.mScripts != nullptr ? frame.mScripts->furnitureKindOf(mind.mPtr) : 0;
            const bool ownRadius = mind.mPackage != nullptr && mind.mPackage->mLocation.radius > 0;
            if (kind != 0 && !ownRadius && goal.mFurnitureTarget)
            {
                if (kind <= 9)
                    return true;
                const osg::Vec2f across(feet.x() - goal.mCenter.x(), feet.y() - goal.mCenter.y());
                return across.length() < 100.f;
            }
            // no controller: a slack of 32 (0x8B30B0)
            float radius = 0.f;
            bool lying = false;
            frame.mWorld.getBodyRadius(mind.mPtr, radius, lying);
            // 0x8853A0: the height of its bounds by its scale
            const float height = 2.f * frame.mWorld.getHalfExtents(mind.mPtr).z();
            return falloutTravelDone(
                feet, height, goal.mCenter, static_cast<float>(goal.mDoneRadius), goal.mPlain, radius, lying);
        }

        bool travelDone(const Frame& frame, const FalloutActors::Mind& mind)
        {
            return travelDone(frame, mind, mind.mGoal);
        }

        /// NV 0x881860, which 0x881D30 calls as an actor gets a High process: it is put on the navmesh, out of the
        /// walls, and out of the player's way. `random` is the game's generator (0x476C00, 0xAA5230).
        void placeActor(const Frame& frame, const OFWorld::Ptr& ptr, const std::function<std::uint32_t()>& random)
        {
            OFScript::FalloutScripts* scripts = frame.mScripts;
            const OFWorld::Ptr player = frame.mWorld.getPlayerPtr();
            if (scripts == nullptr || player.isEmpty() || !ptr.isInCell())
                return;
            // 0x881892 to 0x8818DF with the byte of 0x8820E4 to 0x882110: an actor whose base Health (actor value
            // 0x10 by slot +4, 0x8803A0) is above 0 is placed, a dead one too; one with none only when 0x8843A0 says
            // it can act and its creature flags let it (Fallout 3 0x7041E0 to 0x70421D, the same)
            if (!(scripts->baseHealthOf(ptr) > 0.0) && !scripts->placeableWithoutHealth(ptr))
                return;
            // 0x8818DF to 0x8819C8: not one whose Travel package (type 6) to an XMarkerHeading (0x11CA248) has got
            // there (package vfunc 0x13C = 0x6768D0), nor one whose package's place is its editor location (type 3)
            // with a radius of 0 (0x676280)
            if (const auto found = frame.mMinds->find(ptr.mRef); found != frame.mMinds->end())
            {
                const FalloutActors::Mind& mind = *found->second;
                if (const ESM4::AIPackage* package = mind.mPackage)
                {
                    if (package->mData.type == 6 && package->mLocation.type == 0)
                    {
                        const OFWorld::Ptr target = OFBase::Environment::get().getWorldModel()->getPtr(
                            ESM::FormId::fromUint32(package->mLocation.location));
                        if (!target.isEmpty() && target.getType() == ESM4::Static::sRecordId
                            && isFixedForm(target.get<ESM4::Static>()->mBase->mId, 0x34, frame))
                        {
                            FalloutGoal goal;
                            bool hasFacing = false;
                            float facing = 0.f;
                            FalloutActors::Mind::Following following;
                            if (makeGoal(frame, mind, *package, goal, hasFacing, facing, following)
                                && travelDone(frame, mind, goal))
                                return;
                        }
                    }
                    if (package->mLocation.type == 3 && package->mLocation.radius == 0)
                        return;
                }
            }

            osg::Vec3f position = ptr.getRefData().getPosition().asVec3();
            const float radius = avoidRadius(frame, ptr); // 0x8BE1B0
            FalloutNavMeshes& meshes = *frame.mNavMeshes;
            // 0x6D6F80 (0x881A33): a point that is on a triangle stays; otherwise the middle of the nearest triangle
            // (0x6DDC00, 0x558220); with none the point is left as it is
            const NavMeshPather::Spot spot = spotOf(frame, ptr, position);
            if (spot.mCell != 0)
            {
                const std::vector<NavMeshSearch::Candidate> candidates
                    = meshes.candidates(ESM::FormId::fromUint32(spot.mCell));
                const float water = meshes.waterAt(ESM::FormId::fromUint32(spot.mCell), spot.mPoint);
                std::optional<NavMeshSearch::Point> snapped;
                if (NavMeshSearch::locate(candidates, spot.mPoint, water))
                    snapped = spot.mPoint;
                else if (const auto nearest = NavMeshSearch::locateNearest(candidates, spot.mPoint, water))
                    snapped = meshes.find(nearest->first.mMesh)->centroid(nearest->first.mTriangle);
                if (snapped)
                {
                    position = toVec(*snapped);
                    // 0x6DCE10 and 0x6D4570 (0x881A4F to 0x881B05): the nearest wall less than the actor's radius
                    // away pushes it back to that radius, across the map from the wall's point. A point that the
                    // snap gave is on a triangle, so the branch of 0x6D4570 with no mesh is not reached (R89 4).
                    if (const auto at = NavMeshSearch::locate(candidates, *snapped, water))
                        if (const auto wall = NavMeshSearch::nearestWall(meshes.meshes(), at->first, *snapped, radius))
                        {
                            osg::Vec3f away = position - toVec(*wall);
                            away.z() = 0.f;
                            const float length = away.normalize(); // 0x457910
                            if (length <= 1e-6f) // 0x1017CF8
                                away = osg::Vec3f();
                            if (length < radius)
                                position = toVec(*wall) + away * radius;
                        }
                }
            }

            // 0x881B17 to 0x881B80: too near the player, within 1.5 times the sum of their radii (3D)
            const osg::Vec3f playerPosition = player.getRefData().getPosition().asVec3();
            const float sum = avoidRadius(frame, player) + avoidRadius(frame, ptr);
            if ((position - playerPosition).length2() < sum * sum * 1.5f * 1.5f) // 0x1016FF0
            {
                // 0x6E3F30 and 0x6E29F0: the request is the player's; 0x507610 and 0x6E5EE0: between 1.5 and 3 times
                // the sum away (0x1021928)
                const NavMeshSearch::Request request = requestOf(frame, player, 0.f);
                const float low = sum * 1.5f;
                const float high = sum * 3.f;
                // 0x476B90: low + (high - low) * u / 2^32 (0x101A6B8)
                const auto between = [&] { return static_cast<float>(low + (high - low) * (random() / 4294967296.0)); };
                bool found = false;
                // 0x6D34D0: from the player's triangle (0x6DDC00)
                const NavMeshPather::Spot from = spotOf(frame, player, playerPosition);
                if (from.mCell != 0)
                {
                    const ESM::FormId cell = ESM::FormId::fromUint32(from.mCell);
                    if (const auto start = NavMeshSearch::locateNearest(
                            meshes.candidates(cell), from.mPoint, meshes.waterAt(cell, from.mPoint)))
                    {
                        const NavMeshSearch::DoorRule doors
                            = [&](std::uint32_t door) { return scripts->doorRule(player, door); };
                        const float distance = between(); // 0x6A8BB4
                        // 0x6A9138 to 0x6A915F: room for the player's request radius there (0x6D9480)
                        const auto clear = [&](const NavMeshSearch::Place& place, const NavMeshSearch::Point& middle) {
                            return meshes.clearOfWalls(place.mMesh, middle, request.mRadius);
                        };
                        position = toVec(NavMeshSearch::freeSpot(meshes.meshes(), start->first, toPoint(playerPosition),
                            distance, request, doors, clear, random));
                        found = true;
                    }
                }
                if (!found)
                {
                    // 0x6D33E2 to 0x6D34C4: a point of the ring round the player: the angle u times 1.462918e-9
                    // (0x101E5A0), cos on x (0x4E4490) and sin on y (0x4E44D0); the height of the cell's ground there
                    // (0x5547C0), else the player's
                    const double angle = random() * 1.462918119976564e-09;
                    const float rr = between();
                    position = playerPosition
                        + osg::Vec3f(
                            static_cast<float>(std::cos(angle)) * rr, static_cast<float>(std::sin(angle)) * rr, 0.f);
                    const OFWorld::CellStore* cell = player.getCell();
                    if (cell->isExterior())
                        position.z() = frame.mWorld.getTerrainHeightAt(position, cell->getCell()->getWorldSpace());
                }
            }

            // 0x881C4F to 0x881C67: vfunc 0x2A8, the position only
            frame.mWorld.moveObject(ptr, position);
        }

        /// One frame of going to the place of the package; true when the character has got there
        bool goToPlace(const Frame& frame, FalloutActors::Mind& mind, float duration)
        {
            const bool travel = mind.mGoal.mTravel;
            const auto arrive = [&] {
                mind.mAtGoal = true;
                mind.mRestPlace = mind.position();
                stopWalking(mind);
                return true;
            };
            if (travel && travelDone(frame, mind))
                return arrive();
            // a TRAVEL package is done only by its done test: at the end of a path short of it the actor mover is
            // finished and the package asks for a new path from where it stands (NV 0x8ED9F2, 0x8EDB62)
            // a place in another space: its space for the path (0x6DD280)
            NavMeshPather::Spot elsewhere;
            elsewhere.mInterior = mind.mGoal.mThroughInterior;
            elsewhere.mWorld = mind.mGoal.mThroughWorld;
            const bool through = !mind.mGoal.mThrough.isZeroOrUnset();
            switch (walkTo(frame, mind, mind.mGoal.mCenter, duration, mind.mGoal.mRadius, false, !travel,
                through ? &elsewhere : nullptr))
            {
                case Walk::Arrived:
                    if (travel && !travelDone(frame, mind))
                    {
                        stopWalking(mind);
                        return false;
                    }
                    mind.mAtGoal = true;
                    mind.mRestPlace = mind.position();
                    stopWalking(mind);
                    return true;
                case Walk::Failed:
                    stopWalking(mind);
                    if (travelFailed(frame, mind))
                        return arrive();
                    return false;
                case Walk::Waiting:
                    mind.mPathWaiting += duration;
                    if (mind.mPathWaiting >= pathWaitingReport && !mind.mPathWaitingReported && mind.mPackage != nullptr
                        && hasEvents(*mind.mPackage))
                    {
                        mind.mPathWaitingReported = true;
                        Log(Debug::Info) << "Package " << mind.mPackage->mEditorId << " of "
                                         << mind.mPtr.getCellRef().getRefId() << ": no path for " << pathWaitingReport
                                         << " s (the navigator has no mesh here yet)";
                    }
                    return false;
                default:
                    mind.mPathWaiting = 0.f;
                    return false;
            }
        }

        constexpr int waitNothing = 0;
        constexpr int waitForTarget = 1; // the one it talks to is not around
        constexpr int waitForPlayer = 2; // the player is busy with a menu, a box or a conversation

        /// Tells why a Dialogue package stands still, once for each reason, as the packages that run scripts are the
        /// ones a quest waits for
        void waitFor(FalloutActors::Mind& mind, int reason, const std::string& detail = std::string())
        {
            if (mind.mWaitingFor == reason || mind.mPackage == nullptr)
                return;
            mind.mWaitingFor = reason;
            if (reason == waitNothing)
                return;
            Log(hasEvents(*mind.mPackage) ? Debug::Info : Debug::Verbose)
                << "Package " << mind.mPackage->mEditorId << " of " << mind.mPtr.getCellRef().getRefId() << ": waits, "
                << (reason == waitForTarget ? "the one it talks to is not around"
                                            : "the player is busy (" + detail + ")");
        }

        /// One frame of a Dialogue package. The character goes to the place of the package when it names one, then to
        /// its target, as near as the package says, and talks: a Say To package says a response of its topic, a
        /// Conversation package begins the conversation. The package is done when it has said what it came to say.
        void talk(const Frame& frame, FalloutActors::Mind& mind, float duration)
        {
            const ESM4::AIPackage* package = mind.mPackage;
            if (package == nullptr || mind.mDone.count(package) != 0 || mind.mWait > 0.f)
                return;

            if (!mind.mAtGoal)
            {
                // Its row begins with TRAVEL to its place of any kind (0xa: TRAVEL, DIALOGUE_ACTIVATE, WAIT, DIALOGUE);
                // when that fails it talks from where it stands (travelFailed)
                if (!goToPlace(frame, mind, duration))
                    return;
            }

            if (mind.mSpoke)
            {
                // It is done with the last line that it says
                if (frame.mScripts != nullptr && frame.mScripts->isSaying(mind.mPtr))
                    return;
                mind.mSpoke = false;
                mind.mDone.insert(package);
                keepState(mind);
                raise(frame, mind.mPtr, *package, OFScript::FalloutScripts::PackageEvent::Done);
                mind.mReview = 0.f;
                return;
            }

            osg::Vec3f target;
            if (!followPosition(frame, mind.mPtr, mind.mFollowing, target))
            {
                // The one it talks to is not around: it waits where it is
                stopWalking(mind);
                waitFor(mind, waitForTarget);
                return;
            }
            const float distance = mind.mFollowing.mDistance;
            const float away = distanceByFloor(mind.position(), target);
            // The games walk a Say To package up to the player; any other talk starts where the character is once it
            // has been to its place
            const bool approach
                = package->mDialogue.mType == ESM4::AIPackage::DialogueData::SayTo && mind.mFollowing.mPlayer;
            if (approach && falloutFollowMoves(away, distance, mind.mWalking))
            {
                // The one it talks to has gone on: the path is made again
                if (!mind.mWalking || distanceAcross(target, mind.mDestination) > repathDistance)
                {
                    mind.mDestination = target;
                    mind.mFollower.stop();
                }
                switch (walkTo(frame, mind, mind.mDestination, duration, distance, falloutFollowRuns(away, distance)))
                {
                    case Walk::Arrived:
                    case Walk::Failed:
                        stopWalking(mind);
                        break;
                    default:
                        break;
                }
                return;
            }

            if (mind.mWalking)
                stopWalking(mind);
            faceToward(
                frame, mind, std::atan2(target.x() - mind.position().x(), target.y() - mind.position().y()), duration);

            OFWorld::Ptr listener;
            if (!mind.mFollowing.mPlayer)
                listener = OFBase::Environment::get().getWorldModel()->getPtr(mind.mFollowing.mRef);
            std::string busy;
            if (frame.mScripts != nullptr && !frame.mScripts->speakPackage(mind.mPtr, *package, listener, &busy))
            {
                // The player is busy: it tries again in a moment
                mind.mWait = pathRetryTime;
                waitFor(mind, waitForPlayer, busy);
                return;
            }
            mind.mWaitingFor = waitNothing;
            mind.mSpoke = true;
            keepState(mind);
            Log(Debug::Info) << "Package " << package->mEditorId << " of " << mind.mPtr.getCellRef().getRefId()
                             << ": it talks to " << (mind.mFollowing.mPlayer ? "the player" : "a character");
        }

        /// NV 0x8DA420, the player's process vfunc 0x3FC with the speaker: whether the player can be talked to now
        bool playerReadyToTalk(const Frame& frame, const FalloutActors::Mind& speaker)
        {
            OFScript::FalloutScripts& scripts = *frame.mScripts;
            const OFWorld::Ptr player = frame.mWorld.getPlayerPtr();
            // 0x8DA42E: not in V.A.T.S. (0x525430(0x11F2250))
            if (scripts.vatsOpen())
                return false;
            // 0x8DA44B: the speaker sees the player (0x88C600: byte +0x1C of its detection record of the player, the
            // result of the line-of-sight test 0x88B880 at its last detection update, which runs every frame)
            if (!scripts.hasLineOfSight(speaker.mPtr, player))
                return false;
            // 0x8DA47F: the player follows no package of type 6 (the player follows none here)
            // 0x8DA49B to 0x8DA4B6: life state 0 or 4
            if (scripts.isDead(player) || scripts.isUnconscious(player) || scripts.isRestrained(player))
                return false;
            // 0x8DA4BF to 0x8DA547: less than 0.875 of its height under the water (0x885560)
            if (frame.mWorld.isUnderwater(player, 0.875f))
                return false;
            // 0x8DA56C to 0x8DA5AC: the action word -1 or 7 (table 0x8DA5EC)
            const FalloutScript::FormId reference = scripts.formOfReference(player);
            if (const std::optional<FalloutScript::ActorActivity> activity = scripts.actorStatus().activity(reference))
                if (activity->mAnimAction != FalloutScript::AnimAction::none
                    && activity->mAnimAction != FalloutScript::AnimAction::block)
                    return false;
            // 0x8DA5B2 to 0x8DA5CE: the furniture state [process+0x13D] 0, 4 or 9 (none, seated, asleep). The player
            // here is never between those states, as no getting in or out of furniture is played
            return true;
        }

        /// One frame of StartConversation's package (flow 0xA, NV 0x11A3E38). False when the actor has none, so that
        /// its own packages go on.
        bool converse(const Frame& frame, FalloutActors::Mind& mind, float duration)
        {
            FalloutActors::Mind::Conversation& c = mind.mConversation;
            if (!c.mOn || frame.mScripts == nullptr)
                return false;
            OFScript::FalloutScripts& scripts = *frame.mScripts;
            const auto end = [&] {
                c = FalloutActors::Mind::Conversation();
                stopWalking(mind);
                mind.mReview = 0.f;
            };
            const OFWorld::Ptr other = c.mPlayer ? frame.mWorld.getPlayerPtr()
                                                 : OFBase::Environment::get().getWorldModel()->getPtr(c.mOther);

            if (!c.mSpeaker)
            {
                // The target: step 1 goes on to step 2 at once (0x8E92C7, [P+0xBF] 0). Step 2 (0x8F0C63 to 0x8F0DEC)
                // ends it when the speaker is gone or has no process (0x8F0DDD), or the speaker's request ended
                // (0x8B3B90, 0x8F0D75).
                if (mind.mWalking)
                    stopWalking(mind);
                const FalloutActors::Mind* speaker = nullptr;
                if (!other.isEmpty() && frame.mMinds != nullptr)
                    if (const auto found = frame.mMinds->find(other.mRef); found != frame.mMinds->end())
                        speaker = found->second.get();
                if (speaker == nullptr || !speaker->mConversation.mOn || speaker->mConversation.mEnded)
                {
                    end();
                    return true;
                }
                // The turn step's first branch (0x8EC72F to 0x8EC868): while the package's flag 0x100000 is clear
                // (head tracking on) a standing target faces the speaker every frame (0x8BB520)
                if (speaker->mConversation.mStep >= 3 && c.mHeadTrack && scripts.furnitureKindOf(mind.mPtr) == 0)
                {
                    const osg::Vec3f at = other.getRefData().getPosition().asVec3();
                    faceToward(
                        frame, mind, std::atan2(at.x() - mind.position().x(), at.y() - mind.position().y()), duration);
                }
                return true;
            }

            if (c.mStep >= 3 && c.mPlayer)
            {
                // The turn step has no lines for the player, so it ends the package (0x9EE16A, 0x8ECB8C)
                end();
                return true;
            }
            if (c.mStep >= 3)
            {
                // The turn step (0x8EC460): the lines play, and the speaker ends itself once the chain is through and
                // its own voice stopped (0x8ECB70 to 0x8ECB8C)
                if (mind.mWalking)
                    stopWalking(mind);
                // Its second branch (0x8EC86D to 0x8EC9A1): a standing speaker that is not turning (0x8A3B30) faces
                // the target again only when the target looks more than iActorTurnDegree away from it (0x11CD480)
                if (!other.isEmpty() && scripts.furnitureKindOf(mind.mPtr) == 0)
                {
                    const osg::Vec3f at = other.getRefData().getPosition().asVec3();
                    const float toward = std::atan2(at.x() - mind.position().x(), at.y() - mind.position().y());
                    const double away = Misc::normalizeAngle(
                        static_cast<double>(other.getRefData().getPosition().rot[2]) + osg::PI - toward);
                    const double degree = osg::PI / 180.0;
                    if (std::abs(away) > scripts.gameSettingValue("iActorTurnDegree") * degree)
                        faceToward(frame, mind, toward, duration);
                }
                if (!c.mTalked)
                {
                    c.mTalked = true;
                    if (!other.isEmpty())
                        scripts.converseWith(mind.mPtr, other, c.mTopic);
                }
                else if (!scripts.isSaying(mind.mPtr))
                    end();
                return true;
            }

            // 0x8E9697 to 0x8E96BC: only standing (0) or seated (4); asleep (9) waits. (The engine has no furniture
            // state between those: a character is in its furniture or not.)
            const int kind = scripts.furnitureKindOf(mind.mPtr);
            if (kind >= 1 && kind <= 9)
                return true;
            // 0x8E9732 to 0x8E9762: no target, the package goes on to its end; 0x8E97EA to 0x8E985A: a dead target
            // ends it (vfunc 0x22C(1): dying or dead)
            if (other.isEmpty() || !other.isInCell() || (!c.mPlayer && scripts.isDead(other)))
            {
                end();
                return true;
            }

            const osg::Vec3f at = other.getRefData().getPosition().asVec3();
            // 0x8E9D7A to 0x8E9DBF: there when 0x676E40 says so (the same space, 0x676F10; within R by 0x8B2F90 with
            // the slack of its body, 0x8B3062 to 0x8B30CA), or when its request ended (0x8B3B90)
            bool arrived = c.mEnded;
            if (!arrived && sharesSpace(mind.mPtr, other))
            {
                float radius = 0.f;
                bool lying = false;
                frame.mWorld.getBodyRadius(mind.mPtr, radius, lying);
                const float height = 2.f * frame.mWorld.getHalfExtents(mind.mPtr).z();
                arrived = falloutTravelDone(mind.position(), height, at, c.mRadius, false, radius, lying);
            }

            // 0x8E9515 to 0x8E9567: one that is seated does not get up for it. When it is not within R of the target,
            // or the player is not ready, the package goes on to the turn step at once.
            const bool seated = kind != 0;
            if (seated && mind.mHigh && !arrived)
            {
                Log(Debug::Info) << "StartConversation of " << mind.mPtr.getCellRef().getRefId()
                                 << ": seated and not within " << c.mRadius << " of the target";
                c.mStep = 3;
                return true;
            }
            if (!arrived)
            {
                // A Middle High process walks up when its mover is idle (vfunc 0x824, 0x91622A) and never talks
                // (0x915F10 skips the activation of an actor, 0x91668B)
                const bool idle = !mind.mWalking;
                // 0x8E9EB9 to 0x8E9F42: a new path when the mover is idle, or when the target moved more than
                // min(0.75 R, fAIMoveDistanceToRecalcFollowPath) since the last one was asked for
                bool request = idle;
                if (!idle && mind.mHigh && c.mRequested)
                {
                    const float limit = std::min(c.mRadius * 0.75f,
                        static_cast<float>(scripts.gameSettingValue("fAIMoveDistanceToRecalcFollowPath")));
                    request = (at - c.mRequestedAt).length() > limit;
                }
                if (request)
                {
                    // 0x8EA28F to 0x8EA2DB: to the target's own place, with R as the goal radius
                    mind.mDestination = at;
                    mind.mFollower.stop();
                    c.mRequested = true;
                    c.mRequestedAt = at;
                }
                // 0x8EA33E to 0x8EA3B9: it runs when the package it had runs always (0x2000, 0x67A480); SetForceRun
                // and SetForceSneak are walkTo's
                const bool run = mind.mHigh && (c.mFlags & 0x2000u) != 0;
                switch (walkTo(frame, mind, mind.mDestination, duration, c.mRadius, run, false))
                {
                    case Walk::Arrived:
                    case Walk::Failed:
                        // 0x9DE490(1): the request ended; the next frame counts it as there (0x8E9D9E)
                        stopWalking(mind);
                        if (mind.mHigh)
                            c.mEnded = true;
                        break;
                    default:
                        break;
                }
                return true;
            }
            if (!mind.mHigh)
                return true;

            // 0x8EA450 to 0x8EA574: one that stands turns to the target (0x8BB520), unless its request ended
            if (mind.mWalking)
                stopWalking(mind);
            if (kind == 0 && !c.mEnded)
                faceToward(
                    frame, mind, std::atan2(at.x() - mind.position().x(), at.y() - mind.position().y()), duration);

            if (c.mPlayer)
            {
                // 0x8EA5A1 to 0x8EA5F4: the player must be ready (0x8DA420), unless the request ended
                if (!c.mEnded && !playerReadyToTalk(frame, mind))
                {
                    if (seated)
                    {
                        Log(Debug::Info) << "StartConversation of " << mind.mPtr.getCellRef().getRefId()
                                         << ": seated and the player is not ready (seen "
                                         << scripts.hasLineOfSight(mind.mPtr, other) << ")";
                        c.mStep = 3;
                    }
                    return true;
                }
                // 0x573170(player, speaker) at 0x8EAD89 -> 0x607990 -> 0x709470: the conversation opens with the
                // speaker; step 2 then ends the package (0x8F0C97 -> 0x881680)
                scripts.talkTo(mind.mPtr, c.mTopic);
                end();
                return true;
            }
            // 0x573170(target, speaker) -> 0x607990: the target turns to the speaker; the speaker goes on to the turn
            // step (0x8E946A after 0x607990's own step)
            c.mStep = 3;
            return true;
        }

        /// Whether nothing of the world is between the eyes of one character and those of the other
        bool canSee(OFBase::World& world, const osg::Vec3f& from, const osg::Vec3f& to)
        {
            const osg::Vec3f eyes(from.x(), from.y(), from.z() + eyeHeight);
            const osg::Vec3f goal(to.x(), to.y(), to.z() + eyeHeight);
            const float apart = (goal - eyes).length();
            return apart < 1.f || world.getDistToNearestRayHit(eyes, goal - eyes, apart) >= apart - 1.f;
        }

        /// The animations and the model of the weapon the character holds are the ones it is drawn with
        void showWeapon(const Frame& frame, FalloutActors::Mind& mind, OFScript::FalloutScripts& scripts)
        {
            const OFScript::FalloutScripts::HeldWeapon held = scripts.heldWeapon(mind.mPtr);
            if (mind.mDrawn == held.mWeapon && mind.mDrawn != 0)
                return;
            auto* animation = dynamic_cast<OFRender::FalloutActorAnimation*>(frame.mWorld.getAnimation(mind.mPtr));
            if (animation == nullptr)
                return;
            // Bare hands are held ready once, the form 0 being no weapon: the fight is the mark. A weapon that was
            // drawn (a gun that is used up) is put away by the hands that take its place.
            if (held.mWeapon == 0 && mind.mDrawn == 0 && animation->isWeaponDrawn())
                return;
            mind.mDrawn = held.mWeapon;
            animation->drawWeapon(held.mModel, held.mAnimationType, held.mWeapon);
        }

        /// A character that fights goes for its target, attacks it from where its weapon reaches, or runs away from it.
        /// A character at peace that goes for the player on sight starts a fight. True when the fight takes the
        /// character's frame, so that the packages wait.
        bool fight(const Frame& frame, FalloutActors::Mind& mind, float duration)
        {
            OFScript::FalloutScripts& scripts = *frame.mScripts;
            const OFWorld::Ptr player = frame.mWorld.getPlayerPtr();
            if (mind.mPtr == player)
                return false;
            // What the character makes of the player is kept for the sneak meter
            if ((mind.mWatch -= duration) <= 0.f)
            {
                mind.mWatch = static_cast<float>(scripts.detectionInterval());
                scripts.watchPlayer(mind.mPtr);
            }
            // The packages go on where they were left once the fight is over: the character goes back to its place
            const auto over = [&mind, &frame] {
                if (mind.mDrawn != 0 || mind.mFighting)
                    if (auto* animation
                        = dynamic_cast<OFRender::FalloutActorAnimation*>(frame.mWorld.getAnimation(mind.mPtr)))
                        animation->holsterWeapon();
                mind.mDrawn = 0;
                mind.mShowAfter = 0.f;
                mind.mFighting = false;
                stopWalking(mind);
                mind.mAtGoal = false;
                mind.mWait = 0.f;
                mind.mReview = 0.f;
            };

            // A script told it to shoot (UseWeapon): that takes the place of a fight and of the packages
            OFScript::FalloutScripts::ScriptedAttack order = scripts.scriptedAttack(mind.mPtr);
            // A target that is in another interior, or in a cell that is not around, is where the shooter can not go
            // to and its shots can not land: the order is over, as a fight is
            if (order.mActive && !sharesSpace(mind.mPtr, order.mTarget))
            {
                scripts.endScriptedAttack(mind.mPtr, "its target is in another space");
                order = OFScript::FalloutScripts::ScriptedAttack();
            }
            if (order.mActive)
            {
                // A second order replaces the first one, and gets the walk to its place from the start
                if (!mind.mOrdered || mind.mOrderSerial != order.mSerial)
                {
                    mind.mOrdered = true;
                    mind.mOrderSerial = order.mSerial;
                    mind.mPlaceAbandoned = false;
                    mind.mFighting = true;
                    stopWalking(mind);
                    mind.mAtGoal = false;
                    showWeapon(frame, mind, scripts);
                }
                // It shoots from the place it was told to, which it goes to first
                if (!mind.mPlaceAbandoned && !order.mPlace.isEmpty()
                    && !isNear(mind.position(), order.mPlace.getRefData().getPosition().asVec3(), scriptedPlaceReach))
                {
                    const osg::Vec3f place = order.mPlace.getRefData().getPosition().asVec3();
                    if (!mind.mWalking || distanceAcross(place, mind.mDestination) > fightRepathDistance)
                    {
                        mind.mFollower.stop();
                        mind.mDestination = place;
                        mind.mFleeing = false;
                    }
                    switch (walkTo(frame, mind, mind.mDestination, duration, scriptedPlaceReach, true))
                    {
                        case Walk::Moving:
                        case Walk::Waiting:
                            return true;
                        default:
                            // It is there, or it cannot get there: it shoots from where it stands, and does not try
                            // the walk again for this order (a failed walk waits a second before the next try)
                            stopWalking(mind);
                            mind.mPlaceAbandoned = true;
                            break;
                    }
                }
                // Far from the player it does nothing, and keeps the order (fAIUseWeaponDistance: 5000 in the
                // executable, 15000 in both master files; FalloutNV.exe 0x8f7776)
                if (distanceAcross(mind.position(), frame.mPlayer) > scripts.gameSettingValue("fAIUseWeaponDistance"))
                    return true;
                // It turns toward the place the order names when there is one, and the shot is still at the target
                const osg::Vec3f victim = order.mTarget.getRefData().getPosition().asVec3();
                const osg::Vec3f aim = order.mAim.isEmpty() ? victim : order.mAim.getRefData().getPosition().asVec3();
                faceToward(
                    frame, mind, std::atan2(aim.x() - mind.position().x(), aim.y() - mind.position().y()), duration);
                // With HoldFire it does not shoot while another character stands in the way, nearer than the target
                // and within 30 degrees of the line to it (FalloutNV.exe 0x8f8966; what the list of the executable
                // holds is not known, the characters of the cell stand for it). The line and the distance are those
                // of the victim, because the shot lands on the victim whatever place the character turns toward
                if (order.mOrder.mHoldFire && mind.mPtr.getCell() != nullptr)
                {
                    // Characters that have no mind stand in the way as well: they are all the characters of the cell
                    std::vector<FalloutScript::FightAI::FloorPoint> others;
                    mind.mPtr.getCell()->forEach([&](const OFWorld::Ptr& other) {
                        if ((other.getType() == ESM4::Npc::sRecordId || other.getType() == ESM4::Creature::sRecordId)
                            && other != mind.mPtr && other != order.mTarget && other.getRefData().isEnabled()
                            && !scripts.isDead(other))
                        {
                            const osg::Vec3f at = other.getRefData().getPosition().asVec3();
                            others.push_back({ at.x(), at.y() });
                        }
                        return true;
                    });
                    if (FalloutScript::FightAI::lineOfFireBlocked(
                            { mind.position().x(), mind.position().y() }, { victim.x(), victim.y() }, others))
                    {
                        if ((mind.mHeld += duration) >= holdFireReportAfter)
                        {
                            mind.mHeld = 0.f;
                            Log(Debug::Info) << mind.mPtr.getCellRef().getRefId()
                                             << " holds fire: another character is in the way of its shot";
                        }
                        return true;
                    }
                }
                if (scripts.scriptedShot(mind.mPtr, order.mTarget).mFired)
                {
                    mind.mHeld = 0.f;
                    if (auto* animation
                        = dynamic_cast<OFRender::FalloutActorAnimation*>(frame.mWorld.getAnimation(mind.mPtr)))
                        animation->attack();
                }
                return true;
            }
            if (mind.mOrdered)
            {
                // The attacks are made, or the target is gone: the character goes back to what it was doing
                mind.mOrdered = false;
                over();
            }

            OFScript::FalloutScripts::FightStance stance = scripts.fightStance(mind.mPtr);
            if (stance.mTarget.isEmpty())
            {
                if (mind.mFighting)
                    over();
                // A character that is at peace looks for the player now and then
                mind.mSight -= duration;
                if (mind.mSight > 0.f)
                    return false;
                mind.mSight = static_cast<float>(scripts.detectionInterval());
                float radius = 0.f;
                if (!sharesSpace(mind.mPtr, player) || !scripts.attacksPlayerOnSight(mind.mPtr, radius))
                    return false;
                if (radius > 0.f)
                {
                    // A character with a radius in its AI data goes for the player once it is within it and in sight
                    if (distanceByFloor(mind.position(), frame.mPlayer) > radius
                        || !canSee(frame.mWorld, mind.position(), frame.mPlayer))
                        return false;
                }
                else if (scripts.sightOfPlayer(mind.mPtr) != FalloutScript::Detection::Sighting::Seen)
                    return false;
                Log(Debug::Info) << mind.mPtr.getCellRef().getRefId() << " sees the player and goes for it";
                scripts.fightPlayer(mind.mPtr);
                stance = scripts.fightStance(mind.mPtr);
                if (stance.mTarget.isEmpty())
                    return false;
            }
            if (!sharesSpace(mind.mPtr, stance.mTarget))
            {
                // The target is somewhere it can not go to
                Log(Debug::Info) << mind.mPtr.getCellRef().getRefId()
                                 << " ends its fight: its target is in another space";
                scripts.endFight(mind.mPtr);
                over();
                return false;
            }
            if (!mind.mFighting)
            {
                mind.mFighting = true;
                // A new fight starts with no sight of the target in the past (FalloutNV.exe: the target info starts
                // with the time at 0, 0x9976A4, and 0x997F33 puts it long ago while there is no target)
                mind.mOutOfSight = std::numeric_limits<float>::infinity();
                stopWalking(mind);
                scripts.prepareFight(mind.mPtr, true);
                showWeapon(frame, mind, scripts);
            }

            const osg::Vec3f target = stance.mTarget.getRefData().getPosition().asVec3();
            const bool visible = canSee(frame.mWorld, mind.position(), target);
            mind.mOutOfSight = visible ? 0.f : mind.mOutOfSight + duration;
            // A gunman holds and fires for a while after it loses sight of its target (FightAI::keepsFiring,
            // fCombatLOSBufferTime). The engine's fighters detect their target by sight, so the time since it was
            // detected is the time since it was seen.
            const bool inSight = stance.mMelee ? visible
                                               : FalloutScript::FightAI::keepsFiring(visible, mind.mOutOfSight,
                                                   mind.mOutOfSight, stance.mLosBuffer, stance.mDetectionBuffer);
            // A target it sees is as far as the line between them, whatever the floor: a gunman on a ledge shoots
            // down at it. FalloutNV.exe: the ranged attack (CombatActionAttackRanged, made at 0x97AEB0) needs the
            // target detected and in the same space (worldspace or interior, 0x997CF0) and nothing about height; its
            // procedure (0x9D0A30) measures the straight line to the target (0x9D1175) and limits only left and right
            // (withinFiringArc). One it does not see is gone after, so it is as far as the way to it on its own floor.
            // A melee fighter measures as its walk does (the radius of its path goal, below), or it would stop short of
            // a target above it, out of reach and never striking.
            const float away = visible && !stance.mMelee ? (target - mind.position()).length()
                                                         : distanceByFloor(mind.position(), target);
            // A melee fighter walks to within its distance of the target, middle to middle (stance.mEngage, the radius
            // of the path goal of FalloutNV.exe's melee procedure, 0x9CE7D1)
            const float arrival = !visible ? 0.f
                : stance.mMelee            ? static_cast<float>(stance.mEngage)
                                           : static_cast<float>(stance.mEngage) * engageShare;
            const float heading = std::atan2(target.x() - mind.position().x(), target.y() - mind.position().y());
            const FalloutScript::FightAI::Move move
                = FalloutScript::FightAI::decide(away, stance.mEngage, inSight, stance.mFlee);
            std::optional<Walk> walked;
            bool shotMade = false;
            switch (move)
            {
                case FalloutScript::FightAI::Move::Approach:
                {
                    if (!mind.mWalking || mind.mFleeing
                        || distanceAcross(target, mind.mDestination) > fightRepathDistance)
                    {
                        mind.mFollower.stop();
                        mind.mDestination = target;
                        mind.mFleeing = false;
                    }
                    // A character that cannot get to its target, or see it from where the path ends, stands there
                    // with its weapon drawn (the pistol raider of Fallout 3 in rounds 10L and 10O): the line at the end
                    // of the fight says so
                    walked = walkTo(frame, mind, mind.mDestination, duration, arrival, true);
                    if (walked == Walk::Arrived || walked == Walk::Failed)
                        stopWalking(mind);
                    break;
                }
                case FalloutScript::FightAI::Move::Retreat:
                {
                    // A character that was going for the target and loses its nerve turns away at once, not when the
                    // walk to the target is over
                    if (!mind.mWalking || !mind.mFleeing)
                    {
                        mind.mFollower.stop();
                        mind.mFleeing = true;
                        osg::Vec3f direction = mind.position() - target;
                        direction.z() = 0.f;
                        if (direction.length2() < 1.f)
                            direction = osg::Vec3f(-std::sin(heading), -std::cos(heading), 0.f);
                        direction.normalize();
                        mind.mDestination = mind.position() + direction * fleeStep;
                    }
                    switch (walkTo(frame, mind, mind.mDestination, duration, 0.f, true))
                    {
                        case Walk::Arrived:
                        case Walk::Failed:
                            stopWalking(mind);
                            break;
                        default:
                            break;
                    }
                    break;
                }
                case FalloutScript::FightAI::Move::Hold:
                    if (mind.mWalking)
                        stopWalking(mind);
                    if (stance.mFlee)
                    {
                        // It is far enough away: the fight is over for it
                        Log(Debug::Info) << mind.mPtr.getCellRef().getRefId()
                                         << " ends its fight: it lost its nerve and is far enough away ("
                                         << static_cast<int>(away) << " units)";
                        scripts.endFight(mind.mPtr);
                        over();
                        return false;
                    }
                    faceToward(frame, mind, heading, duration);
                    if (mind.mShowAfter > 0.f)
                    {
                        mind.mShowAfter -= duration;
                        if (mind.mShowAfter <= 0.f)
                            showWeapon(frame, mind, scripts);
                    }
                    // A gun is fired only at a target within its arcs left or right of where the character faces now
                    // (FightAI::withinFiringArc: FalloutNV.exe 0x9D0ADA and 0x9D11A6); it turns toward it meanwhile
                    const bool inArc = stance.mMelee
                        || FalloutScript::FightAI::withinFiringArc(
                            heading - mind.mPtr.getRefData().getPosition().rot[2], stance.mTargetingFov, stance.mAimArc,
                            false, stance.mStationaryArcShare);
                    const OFScript::FalloutScripts::FireResult shot = inArc
                        ? scripts.attack(mind.mPtr, stance.mTarget, visible)
                        : OFScript::FalloutScripts::FireResult{};
                    if (!shot.mFired)
                    {
                        // The weapon may have changed without a shot (it was empty, the character took another)
                        if (mind.mShowAfter <= 0.f)
                            showWeapon(frame, mind, scripts);
                        // A character in range that does not fire for a while says why (round 10L: the pistol raider of
                        // Fallout 3 stood at 1,250 units for 30 s and the log had no line about it)
                        if ((mind.mHeld += duration) >= holdFireReportAfter)
                        {
                            mind.mHeld = 0.f;
                            Log(Debug::Info)
                                << mind.mPtr.getCellRef().getRefId() << " holds fire at " << static_cast<int>(away)
                                << " units (engage " << static_cast<int>(stance.mEngage) << ", "
                                << (visible ? "sees" : "does not see") << " the target): "
                                << (inArc ? scripts.attackDiagnosis(mind.mPtr)
                                          : std::string("the target is outside its firing arc"));
                        }
                        break;
                    }
                    mind.mHeld = 0.f;
                    shotMade = true;
                    // The weapon that fired is the one that is shown with the shot, which has used it up when it was
                    // the last round or the last grenade and the character took another: that one is drawn after the
                    // shot
                    if (mind.mShowAfter > 0.f)
                    {
                        mind.mShowAfter = 0.f;
                        showWeapon(frame, mind, scripts);
                    }
                    if (auto* animation
                        = dynamic_cast<OFRender::FalloutActorAnimation*>(frame.mWorld.getAnimation(mind.mPtr)))
                        animation->attack();
                    if (scripts.heldWeapon(mind.mPtr).mWeapon != mind.mDrawn)
                        mind.mShowAfter = shotShownFor;
                    break;
            }
            // A character that has neither shot nor gone anywhere for a while says what it is doing and why
            if (shotMade || distanceAcross(mind.position(), mind.mIdleAt) > idleReportMove)
            {
                mind.mIdle = 0.f;
                mind.mIdleAt = mind.position();
            }
            else if ((mind.mIdle += duration) >= holdFireReportAfter)
            {
                mind.mIdle = 0.f;
                const char* moveName = move == FalloutScript::FightAI::Move::Approach ? "going for the target"
                    : move == FalloutScript::FightAI::Move::Retreat                   ? "running from the target"
                                                                                      : "in range of the target";
                const char* walkName = !walked ? "not walking"
                    : *walked == Walk::Arrived ? "arrived"
                    : *walked == Walk::Failed  ? "no way"
                    : *walked == Walk::Waiting
                    ? (mind.mPartial ? "waiting, the path stops short" : "waiting for a path")
                    : "moving";
                Log(Debug::Info) << scripts.referenceName(mind.mPtr) << " has stood still in a fight for "
                                 << static_cast<int>(holdFireReportAfter) << " s, " << moveName << ", "
                                 << static_cast<int>(away) << " units away (engage " << static_cast<int>(stance.mEngage)
                                 << ", " << (visible ? "sees" : "does not see") << " it; " << walkName
                                 << "): " << scripts.attackDiagnosis(mind.mPtr);
            }
            return true;
        }
    }

    namespace
    {
        /// The character that the player talks with stands still and turns to the player, as the games have it face
        /// the one it talks with (the camera of the conversation looks at its face); one in a piece of furniture stays
        /// in it. True for that character, whose turn it is then.
        bool facesSpeaker(const Frame& frame, FalloutActors::Mind& mind, const OFWorld::Ptr& speaker, float duration)
        {
            if (speaker.isEmpty() || !(mind.mPtr == speaker) || frame.mScripts == nullptr
                || !sharesSpace(mind.mPtr, frame.mWorld.getPlayerPtr()) || frame.mScripts->usesFurniture(mind.mPtr))
                return false;
            stopWalking(mind);
            faceToward(frame, mind,
                std::atan2(frame.mPlayer.x() - mind.position().x(), frame.mPlayer.y() - mind.position().y()), duration);
            return true;
        }
    }

    void FalloutActors::faceSpeaker(float duration)
    {
        // A conversation pauses the world, and the minds are not given their turn then: the one it is with turns here
        OFScript::FalloutScripts* scripts = OFBase::Environment::get().getFalloutScripts();
        if (mMinds.empty() || scripts == nullptr)
            return;
        const OFWorld::Ptr speaker = scripts->conversationSpeaker();
        if (speaker.isEmpty())
            return;
        const auto found = mMinds.find(speaker.mRef);
        if (found == mMinds.end())
            return;
        OFBase::World& world = *OFBase::Environment::get().getWorld();
        const OFWorld::Ptr player = world.getPlayerPtr();
        if (player.isEmpty() || !player.isInCell())
            return;
        const OFWorld::TimeStamp now = world.getTimeStamp();
        Frame frame{ world, falloutClock(now.getHour(), now.getDay()), player.getRefData().getPosition().asVec3(),
            &mNavMeshes, scripts, nullptr, &mMinds };
        facesSpeaker(frame, *found->second, speaker, std::min(duration, longestStep));
    }

    void FalloutActors::placeLine(
        const OFWorld::Ptr& leader, const std::vector<ESM::RefNum>& line, osg::Vec3f base, float heading)
    {
        // 0x8AD356 to 0x8AD680: from 0x973DE0 with no spacing (0x8AD35C), each one its radius (0x8BE1B0) further back
        // along (-sin h, -cos h) before it is placed and its radius again after (0x8AD801)
        OFBase::World& world = *OFBase::Environment::get().getWorld();
        OFWorld::WorldModel& model = *OFBase::Environment::get().getWorldModel();
        OFScript::FalloutScripts* scripts = OFBase::Environment::get().getFalloutScripts();
        const OFWorld::TimeStamp now = world.getTimeStamp();
        const Frame frame{ world, falloutClock(now.getHour(), now.getDay()), base, &mNavMeshes, scripts, nullptr,
            &mMinds };
        const osg::Vec3f back(-std::sin(heading), -std::cos(heading), 0.f);
        const auto& active = world.getActiveCells();
        const bool loaded = active.find(leader.getCell()) != active.end(); // 0x4511E0
        float d = 0.f;
        for (const ESM::RefNum& ref : line)
        {
            const OFWorld::Ptr ptr = model.getPtr(ref);
            if (ptr.isEmpty() || !ptr.isInCell())
                continue;
            const float radius = avoidRadius(frame, ptr);
            d += radius; // 0x8AD62D
            // it goes to the base (0x8AD7E1), which a path moves on
            osg::Vec3f there = base;
            if (loaded)
            {
                // 0x8AD670 to 0x8AD78E: a path from the leader's place to the point d back from the base, with no doors
                // (0x6E2B50); the point d along it (0x6E7E70) becomes the base. No path, or one shorter than d, leaves
                // the base where it is.
                NavMeshSearch::Request request = requestOf(frame, leader, 0.f);
                request.mNoDoors = true;
                const NavMeshPather::World paths = patherWorld(frame, leader);
                const NavMeshPather::Spot from = spotOf(frame, leader, leader.getRefData().getPosition().asVec3());
                if (const std::optional<NavMeshPather::Path> path
                    = NavMeshPather::findPath(paths, request, from, spotAt(frame, toPoint(base + back * d), from)))
                {
                    float left = d;
                    for (std::size_t i = 1; i < path->mPoints.size(); ++i)
                    {
                        const osg::Vec3f a = toVec(path->mPoints[i - 1].mLocation.mPoint);
                        const osg::Vec3f b = toVec(path->mPoints[i].mLocation.mPoint);
                        const float length = (b - a).length();
                        if (left <= length && length > 0.f)
                        {
                            there = a + (b - a) * (left / length);
                            base = there;
                            break;
                        }
                        left -= length;
                    }
                }
            }
            Log(Debug::Info) << ptr.getCellRef().getRefId() << " comes through the door behind "
                             << leader.getCellRef().getRefId();
            const OFWorld::Ptr moved = world.moveObject(ptr, leader.getCell(), there, true, true);
            world.rotateObject(moved,
                osg::Vec3f(loaded ? 0.f : moved.getRefData().getPosition().rot[0],
                    moved.getRefData().getPosition().rot[1], heading),
                OFBase::RotationFlag_none);
            d += radius; // 0x8AD801
        }
    }

    void FalloutActors::place(const std::vector<OFWorld::Ptr>& actors)
    {
        if (actors.empty())
            return;
        OFBase::World& world = *OFBase::Environment::get().getWorld();
        const OFWorld::Ptr player = world.getPlayerPtr();
        if (player.isEmpty() || !player.isInCell())
            return;
        OFScript::FalloutScripts* scripts = OFBase::Environment::get().getFalloutScripts();
        mNavMeshes.update(world.getStore(), world.getActiveCells());
        if (scripts != nullptr)
            markDoors(world, mNavMeshes, *scripts);
        const OFWorld::TimeStamp now = world.getTimeStamp();
        const Frame frame{ world, falloutClock(now.getHour(), now.getDay()), player.getRefData().getPosition().asVec3(),
            &mNavMeshes, scripts, nullptr, &mMinds, &mUnminded };
        // The game's one generator (0xAA5230): seeded from the clock, so no run repeats another
        const std::function<std::uint32_t()> random = [this] { return static_cast<std::uint32_t>(mPlaceRandom()); };
        for (const OFWorld::Ptr& ptr : actors)
            placeActor(frame, ptr, random);
    }

    void FalloutActors::update(float duration, const ProcessLists& tiers)
    {
        // An actor with nothing to do has no mind until a Lua script switches its AI off: then its controls drive it,
        // which a mind does
        if (OFBase::LuaManager* lua = OFBase::Environment::get().getLuaManager(); lua != nullptr)
        {
            std::vector<OFWorld::Ptr> driven;
            for (const auto& entry : mUnminded)
                if (const OFBase::LuaManager::ActorControls* controls
                    = entry.second.isEmpty() ? nullptr : lua->getActorControls(entry.second);
                    controls != nullptr && controls->mDisableAI)
                    driven.push_back(entry.second);
            for (const OFWorld::Ptr& ptr : driven)
                makeMind(ptr);
        }
        const bool loadEnded = std::exchange(mLoadEnded, false);
        // The fades of the actors with no mind run whether any actor has one or not
        fadeInUnminded(std::min(duration, longestStep), tiers);
        moveUnmindedLater(std::min(duration, longestStep), tiers);
        if (mMinds.empty())
            return;

        OFBase::World& world = *OFBase::Environment::get().getWorld();
        const OFWorld::Ptr player = world.getPlayerPtr();
        if (player.isEmpty() || !player.isInCell())
            return;

        const OFWorld::TimeStamp now = world.getTimeStamp();
        std::vector<PendingEvent> events;
        mNavMeshes.update(world.getStore(), world.getActiveCells());
        if (OFScript::FalloutScripts* scripts = OFBase::Environment::get().getFalloutScripts())
            markDoors(world, mNavMeshes, *scripts);
        Frame frame{ world, falloutClock(now.getHour(), now.getDay()), player.getRefData().getPosition().asVec3(),
            &mNavMeshes, OFBase::Environment::get().getFalloutScripts(), &events, &mMinds, &mUnminded };
        duration = std::min(duration, longestStep);

        if (loadEnded)
            for (const OFWorld::Ptr& ptr : tiers.highActors())
                if (const auto found = mMinds.find(ptr.mRef); found != mMinds.end())
                    seatAtLoadEnd(frame, *found->second);

        // The character that the player talks with
        const OFWorld::Ptr speaker = frame.mScripts != nullptr ? frame.mScripts->conversationSpeaker() : OFWorld::Ptr();

        // An actor that moves to another cell is another reference, and it is added to the map as it is moved
        std::vector<const OFWorld::LiveCellRefBase*> keys;
        keys.reserve(mMinds.size());
        for (const auto& [key, mind] : mMinds)
            keys.push_back(key);

        for (const OFWorld::LiveCellRefBase* key : keys)
        {
            const auto found = mMinds.find(key);
            if (found == mMinds.end())
                continue;
            Mind& mind = *found->second;
            // The tier says whether the actor is near (rule A.T2: its cell is in the scene and its 3D is loaded); a
            // Middle Low or Low actor keeps where it is and what it does
            const ProcessLevel level = tiers.levelOf(mind.mPtr);
            if (level != ProcessLevel::High && level != ProcessLevel::MiddleHigh)
                continue;
            // 0x96DC3F: the probe of the High actors (0x8E4E50 makes it for a High process only)
            mind.mHigh = level == ProcessLevel::High;
            if (level == ProcessLevel::High)
            {
                probeDoors(frame, mind, duration);
                fadeThroughDoor(frame, mind, duration); // 0x887CF1
            }
            else if (mind.mFade != 0)
            {
                // The fade is the High process's (+0x3E8; a MiddleHigh process is 0x25C bytes, 0x932268): a new level
                // (0x9320E0) loses it with its door and alpha, and the door is not used. The 3D keeps the alpha it
                // has (0x883800 does not call 0x8C4640)
                mind.mFade = 0;
                mind.mFadeDoor = 0;
                mind.mFadeMove = {};
                mind.mAlpha = 1.f;
            }

            // It is dead (a blow or a script killed it): it does nothing more, and its body falls, at once for one
            // that was dead when it came into view
            if (frame.mScripts != nullptr && frame.mScripts->isDead(mind.mPtr))
            {
                stopWalking(mind);
                mind.mFighting = false;
                publishMind(frame.mScripts, mind, true);
                if (!mind.mFell)
                {
                    mind.mFell = true;
                    fall(frame, mind);
                }
                // A blow that killed it threw it back, or it died in the air: a body that has no ragdoll goes on to
                // where the throw takes it and falls to the ground (a body that is dead takes no damage from the fall);
                // the ragdoll moves one that has
                if (mind.mThrown && !frame.mWorld.hasRagdoll(mind.mPtr))
                    thrown(frame, mind, duration);
                continue;
            }
            // 0x8EEF80 to 0x8EEFB5: while it fades out to a door (4) or in from one (3), its High process does nothing
            // more this update (no package, no fight); its mover keeps its path and does nothing either (0x9DC1D7)
            if (mind.mFade == 3 || mind.mFade == 4)
                continue;
            mind.mSeenAlive = true;
            // It heals by its heal rate, as the player does (fallout-rules.md D.R1)
            if (frame.mScripts != nullptr)
                frame.mScripts->regenerate(mind.mPtr, duration);

            // A blow threw it back, or it is falling: it does nothing else until it stands
            if (mind.mThrown)
            {
                if (thrown(frame, mind, duration))
                    continue;
                // It died of the fall that ended it: the next frame lets its body fall, and nothing of the fight or the
                // packages is done for a corpse
                if (frame.mScripts != nullptr && frame.mScripts->isDead(mind.mPtr))
                    continue;
            }

            // Scripts told it to do nothing (SetActorsAI 0): it follows no package, fights no one and turns to no one (the
            // executable does not process an actor whose flag is off); it stands where it is
            if (frame.mScripts != nullptr && frame.mScripts->actorAiOff(mind.mPtr))
            {
                if (mind.mWalking)
                    stopWalking(mind);
                mind.mFighting = false;
                publishMind(frame.mScripts, mind, false);
                continue;
            }
            publishMind(frame.mScripts, mind, false);

            // A Lua script switched its AI off (self:enableAI(false)): no package, fight or turn to a speaker; the
            // script's controls drive it
            if (OFBase::LuaManager* lua = OFBase::Environment::get().getLuaManager(); lua != nullptr)
            {
                if (OFBase::LuaManager::ActorControls* controls = lua->getActorControls(mind.mPtr);
                    controls != nullptr && controls->mDisableAI)
                {
                    if (mind.mWalking)
                        stopWalking(mind);
                    mind.mFighting = false;
                    driveByControls(frame, mind, *controls);
                    continue;
                }
            }

            if (facesSpeaker(frame, mind, speaker, duration))
                continue;

            // A character in a piece of furniture holds the pose of its entry
            if (frame.mScripts != nullptr)
                if (auto* animation
                    = dynamic_cast<OFRender::FalloutActorAnimation*>(frame.mWorld.getAnimation(mind.mPtr)))
                    animation->setPose(frame.mScripts->furnitureKindOf(mind.mPtr));

            // A fight comes before the packages
            if (frame.mScripts != nullptr && fight(frame, mind, duration))
                continue;
            // StartConversation's package is put over its own (actor vfunc 0x2F4)
            if (converse(frame, mind, duration))
                continue;

            mind.mReview -= duration;
            if (mind.mReview <= 0.f)
            {
                mind.mReview = reviewInterval;
                if (!mind.mCommanded)
                    review(frame, mind);
            }
            mind.mWait = std::max(0.f, mind.mWait - duration);

            // A package that ran out (SetPackDuration) is over: when no other package is on, the review keeps it as the one
            // that is followed, but what it asks (a walk, a follow, a roam) is not carried on: the character stays where
            // it is until a package comes on
            if (mind.mPackage != nullptr && mind.mExpired)
            {
                if (mind.mWalking)
                    stopWalking(mind);
                continue;
            }

            switch (mind.mGoal.mBehaviour)
            {
                case ESM4::PackageBehaviour::None:
                    break;
                case ESM4::PackageBehaviour::Stay:
                {
                    // Something else (a script) moved it from where it stood, up or down as well: it goes back
                    if (mind.mAtGoal && (mind.position() - mind.mRestPlace).length() > waypointDistance
                        && !(frame.mScripts != nullptr && frame.mScripts->usesFurniture(mind.mPtr)))
                        mind.mAtGoal = false;
                    if (!mind.mAtGoal && mind.mWait <= 0.f && goToPlace(frame, mind, duration))
                        finishTravel(frame, mind);
                    if (mind.mAtGoal && mind.mHasFacing
                        && !(frame.mScripts != nullptr && frame.mScripts->usesFurniture(mind.mPtr)))
                        faceToward(frame, mind, mind.mFacing, duration);
                    break;
                }
                case ESM4::PackageBehaviour::Use:
                {
                    // Something else moved it from the furniture it was led to: it goes back
                    if (mind.mAtGoal && (mind.position() - mind.mRestPlace).length() > waypointDistance
                        && !(frame.mScripts != nullptr && frame.mScripts->usesFurniture(mind.mPtr)))
                        mind.mAtGoal = false;
                    if (!mind.mAtGoal && mind.mWait <= 0.f && goToPlace(frame, mind, duration))
                        finishTravel(frame, mind);
                    break;
                }
                case ESM4::PackageBehaviour::Escort:
                {
                    // It leads the way: it waits for the one it escorts when that one is far behind
                    const bool hasTarget = mind.mFollowing.mPlayer || mind.mFollowing.mRef.isSet();
                    if (mind.mAtGoal && (mind.position() - mind.mRestPlace).length() > waypointDistance)
                        mind.mAtGoal = false;
                    if (hasTarget && !mind.mAtGoal)
                    {
                        osg::Vec3f target;
                        if (!followPosition(frame, mind.mPtr, mind.mFollowing, target)
                            || !falloutEscortMoves(
                                distanceByFloor(mind.position(), target), mind.mFollowing.mDistance, mind.mWalking))
                        {
                            if (mind.mWalking)
                                stopWalking(mind);
                            break;
                        }
                    }
                    if (!mind.mAtGoal && mind.mWait <= 0.f && goToPlace(frame, mind, duration))
                        finishTravel(frame, mind);
                    break;
                }
                case ESM4::PackageBehaviour::Talk:
                    talk(frame, mind, duration);
                    break;
                case ESM4::PackageBehaviour::Follow:
                {
                    // The row of steps (0x11A3FF0 by 0x6777B0): 7 is TRAVEL, WAIT, FOLLOW, DONE and 0x2D is FOLLOW,
                    // DONE. The NPC's runner is 0x8F4020 (0x886360 calls it for an actor that is not the player); each
                    // step that is through goes on to the next in the same update. A script's follow (Lua) has no
                    // package and only follows.
                    const ESM4::AIPackage* package = mind.mPackage;
                    const bool travels = package != nullptr && followTravels(*package);
                    if (travels && mind.mStep == 0)
                    {
                        // TRAVEL (0x8F4375): done by the package's test (0x6768D0), else a path to its place
                        if (mind.mWait > 0.f || !goToPlace(frame, mind, duration))
                            break;
                        stopWalking(mind);
                        mind.mStep = 1;
                    }
                    if (travels && mind.mStep == 1)
                    {
                        // WAIT (0x8F4A01 to 0x8F4A98): through when there is no one to follow, or while the player has
                        // fewer followers than iNumberActorsAllowedToFollowPlayer (0x11CDAD0, strictly less, jge stays)
                        if (!followedGone(frame, mind) && frame.mScripts != nullptr
                            && followersOfPlayer(frame)
                                >= frame.mScripts->gameSettingValue("iNumberActorsAllowedToFollowPlayer"))
                        {
                            if (mind.mWalking)
                                stopWalking(mind);
                            break;
                        }
                        mind.mStep = 2;
                    }
                    // FOLLOW (0x8F4CC7, 0x8F31D0): through, to DONE, when the one it follows is no more (0x440D80,
                    // 0x440DA0); DONE ends the package (0x91ECF0 at 54, then 0x8DA9F0 stops the mover)
                    if (package != nullptr && followedGone(frame, mind))
                    {
                        stopWalking(mind);
                        mind.mStep = travels ? 3 : 1;
                        if (mind.mDone.count(package) == 0)
                            markDone(frame, mind, *package);
                        break;
                    }
                    osg::Vec3f target;
                    if (!followPosition(frame, mind.mPtr, mind.mFollowing, target))
                    {
                        // The one it follows is not around: it waits where it is
                        stopWalking(mind);
                        break;
                    }
                    const float away = distanceByFloor(mind.position(), target);
                    if (!falloutFollowMoves(away, mind.mFollowing.mDistance, mind.mWalking))
                    {
                        if (mind.mWalking)
                            stopWalking(mind);
                        faceToward(frame, mind,
                            std::atan2(target.x() - mind.position().x(), target.y() - mind.position().y()), duration);
                        break;
                    }
                    if (mind.mWait > 0.f)
                        break;
                    // The one it follows has gone on: the path is made again
                    if (!mind.mWalking || distanceAcross(target, mind.mDestination) > repathDistance)
                    {
                        mind.mDestination = target;
                        mind.mFollower.stop();
                    }
                    switch (walkTo(frame, mind, mind.mDestination, duration, mind.mFollowing.mDistance,
                        falloutFollowRuns(away, mind.mFollowing.mDistance)))
                    {
                        case Walk::Arrived:
                            stopWalking(mind);
                            break;
                        case Walk::Failed:
                            stopWalking(mind);
                            mind.mWait = pathRetryTime;
                            break;
                        default:
                            break;
                    }
                    break;
                }
                case ESM4::PackageBehaviour::Roam:
                {
                    if (!mind.mWalking)
                    {
                        if (mind.mWait > 0.f)
                            break;
                        mind.mDestination = falloutRoamPoint(mind.mGoal, mind.mRandom);
                        // On its own floor the point is at the height of the character, as the ground is not at the
                        // height of the place; the place of another floor keeps its height, so that the path goes there
                        if (onSameFloor(mind.position(), mind.mDestination))
                            mind.mDestination.z() = mind.position().z();
                    }
                    switch (walkTo(frame, mind, mind.mDestination, duration))
                    {
                        case Walk::Arrived:
                            stopWalking(mind);
                            mind.mWait = falloutRoamPause(mind.mRandom);
                            break;
                        case Walk::Failed:
                            stopWalking(mind);
                            mind.mWait = pathRetryTime + falloutRoamPause(mind.mRandom) / 3.f;
                            break;
                        default:
                            break;
                    }
                    break;
                }
            }
        }

        // The scripts of the packages run now that every actor has had its turn: what they do (give an actor a package,
        // move one) is for the next frame
        if (frame.mScripts != nullptr)
        {
            // What a script of a package asks of the actor (GetCurrentAIProcedure) is the state the frame ended with: the
            // package, the stage and the end of it that the frame brought, not what was told before it
            for (const PendingEvent& event : events)
                if (!event.mActor.isEmpty())
                    if (const auto found = mMinds.find(event.mActor.mRef); found != mMinds.end())
                        publishMind(frame.mScripts, *found->second, frame.mScripts->isDead(event.mActor));
            for (const PendingEvent& event : events)
                if (!event.mActor.isEmpty())
                    frame.mScripts->packageEvent(event.mActor, *event.mPackage, event.mEvent);
        }
    }
}
