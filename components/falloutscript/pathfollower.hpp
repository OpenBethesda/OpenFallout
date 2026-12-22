#ifndef OPENFALLOUT_COMPONENTS_FALLOUTSCRIPT_PATHFOLLOWER_H
#define OPENFALLOUT_COMPONENTS_FALLOUTSCRIPT_PATHFOLLOWER_H

#include "navmeshsmoother.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/// How an actor walks a path, as DetailedActorPathHandler of the executables (FalloutNV.exe vtable 0x10923EC, start
/// 0x9E0470, update 0x9E0A00) does it each frame: along a spline through the smoother's points, a tenth of a segment at
/// a time, turning at a limited rate, and marking where it got stuck
namespace FalloutScript::PathFollower
{
    using NavMeshSearch::Point;
    using Path = std::vector<NavMeshSearch::WayPoint>;

    /// The point of the path at `t` (a point's number and how far on to the next): a cubic Hermite curve between the
    /// points with their tangents on the map, the height without (NV 0x6E7A10, 0x6E7C40, 0x6E7D60)
    Point pointAt(const Path& path, float t);

    /// The sum of the straight lines between the points (NV 0x6E78D0)
    float lengthOf(const Path& path);

    /// The point `distance` on from `t` along the path (NV 0x6E7E70 forward): the straight distance from the point at
    /// `t`, found within 1 unit on its segment, and on a later segment the rest after the length of the curve on
    /// before. False with the end of the path when it is not found.
    bool along(const Path& path, float t, float distance, float& outT, Point& outPoint);

    /// NV 0x6E8790: the point `distance` on from `t` by the length of the curve (two chords a segment, 0x6E9AF0), then
    /// within 10 units of straight distance on the segment it ends in; the last point when the path is shorter
    Point alongArc(const Path& path, float t, float distance);

    /// NV 0x9A8050 for a character: the nodes of its 3D that it looks from, in the order they are tried; none (or none
    /// found) is where it stands. `weapon` is whether it has one (0x8A1710), `type` the weapon's animation type (the
    /// byte DNAM+0), `embedded` the flag 0x20 of DNAM+0xC and `node` its NNAM.
    std::vector<std::string> eyeNodes(bool weapon, int type, bool embedded, std::string_view node);

    /// Another actor, as the avoidance reads it (NV 0x9E5690, 0x9E6900, 0x9E5AE0)
    struct Other
    {
        std::uint32_t mId = 0;
        Point mPosition{};
        float mHeading = 0.f;
        float mRadius = 16.f; // 0x8BE1B0
        /// The low bits of its movement word (0x4938E0), and its run bit 0x200 (0x8846E0)
        bool mMoving = false;
        bool mRunning = false;
        /// 0x8B3C50: it has no usable path, or it waits for others (+0xD0 == 2)
        bool mStill = true;
        /// 0x8B3860: the end of its usable path
        std::optional<Point> mDestination;
        /// 0x8B3D50, ActorMover +0x10: what its handler planned last, in its own frame (y ahead), a frame's worth
        Point mMoved{};
        /// Its furniture state (vfunc 0x214) is 4 or 9: it sits or sleeps
        bool mInFurniture = false;
        /// 0x8BC7D0: it is one of the walker's followers (ExtraFollower)
        bool mFollowsMe = false;
    };

