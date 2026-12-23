#include "pathfollower.hpp"

#include <algorithm>
#include <cmath>
#include <format>

namespace FalloutScript::PathFollower
{
    namespace
    {
        constexpr float pi = 3.1415927f; // 0x102B3C8
        constexpr float twoPi = 6.2831855f; // 0x101FF50
        constexpr float degree = 0.0174533f; // 0x1023128
        // The settings of the avoidance (Pathfinding, defaults)
        constexpr float avoidanceDetectionTime = 0.5f; // fAvoidanceDetectionTime 0x11F2B1C
        constexpr float avoidanceDefaultWaitTime = 5.f; // 0x11F2B74
        constexpr float avoidanceMinWaitTime = 0.25f; // 0x11F2B2C
        constexpr float avoidanceIgnoreTime = 5.f; // 0x11F2B3C
        constexpr float avoidanceIgnoreMinTime = 2.5f; // 0x11F2BC4
        constexpr float avoidanceAvoidNodeCost = 2.f; // 0x11F2B5C
        constexpr float avoidanceAvoidAllRadius = 100.f; // 0x11F2B8C
        constexpr float avoidanceTimeCheck = 0.75f; // 0x11F2B98

        Point minus(const Point& a, const Point& b)
        {
            return { a[0] - b[0], a[1] - b[1], a[2] - b[2] };
        }
        float length2Across(const Point& v)
        {
            return v[0] * v[0] + v[1] * v[1];
        }
        float length2(const Point& v)
        {
            return v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
        }
        // NV 0x4E44F0
        float wrap(float a)
        {
            while (a > pi)
                a -= twoPi;
            while (a < -pi)
                a += twoPi;
            return a;
        }
        // NV 0x4B13C0: the heading of a way on the map, clockwise from +y
        float headingOf(const Point& v)
        {
            return std::atan2(v[0], v[1]);
        }
        // NV 0x9E1640 with 0x4B4500: a vector of the actor's frame (x right, y forward) turned by a heading
        Point rotate(const Point& v, float a)
        {
            const float c = std::cos(a);
            const float s = std::sin(a);
            return { v[0] * c + v[1] * s, -v[0] * s + v[1] * c, v[2] };
        }

        float dot(const Point& a, const Point& b)
        {
            return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
        }
        // NV 0x457910: made a unit vector in place; its old length
        float normalize(Point& v)
        {
            const float l = std::sqrt(length2(v));
            if (l > 0.f)
                v = { v[0] / l, v[1] / l, v[2] / l };
            return l;
        }

        // The point of segment `i` at `u`, the basis taken at `u` itself (NV 0x6E9AB0: 0x6E7C40, then 0x6E7D60)
        Point onSegment(const Path& path, int i, float u)
        {
            const float f2 = u * u;
            const float f3 = f2 * u;
            const float h01 = -2.f * f3 + 3.f * f2;
            const float h00 = 1.f - h01;
            const float h11 = f3 - f2;
            const float h10 = h11 - f2 + u;
            const NavMeshSearch::WayPoint& a = path[i];
            const NavMeshSearch::WayPoint& b = path[i + 1];
            Point p{};
            for (int k = 0; k < 3; ++k)
            {
                // the height has no tangent (NV 0x6E7DB9)
                const float ta = k < 2 ? a.mTangent[k] : 0.f;
                const float tb = k < 2 ? b.mTangent[k] : 0.f;
                p[k] = h00 * a.mLocation.mPoint[k] + h01 * b.mLocation.mPoint[k] + h10 * ta + h11 * tb;
            }
            return p;
        }

        // NV 0x6E9AF0 with two chords, as its callers have it
        float arc(const Path& path, int i, float from, float to)
        {
            constexpr int chords = 2;
            Point previous = onSegment(path, i, from);
            float sum = 0.f;
            for (int k = 0; k < chords; ++k)
            {
                const float s = std::clamp(from + (to - from) * static_cast<float>(k + 1) / chords, 0.f, 1.f);
                const Point point = onSegment(path, i, s);
                sum += std::sqrt(length2(minus(point, previous)));
                previous = point;
            }
            return sum;
        }

        // NV 0x6E9830 forward: the point of the segment at the straight distance from the point at `u`, within
        // `tolerance` (1 from 0x6E7E70, 10 from 0x6E8790), by halving
        bool searchSegment(
            const Path& path, int i, float u, float distance, float tolerance, float& outU, Point& outPoint)
        {
            if (!(tolerance < distance))
            {
                outU = u;
                outPoint = onSegment(path, i, u);
                return true;
            }
            const float far2 = (distance + tolerance) * (distance + tolerance);
            const float near2 = (distance - tolerance) * (distance - tolerance);
            u = std::clamp(u, 0.f, 1.f);
            const Point from = onSegment(path, i, u);
            float low = u;
            float high = 1.f;
            float current = 1.f;
            while (true)
            {
                const Point point = onSegment(path, i, current);
                const float d2 = length2(minus(from, point));
                if (near2 <= d2 && d2 <= far2)
                {
                    outU = current;
                    outPoint = point;
                    return true;
                }
                if (d2 < near2)
                {
                    if (!(current < 0.99f)) // 0x6E99A8: 0.99
                        break;
                    low = current;
                }
                else
                {
                    if (!(current > 0.01f)) // 0x6E99F6: 0.01
                        break;
                    high = current;
                }
                current = (low + high) * 0.5f;
            }
            outU = 1.f;
            outPoint = path[i + 1].mLocation.mPoint;
            return false;
        }
    }

    Point pointAt(const Path& path, float t)
    {
        if (path.empty())
            return {};
        const int last = static_cast<int>(path.size()) - 1;
        const int i = static_cast<int>(t);
        if (i >= last)
            return path.back().mLocation.mPoint;
        return onSegment(path, i, t - static_cast<float>(i)); // NV 0x6E7A10
    }

