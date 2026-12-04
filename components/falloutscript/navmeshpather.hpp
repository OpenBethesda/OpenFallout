#ifndef OPENFALLOUT_COMPONENTS_FALLOUTSCRIPT_NAVMESHPATHER_H
#define OPENFALLOUT_COMPONENTS_FALLOUTSCRIPT_NAVMESHPATHER_H

#include "navmeshroute.hpp"
#include "navmeshsmoother.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

/// The pather of the executables (FalloutNV.exe, the object of 0x6C8D30, run from 0x6C8E10): from a path request to
/// the points an actor walks. The coarse route over the navigation data (NavMeshRoute), then the stretches of it in
/// loaded cells, each with its ends put on the meshes, a straight look first, the search over the triangles (up to
/// the request's number of times, each time with more meshes and the narrow edges of the last try avoided) and the
/// smoother along them
namespace FalloutScript::NavMeshPather
{
    using NavMeshSearch::Candidate;
    using NavMeshSearch::Mesh;
    using NavMeshSearch::Point;
    using NavMeshSearch::Request;
    using NavMeshSearch::WayPoint;

    /// A place as the pather carries it (NV PathingLocation, 0x28 bytes)
    struct Spot
    {
        Point mPoint{}; // +4
        /// +0x1C: its cell (for a place outside, the exterior cell under it); 0 when that is not loaded
        std::uint32_t mCell = 0;
        /// The world space of a place outside, 0 inside (0x6DD4F0)
        std::uint32_t mWorld = 0;
        /// The interior cell of a place inside, loaded or not (0x441110); 0 outside
        std::uint32_t mInterior = 0;
        /// +0x10: the mesh it is on (its NavMeshInfo); 0 while not known
        std::uint32_t mMesh = 0;
        /// +0x24, none for 0xFFFF
        std::optional<std::uint16_t> mTriangle;
    };

    /// What the pather reads of the world
    struct World
    {
        NavMeshSearch::Meshes mMeshes;
        NavMeshRoute::Infos mInfos;
        /// The meshes of a loaded cell (NV PathingLocation 0x6DD280)
        std::function<std::vector<Candidate>(std::uint32_t cell)> mCandidates;
        /// The meshes the navigation data lists for a place whose cell is not loaded (NV 0x6DD280, 0x6B7850,
        /// 0x6B78B0), in the order it lists them: outside, those of the square of 4096 under the point in its world
        /// space; inside, those of its cell
        std::function<std::vector<std::uint32_t>(const Spot& spot)> mListed;
        /// A place at a point, with its cell and world space and no mesh (NV 0x6DD280), `near` a place it is by
        std::function<Spot(const Point& point, const Spot& near)> mSpotAt;
        /// The cell and world space of a mesh, the cell 0 when it is not loaded
        std::function<Spot(std::uint32_t mesh)> mSpotOfMesh;
        /// The meshes of the cells around a place within a distance (NV 0x6D8A00: an interior's own; outside, the
        /// cells of the 3 by 3 around it whose square meets the place's square of that distance)
        std::function<std::vector<const Mesh*>(const Spot& spot, float distance)> mNear;
        /// Every mesh of the loaded cells (NV 0x6D91D0)
        std::function<std::vector<std::uint32_t>()> mLoaded;
        /// The height of the water at a point of a cell (NV 0x45CBC0)
        std::function<float(std::uint32_t cell, const Point& point)> mWater;
        /// A ray of the pather (NV 0x6E6C00, the filter 0x00030026) from one point to another hits nothing
        std::function<bool(const Point& from, const Point& to)> mClear;
        /// Where a ray of the pather straight down from a point for a length hits, if it does
        std::function<std::optional<Point>(const Point& from, float length)> mDown;
        NavMeshSearch::DoorRule mDoors;
        NavMeshRoute::Doors mRouteDoors;
        /// The teleport doors of a space for TeleportDoorSearch (0x6F36D0)
        NavMeshRoute::SpaceDoors mSpaceDoors;
    };

    /// The points of a path (NV path object +0x20, 0x3C bytes each), with the door each one is tagged with (+0x38,
    /// 0x6CC560; 0 for none)
    struct Path
    {
        std::vector<WayPoint> mPoints;
        std::vector<std::uint32_t> mDoors;
        /// +0x30: the doors on the triangles of the ways of the smoother (0x6AD770), read by 0x9E2660
        std::vector<std::uint32_t> mDoorRefs;
        /// +0x40: the path stops short of the goal (setter 0x6C9FA0)
        bool mPartial = false;
    };

    /// Asked at a crossing of a walk from one triangle to the next (NV 0x6D74C0's filter, 0x6D763E): no stops it
    using Crossing = std::function<bool(const NavMeshSearch::Place& from, const NavMeshSearch::Place& to)>;

    /// NV 0x6D7490: the walk on the map from a place to a point; true when nothing stops it before the triangle that
    /// holds the point. `out` gets where it stopped (0x6D74C0's outLoc)
    bool walk(const World& world, const Spot& from, const Point& to, Spot* out, const Crossing& filter);

    /// NV 0x6DD6F0: the mesh of a place and, when there is one, its triangle under the place; false when it is on no
    /// usable mesh
    bool resolve(const World& world, Spot& spot);

    /// NV 0x9E2690 with 0x6D7490: a walk from a place to a point goes over the triangles of a door (0x1000, the door
    /// of mesh +0x68): it starts on one of any door (0x9E25B6), or a crossing has the door on one side only
    /// (0x9E26D0 sets +8 or +9), or every crossing has it on both sides
    bool crossesDoor(const World& world, const Spot& from, const Point& to, std::uint32_t door);

    /// NV 0x6C8E10 with 0x6C8F50 and 0x6CA0E0: the path from `start` to `goal`, or nothing. With `complete`, a search
    /// that fails keeps the points it made (0x6CA191: the earlier segments stay) and `complete` tells which it was.
    std::optional<Path> findPath(
        const World& world, const Request& request, Spot start, Spot goal, bool* complete = nullptr);
}

#endif
