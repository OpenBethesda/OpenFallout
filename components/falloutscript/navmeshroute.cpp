#include "navmeshroute.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <list>
#include <map>

namespace FalloutScript::NavMeshRoute
{
    namespace
    {
        float distance(const Point& a, const Point& b)
        {
            const float x = a[0] - b[0];
            const float y = a[1] - b[1];
            const float z = a[2] - b[2];
            return std::sqrt(x * x + y * y + z * z); // 0x439EF0, 0x457990
        }

        struct Node
        {
            float mG = 0.f; // +0
            float mH = 0.f; // +4
            const Info* mInfo = nullptr; // +8
            std::uint32_t mDoor = 0; // +0xC
            Node* mParent = nullptr; // +0x10
            bool mOpen = false;
        };
    }

    Found search(const Infos& infos, const Doors& doors, const Info& start, const Point& startPosition,
        const Info& goal, const Point& goalPosition, bool withDoors, bool ignoreLocks)
    {
        constexpr float estimateWeight = 0.1f; // the double at 0x101FFA0
        constexpr float doorPenalty = 409600.f; // 0x106C238
        constexpr float firstListFactor = 3.f; // the double at 0x1021928

        // Both in one world space (0x6B8CCF): only then the estimate is a distance
        const bool sameWorld = start.mWorld != 0 && start.mWorld == goal.mWorld;
        const auto position = [&](const Info* info) -> const Point& {
            if (info == &start)
                return startPosition;
            if (info == &goal)
                return goalPosition;
            return info->mCentre;
        };

        std::map<const Info*, Node> nodes;
        // One list in the order of g + h; a node goes before the first that costs as much or more (0x6B94E8 to
        // 0x6B94F0), and the head is taken (0x996CE0)
        std::list<Node*> open;
        const auto insert = [&](Node* node) {
            const float f = node->mG + node->mH;
            auto at
                = std::find_if(open.begin(), open.end(), [&](const Node* other) { return f <= other->mG + other->mH; });
            open.insert(at, node);
            node->mOpen = true;
        };
        const auto remove = [&](Node* node) {
            if (node->mOpen)
                open.remove(node);
            node->mOpen = false;
        };
        // 0x6B8FE0: a node of a mesh met before keeps its cost unless the new one is lower (0x6B9029); 2 when it is
        // not, 1 when it is lowered, 0 for a new node
        const auto reach = [&](const Info* info, float g, Node*& out) -> int {
            auto [it, inserted] = nodes.try_emplace(info);
            out = &it->second;
            if (!inserted)
            {
                if (!(g < out->mG))
                    return 2;
                remove(out);
                out->mG = g;
                return 1;
            }
            out->mG = g;
            return 0;
        };

        Node* first = &nodes[&start];
        first->mInfo = &start;
        first->mH = sameWorld ? distance(goalPosition, start.mCentre) * estimateWeight : 1.f; // 0x6B8CF8 to 0x6B8D45
        insert(first);

        Node* best = nullptr;
        Node* reached = nullptr;
        std::vector<Node*> children;
        while (!open.empty())
        {
            Node* current = open.front();
            open.pop_front();
            current->mOpen = false;
            if (best == nullptr)
                best = current; // 0x6B9210
            if (current->mInfo == &goal) // 0x6B8C20
            {
                reached = current;
                best = current;
                break;
            }

            // Expand, NV 0x6B8490
            children.clear();
            const Info& info = *current->mInfo;
            const float scale = std::clamp(1.f - 100.f * info.mCost, 0.1f, 1.f); // 0x6B84B3 to 0x6B84D9
            const auto estimate = [&](const Info* to) {
                return sameWorld ? distance(goalPosition, to->mCentre) * estimateWeight : 1.f; // 0x6B8634
            };
            const auto neighbours = [&](const std::vector<std::uint32_t>& list, float factor) {
                for (const std::uint32_t id : list)
                {
                    const Info* to = infos(id);
                    if (to == nullptr)
                        continue;
                    float cost = distance(position(&info), position(to)) * scale;
                    cost = cost * factor + current->mG; // 0x6B85EB to 0x6B85F4; the second list has no factor
                    Node* node = nullptr;
                    const int result = reach(to, cost, node);
                    if (result == 2)
                        continue;
                    if (result == 0)
                    {
                        node->mInfo = to;
                        node->mH = estimate(to);
                    }
                    node->mDoor = 0;
                    children.push_back(node);
                }
            };
            neighbours(info.mNeighbours, firstListFactor);
            neighbours(info.mNeighboursToo, 1.f); // 0x6B87A9
            if (withDoors || ignoreLocks) // 0x6B885D to 0x6B8873
            {
                for (const std::uint32_t id : info.mDoors)
                {
                    if (id == 0)
                        continue;
                    const std::optional<Door> door = doors(id);
                    if (!door)
                        continue;
                    float penalty = 0.f;
                    if (!door->mPasses && !ignoreLocks)
                        continue; // mode 0 (0x6B8958); mode 1 costs nothing more
                    if (door->mMinimalUse)
                        penalty = doorPenalty; // 0x6B8973
                    const Info* to = infos(door->mTarget);
                    if (to == nullptr || (to->mFlags & InfoFlag_Unusable) != 0) // 0x6B8A09, 0x6B8A1A
                        continue;
                    float cost = distance(door->mNear, position(&info)) + distance(position(to), door->mFar);
                    cost = cost * scale * firstListFactor + current->mG + penalty; // 0x6B8B36 to 0x6B8B7B
                    Node* node = nullptr;
                    const int result = reach(to, cost, node);
                    if (result == 2)
                        continue;
                    if (result == 0)
                    {
                        node->mInfo = to;
                        node->mH = sameWorld ? current->mH + current->mH : 1.f; // 0x6B8BD8 to 0x6B8BF3
                    }
                    node->mDoor = id;
                    children.push_back(node);
                }
            }

            // NV 0x6B92CF to 0x6B935C
            bool abort = false;
            for (Node* child : children)
            {
                remove(child);
                if (child == current->mParent)
                {
                    abort = true; // 0x6B92F7: the search ends without the goal
                    break;
                }
                child->mParent = current;
                insert(child);
                if (child->mH < best->mH)
                    best = child;
            }
            if (abort)
                break;
        }

        // 0x6B8F40 with a partial route, and 0x996AE0
        Found found;
        found.mReached = reached != nullptr;
        for (const Node* node = best; node != nullptr; node = node->mParent)
        {
            found.mInfos.push_back(node->mInfo);
            if (node->mParent != nullptr)
                found.mDoors.push_back(node->mDoor);
        }
        std::reverse(found.mInfos.begin(), found.mInfos.end());
        std::reverse(found.mDoors.begin(), found.mDoors.end());
        return found;
    }