    float lengthOf(const Path& path)
    {
        float sum = 0.f;
        for (std::size_t i = 1; i < path.size(); ++i)
            sum += std::sqrt(length2(minus(path[i].mLocation.mPoint, path[i - 1].mLocation.mPoint)));
        return sum;
    }

    bool along(const Path& path, float t, float distance, float& outT, Point& outPoint)
    {
        const int n = static_cast<int>(path.size());
        if (n == 0)
            return false;
        const float last = static_cast<float>(n - 1);
        const auto end = [&] {
            outT = last;
            outPoint = path.back().mLocation.mPoint;
            return false;
        };
        if (t >= last)
            return end();
        int segment = static_cast<int>(t);
        float u = t - static_cast<float>(segment);
        while (true)
        {
            float found = 0.f;
            if (searchSegment(path, segment, u, distance, 1.f, found, outPoint))
            {
                outT = found + static_cast<float>(segment);
                return true;
            }
            distance -= arc(path, segment, u, 1.f);
            ++segment;
            u = 0.f;
            // 0x6E8029: the last segment is searched only when it is the first
            if (!(segment < n - 2))
                return end();
        }
    }

    std::optional<Point> Follower::jumpPoint(
        const Point& position, float partialMargin, const std::function<bool(const Point&)>& doorOnLine)
    {
        if (mRequest.mRadius > 100.f || mPath.empty()) // 0x9E884E, 0x9E8910
            return std::nullopt;
        const auto across = [](const Point& a, const Point& b) { return std::hypot(a[0] - b[0], a[1] - b[1]); };
        // 0x9E8920: 0x9E3C00(128 - d), the waypoint moved on by the straight distance (0x6E7E70)
        const float first = across(mWaypoint, position);
        if (128.f > first && mSegment + 1 < static_cast<int>(mPath.size()))
        {
            mPrevious = mWaypoint;
            mStuck = false; // 0x9E5480
            mStuckTime = 0.f;
            float t = mT;
            along(mPath, mT, 128.f - first, t, mWaypoint);
            mT = t;
            mSegment = static_cast<int>(mT);
        }
        if (64.f > across(mWaypoint, position)) // 0x9E89D2
            return std::nullopt;
        if (!(partialMargin <= across(mPath.back().mLocation.mPoint, mWaypoint))) // 0x9E89E1
            return std::nullopt;
        if (doorOnLine(mWaypoint)) // 0x9E8A97: 0x6D7490 with DoorInPathFilter(0)
            return std::nullopt;
        return mWaypoint;
    }

    Point alongArc(const Path& path, float t, float distance)
    {
        const int n = static_cast<int>(path.size());
        if (n == 0)
            return {}; // 0x6E87C4
        if (!(t < static_cast<float>(n - 1)))
            return path.back().mLocation.mPoint; // 0x6E8822
        int segment = static_cast<int>(t);
        float u = t - static_cast<float>(segment);
        float length = arc(path, segment, u, 1.f);
        // 0x6E88E9: on while there is a later segment and the rest is beyond this one
        while (segment < n - 2 && !(distance <= length))
        {
            distance -= length;
            ++segment;
            u = 0.f;
            length = arc(path, segment, 0.f, 1.f);
        }
        if (distance >= length)
            return path.back().mLocation.mPoint; // 0x6E89BE
        float found = 0.f;
        Point point{};
        searchSegment(path, segment, u, distance, 10.f, found, point); // 0x6E89F7; not found, the segment's end
        return point;
    }

    Result Follower::start(Path path, const Start& request, const Actor& actor)
    {
        mPath = std::move(path);
        mRequest = request;
        mState = 1; // 0x9E047C
        if (mRunStart == 0)
            mRunStart = 3; // 0x9E0489 to 0x9E0495
        // 0x9E3438: a path made round actors takes over the old handler's ignore time and set (state 3 is 4 now)
        if (mAvoidance == 3)
        {
            mAvoidance = 4;
            mWaitBudget = 0.f;
        }
        if (mAvoidance != 2 && mAvoidance != 4) // 0x9E04A2
        {
            mAvoidance = 1;
            mWaitTime = 0.f;
        }
        mPlanned = {};
        mPlannedLength = 0.f;
        mTurning = false;
        mStuck = false; // 0x9E04DB
        mStuckTime = 0.f;
        mLast = actor.mPosition; // 0x9E0572
        mTurnTime = -1.f; // 0x9E05A9
        // a new handler has no door (the copy 0x9E3380 does not carry +0xD4 or +0xD8)
        mDoorStep = 0;
        mOpening = 0;
        if (mPath.size() < 2) // 0x9E05B8
        {
            mWaypoint = actor.mPosition;
            mPrevious = mWaypoint;
            mState = 5;
            return Result::Arrived;
        }
        // 0x9E063D to 0x9E06DF: a way that does not get there ends 40 away
        if (request.mPartial)
            mArrival2 = 1600.f;
        else
            mArrival2 = std::max(0.1f, request.mGoalRadius * request.mGoalRadius);
        // 0x9E27E0: the waypoint is passed at half the request's radius
        mPass = request.mRadius * 0.5f;
        // 0x9E77D0 with 0 and 0x9E3C00(0): the first point
        mT = 0.f;
        mSegment = 0;
        mWaypoint = pointAt(mPath, 0.f);
        mPrevious = mWaypoint;
        // 0x9E0757: a way shorter than the request's radius is walked without turning (+0xC1: its own heading), unless
        // the owner has a goal point to face (0x9E078A)
        mKeepHeading = !actor.mMounted && request.mRadius > lengthOf(mPath) && !actor.mGoalPoint;
        if (reached(actor) == Result::Moving) // 0x9E07D5
        {
            // 0x9E07E5 to 0x9E08C8: it turns on the spot to the first point, or to the goal point (0x9E07F6), unless
            // that is almost straight up or down
            const Point to = minus(!mTurnInPlace && actor.mGoalPoint ? *actor.mGoalPoint : mWaypoint, actor.mPosition);
            const float heading = std::abs(to[2]) < 0.95f * std::sqrt(length2(to)) ? headingOf(to) : actor.mHeading;
            startTurn(actor, heading);
        }
        mState = 2; // 0x9E08EA
        return Result::Moving;
    }

