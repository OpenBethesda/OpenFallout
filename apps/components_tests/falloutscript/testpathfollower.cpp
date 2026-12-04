#include <components/falloutscript/pathfollower.hpp>

#include <gtest/gtest.h>

#include <cmath>
#include <string>
#include <vector>

namespace
{
    using namespace FalloutScript;
    using namespace FalloutScript::PathFollower;

    NavMeshSearch::WayPoint at(float x, float y)
    {
        NavMeshSearch::WayPoint point;
        point.mLocation.mPoint = { x, y, 0.f };
        return point;
    }

    TEST(FalloutScriptPathFollowerTest, the_spline_goes_through_the_points)
    {
        const std::vector<NavMeshSearch::WayPoint> path{ at(0, 0), at(100, 0), at(100, 100) };
        EXPECT_FLOAT_EQ(pointAt(path, 0.f)[0], 0.f);
        EXPECT_FLOAT_EQ(pointAt(path, 1.f)[0], 100.f);
        EXPECT_FLOAT_EQ(pointAt(path, 1.5f)[1], 50.f); // no tangents: halfway
        EXPECT_FLOAT_EQ(pointAt(path, 7.f)[1], 100.f); // beyond the end: the last point
        EXPECT_FLOAT_EQ(lengthOf(path), 200.f);
        // 0x6E7E70: 50 on from the start, within 1
        float t = 0.f;
        Point point{};
        ASSERT_TRUE(along(path, 0.f, 50.f, t, point));
        EXPECT_NEAR(point[0], 50.f, 1.f);
        // the last segment is searched only from a point on it (0x6E8029)
        EXPECT_FALSE(along(path, 0.f, 150.f, t, point));
        EXPECT_FLOAT_EQ(t, 2.f);
        ASSERT_TRUE(along(path, 1.f, 50.f, t, point));
        EXPECT_NEAR(point[1], 50.f, 1.f);
    }

    // Walks an actor that goes where the follower says, as a frame loop would
    Result walk(Follower& follower, Actor& actor, int frames, float dt = 0.05f)
    {
        Result result = Result::Moving;
        for (int i = 0; i < frames && result == Result::Moving; ++i)
        {
            Frame frame;
            result = follower.update(actor, dt, frame);
            actor.mHeading = frame.mHeading;
            for (int k = 0; k < 3; ++k)
                actor.mPosition[k] += frame.mMovement[k];
        }
        return result;
    }

    TEST(FalloutScriptPathFollowerTest, an_actor_walks_a_path_to_its_end)
    {
        Follower follower;
        Actor actor;
        actor.mSpeed = 100.f;
        ASSERT_EQ(follower.start({ at(0, 0), at(0, 300), at(300, 300) }, Start{}, actor), Result::Moving);
        EXPECT_EQ(walk(follower, actor, 400), Result::Arrived);
        // within the arrival radius of 25 (0x9E06B0)
        EXPECT_LT(std::hypot(actor.mPosition[0] - 300.f, actor.mPosition[1] - 300.f), 25.f);
        EXPECT_FALSE(follower.active());
    }

    TEST(FalloutScriptPathFollowerTest, the_turn_is_limited_and_slows_the_step)
    {
        Follower follower;
        Actor actor; // facing +y, the path goes to -y
        actor.mSpeed = 100.f;
        actor.mNoTurnMinTime = true;
        Frame frame;
        // the first point is where it stands: no turn on the spot (0x9E7719)
        ASSERT_EQ(follower.start({ at(0, 0), at(0, -300) }, Start{}, actor), Result::Moving);
        ASSERT_EQ(follower.update(actor, 0.1f, frame), Result::Moving);
        // 90 degrees a second times 3 for a tenth of a second (0x9E4800)
        EXPECT_NEAR(std::abs(frame.mHeading), 27.f * 0.0174533f, 1e-4f);
        // a turn of more than 2.7 radians walks at 0.05 of the gait
        EXPECT_NEAR(std::hypot(frame.mMovement[0], frame.mMovement[1]), 100.f * 0.1f * 0.05f, 1e-3f);
    }

