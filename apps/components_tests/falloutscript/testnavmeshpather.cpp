#include <components/falloutscript/navmeshpather.hpp>

#include <gtest/gtest.h>

#include <cmath>
#include <limits>

namespace
{
    using namespace FalloutScript;
    using NavMeshPather::Spot;
    using NavMeshSearch::Mesh;
    using NavMeshSearch::Point;
    using NavMeshSearch::Triangle;

    // A grid of squares of 100 units, two triangles each, in one square of the mesh's grid
    Mesh grid(std::uint32_t id, int width, int height)
    {
        Mesh mesh;
        mesh.mId = id;
        const auto corner = [&](int x, int y) { return static_cast<std::uint16_t>(y * (width + 1) + x); };
        for (int y = 0; y <= height; ++y)
            for (int x = 0; x <= width; ++x)
                mesh.mVertices.push_back({ x * 100.f, y * 100.f, 0.f });
        const auto first = [&](int x, int y) { return static_cast<std::uint16_t>(2 * (y * width + x)); };
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
            {
                Triangle a;
                a.mVertices = { corner(x, y), corner(x + 1, y), corner(x + 1, y + 1) };
                a.mEdges = { y > 0 ? static_cast<std::uint16_t>(first(x, y - 1) + 1) : std::uint16_t(0xffff),
                    x + 1 < width ? static_cast<std::uint16_t>(first(x + 1, y) + 1) : std::uint16_t(0xffff),
                    static_cast<std::uint16_t>(first(x, y) + 1) };
                Triangle b;
                b.mVertices = { corner(x, y), corner(x + 1, y + 1), corner(x, y + 1) };
                b.mEdges = { first(x, y), y + 1 < height ? first(x, y + 1) : std::uint16_t(0xffff),
                    x > 0 ? first(x - 1, y) : std::uint16_t(0xffff) };
                mesh.mTriangles.push_back(a);
                mesh.mTriangles.push_back(b);
            }
        mesh.mGrid.mDivisor = 1;
        mesh.mGrid.mCellX = width * 100.f;
        mesh.mGrid.mCellY = height * 100.f;
        mesh.mGrid.mMin = { 0.f, 0.f, 0.f };
        mesh.mGrid.mMax = { width * 100.f, height * 100.f, 0.f };
        mesh.mGrid.mCells.resize(1);
        for (std::size_t t = 0; t < mesh.mTriangles.size(); ++t)
            mesh.mGrid.mCells[0].push_back(static_cast<std::uint16_t>(t));
        return mesh;
    }

    Spot spotAt(const Point& point)
    {
        Spot spot;
        spot.mPoint = point;
        spot.mCell = 1;
        spot.mInterior = 1;
        return spot;
    }

    // One cell (1) with one mesh on flat ground
    struct Fixture
    {
        Mesh mMesh;
        NavMeshRoute::Info mInfo;
        NavMeshPather::World mWorld;

        explicit Fixture(Mesh mesh)
            : mMesh(std::move(mesh))
        {
            mInfo.mId = mMesh.mId;
            mWorld.mMeshes = [this](std::uint32_t id) { return id == mMesh.mId ? &mMesh : nullptr; };
            mWorld.mInfos = [this](std::uint32_t id) { return id == mMesh.mId ? &mInfo : nullptr; };
            mWorld.mCandidates = [this](std::uint32_t cell) {
                return cell == 1 ? std::vector<NavMeshSearch::Candidate>{ { &mMesh, false } }
                                 : std::vector<NavMeshSearch::Candidate>{};
            };
            mWorld.mSpotAt = [](const Point& point, const Spot&) { return spotAt(point); };
            mWorld.mSpotOfMesh = [](std::uint32_t) { return spotAt({}); };
            mWorld.mNear = [this](const Spot&, float) { return std::vector<const Mesh*>{ &mMesh }; };
            mWorld.mLoaded = [this] { return std::vector<std::uint32_t>{ mMesh.mId }; };
            mWorld.mWater = [](std::uint32_t, const Point&) { return std::numeric_limits<float>::lowest(); };
            mWorld.mClear = [](const Point&, const Point&) { return true; };
            mWorld.mDown = [](const Point& from, float) { return Point{ from[0], from[1], 0.f }; };
            mWorld.mDoors = [](std::uint32_t) { return NavMeshSearch::Door::Open; };
            mWorld.mRouteDoors = [](std::uint32_t) { return std::optional<NavMeshRoute::Door>{}; };
            mWorld.mSpaceDoors = [](const NavMeshRoute::Space&) { return std::vector<NavMeshRoute::SpaceDoor>{}; };
        }