    bool Follower::startTurn(const Actor& actor, float heading)
    {
        if (mKeepHeading)
            return false; // 0x9E7623
        // 0x4B15E0: the shorter way round
        const float d = wrap(heading - wrap(actor.mHeading));
        if (degree >= std::abs(d)) // 0x9E7719: 0x10923DC
            return false;
        mTurning = true;
        mTurnTo = wrap(heading);
        if (!actor.mNoTurnMinTime)
            mTurnTime = 0.3f; // fActorTurnAnimMinTime (0x11CD294)
        return true;
    }

    float Follower::turnStep(const Actor& actor, float dt)
    {
        const float h = wrap(actor.mHeading);
        const float d = wrap(mTurnTo - h);
        float heading = mTurnTo;
        // 0x9E7E8D to 0x9E7F0C: fAICombatTurnSpeedScale 2.5 when mounted, fAITurnSpeedScale 1.5, fCreature(Combat)
        // TurnSpeedScale 1.25
        const float scale = actor.mCreature ? 1.25f : (actor.mMounted ? 2.5f : 1.5f);
        const float step = actor.mTurnSpeed * degree * dt * scale;
        if (std::abs(d) > degree && !(step > std::abs(d)))
        {
            // 0x9E7F6B to 0x9E7F9B: the owner's gait with the bit of the way it turns
            mMove = (actor.mRequested & 0xFF00u) | (d > 0.f ? 0x20u : 0x10u);
            heading = d > 0.f ? h + step : h - step;
        }
        else if (mTurnTime <= 0.f)
            mTurning = false;
        mTurnTime -= dt; // 0x9E7FE0
        return heading;
    }

    Result Follower::reached(const Actor& actor) const
    {
        // NV 0x9E824A: the end of the path, near enough on the map
        const Point d = minus(mPath.back().mLocation.mPoint, actor.mPosition);
        const float dist2 = length2Across(d);
        if (!(dist2 <= mArrival2))
            return Result::Moving;
        // 0x9E83E4 to 0x9E84E0: not before it has passed the waypoint, unless it waits or is stuck
        if (mRequest.mHoldOff && mArrival2 > 25.f && dist2 > 25.f)
        {
            const Point along = minus(mWaypoint, mPrevious);
            const Point to = minus(mWaypoint, actor.mPosition);
            if (along[0] * to[0] + along[1] * to[1] >= 0.f && mWaitTime == 0.f && mStuckTime == 0.f)
                return Result::Moving;
        }
        if (!(std::abs(d[2]) > mRequest.mGoalHeight)) // 0x9E851E: request +0x70
            return Result::Arrived;
        if (mSegment + 1 >= static_cast<int>(mPath.size()))
            return Result::TooHigh; // "failed pathing due to goal Z difference" (0x10924B0)
        return Result::Moving;
    }

    void Follower::advance(const Actor& actor)
    {
        const int n = static_cast<int>(mPath.size());
        if (n == 0)
            return;
        if (mSegment + 1 >= n)
        {
            mWaypoint = mPath.back().mLocation.mPoint;
            return;
        }
        // 0x9E3E01 to 0x9E3EA0: not while the last frame's plan goes against the way it walks
        if ((mMove & 1) != 0 && mPlanned[1] < 0.f) // 0x9E3E20
            return;
        if ((mMove & 2) != 0 && mPlanned[1] > 0.f) // 0x9E3E49
            return;
        if ((mMove & 4) != 0 && mPlanned[0] > 0.f) // 0x9E3E72
            return;
        if ((mMove & 8) != 0 && mPlanned[0] < 0.f) // 0x9E3E9B
            return;
        const Point world = rotate(mPlanned, actor.mHeading);
        const auto measure = [&](float& a, float& b, float& c) {
            Point d = minus(mWaypoint, actor.mPosition);
            d[2] = 0.f;
            a = world[0] * d[0] + world[1] * d[1];
            const Point next = minus(pointAt(mPath, mT + 0.1f), mWaypoint);
            b = next[0] * d[0] + next[1] * d[1];
            c = length2Across(d);
        };
        // 0x9E3FAA: four times the plan of a frame, at least +0x14
        const float threshold = std::max(4.f * length2(mPlanned), mPass * mPass);
        float a, b, c;
        measure(a, b, c);
        if (!(a < 0.f || b < 0.f || c < threshold))
            return;
        mPrevious = mWaypoint;
        const float last = static_cast<float>(n - 1);
        if (mT >= last)
        {
            mT = last;
            mSegment = static_cast<int>(mT);
            mWaypoint = mPath.back().mLocation.mPoint;
            return;
        }
        float before = a;
        mT += 0.1f; // 0x101FFA0
        mWaypoint = pointAt(mPath, mT);
        measure(a, b, c);
        // 0x9E4245: on while it is behind or near, and the dot does not shrink when it is behind
        while (true)
        {
            if (mT >= last)
            {
                mT = last;
                break;
            }
            if (a < 0.f || b < 0.f) // 0x9E42D1 to 0x9E4313
            {
                if (!(before <= a))
                    break;
            }
            else if (!(c < threshold))
                break;
            before = a;
            mT += 0.1f;
            mWaypoint = pointAt(mPath, mT);
            measure(a, b, c);
        }
        mSegment = static_cast<int>(mT);
    }