    std::vector<RoutePoint> route(const Found& found, const Doors& doors, const Info& start, const Point& startPosition,
        const Info& goal, const Point& goalPosition)
    {
        using Kind = RoutePoint::Kind;
        std::vector<RoutePoint> points;
        points.push_back({ Kind::Location, startPosition, &start, 0 });
        if (found.mInfos.size() > 1) // 0x6C9611
        {
            const auto crossing = [&](std::size_t i) {
                const std::uint32_t id = found.mDoors[i];
                const std::optional<Door> door = doors(id);
                const Point nearSide = door ? door->mNear : Point{}; // the zero vector 0x11F426C
                const Point farSide = door ? door->mFar : Point{};
                points.push_back({ Kind::Door, nearSide, found.mInfos[i], id }); // 0x6C9A70
                points.push_back({ Kind::Landing, farSide, found.mInfos[i + 1], 0 }); // 0x6C99C0
            };
            if (found.mDoors[0] != 0) // 0x6C9677
                crossing(0);
            for (std::size_t i = 1; i + 1 < found.mInfos.size(); ++i) // 0x6C9748 to 0x6C9887
            {
                if (found.mDoors[i] != 0)
                    crossing(i);
                else
                    points.push_back({ Kind::Mesh, found.mInfos[i]->mCentre, found.mInfos[i], 0 }); // 0x6C9920
            }
        }
        points.push_back({ Kind::Location, goalPosition, &goal, 0 }); // 0x6C9899
        return points;
    }