        Spot at(float x, float y) const { return spotAt({ x, y, 0.f }); }
    };

    // Two interior cells, 1 and 2, each with its mesh of the same number, both loaded; the door 77 in cell 1 leads to
    // cell 2 when `door` is set
    struct TwoCells
    {
        Mesh mMeshes[2] = { grid(1, 3, 1), grid(2, 3, 1) };
        NavMeshRoute::Info mInfos[2];
        NavMeshPather::World mWorld;

        explicit TwoCells(bool door)
        {
            for (std::uint32_t i = 0; i < 2; ++i)
                mInfos[i].mId = i + 1;
            const auto inCell = [](const Point& point, std::uint32_t cell) {
                Spot spot;
                spot.mPoint = point;
                spot.mCell = cell;
                spot.mInterior = cell;
                return spot;
            };
            const auto mesh
                = [this](std::uint32_t id) -> const Mesh* { return id == 1 || id == 2 ? &mMeshes[id - 1] : nullptr; };
            mWorld.mMeshes = mesh;
            mWorld.mInfos = [this](std::uint32_t id) -> const NavMeshRoute::Info* {
                return id == 1 || id == 2 ? &mInfos[id - 1] : nullptr;
            };
            mWorld.mCandidates = [mesh](std::uint32_t cell) {
                return mesh(cell) != nullptr ? std::vector<NavMeshSearch::Candidate>{ { mesh(cell), false } }
                                             : std::vector<NavMeshSearch::Candidate>{};
            };
            mWorld.mSpotAt = [inCell](const Point& point, const Spot& near) { return inCell(point, near.mInterior); };
            mWorld.mSpotOfMesh = [inCell](std::uint32_t id) { return inCell({}, id); };
            mWorld.mNear = [mesh](const Spot& spot, float) { return std::vector<const Mesh*>{ mesh(spot.mCell) }; };
            mWorld.mLoaded = [] { return std::vector<std::uint32_t>{ 1, 2 }; };
            mWorld.mWater = [](std::uint32_t, const Point&) { return std::numeric_limits<float>::lowest(); };
            mWorld.mClear = [](const Point&, const Point&) { return true; };
            mWorld.mDown = [](const Point& from, float) { return Point{ from[0], from[1], 0.f }; };
            mWorld.mDoors = [](std::uint32_t) { return NavMeshSearch::Door::Open; };
            mWorld.mRouteDoors = [](std::uint32_t) { return std::optional<NavMeshRoute::Door>{}; };
            mWorld.mSpaceDoors = [door](const NavMeshRoute::Space& space) {
                std::vector<NavMeshRoute::SpaceDoor> doors;
                if (door && space == NavMeshRoute::Space{ true, 1, 0 })
                {
                    NavMeshRoute::SpaceDoor d;
                    d.mDoor = 77;
                    d.mPosition = { 290.f, 50.f, 0.f };
                    d.mTarget = { true, 2, 0 };
                    d.mLanding = { 50.f, 50.f, 0.f };
                    d.mNear = { 250.f, 50.f, 0.f };
                    d.mPasses = true;
                    doors.push_back(d);
                }
                return doors;
            };
        }

        Spot at(float x, float y, std::uint32_t cell) const
        {
            Spot spot;
            spot.mPoint = { x, y, 0.f };
            spot.mCell = cell;
            spot.mInterior = cell;
            return spot;
        }
    };