    std::vector<std::string> eyeNodes(bool weapon, int type, bool embedded, std::string_view node)
    {
        // 0x9A80C9 to 0x9A80D3: a weapon of the hands or of melee (types 0 to 2, any outside 3 to 13) looks from
        // where it stands
        if (weapon && (type < 3 || type > 13))
            return {};
        // 0x9A80F8 to 0x9A8130: none, or a thrown one (10 OneHandGrenade to 13 OneHandThrown), the biped's node
        // "Weapon" (0x922AF0, slot 1 of 0x4AAD00)
        if (!weapon || type >= 10)
            return { "Weapon" };
        // 0x8BE0A0 with 0x5256B0: its own node with the flag (0x46E8C0), else ProjectileNode; then ##ProjectileNode
        return { embedded && !node.empty() ? std::string(node) : std::string("ProjectileNode"), "##ProjectileNode" };
    }

    float Follower::turn(const Actor& actor, float dt, float& slow) const
    {
        // NV 0x9E4450: its own heading on a short way; the goal point's way (0x9E4584 to 0x9E46B4), or its own heading
        // within half its radius of it across the map; else toward the path a tenth of a segment on.
        float want = 0.f;
        if (mKeepHeading)
            want = actor.mHeading;
        else if (!mTurnInPlace && actor.mGoalPoint)
        {
            const Point to = minus(*actor.mGoalPoint, actor.mEye.value_or(actor.mPosition)); // 0x9E45A6
            want = 0.25f * actor.mRadius * actor.mRadius <= length2Across(to) ? headingOf(to) : actor.mHeading;
        }
        else
            want = headingOf(minus(pointAt(mPath, mT + 0.1f), actor.mPosition));
        const float h = wrap(actor.mHeading);
        const float c = wrap(wrap(want) - h);
        if (std::abs(c) < degree)
            return want;
        // 0x9E48F6 to 0x9E4A6B: a turner of more than 45 degrees a second turns as fast as the turn it is coming to
        // asks, within a gait of the waypoint
        float f = 1.f;
        if (actor.mTurnSpeed > 45.f)
        {
            const float l = std::sqrt(length2(minus(mWaypoint, actor.mPosition)));
            const float speed = (mMove & 0x200u) != 0 ? actor.mRunSpeed : actor.mSpeed; // 0x9E4942
            if (l < speed)
            {
                float t = 0.f;
                Point ahead{};
                along(mPath, mT, speed - l, t, ahead);
                const float to = std::abs(wrap(headingOf(minus(ahead, actor.mPosition)) - actor.mHeading));
                f = std::clamp(to / (pi / 2.f), 0.025f, 1.f); // 0x10313D4
            }
        }
        const float maxStep = actor.mTurnSpeed * degree * dt * 3.f * f; // 0x1021928
        if (maxStep < std::abs(c)) // 0x9E4AB4
        {
            const float a = std::abs(c);
            if (a > 2.7f) // 0x1092498
                slow = 0.05f;
            else if (a > 2.f) // 0x1011590
                slow = 0.1f;
            else if (a > 1.6f) // 0x106EFA0
                slow = 0.2f;
            else if (length2Across(minus(mPath.back().mLocation.mPoint, actor.mPosition))
                < actor.mRadius * actor.mRadius)
                slow = 0.5f;
        }
        return h + std::clamp(c, -maxStep, maxStep);
    }

    std::string Follower::describe() const
    {
        std::string avoided;
        for (const std::uint32_t id : mAvoided)
            avoided += std::format(" {:X}", id);
        std::string path;
        for (const NavMeshSearch::WayPoint& point : mPath)
            path += std::format(" {:.0f},{:.0f}", point.mLocation.mPoint[0], point.mLocation.mPoint[1]);
        return std::format(
            "state {} avoidance {} stuck {} for {:.2f} ignore {:.2f} wait {:.2f} of {:.2f} planned {:.2f} "
            "({:.2f},{:.2f}) move {:X} waypoint {:.0f},{:.0f},{:.0f} segment {} of {} door {} path{} avoided{}",
            mState, mAvoidance, mStuck, mStuckTime, mIgnoreTime, mWaitTime, mWaitBudget, mPlannedLength, mPlanned[0],
            mPlanned[1], mMove, mWaypoint[0], mWaypoint[1], mWaypoint[2], mSegment, mPath.size(), mDoorStep, path,
            avoided);
    }

    bool Follower::stuck(const Actor& actor, float dt, Frame& out)
    {
        if (mAvoidance == 3 || mAvoidance == 4)
            return true; // 0x9E4D28
        const bool notMoved
            = length2(minus(actor.mPosition, mLast)) < 0.125f * mPlannedLength * mPlannedLength; // 0x10924A8
        mLast = actor.mPosition;
        if (notMoved)
        {
            mStuckTime += actor.mBlockedByActor ? dt * 0.2f : dt; // 0x9E5088: 0x1018A90
            if (mState == 3)
            {
                mState = 4;
                return false;
            }
        }
        else if (!mStuck)
        {
            mStuckTime = 0.f;
            return true;
        }
        if (mStuckTime > 1.5f && actor.mMoving) // 0x9E5117: 0x1016FF0; 0x9E5176
            mStuck = true;
        if (!mStuck)
            return true;
        if (mAvoidance == 0 || mAvoidance == 1 || mAvoidance == 5) // 0x9E51A2
        {
            out.mMarkStuck = true;
            out.mStuckAt = mWaypoint;
        }
        return false;
    }