    SpaceRoute searchSpaces(
        const SpaceDoors& doors, const Space& start, const Point& startPosition, const Space& goal, bool withDoors)
    {
        constexpr float doorPenalty = 409600.f; // 0x106C238
        struct SpaceNode
        {
            float mG = 0.f; // +0; the estimate +4 is always 1 (0x6F3D00, 0x6F3A35)
            Space mSpace; // +8 to +0x13
            SpaceDoor mDoor; // +0x14 and the landing +0x18
            SpaceNode* mParent = nullptr; // +0x24
            bool mOpen = false;
        };
        std::map<Space, SpaceNode> nodes;
        std::list<SpaceNode*> open;
        // The same list as the other searches (0x6F4390 to 0x6F43E0): with the estimate always 1, the order of g
        const auto insert = [&](SpaceNode* node) {
            auto at = std::find_if(
                open.begin(), open.end(), [&](const SpaceNode* other) { return node->mG + 1.f <= other->mG + 1.f; });
            open.insert(at, node);
            node->mOpen = true;
        };
        const auto remove = [&](SpaceNode* node) {
            if (node->mOpen)
                open.remove(node);
            node->mOpen = false;
        };

        SpaceNode* first = &nodes[start];
        first->mSpace = start;
        insert(first);
        SpaceNode* best = nullptr;
        SpaceNode* reached = nullptr;
        std::vector<SpaceNode*> children;
        while (!open.empty())
        {
            SpaceNode* current = open.front();
            open.pop_front();
            current->mOpen = false;
            if (best == nullptr)
                best = current;
            if (current->mSpace == goal) // 0x6F3B7A to 0x6F3BBA
            {
                reached = current;
                best = current;
                break;
            }
            children.clear();
            if (withDoors) // 0x6F3745 to 0x6F3764
            {
                // where one is in this space: where one came out of the last door, or the start (0x6F394A)
                const Point& from = current == first ? startPosition : current->mDoor.mLanding;
                for (const SpaceDoor& door : doors(current->mSpace))
                {
                    if (!door.mPasses)
                        continue; // mode2 0 (0x6F38C6)
                    const float penalty = door.mMinimalUse ? doorPenalty : 0.f; // 0x6F38FB to 0x6F391D
                    const float g = current->mG + distance(door.mPosition, from) + penalty; // 0x6F39E1 to 0x6F39EC
                    auto [it, inserted] = nodes.try_emplace(door.mTarget);
                    SpaceNode* node = &it->second;
                    if (!inserted)
                    {
                        if (!(g < node->mG)) // 0x6F3E79
                            continue;
                        remove(node);
                    }
                    node->mG = g;
                    node->mSpace = door.mTarget;
                    node->mDoor = door;
                    children.push_back(node);
                }
            }
            bool abort = false;
            for (SpaceNode* child : children) // 0x6F3FB0, the abort at 0x6F4127
            {
                remove(child);
                if (child == current->mParent)
                {
                    abort = true;
                    break;
                }
                child->mParent = current;
                insert(child);
            }
            if (abort)
                break;
        }

        // 0x6F4230; with every estimate 1 the nearest is the first node (a strictly lower estimate never comes)
        SpaceRoute found;
        found.mReached = reached != nullptr;
        for (const SpaceNode* node = best; node != nullptr; node = node->mParent)
        {
            found.mSpaces.push_back(node->mSpace);
            if (node->mParent != nullptr)
                found.mDoors.push_back(node->mDoor);
        }
        std::reverse(found.mSpaces.begin(), found.mSpaces.end());
        std::reverse(found.mDoors.begin(), found.mDoors.end());
        return found;
    }