    TEST(FalloutScriptPathFollowerTest, a_first_point_behind_is_turned_to_on_the_spot)
    {
        Follower follower;
        Actor actor;
        actor.mPosition = { 0, 100, 0 };
        actor.mSpeed = 100.f;
        Frame frame;
        ASSERT_EQ(follower.start({ at(0, 0), at(0, -300) }, Start{}, actor), Result::Moving);
        ASSERT_EQ(follower.update(actor, 0.1f, frame), Result::Moving);
        // 0x9E7D70: 90 degrees a second times fAITurnSpeedScale 1.5, and no step
        EXPECT_NEAR(std::abs(frame.mHeading), 13.5f * 0.0174533f, 1e-4f);
        EXPECT_FLOAT_EQ(frame.mMovement[1], 0.f);
    }

    TEST(FalloutScriptPathFollowerTest, an_actor_that_does_not_move_is_stuck_after_a_second_and_a_half)
    {
        Follower follower;
        Actor actor;
        actor.mSpeed = 100.f;
        follower.start({ at(0, 0), at(0, 300) }, Start{}, actor);
        Result result = Result::Moving;
        Frame frame;
        int frames = 0;
        while (result == Result::Moving && frames < 100)
        {
            result = follower.update(actor, 0.1f, frame); // it never moves
            ++frames;
        }
        EXPECT_EQ(result, Result::Stuck);
        EXPECT_TRUE(frame.mMarkStuck);
        EXPECT_EQ(frames, 16); // the first frame has no plan to fall short of; then 15 tenths add up to just over 1.5 s
        // blocked by an actor the time counts a fifth (0x9E5088)
        actor.mBlockedByActor = true;
        follower.start({ at(0, 0), at(0, 300) }, Start{}, actor);
        frames = 0;
        result = Result::Moving;
        while (result == Result::Moving && frames < 200)
        {
            result = follower.update(actor, 0.1f, frame);
            ++frames;
        }
        EXPECT_EQ(result, Result::Stuck);
        EXPECT_GT(frames, 70);
        // without a movement animation it never counts as stuck (0x495BE0)
        actor.mBlockedByActor = false;
        actor.mMoving = false;
        follower.start({ at(0, 0), at(0, 300) }, Start{}, actor);
        for (int i = 0; i < 100; ++i)
            ASSERT_EQ(follower.update(actor, 0.1f, frame), Result::Moving);
    }

    TEST(FalloutScriptPathFollowerTest, on_a_short_way_behind_it_backs_up_without_turning)
    {
        // 30 units behind it and a little to its left, under the request's radius of 35: it keeps its heading
        // (0x9E0757)
        Follower follower;
        Actor actor;
        actor.mSpeed = 100.f;
        actor.mHasBackward = true;
        actor.mRootMotion = Point{ 0.f, -2.f, 0.f }; // its Backward animation moves it back
        Frame frame;
        ASSERT_EQ(follower.start({ at(0, 0), at(-5, -30) }, Start{}, actor), Result::Moving);
        ASSERT_EQ(follower.update(actor, 0.1f, frame), Result::Moving);
        EXPECT_EQ(frame.mMove & 0xFu, 2u); // 0x9E2EA6: more than 135 degrees off with a Backward group
        EXPECT_FLOAT_EQ(frame.mHeading, 0.f);
        EXPECT_LT(frame.mMovement[1], -1.9f); // toward the end, behind it
        // without a Backward group it goes to the side it is on, the left (0x9E2F43)
        Follower side;
        actor.mHasBackward = false;
        side.start({ at(0, 0), at(-5, -30) }, Start{}, actor);
        side.update(actor, 0.1f, frame);
        EXPECT_EQ(frame.mMove & 0xFu, 4u);
    }

    TEST(FalloutScriptPathFollowerTest, a_run_starts_with_a_walk_of_half_the_forward_cycle)
    {
        Follower follower;
        Actor actor;
        actor.mSpeed = 100.f;
        actor.mRequested = 0x201;
        actor.mForwardEnd = 1.f; // 0x9E3072: half of it, 0.5 s
        follower.start({ at(0, 0), at(0, 1000) }, Start{}, actor);
        for (int i = 0; i < 6; ++i)
        {
            Frame frame;
            ASSERT_EQ(follower.update(actor, 0.125f, frame), Result::Moving);
            actor.mPosition[1] += frame.mMovement[1];
            // a walk while the time left is not below 0, and on the frame it goes below (0x9E30C6)
            EXPECT_EQ(frame.mMove, i < 5 ? 0x101u : 0x201u);
        }
    }