    void Follower::chooseMove(const Actor& actor, float dt)
    {
        if (actor.mHeld) // 0x9E2AAF to 0x9E2ACD
        {
            mMove = 0;
            return;
        }
        const std::uint32_t old = mMove;
        if (mTurnInPlace) // 0x9E2AEA to 0x9E2B2F
        {
            mTurnInPlaceTime -= dt;
            if (mTurnInPlaceTime < 0.f)
            {
                mTurnInPlace = false;
                mDecisionTime = 1.f;
            }
        }
        std::uint32_t hi = actor.mRequested & 0xFF00u; // 0x9DD130
        std::uint32_t lo = mMove & 0x3Fu;
        if (!mTurnInPlace && (actor.mGoalPoint || mKeepHeading)) // 0x9E2B94 to 0x9E2BC1
        {
            // the way it would face: to the goal point, or its own (+0xC1 is set with +0xC0, 0x9E0796)
            const float b
                = actor.mGoalPoint ? headingOf(minus(*actor.mGoalPoint, actor.mPosition)) : wrap(actor.mHeading);
            // the way to the waypoint (0x9A8AF0), from 0 to 2 pi (0x4B1480), and the angle between (0x4B15E0)
            float a = headingOf(minus(mWaypoint, actor.mPosition));
            if (a < 0.f)
                a += twoPi;
            float d = b - a;
            float side = 0.f;
            if (d > 0.f)
            {
                side = 1.f;
                if (d > pi)
                {
                    side = -1.f;
                    d = twoPi - d;
                }
            }
            else if (d < 0.f)
            {
                if (d <= -pi)
                {
                    d += twoPi;
                    side = 1.f;
                }
                else
                    side = -1.f;
            }
            if (!(mDecisionTime <= 0.25f)) // 0x9E2DDD to 0x9E2DEE (it starts at 1 and is never lowered)
            {
                const float e = std::abs(d) * 57.29578f; // 0x102F248
                if (std::abs(d) <= degree)
                    lo = actor.mRequested & 0x3Fu; // 0x9E2FBF
                else if (e > 135.f && actor.mHasBackward) // 0x1092488
                    lo = 2;
                else if (e <= 45.f) // 0x10357E8
                    lo = 1;
                else if (actor.mCreature && !(side > 0.f ? actor.mHasLeft : actor.mHasRight))
                {
                    // 0x9E2F25 to 0x9E2F3B, 0x9E2F8F: a creature without the group turns on the spot for a second
                    lo = 1;
                    mTurnInPlace = true;
                    mTurnInPlaceTime = 1.f;
                }
                else
                    lo = side > 0.f ? 4 : 8;
            }
            else
                mDecisionTime += dt;
        }
        else
            lo = actor.mRequested & 0x3Fu; // 0x9E2FF1
        // 0x9E3011 to 0x9E30F8: a run starts with a walk of half the Forward animation's cycle
        if (mRunStart == 3 && (hi & 0x200u) != 0 && ((old & 0x200u) == 0 || ((old & 0x30u) != 0 && (lo & 0x30u) == 0)))
        {
            mRunStart = 1;
            mRunStartTime = 0.5f * actor.mForwardEnd;
        }
        if (mRunStart == 1)
        {
            hi = (hi & ~0x200u) | 0x100u;
            mRunStartTime -= dt;
            if (mRunStartTime < 0.f) // 0x9E30C6
            {
                mRunStart = 2;
                mRunStartTime = 0.f;
            }
        }
        else if (mRunStart == 2)
            mRunStart = 3;
        mMove = lo | hi;
    }

    bool Follower::doorOnWay(const Actor& actor, std::uint32_t door) const
    {
        if (!actor.mCrossesDoor)
            return false;
        if (mPath.empty()) // 0x9E2304: from where it is to its waypoint
            return actor.mCrossesDoor(actor.mPosition, mWaypoint, door);
        // 0x9E2660: a door of the way
        if (std::find(mRequest.mDoors.begin(), mRequest.mDoors.end(), door) != mRequest.mDoors.end())
            return true;
        // 0x9E2469 to 0x9E2640: the whole path from its start in halves of a point (0x1011588), where it is or not
        const float last = static_cast<float>(mPath.size()) - 1.f;
        for (float t = 0.f; t < last; t += 0.5f)
            if (actor.mCrossesDoor(pointAt(mPath, t), pointAt(mPath, t + 0.5f), door))
                return true;
        return false;
    }

    const Other* Follower::find(const Actor& actor, std::uint32_t id) const
    {
        if (actor.mPlayer && actor.mPlayer->mId == id)
            return &*actor.mPlayer;
        for (const Other& other : actor.mOthers)
            if (other.mId == id)
                return &other;
        return nullptr;
    }

    bool Follower::sees(
        const Actor& actor, const Other& other, const Point& dir, float reach, float cosine, float& weight) const
    {
        weight = 0.f;
        if ((mAvoidance == 3 || mAvoidance == 4)
            && std::find(mAvoided.begin(), mAvoided.end(), other.mId) != mAvoided.end())
            return false; // 0x9E6915 to 0x9E6949
        Point v = minus(other.mPosition, actor.mPosition);
        const float h = actor.mHalfLength;
        const float s = other.mRadius + reach + h; // 0x9E698E
        if (!(length2Across(v) < s * s) || std::abs(v[2]) >= 180.f) // 0x9E69B7, 0x9E69D7 (0x104ED58)
            return false;
        // (0x9E69DD: a rider does not avoid its mount; nobody rides in the engine)
        if (actor.mPackageTarget != 0 && other.mId == actor.mPackageTarget && !actor.mPackageFollows)
            return false; // 0x9E6A05 to 0x9E6A7D
        v[2] = 0.f;
        float len = normalize(v);
        const bool close = len < avoidanceAvoidAllRadius; // 0x9E6AAE
        len = std::max(len - h, 0.f); // 0x404010
        const float d = dot(v, dir);
        if (!(d >= cosine) && !close) // 0x9E6AF7
            return false;
        // 0x9E6B0C to 0x9E6B7E: the farther, the higher the power of the cosine (the table 0x9E6B90)
        const float t = std::clamp(len / s, 0.f, 1.f);
        switch (static_cast<int>(t * 4.f))
        {
            case 1:
                weight = d * d;
                break;
            case 2:
                weight = d * d * d * d;
                break;
            case 3:
            case 4:
                weight = std::pow(d, 8.f);
                break;
            default:
                weight = d;
                break;
        }
        return true;
    }