    /// What the follower reads of the actor this frame
    struct Actor
    {
        Point mPosition{};
        float mHeading = 0.f; // radians, clockwise from +y
        /// vfunc 0x354: degrees a second (fCharacterDefaultTurningSpeed 90 for characters, NV 0x8D3290;
        /// fCreatureDefaultTurningSpeed 45 for a creature without its own, 0x8D47F0)
        float mTurnSpeed = 90.f;
        /// How far it goes in a second walking, and running (NV 0x884DC0, 0x884EB0 by the word, 0x8A0B10)
        float mSpeed = 0.f;
        float mRunSpeed = 0.f;
        /// NV 0x8BE1B0 to 0x885020: half the larger of its widths on the map by its scale, or of 32
        float mRadius = 16.f;
        /// It may act (NV 0x8843A0: alive, not paralysed, not in a scene that holds it)
        bool mCanAct = true;
        /// vfunc 0x21C
        bool mCreature = false;
        /// Byte +0x104 (NV 0x493BB0): it rides (set when it is put on a mount, 0x8A01B8 in 0x89FCF0, and from a mount
        /// form, 0x8ABDC4): the fast turn scales, and no short-way rule (0x9E0757)
        bool mMounted = false;
        /// Byte +0x1B0 (NV 0x87EEB0): a creature loaded without its ragdoll and look controllers (0x87E960 from
        /// 0x87E130 when 0x5F0C80 holds); when it is not set a turn on the spot lasts fActorTurnAnimMinTime at least
        bool mNoTurnMinTime = false;
        /// What its character controller touches is an actor (NV 0x9E4E75 to 0x9E4EF6)
        bool mBlockedByActor = false;
        /// Its strongest animation is its movement one and plays a group from Forward to DodgeRight, 3 to 14 (NV
        /// 0x495BE0)
        bool mMoving = true;
        /// The movement word its owner asks for (ActorMover +0x34, owner vfunc 0x1C): 0x100 walk, 0x200 run, and the
        /// way in the low bits (1 forward); a package asks for 0x101, or 0x201 to run (NV 0x8DA950)
        std::uint32_t mRequested = 0x101;
        /// The owner's goal point (+0x73 with +0x4 to +0xC, NV 0x8B3D10): it faces it while it walks. Set by a script's
        /// Look with its integer (0x5C988B, 0x8EF4E3), by combat (0x9817E4, 0x981892) and by the UseWeapon and Guard
        /// packages
        std::optional<Point> mGoalPoint;
        /// The point it looks at the goal point from (NV 0x9A8050, called at 0x9E45A6 and through 0x9A88E0 at
        /// 0x9E463B): a node of its 3D, else where it stands. Only its x and y are read.
        std::optional<Point> mEye;
        /// Its life state is Unconscious (3) or Restrained (5): no movement (NV 0x9E2AAF to 0x9E2ACD)
        bool mHeld = false;
        /// Its plain set of animations has the groups Backward, Left and Right (NV 0x494710 with 4, 5 and 6)
        bool mHasBackward = false;
        bool mHasLeft = false;
        bool mHasRight = false;
        /// The time of the text key "End" of its Forward group (NV 0x897B50(3), 0x5F3780(1))
        float mForwardEnd = 0.f;
        /// What its movement animation moved it this frame, in its own frame (x right, y forward; NV 0x8B7100 with
        /// 0x494390); none when it has no 3D, and then it goes at its gait (0x9E3520)
        std::optional<Point> mRootMotion;
        /// The door the probe in front of it found last (ActorMover +0x2C, NV 0x8E51B0 with 0x8B3CB0), 0 for none
        std::uint32_t mDoor = 0;
        /// A door's state (NV 0x47B250): 0 none, 1 open, 2 opening, 3 closed, 4 closing
        std::function<int(std::uint32_t door)> mDoorState;
        /// A walk on the map from one point to another goes over the door (NV 0x9E2690 with 0x6D7490, from the
        /// actor's cell)
        std::function<bool(const Point& from, const Point& to, std::uint32_t door)> mCrossesDoor;
        /// It activates the door (NV 0x573170 with (actor, 0, 0, 1)); false when the door does not let it
        std::function<bool(std::uint32_t door)> mOpenDoor;
        /// The actors of its space that are not the player (the list 0x11F2BF8), and the player
        std::vector<Other> mOthers;
        std::optional<Other> mPlayer;
        /// 0x8BE420 to 0x8852E0: the half length of its bounds by its scale
        float mHalfLength = 0.f;
        /// 0x9E5B3D to 0x9E5B8A: no avoidance (no 3D, or culled more than fLODActorAvoidanceDistance from the player)
        bool mNoAvoidance = false;
        /// 0x9E6A05: the target of its package, and whether the package's type is 1 (it avoids its target only then)
        std::uint32_t mPackageTarget = 0;
        bool mPackageFollows = false;
        /// 0x9E55E0: the target of its package while the package's step is Travel (6), when that is an actor
        std::uint32_t mPartner = 0;
    };