    TEST(FalloutScriptPathFollowerTest, a_closed_door_on_the_way_is_opened_and_waited_for)
    {
        Follower follower;
        Actor actor;
        actor.mSpeed = 100.f;
        int state = 3; // closed
        int opened = 0;
        std::vector<std::pair<Point, Point>> walks;
        actor.mDoor = 7;
        actor.mDoorState = [&](std::uint32_t) { return state; };
        actor.mCrossesDoor = [&](const Point& from, const Point& to, std::uint32_t) {
            walks.emplace_back(from, to);
            return to[1] > 200.f;
        };
        actor.mOpenDoor = [&](std::uint32_t) {
            ++opened;
            state = 2; // opening
            return true;
        };
        ASSERT_EQ(follower.start({ at(0, 0), at(0, 300) }, Start{}, actor), Result::Moving);
        Frame frame;
        // 0x9E2469: the path in halves of a point, from its start; 0x9E0ED9: state 1 waits with no movement
        EXPECT_EQ(follower.update(actor, 0.05f, frame), Result::Moving);
        EXPECT_EQ(opened, 1);
        EXPECT_EQ(walks.size(), 2u);
        EXPECT_FLOAT_EQ(frame.mMovement[1], 0.f);
        // open: it goes on
        state = 1;
        EXPECT_EQ(walk(follower, actor, 400), Result::Arrived);
        EXPECT_EQ(opened, 1);
        // a door of the way's triangles (path +0x30) needs no walk; one that does not open fails the path
        Follower second;
        Actor stuck = actor;
        stuck.mPosition = { 0.f, 0.f, 0.f };
        state = 3;
        stuck.mOpenDoor = [](std::uint32_t) { return false; };
        stuck.mCrossesDoor = [](const Point&, const Point&, std::uint32_t) { return false; };
        Start withDoor;
        withDoor.mDoors = { 7 };
        ASSERT_EQ(second.start({ at(0, 0), at(0, 300) }, withDoor, stuck), Result::Moving);
        EXPECT_EQ(second.update(stuck, 0.05f, frame), Result::Door);
    }

    TEST(FalloutScriptPathFollowerTest, an_actor_standing_in_the_way_is_gone_round)
    {
        Follower follower;
        Actor actor;
        actor.mSpeed = 100.f;
        Other other;
        other.mId = 9;
        other.mPosition = { 0.f, 150.f, 0.f };
        other.mRadius = 30.f;
        actor.mOthers.push_back(other);
        ASSERT_EQ(follower.start({ at(0, 0), at(0, 400) }, Start{}, actor), Result::Moving);
        // 0x9E601F: a standing actor counts twice its weight; past fAvoidanceDetectionTime (0.5) it is gone round
        Frame frame;
        Result result = Result::Moving;
        int frames = 0;
        for (; frames < 100 && result == Result::Moving; ++frames)
        {
            result = follower.update(actor, 0.05f, frame);
            for (int k = 0; k < 3; ++k)
                actor.mPosition[k] += frame.mMovement[k];
        }
        ASSERT_EQ(result, Result::Repath);
        EXPECT_LT(frames, 20);
        ASSERT_EQ(frame.mAvoid.size(), 1u); // it does not move: no circle ahead of it
        EXPECT_FLOAT_EQ(frame.mAvoid[0].mA[1], 150.f);
        EXPECT_FLOAT_EQ(frame.mAvoid[0].mRadius, 45.f); // 1.5 by its radius, farther than both radii
        EXPECT_EQ(frame.mAvoid[0].mType, 2);
        // the new path takes over in state 4: it does not see that actor again while the ignore time lasts
        ASSERT_EQ(follower.start({ at(0, 0), at(80, 150), at(0, 400) }, Start{}, actor), Result::Moving);
        EXPECT_NE(follower.update(actor, 0.05f, frame), Result::Repath);
    }