    std::vector<Follower::Seen> Follower::gather(
        const Actor& actor, float radius, bool wide, const Point& moved, float dt) const
    {
        std::vector<Seen> seen;
        const Point rv = rotate(moved, actor.mHeading);
        Point rvN = rv;
        const float speed = normalize(rvN);
        const float ahead = avoidanceTimeCheck * (speed / dt); // 0x9E570C
        const float r = radius;
        const float cosine = wide ? 0.8660254f : 0.70710677f; // 0x11A5CFC, 0x11A5CF4
        for (const Other& other : actor.mOthers)
        {
            const Point v = minus(other.mPosition, actor.mPosition);
            const float d2 = length2Across(v);
            if (d2 > 1e6f || other.mRadius < r * 0.33f) // 0x9E5820, 0x9E5843 (0x1026998)
                continue;
            Point dir = rv;
            if (other.mMoving) // 0x9E5867: against its own movement
                dir = minus(dir, rotate(other.mMoved, other.mHeading));
            const float rl = normalize(dir);
            if (!(d2 <= avoidanceAvoidAllRadius * avoidanceAvoidAllRadius)) // 0x9E58DD to 0x9E598E: ahead only
            {
                Point w = v;
                normalize(w);
                if (!(dot(w, rvN) >= 0.f))
                    continue;
            }
            const float reach = std::max(r + avoidanceTimeCheck * (rl / dt), avoidanceAvoidAllRadius); // 0x9E59E5
            float weight = 0.f;
            if (sees(actor, other, dir, reach, cosine, weight))
                seen.push_back({ &other, weight });
        }
        // 0x9E5A4E: the player last, with its own way and the look ahead for a reach
        float weight = 0.f;
        if (actor.mPlayer && sees(actor, *actor.mPlayer, rv, ahead, cosine, weight))
            seen.push_back({ &*actor.mPlayer, weight });
        return seen;
    }

    int Follower::avoid(const Actor& actor, float dt, Frame& out)
    {
        if (actor.mNoAvoidance) // 0x9E5B3D to 0x9E5B8A
            return 0;
        if (mAvoidance != 2 && length2Across(mPlanned) < 0.25f) // 0x9E5BB5
            return 0;
        if (mAvoidance != 3 && mAvoidance != 4)
            mAvoided.clear(); // 0x9E5BD9
        const bool wide = (mMove & 0x200u) != 0; // a run looks along a narrower cone
        const std::vector<Seen> seen = gather(
            actor, mRequest.mRadius, wide, mAvoidance == 2 ? Point{ 0.f, 1.f, 0.f } : mPlanned, dt); // 0x9E5C1C
        const auto covers = [](const Point& end, const Point& spot, float radius) { // 0x6DEEB0
            return length2(minus(spot, end)) <= radius * radius;
        };
        const std::optional<Point> end
            = mPath.empty() ? std::nullopt : std::optional<Point>(mPath.back().mLocation.mPoint);
        bool wait = false;
        bool sawPlayer = false;
        std::vector<const Other*> blockers;
        for (const Seen& entry : seen)
        {
            const Other& other = *entry.mOther;
            if (actor.mPlayer && &other == &*actor.mPlayer) // 0x9E5CDB
            {
                if (other.mId == actor.mPartner)
                    continue;
                if (end && covers(*end, other.mPosition, other.mRadius)) // 0x9E5D75
                {
                    if (mRequest.mGiveUpWhenBlocked)
                        return 3;
                    mRequest.mHoldOff = false; // 0x8E7C50
                }
                mWaitTime += entry.mWeight * dt;
                blockers.push_back(&other);
                sawPlayer = true;
                continue;
            }
            // 0x9E5E4D: it walks a path away, unless that path ends where this one stands
            bool away = other.mMoving && !other.mStill;
            if (away && other.mDestination && covers(*other.mDestination, actor.mPosition, mRequest.mRadius))
                away = false;
            if (away)
            {
                if (mAvoidance == 2)
                    return 1;
                mWaitTime += entry.mWeight * dt;
                if (wide)
                {
                    if (other.mRunning)
                        wait = true;
                    else
                        blockers.push_back(&other);
                }
                else if (!other.mFollowsMe)
                {
                    wait = true;
                    if (avoidanceDetectionTime <= mWaitTime) // 0x9E5FE4
                        break;
                }
                continue;
            }
            if (mAvoidance == 2)
                continue;
            mWaitTime += entry.mWeight * 2.f * dt; // 0x9E601F
            if (actor.mPartner != 0 && other.mId == actor.mPartner)
                wait = true;
            if (end && covers(*end, other.mPosition, other.mRadius)) // 0x9E60C3
            {
                if (mRequest.mGiveUpWhenBlocked)
                    return 3;
                mRequest.mHoldOff = false;
            }
            blockers.push_back(&other);
        }
        const auto tail = [&] { // 0x9E67DC to 0x9E6815
            if (!wait && blockers.empty())
                mWaitTime = std::max(mWaitTime - dt, 0.f);
            return 0;
        };
        if (mAvoidance == 2 || mWaitTime == 0.f)
            return 0;
        if (mWaitTime < avoidanceDetectionTime)
            return tail();
        if (wait) // 0x9E6232
        {
            mWaitBudget = avoidanceDefaultWaitTime;
            mIgnoreTime = avoidanceMinWaitTime;
            return 1;
        }
        if (blockers.empty())
            return tail();
        // 0x9E62A9: how long it goes round them
        mIgnoreTime = mAvoidance == 4 || sawPlayer || wide ? std::max(mIgnoreTime, avoidanceIgnoreMinTime)
                                                           : avoidanceIgnoreTime;
        for (const Other* other : blockers)
            if (std::find(mAvoided.begin(), mAvoided.end(), other->mId) == mAvoided.end())
                mAvoided.push_back(other->mId);
        const float f = wide ? 1.75f : 1.5f; // 0x1028358, 0x1016088
        out.mAvoid.clear();
        for (const std::uint32_t id : mAvoided) // 0x9E630D to 0x9E673B
        {
            const Other* other = find(actor, id);
            if (other == nullptr)
                continue;
            const float m
                = std::sqrt(length2(minus(other->mPosition, actor.mPosition))) < other->mRadius + mRequest.mRadius
                ? 1.5f
                : 1.f; // 0x9E64BA
            NavMeshSearch::AvoidObject circle;
            circle.mType = other->mInFurniture ? 0 : 2;
            circle.mRadius = other->mInFurniture ? other->mRadius * 0.5f * f : other->mRadius * f * m;
            // 0x53D280: where its last step takes it in a second
            const Point step = rotate(other->mMoved, other->mHeading);
            const Point p{ step[0] / dt, step[1] / dt, step[2] / dt };
            if (length2(p) > other->mRadius) // 0x9E65E3, as written: a squared length against a radius
            {
                circle.mA = { other->mPosition[0] + p[0], other->mPosition[1] + p[1], other->mPosition[2] + p[2] };
                circle.mCost = 2.f; // 0x10162C0
                out.mAvoid.push_back(circle);
            }
            circle.mA = other->mPosition;
            circle.mCost = avoidanceAvoidNodeCost; // 0x9E66FE
            out.mAvoid.push_back(circle);
        }
        return 2;
    }