    /// What the path request says to the follower (NV PathingRequest)
    struct Start
    {
        float mRadius = 35.f; // +0x68 (0x69EF80)
        float mGoalRadius = 25.f; // +0x74 (0x9B0BD0)
        float mGoalHeight = 180.f; // +0x70 (0x51B860)
        bool mHoldOff = false; // +0x9C (0x9E8670)
        std::optional<float> mGoalHeading; // +0x8C when +0x99 (0x507E10, 0x505C00)
        /// The search did not get to the goal (path byte +0x40, 0x6C9FA0)
        bool mPartial = false;
        /// +0x98: no door at all (NV 0x73CB80)
        bool mNoDoors = false;
        /// +0xAC (0x632CE0): the path fails when someone stands on its end
        bool mGiveUpWhenBlocked = false;
        /// The doors on the triangles of the way (path +0x30)
        std::vector<std::uint32_t> mDoors;
    };

    /// What the follower does this frame
    struct Frame
    {
        float mHeading = 0.f;
        /// The movement of this frame on the map: the plan H+0x1C that the mover takes (slot 19, 0x9E32F0), turned by
        /// the heading (0x92F260) and given to the character controller as a velocity (0xC73170)
        Point mMovement{};
        /// Where it got stuck, for the mark on the mesh (NV 0x9E4CF0 to 0x691510)
        bool mMarkStuck = false;
        Point mStuckAt{};
        /// The movement word it publishes (H+0x60, published by 0x9DDC00 for the animation, 0x895110): 0x100 walk,
        /// 0x200 run; 1 forward, 2 backward, 4 left, 8 right, 0x10 and 0x20 a turn on the spot to the left and right
        std::uint32_t mMove = 0;
        /// For Result::Repath: the circles round the actors to go round (the request's avoid list, 0x6D61E0)
        std::vector<NavMeshSearch::AvoidObject> mAvoid;
    };

    enum class Result
    {
        Moving = 0,
        Stuck = 1, // the path is to be made again (NV 0x9DC5E0: owner +0x6C = 7)
        TooHigh = 2, // the end is too far above or below (NV 0x9E8000)
        Door = 3,
        /// Around the actors in the way: a path to the same end with Frame::mAvoid (NV 0x9E1052 to 0x9E1220)
        Repath = 4,
        Arrived = 5,
    };

    class Follower
    {
    public:
        /// NV 0x9E0470 with a start fraction of 0. Arrived for a path of less than two points; the caller runs the
        /// first update in the same frame (0x9DC0F1)
        Result start(Path path, const Start& request, const Actor& actor);
        bool active() const { return mState != 5 && mState != 6; }
        /// No path to walk: the next walk asks for one
        void stop()
        {
            mState = 5;
            mPath.clear();
            // the mover lets its handler go (0x9DAF80); the next path has a new one (0x9E00BB)
            mAvoidance = 0;
            mAvoided.clear();
            mIgnoreTime = 0.f;
            mWaitBudget = 0.f;
        }
        const Path& path() const { return mPath; }
        /// It waits for the actors in its way (+0xD0 == 2, NV 0x9E2A80)
        bool waiting() const { return mAvoidance == 2; }
        /// The movement it planned this frame, in its own frame (+0x1C; zero on a frame it did not move)
        const Point& planned() const { return mPlanned; }
        /// Its state in one line, for the log
        std::string describe() const;