    TEST(FalloutScriptPathFollowerTest, an_actor_walking_ahead_is_waited_for)
    {
        Follower follower;
        Actor actor;
        actor.mSpeed = 100.f;
        Other other;
        other.mId = 9;
        other.mPosition = { 0.f, 120.f, 0.f };
        other.mRadius = 30.f;
        other.mMoving = true;
        other.mStill = false;
        other.mMoved = { 0.f, 2.f, 0.f };
        actor.mOthers.push_back(other);
        ASSERT_EQ(follower.start({ at(0, 0), at(0, 400) }, Start{}, actor), Result::Moving);
        Frame frame;
        // 0x9E5FC7: it waits once fAvoidanceDetectionTime (0.5) of it is seen, and stands (0x9E0DB9)
        int waited = 0;
        for (int i = 0; i < 20; ++i)
        {
            ASSERT_EQ(follower.update(actor, 0.05f, frame), Result::Moving);
            if (frame.mMovement[1] == 0.f)
                ++waited;
        }
        // waiting it looks ahead with (0, 1, 0) (0x9E5C1C): one that walks away faster than that leaves its cone, and
        // the wait ends after fAvoidanceMinWaitTime
        EXPECT_GE(waited, 5);
        EXPECT_LT(waited, 20);
        // its follower is not waited for (0x8BC7D0)
        Follower second;
        actor.mOthers[0].mFollowsMe = true;
        ASSERT_EQ(second.start({ at(0, 0), at(0, 400) }, Start{}, actor), Result::Moving);
        ASSERT_EQ(second.update(actor, 0.05f, frame), Result::Moving);
        EXPECT_GT(frame.mMovement[1], 0.f);
    }

    TEST(FalloutScriptPathFollowerTest, the_eye_is_the_weapon_node_or_where_the_shot_leaves_as_nv_0x9a8050)
    {
        using Nodes = std::vector<std::string>;
        EXPECT_EQ(eyeNodes(false, -1, false, ""), Nodes{ "Weapon" }); // bare hands
        EXPECT_EQ(eyeNodes(true, 1, false, ""), Nodes{}); // melee: where it stands
        EXPECT_EQ(eyeNodes(true, -1, false, ""), Nodes{}); // a record without DNAM reads type 0
        EXPECT_EQ(eyeNodes(true, 11, false, ""), Nodes{ "Weapon" }); // a mine
        EXPECT_EQ(eyeNodes(true, 5, false, "Barrel"), (Nodes{ "ProjectileNode", "##ProjectileNode" }));
        EXPECT_EQ(eyeNodes(true, 5, true, "Barrel"), (Nodes{ "Barrel", "##ProjectileNode" }));
        EXPECT_EQ(eyeNodes(true, 9, true, ""), (Nodes{ "ProjectileNode", "##ProjectileNode" }));
    }

    TEST(FalloutScriptPathFollowerTest, the_point_along_the_arc_follows_0x6E8790)
    {
        // tangents along a straight line make the curve the line itself
        std::vector<NavMeshSearch::WayPoint> path{ at(0, 0), at(100, 0), at(200, 0) };
        for (NavMeshSearch::WayPoint& point : path)
            point.mTangent = { 100.f, 0.f, 0.f };
        // the rest after the first segment is found on the second, within 10 of the straight distance
        EXPECT_NEAR(alongArc(path, 0.f, 150.f)[0], 150.f, 10.f);
        // beyond the path's length: its last point
        EXPECT_FLOAT_EQ(alongArc(path, 0.f, 250.f)[0], 200.f);
        // within the tolerance of 10: the point it starts from
        EXPECT_FLOAT_EQ(alongArc(path, 0.f, 5.f)[0], 0.f);
        EXPECT_FLOAT_EQ(alongArc(path, 0.5f, 5.f)[0], 50.f);
        // a start at or past the last point, and a path of one point: the last point; no point, the zero vector
        EXPECT_FLOAT_EQ(alongArc(path, 2.f, 50.f)[0], 200.f);
        EXPECT_FLOAT_EQ(alongArc({ at(7, 0) }, 0.f, 50.f)[0], 7.f);
        EXPECT_FLOAT_EQ(alongArc({}, 0.f, 50.f)[0], 0.f);
    }
}