    std::vector<NavMeshSearch::AvoidObject> Follower::avoidAround(const Actor& actor, float dt, float radius)
    {
        // 0x9DB740: with a handler (a path being walked) the actors go in its set and it is state 3; with none
        // (0x9DB793) only the circles are made
        const bool handler = !mPath.empty();
        std::vector<NavMeshSearch::AvoidObject> list;
        if (mAvoidance == 3 || dt <= 0.f) // 0x9E71EF
            return list;
        const std::vector<Seen> seen = gather(actor, radius, false, Point{}, dt); // flags 0x101, no movement
        for (const Seen& entry : seen)
        {
            const Other& other = *entry.mOther;
            if (handler && std::find(mAvoided.begin(), mAvoided.end(), other.mId) == mAvoided.end())
                mAvoided.push_back(other.mId); // 0x9E72FB
            NavMeshSearch::AvoidObject circle;
            circle.mType = other.mInFurniture ? 0 : 2;
            circle.mRadius = other.mInFurniture ? 0.5f * other.mRadius * 1.5f : other.mRadius * 1.5f;
            circle.mCost = 2.f; // both circles here (0x10162C0)
            const Point step = rotate(other.mMoved, other.mHeading);
            const Point p{ step[0] / dt, step[1] / dt, step[2] / dt };
            if (length2(p) > other.mRadius) // 0x9E73DE
            {
                circle.mA = { other.mPosition[0] + p[0], other.mPosition[1] + p[1], other.mPosition[2] + p[2] };
                list.push_back(circle);
            }
            circle.mA = other.mPosition;
            list.push_back(circle);
        }
        if (handler && !seen.empty())
            mAvoidance = 3; // 0x9E7513
        return list;
    }

    int Follower::doors(const Actor& actor)
    {
        const auto stateOf = [&](std::uint32_t door) { return actor.mDoorState ? actor.mDoorState(door) : 0; };
        switch (mDoorStep)
        {
            case 0: // 0x9E20F4 to 0x9E21F9
                // (0x9E20C0 also asks the reference's vfunc 0xF0, which every reference answers true)
                if (actor.mDoor == 0 || stateOf(actor.mDoor) != 3 || mRequest.mNoDoors)
                    return 0;
                if (!doorOnWay(actor, actor.mDoor))
                    return 0;
                if (!actor.mOpenDoor || !actor.mOpenDoor(actor.mDoor))
                    mDoorStep = 2; // 0x9E21B1
                else
                {
                    mOpening = actor.mDoor;
                    mDoorStep = 1; // 0x9E21DF
                }
                return mDoorStep;
            case 1: // 0x9E2205 to 0x9E2283
            {
                if (mOpening == 0)
                {
                    mDoorStep = 2;
                    return 2;
                }
                const int state = stateOf(mOpening);
                if (state == 1)
                {
                    mOpening = 0;
                    mDoorStep = 0;
                    return 0;
                }
                return state == 2 ? 1 : 0;
            }
            case 2:
                return 2; // 0x9E2289
            default:
                mDoorStep = 0;
                return 0;
        }
    }