    TEST(FalloutScriptNavMeshPatherTest, a_goal_in_another_cell_is_gone_to_through_its_teleport_door)
    {
        TwoCells cells(true);
        const auto path = NavMeshPather::findPath(cells.mWorld, {}, cells.at(20.f, 50.f, 1), cells.at(250.f, 50.f, 2));
        ASSERT_TRUE(path);
        // 0x6C9FC0: the first piece ends at the door, where one stands to use it, and its last point has the door
        ASSERT_GE(path->mPoints.size(), 2u);
        EXPECT_NEAR(path->mPoints.back().mLocation.mPoint[0], 250.f, 1.f);
        EXPECT_EQ(path->mPoints.back().mLocation.mPlace.mMesh, 1u);
        ASSERT_EQ(path->mDoors.size(), path->mPoints.size());
        EXPECT_EQ(path->mDoors.back(), 77u);
        EXPECT_FALSE(path->mPartial);
    }

    TEST(FalloutScriptNavMeshPatherTest, a_goal_in_another_cell_with_no_door_there_has_no_path)
    {
        TwoCells cells(false);
        EXPECT_FALSE(NavMeshPather::findPath(cells.mWorld, {}, cells.at(20.f, 50.f, 1), cells.at(250.f, 50.f, 2)));
    }

    TEST(FalloutScriptNavMeshPatherTest, a_place_off_the_one_mesh_of_its_cell_keeps_the_mesh_with_no_triangle)
    {
        Fixture fixture(grid(1, 3, 1));
        Spot off = fixture.at(150.f, 150.f);
        // 0x6DD7D6: true, the triangle stays 0xFFFF
        EXPECT_TRUE(NavMeshPather::resolve(fixture.mWorld, off));
        EXPECT_EQ(off.mMesh, 1u);
        EXPECT_FALSE(off.mTriangle);
        Spot on = fixture.at(150.f, 50.f);
        EXPECT_TRUE(NavMeshPather::resolve(fixture.mWorld, on));
        EXPECT_TRUE(on.mTriangle);
    }

    TEST(FalloutScriptNavMeshPatherTest, a_place_in_a_cell_not_loaded_takes_the_mesh_of_its_island)
    {
        // three meshes the data lists there and none loaded: 1 and 2 with islands of one triangle, 3 with none
        NavMeshRoute::Info infos[3];
        for (std::uint32_t i = 0; i < 3; ++i)
            infos[i].mId = i + 1;
        const auto island = [](float x) {
            NavMeshRoute::Info::Island result;
            result.mMin = { x, 0, 0 };
            result.mMax = { x + 100, 100, 10 };
            result.mVertices = { { x, 0, 0 }, { x + 100, 0, 0 }, { x, 100, 10 } };
            result.mTriangles = { { 0, 1, 2 } };
            return result;
        };
        infos[0].mIsland = island(0);
        infos[1].mIsland = island(1000);
        NavMeshPather::World world;
        world.mMeshes = [](std::uint32_t) -> const Mesh* { return nullptr; };
        world.mInfos = [&](std::uint32_t id) -> const NavMeshRoute::Info* {
            return id >= 1 && id <= 3 ? &infos[id - 1] : nullptr;
        };
        world.mListed = [](const Spot&) { return std::vector<std::uint32_t>{ 1, 2, 3 }; };
        world.mWater = [](std::uint32_t, const Point&) { return std::numeric_limits<float>::lowest(); };
        const auto resolved = [&](const Point& point) -> std::uint32_t {
            Spot spot;
            spot.mPoint = point;
            spot.mWorld = 7;
            return NavMeshPather::resolve(world, spot) && !spot.mTriangle ? spot.mMesh : 0u; // no triangle: not loaded
        };
        EXPECT_EQ(resolved({ 1010, 10, 0 }), 2u); // over its triangle (0x69BEA0)
        EXPECT_EQ(resolved({ 1090, 90, 0 }), 2u); // in its box, off its triangle, 57 from its edge (0x69C070)
        EXPECT_EQ(resolved({ 1050, 300, 0 }), 3u); // 200 from both: the one with no island
        infos[2].mFlags = NavMeshRoute::InfoFlag_Unusable;
        Spot none;
        none.mPoint = { 1050, 300, 0 };
        EXPECT_FALSE(NavMeshPather::resolve(world, none)); // the exe reads before its list here
        // the island tests themselves
        EXPECT_TRUE(NavMeshRoute::onIsland(*infos[0].mIsland, { 50, 0, 5 })); // on an edge, within its height
        EXPECT_FALSE(NavMeshRoute::onIsland(*infos[0].mIsland, { 50, 0, 50 })); // in the box, too far over the plane
        EXPECT_FALSE(NavMeshRoute::onIsland(*infos[0].mIsland, { 90, 90, 0 }));
        EXPECT_NEAR(NavMeshRoute::distance2ToIsland(*infos[0].mIsland, { 10, 10, 3 }), 4.f, 1e-3f); // straight over
        EXPECT_NEAR(NavMeshRoute::distance2ToIsland(*infos[0].mIsland, { -30, 10, 1 }), 900.f, 1e-2f);
        NavMeshRoute::Info::Island box = *infos[0].mIsland;
        box.mVertices.clear();
        EXPECT_FLOAT_EQ(NavMeshRoute::distance2ToIsland(box, { 130, 50, 5 }), 900.f); // from the box alone
    }