    namespace
    {
        // NV 0x6B9CF0: over the triangle on the map (its edges inside), and from `h2` below to `h1` above its plane;
        // `dz` the height of the plane over the point
        bool overTriangle(const Point& a, const Point& b, const Point& c, const Point& p, float h1, float h2, float& dz)
        {
            const float d = (b[1] - c[1]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[1] - c[1]);
            if (d == 0.f)
                return false;
            const float w0 = ((b[1] - c[1]) * (p[0] - c[0]) + (c[0] - b[0]) * (p[1] - c[1])) / d;
            const float w1 = ((c[1] - a[1]) * (p[0] - c[0]) + (a[0] - c[0]) * (p[1] - c[1])) / d;
            const float w2 = 1.f - w0 - w1;
            if (w0 < 0.f || w1 < 0.f || w2 < 0.f)
                return false;
            const float z = w0 * a[2] + w1 * b[2] + w2 * c[2] - p[2];
            if (!(-h2 <= z && z <= h1)) // 0x6B9E4C to 0x6B9E70
                return false;
            dz = z;
            return true;
        }

        // NV 0x6B9C20: the point of the stretch a-b nearest p
        Point nearestOn(const Point& p, const Point& a, const Point& b)
        {
            const Point ab{ b[0] - a[0], b[1] - a[1], b[2] - a[2] };
            const float t = ab[0] * (p[0] - a[0]) + ab[1] * (p[1] - a[1]) + ab[2] * (p[2] - a[2]);
            if (t <= 0.f)
                return a;
            const float l2 = ab[0] * ab[0] + ab[1] * ab[1] + ab[2] * ab[2];
            if (t >= l2)
                return b;
            const float f = t / l2;
            return { a[0] + ab[0] * f, a[1] + ab[1] * f, a[2] + ab[2] * f };
        }
    }

    bool onIsland(const Info::Island& island, const Point& point)
    {
        for (int k = 0; k < 2; ++k) // 0x69BEAA to 0x69BF04: no slack on the map
            if (point[k] < island.mMin[k] || point[k] > island.mMax[k])
                return false;
        if (point[2] < island.mMin[2] - 180.f || point[2] > island.mMax[2] + 180.f) // 0x104ED58
            return false;
        if (island.mVertices.empty()) // 0x69BF4E
            return true;
        const float h = island.mMax[2] - island.mMin[2];
        float dz = 0.f;
        for (const auto& t : island.mTriangles)
            if (overTriangle(island.mVertices[t[0]], island.mVertices[t[1]], island.mVertices[t[2]], point, h, h, dz))
                return true;
        return false;
    }

    float distance2ToIsland(const Info::Island& island, const Point& point)
    {
        if (island.mVertices.empty()) // 0x69C28A: from the box, 0 inside it
        {
            float d2 = 0.f;
            for (int k = 0; k < 3; ++k)
            {
                float d = 0.f;
                if (point[k] < island.mMin[k])
                    d = point[k] - island.mMin[k];
                else if (point[k] > island.mMax[k])
                    d = point[k] - island.mMax[k];
                d2 += d * d;
            }
            return d2;
        }
        const float h = island.mMax[2] - island.mMin[2];
        float best = std::numeric_limits<float>::max(); // 0x69C08F
        for (const auto& t : island.mTriangles)
        {
            const Point* v[3] = { &island.mVertices[t[0]], &island.mVertices[t[1]], &island.mVertices[t[2]] };
            float dz = 0.f;
            if (overTriangle(*v[0], *v[1], *v[2], point, h, h, dz)) // 0x69C198: straight under or over it
                return dz * dz;
            for (int e = 0; e < 3; ++e) // 0x69C1CA to 0x69C268
            {
                const Point q = nearestOn(point, *v[e], *v[(e + 1) % 3]);
                const float d2 = (point[0] - q[0]) * (point[0] - q[0]) + (point[1] - q[1]) * (point[1] - q[1])
                    + (point[2] - q[2]) * (point[2] - q[2]);
                if (d2 < best)
                    best = d2;
            }
        }
        return best;
    }
}