    Result Follower::update(const Actor& actor, float dt, Frame& out)
    {
        out = Frame{};
        out.mHeading = actor.mHeading;
        out.mMove = mMove; // published every update (0x9DDD2B)
        const auto cleanup = [&] { // 0x9E8790
            mPlanned = {};
            mPlannedLength = 0.f;
            out.mMovement = {};
        };
        if (mState == 5 || mState == 6)
            return Result::Arrived;
        if (!actor.mCanAct)
        {
            if (reached(actor) == Result::Arrived)
            {
                cleanup();
                mState = 5;
                return Result::Arrived;
            }
            return Result::Moving;
        }
        if (dt == 0.f)
        {
            cleanup();
            return Result::Moving;
        }
        if (!mTurning) // 0x9E0BBD
        {
            if (const Result r = reached(actor); r != Result::Moving)
            {
                // 0x9E7550: at the end of the last segment it first turns to the goal's heading
                const bool turns = r == Result::Arrived && mRequest.mGoalHeading
                    && mSegment + 1 >= static_cast<int>(mPath.size()) && startTurn(actor, *mRequest.mGoalHeading);
                if (!turns)
                {
                    cleanup();
                    mState = 5;
                    return r;
                }
            }
        }
        advance(actor); // 0x9E0C2E
        if (mTurning) // 0x9E0CAE
        {
            out.mHeading = turnStep(actor, dt);
            out.mMove = mMove;
            cleanup();
            return Result::Moving;
        }
        if (mState == 4)
        {
            cleanup();
            return Result::Moving;
        }
        // 0x9E0DB9: it waits for the actors in its way, standing, while its budget lasts
        if (mAvoidance == 2)
        {
            mWaitBudget -= dt;
            if (mWaitBudget <= 0.f)
            {
                mWaitBudget = 0.f;
                mAvoidance = 1;
            }
            else
            {
                const int r = avoid(actor, dt, out);
                if (r == 3)
                {
                    cleanup();
                    return Result::Stuck; // 0x9E0E80: the update returns 1
                }
                if (r == 0)
                {
                    mIgnoreTime -= dt;
                    if (mIgnoreTime <= 0.f)
                    {
                        mWaitBudget = 0.f;
                        mAvoidance = 1;
                    }
                }
                else
                    mIgnoreTime = avoidanceMinWaitTime; // 0x9E0E97
            }
            cleanup();
            return Result::Moving;
        }
        // 0x9E0ECE: it waits while a door it opened opens, and the path fails on one it may not open
        if (const int door = doors(actor); door != 0)
        {
            cleanup();
            return door == 1 ? Result::Moving : Result::Door;
        }
        chooseMove(actor, dt); // 0x9E0F1C
        out.mMove = mMove;
        if (!stuck(actor, dt, out))
        {
            if (mState == 4)
            {
                cleanup();
                return Result::Moving;
            }
            mAvoidance = 5;
            return Result::Stuck;
        }
        // 0x9E3520: what its movement animation moved it, else forward at its gait
        const float speed = (mMove & 0x200u) != 0 ? actor.mRunSpeed : actor.mSpeed; // 0x8A0B10 by the word
        mPlanned = actor.mRootMotion ? *actor.mRootMotion : Point{ 0.f, speed * dt, 0.f };
        // 0x9E0F94: the actors in the way (bUseActorAvoidance 1)
        if (!mStuck)
        {
            const int r = avoid(actor, dt, out);
            if (r != 0)
                mWaitTime = 0.f; // 0x9E0FDD
            if (r == 1)
            {
                mAvoidance = 2;
                cleanup();
                return Result::Moving;
            }
            if (r == 3)
            {
                cleanup();
                return Result::Stuck;
            }
            if (r == 2)
            {
                // 0x9E10D9: with no path it waits; else a path to the same end round them (0x9E1204)
                if (mPath.empty())
                {
                    mAvoidance = 2;
                    cleanup();
                    return Result::Moving;
                }
                mAvoidance = 3;
                cleanup();
                return Result::Repath;
            }
        }
        if (mAvoidance == 4) // 0x9E12DC
        {
            mIgnoreTime -= dt;
            if (mIgnoreTime < 0.f)
            {
                mIgnoreTime = 0.f;
                mAvoidance = 1;
            }
        }
        float slow = 0.f;
        const float heading = turn(actor, dt, slow);
        out.mHeading = heading;
        if (slow > 0.f)
            mPlanned = { mPlanned[0] * slow, mPlanned[1] * slow, mPlanned[2] * slow };
        // 0x9E37D7: toward the waypoint, from the axis of the body the animation moves it along (the table at 0x9E3940:
        // back +pi, left -pi/2, right +pi/2)
        Point to = minus(mWaypoint, actor.mPosition);
        to[2] = 0.f;
        float offset = 0.f;
        switch (mMove & 0xFu)
        {
            case 2:
                offset = pi;
                break;
            case 4:
                offset = -pi / 2.f;
                break;
            case 8:
                offset = pi / 2.f;
                break;
            default:
                break;
        }
        mPlanned = rotate(mPlanned, headingOf(to) - (heading + offset));
        mPlannedLength = std::sqrt(length2Across(mPlanned));
        out.mMovement = rotate(mPlanned, heading);
        // 0x9E14D8: on the last segment it goes no farther than the end
        if (mSegment + 1 >= static_cast<int>(mPath.size()))
        {
            const float d = std::sqrt(length2Across(minus(actor.mPosition, mPath.back().mLocation.mPoint)));
            if (mPlannedLength > d)
            {
                const float z = mPlanned[2];
                const float l = std::sqrt(length2(mPlanned));
                if (l > 0.f)
                    mPlanned = { mPlanned[0] / l * d, mPlanned[1] / l * d, z };
                mPlannedLength = std::sqrt(length2Across(mPlanned));
                // (the game also copies this unturned into +0xA0 at 0x9E1602, which nothing reads)
                out.mMovement = rotate(mPlanned, heading);
            }
        }
        return Result::Moving;
    }
}