        /// NV 0x9E0A00
        Result update(const Actor& actor, float dt, Frame& out);
        /// NV 0x9E71B0 at every path search (0x9DB740): circles round the actors near it, which it then ignores a
        /// while (state 3, then 4 on the new path)
        std::vector<NavMeshSearch::AvoidObject> avoidAround(const Actor& actor, float dt, float radius);
        /// NV 0x9E8800 (the Detailed handler's vfunc 0x74, the first step of the mover's nudge 0x9DE8B0): the waypoint
        /// that it puts the actor standing at `position` on, after moving it on to 128 units ahead (0x9E3C00), when its
        /// request's radius is at most 100, the waypoint is at least 64 away on the map and at least `partialMargin`
        /// (0 for a path that gets there) from the path's end, and `doorOnLine` is false for it; none otherwise
        std::optional<Point> jumpPoint(
            const Point& position, float partialMargin, const std::function<bool(const Point&)>& doorOnLine);

    private:
        void advance(const Actor& actor); // NV 0x9E3D50
        float turn(const Actor& actor, float dt, float& slow) const; // NV 0x9E4800
        bool stuck(const Actor& actor, float dt, Frame& out); // NV 0x9E4CF0
        Result reached(const Actor& actor) const; // NV 0x9E8000
        bool startTurn(const Actor& actor, float heading); // NV 0x9E7610 with both flags clear
        float turnStep(const Actor& actor, float dt); // NV 0x9E7D70
        void chooseMove(const Actor& actor, float dt); // NV 0x9E2AA0
        int doors(const Actor& actor); // NV 0x9E20C0
        struct Seen
        {
            const Other* mOther;
            float mWeight;
        };
        std::vector<Seen> gather(
            const Actor& actor, float radius, bool wide, const Point& moved, float dt) const; // NV 0x9E5690
        bool sees(const Actor& actor, const Other& other, const Point& dir, float reach, float cosine,
            float& weight) const; // NV 0x9E6900
        int avoid(const Actor& actor, float dt, Frame& out); // NV 0x9E5AE0
        const Other* find(const Actor& actor, std::uint32_t id) const;
        bool doorOnWay(const Actor& actor, std::uint32_t door) const; // NV 0x9E22D0

        Path mPath;
        Start mRequest;
        Point mPlanned{}; // +0x1C, in the frame of the actor: x right, y forward
        float mPlannedLength = 0.f; // +0x9C
        Point mWaypoint{}; // +0x34
        Point mPrevious{}; // +0x4C
        Point mLast{}; // +0x40
        float mT = 0.f; // +0x70
        int mSegment = 0; // +0x64
        float mPass = 10.f; // +0x14
        float mArrival2 = 625.f; // +0xAC
        float mStuckTime = 0.f; // +0x88
        bool mStuck = false; // +0xDE
        int mState = 5; // +0xC8
        int mAvoidance = 0; // +0xD0
        float mIgnoreTime = 0.f; // +0x74
        float mWaitBudget = 0.f; // +0x98
        std::vector<std::uint32_t> mAvoided; // +0x58
        float mWaitTime = 0.f; // +0x78
        bool mKeepHeading = false; // +0xC0 with +0xC1
        bool mTurning = false; // +0xDC
        float mTurnTo = 0.f; // +0x68
        float mTurnTime = -1.f; // +0x94
        std::uint32_t mMove = 0; // +0x60
        int mRunStart = 0; // +0xCC
        float mRunStartTime = 0.f; // +0x90
        float mDecisionTime = 1.f; // +0x8C
        bool mTurnInPlace = false; // +0xE1
        float mTurnInPlaceTime = 0.f; // +0xB8
        int mDoorStep = 0; // +0xD4
        std::uint32_t mOpening = 0; // +0xD8, the door it opened
    };
}

#endif