    TEST(FalloutScriptNavMeshPatherTest, a_clear_straight_line_is_the_path)
    {
        Fixture fixture(grid(1, 3, 1));
        const auto path = NavMeshPather::findPath(fixture.mWorld, {}, fixture.at(20.f, 50.f), fixture.at(280.f, 50.f));
        ASSERT_TRUE(path);
        // the start (0x6CD542) and the goal chain (0x6CC318)
        ASSERT_EQ(path->mPoints.size(), 2u);
        EXPECT_FLOAT_EQ(path->mPoints[0].mLocation.mPoint[0], 20.f);
        EXPECT_FLOAT_EQ(path->mPoints[1].mLocation.mPoint[0], 280.f);
        EXPECT_FALSE(path->mPartial);
    }

    TEST(FalloutScriptNavMeshPatherTest, a_marked_triangle_on_the_line_sends_it_to_the_search_and_the_smoother)
    {
        Fixture fixture(grid(1, 3, 3));
        // the straight check does not go over a mark of a stuck actor (0x6CD60A)
        for (const std::uint16_t t : { 8, 9 })
            fixture.mMesh.mTriangles[t].mFlags |= NavMeshSearch::Flag_Stuck;
        const auto path
            = NavMeshPather::findPath(fixture.mWorld, {}, fixture.at(20.f, 150.f), fixture.at(280.f, 150.f));
        ASSERT_TRUE(path);
        ASSERT_GE(path->mPoints.size(), 2u);
        EXPECT_FLOAT_EQ(path->mPoints.front().mLocation.mPoint[0], 20.f);
        EXPECT_FLOAT_EQ(path->mPoints.back().mLocation.mPoint[0], 280.f);
        EXPECT_FALSE(path->mPartial);
    }

    TEST(FalloutScriptNavMeshPatherTest, a_goal_just_off_the_mesh_ends_on_the_nearest_edge)
    {
        Fixture fixture(grid(1, 3, 1));
        // an actor thin enough for the smoother to get that near the edge
        NavMeshSearch::Request thin;
        thin.mRadius = 2.f;
        const auto path
            = NavMeshPather::findPath(fixture.mWorld, thin, fixture.at(20.f, 50.f), fixture.at(280.f, 110.f));
        ASSERT_TRUE(path);
        // 0x6CAEE4: the first candidate within the goal radius (25), a tenth of the way to its triangle's middle
        const Point& end = path->mPoints.back().mLocation.mPoint;
        EXPECT_LT(end[1], 100.f);
        EXPECT_LT(std::hypot(end[0] - 280.f, end[1] - 110.f), 25.f);
    }

    TEST(FalloutScriptNavMeshPatherTest, a_goal_far_off_the_mesh_is_reached_over_the_ground_when_the_rays_allow)
    {
        Fixture fixture(grid(1, 3, 1));
        const auto path = NavMeshPather::findPath(fixture.mWorld, {}, fixture.at(20.f, 50.f), fixture.at(250.f, 300.f));
        ASSERT_TRUE(path);
        // 0x6CB050 with 0x6E6320 mode 1: the goal chain is the goal and the snapped edge point, appended backwards
        EXPECT_FLOAT_EQ(path->mPoints.back().mLocation.mPoint[1], 300.f);
        // with every ray blocked there is no way
        fixture.mWorld.mClear = [](const Point&, const Point&) { return false; };
        EXPECT_FALSE(NavMeshPather::findPath(fixture.mWorld, {}, fixture.at(20.f, 50.f), fixture.at(250.f, 300.f)));
    }

    TEST(FalloutScriptNavMeshPatherTest, the_start_of_a_path_gets_a_tangent_along_the_start_heading)
    {
        Fixture fixture(grid(1, 3, 1));
        NavMeshSearch::Request request;
        request.mHasStartHeading = true;
        request.mStartHeading = std::acos(0.f); // east
        request.mHasHeading = true;
        request.mHeading = request.mStartHeading;
        const auto path
            = NavMeshPather::findPath(fixture.mWorld, request, fixture.at(20.f, 50.f), fixture.at(280.f, 50.f));
        ASSERT_TRUE(path);
        ASSERT_GE(path->mPoints.size(), 2u);
        // 0x6D99A0: 256 along the heading, less 1.2 radii (35)
        EXPECT_NEAR(path->mPoints.front().mTangent[0], 256.f - 42.f, 0.01f);
        EXPECT_NEAR(path->mPoints.front().mTangent[1], 0.f, 0.01f);
        // 0x6DA420 never runs here: the smoother's last arrival point (0x6B03CF) and the goal chain (0x6CC318) both
        // write the goal, so the last two points are not 64 apart (0x6CA408)
        EXPECT_FLOAT_EQ(path->mPoints[path->mPoints.size() - 2].mLocation.mPoint[0], 280.f);
        EXPECT_FLOAT_EQ(path->mPoints.back().mTangent[0], 0.f);
        // a heading back past the second point gives none (0x6DA156: the dot under -0.7)
        request.mHasHeading = false;
        request.mStartHeading = -request.mStartHeading;
        const auto back
            = NavMeshPather::findPath(fixture.mWorld, request, fixture.at(20.f, 50.f), fixture.at(280.f, 50.f));
        ASSERT_TRUE(back);
        EXPECT_FLOAT_EQ(back->mPoints.front().mTangent[0], 0.f);
    }

    TEST(FalloutScriptNavMeshPatherTest, a_walk_goes_over_a_door_when_it_enters_leaves_or_stays_on_its_triangles)
    {
        Fixture fixture(grid(1, 3, 1));
        for (const std::uint16_t t : { 2, 3 }) // the middle square
        {
            fixture.mMesh.mTriangles[t].mFlags |= NavMeshSearch::Flag_Door;
            fixture.mMesh.mDoors.emplace_back(t, 7u);
        }
        const auto crosses = [&](float fromX, float toX, std::uint32_t door) {
            return NavMeshPather::crossesDoor(fixture.mWorld, fixture.at(fromX, 50.f), { toX, 50.f, 0.f }, door);
        };
        // 0x9E26D0: into or out of the door's triangles
        EXPECT_TRUE(crosses(20.f, 280.f, 7));
        EXPECT_TRUE(crosses(150.f, 280.f, 7));
        EXPECT_FALSE(crosses(20.f, 280.f, 8));
        EXPECT_FALSE(crosses(220.f, 280.f, 7));
        // 0x9E25B6: a start on a door triangle counts for any door until a crossing is not on the door both sides
        EXPECT_TRUE(crosses(130.f, 180.f, 7));
        EXPECT_FALSE(crosses(130.f, 180.f, 8));
        EXPECT_TRUE(crosses(105.f, 110.f, 8));
    }
}
