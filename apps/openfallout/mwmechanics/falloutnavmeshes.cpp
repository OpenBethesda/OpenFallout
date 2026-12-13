#include "falloutnavmeshes.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>

#include <components/debug/debuglog.hpp>

#include <components/esm4/loadcell.hpp>
#include <components/esm4/loadnavi.hpp>
#include <components/esm4/loadnavm.hpp>
#include <components/esm4/loadpwat.hpp>
#include <components/esm4/loadrefr.hpp>
#include <components/esm4/loadwrld.hpp>
#include <components/misc/convert.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/nif/data.hpp>
#include <components/nif/niffile.hpp>
#include <components/nif/node.hpp>
#include <components/resource/niffilemanager.hpp>
#include <components/resource/resourcesystem.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/world.hpp"
#include "../mwworld/cell.hpp"
#include "../mwworld/cellstore.hpp"
#include "../mwworld/esmstore.hpp"

namespace OFMechanics
{
    namespace NavMeshSearch = FalloutScript::NavMeshSearch;

    NavMeshSearch::Mesh toSearchMesh(const ESM4::NavMesh& record)
    {
        NavMeshSearch::Mesh mesh;
        mesh.mId = record.mId.toUint32();
        mesh.mVertices.reserve(record.mVertices.size());
        for (const ESM4::Vertex& v : record.mVertices)
            mesh.mVertices.push_back({ v.x, v.y, v.z });
        mesh.mTriangles.reserve(record.mTriangles.size());
        for (const ESM4::NavMesh::PathTriangle& t : record.mTriangles)
        {
            NavMeshSearch::Triangle triangle;
            triangle.mVertices = { t.vertices[0], t.vertices[1], t.vertices[2] };
            triangle.mEdges = { t.edges[0], t.edges[1], t.edges[2] };
            triangle.mFlags = t.flags; // NV 0x692FE7
            mesh.mTriangles.push_back(triangle);
        }
        for (const ESM4::NavMesh::ExtConnection& c : record.mExternal)
            mesh.mExternal.push_back({ c.navMesh, c.triangleIndex, c.unknown });
        const ESM4::NavMesh::TriangleGrid& g = record.mTriangleGrid;
        mesh.mGrid.mDivisor = g.divisor;
        mesh.mGrid.mCellX = g.cellX;
        mesh.mGrid.mCellY = g.cellY;
        mesh.mGrid.mMin = { g.minX, g.minY, g.minZ };
        mesh.mGrid.mMax = { g.maxX, g.maxY, g.maxZ };
        mesh.mGrid.mCells = g.cells;
        // A plugin's indices are not trusted: a triangle with a corner that is not there makes the mesh unusable, and
        // a link to a triangle or connection that is not there is no link
        for (NavMeshSearch::Triangle& triangle : mesh.mTriangles)
        {
            for (const std::uint16_t corner : triangle.mVertices)
                if (corner >= mesh.mVertices.size())
                {
                    Log(Debug::Warning) << "NavMesh " << std::hex << record.mId.toUint32() << std::dec
                                        << " has a triangle with a corner that is not there";
                    return NavMeshSearch::Mesh{ mesh.mId };
                }
            for (unsigned edge = 0; edge < 3; ++edge)
            {
                const bool external = (triangle.mFlags & (1u << edge)) != 0;
                const std::size_t count = external ? mesh.mExternal.size() : mesh.mTriangles.size();
                if (triangle.mEdges[edge] != 0xffff && triangle.mEdges[edge] >= count)
                {
                    triangle.mEdges[edge] = 0xffff;
                    triangle.mFlags &= ~(1u << edge);
                }
            }
        }
        for (std::vector<std::uint16_t>& square : mesh.mGrid.mCells)
            std::erase_if(square, [&](std::uint16_t t) { return t >= mesh.mTriangles.size(); });
        return mesh;
    }

    void FalloutNavMeshes::update(
        const OFWorld::ESMStore& store, const std::set<OFWorld::CellStore*, std::less<>>& cells)
    {
        if (!mIndexed)
        {
            for (const ESM4::NavMesh& record : store.get<ESM4::NavMesh>())
            {
                mByCell[record.mCell].push_back(&record);
                // its NVMI and NVCI (NV 0x6B4B50, 0x6B51A0)
                const ESM4::Navigation::FalloutInfo* data = store.get<ESM4::Navigation>().search(record.mId);
                if (data == nullptr)
                    continue;
                FalloutScript::NavMeshRoute::Info& info = mInfos[record.mId.toUint32()];
                info.mId = record.mId.toUint32();
                info.mFlags = data->mFlags;
                info.mSpace = data->mSpace.toUint32();
                // the world space it is in (0x690800: +0x1C as a TESWorldSpace), 0 in an interior
                if (store.get<ESM4::World>().search(ESM::RefId(data->mSpace)) != nullptr)
                    info.mWorld = data->mSpace.toUint32();
                info.mCentre = { data->mCentre[0], data->mCentre[1], data->mCentre[2] };
                info.mCost = data->mCost;
                for (const ESM::FormId& id : data->mNeighbours)
                    info.mNeighbours.push_back(id.toUint32());
                for (const ESM::FormId& id : data->mNeighboursToo)
                    info.mNeighboursToo.push_back(id.toUint32());
                for (const ESM::FormId& id : data->mDoors)
                    info.mDoors.push_back(id.toUint32());
                if (data->mIsland)
                {
                    const ESM4::Navigation::FalloutInfo::Island& from = *data->mIsland;
                    FalloutScript::NavMeshRoute::Info::Island& island = info.mIsland.emplace();
                    island.mMin = { from.mMin[0], from.mMin[1], from.mMin[2] };
                    island.mMax = { from.mMax[0], from.mMax[1], from.mMax[2] };
                    island.mVertices.assign(from.mVertices.begin(), from.mVertices.end());
                    // a triangle with a corner past the vertices would read past them in the game too; it is left out
                    for (const auto& t : from.mTriangles)
                        if (t[0] < from.mVertices.size() && t[1] < from.mVertices.size()
                            && t[2] < from.mVertices.size())
                            island.mTriangles.push_back(t);
                }
            }
            // NV 0x6B7980: an exterior mesh under its world space and square, an interior one under its cell (key 0)
            const OFWorld::Store<ESM4::Navigation>& navigation = store.get<ESM4::Navigation>();
            for (const ESM::FormId id : navigation.order())
            {
                const auto info = mInfos.find(id.toUint32());
                if (info == mInfos.end())
                    continue;
                const std::uint32_t square = info->second.mWorld != 0 ? navigation.search(id)->mGrid : 0;
                mListed[{ info->second.mSpace, square }].push_back(info->first);
            }
            mIndexed = true;
        }
        std::set<ESM::FormId> active;
        for (const OFWorld::CellStore* cellStore : cells)
        {
            const OFWorld::Cell& cell = *cellStore->getCell();
            const ESM::FormId* id = cell.getId().getIf<ESM::FormId>();
            if (id == nullptr)
                continue;
            active.insert(*id);
            if (!mWaters.contains(*id))
                addWater(store, *cellStore, *id);
            if (mCells.contains(*id))
                continue;
            std::vector<std::uint32_t>& ids = mCells[*id];
            const auto found = mByCell.find(*id);
            if (found == mByCell.end())
                continue;
            for (const ESM4::NavMesh* record : found->second)
            {
                Loaded& loaded = mLoaded[record->mId.toUint32()];
                loaded.mMesh = toSearchMesh(*record);
                loaded.mCell = *id;
                if (cell.isExterior())
                {
                    loaded.mWorldspace = cell.getWorldSpace();
                    if (const ESM::FormId* world = loaded.mWorldspace.getIf<ESM::FormId>())
                        loaded.mWorld = world->toUint32();
                    loaded.mGridX = cell.getGridX();
                    loaded.mGridY = cell.getGridY();
                }
                // the closed doors mark it as they mark the others (marking a mesh again adds nothing, 0x699990)
                mMeshesAdded = true;
                loaded.mDisabled = (record->mFlags & 0x800) != 0; // NV 0x440DA0
                ids.push_back(loaded.mMesh.mId);
            }
        }
        for (auto it = mCells.begin(); it != mCells.end();)
        {
            if (active.contains(it->first))
            {
                ++it;
                continue;
            }
            for (const std::uint32_t mesh : it->second)
                mLoaded.erase(mesh);
            it = mCells.erase(it);
        }
        std::erase_if(mWaters, [&](const auto& entry) { return !active.contains(entry.first); });
    }

    NavMeshSearch::Meshes FalloutNavMeshes::meshes() const
    {
        return [this](std::uint32_t id) -> const NavMeshSearch::Mesh* {
            const auto found = mLoaded.find(id);
            return found != mLoaded.end() ? &found->second.mMesh : nullptr;
        };
    }

    NavMeshSearch::Mesh* FalloutNavMeshes::find(std::uint32_t id)
    {
        const auto found = mLoaded.find(id);
        return found != mLoaded.end() ? &found->second.mMesh : nullptr;
    }

    std::vector<std::uint32_t> FalloutNavMeshes::listed(const FalloutScript::NavMeshPather::Spot& spot) const
    {
        std::pair<std::uint32_t, std::uint32_t> key{ spot.mInterior, 0 };
        if (spot.mInterior == 0)
        {
            // NV 0x587440: the square of the point, x << 16 | (y & 0xFFFF), 0x7FFF7FFF when it is not a number
            const float x = spot.mPoint[0];
            const float y = spot.mPoint[1];
            key = { spot.mWorld,
                std::isfinite(x) && std::isfinite(y)
                    ? static_cast<std::uint32_t>(static_cast<std::int32_t>(x) >> 12) << 16
                        | (static_cast<std::uint32_t>(static_cast<std::int32_t>(y) >> 12) & 0xffffu)
                    : 0x7fff7fffu };
        }
        const auto found = mListed.find(key);
        return found != mListed.end() ? found->second : std::vector<std::uint32_t>{};
    }

    std::vector<NavMeshSearch::Candidate> FalloutNavMeshes::candidates(ESM::FormId cell) const
    {
        std::vector<NavMeshSearch::Candidate> result;
        const auto found = mCells.find(cell);
        if (found == mCells.end())
            return result;
        for (const std::uint32_t id : found->second)
        {
            const Loaded& loaded = mLoaded.at(id);
            result.push_back({ &loaded.mMesh, loaded.mDisabled });
        }
        return result;
    }

    bool FalloutNavMeshes::placedWater(
        const CellWater& cell, const FalloutScript::NavMeshSearch::Point& point, float& out) const
    {
        // 0x547260: an interior without the flag of water has none
        out = std::numeric_limits<float>::lowest();
        if (cell.mInterior && !cell.mFlag)
            return false;
        out = cell.mHeight;
        bool found = false;
        for (const FalloutScript::PlacedWater::Box& box : cell.mPlaced)
            if (FalloutScript::PlacedWater::holds(box, point[0], point[1]))
            {
                out = std::max(out, box.mHeight); // 0x54740C
                found = true;
            }
        return found;
    }

    float FalloutNavMeshes::waterAt(ESM::FormId cell, const FalloutScript::NavMeshSearch::Point& point) const
    {
        const auto found = mWaters.find(cell);
        if (found == mWaters.end())
            return std::numeric_limits<float>::lowest();
        const CellWater& water = found->second;
        float out = 0.f;
        if (placedWater(water, point, out)) // 0x45CBE3
            return out;
        if (water.mInterior) // 0x45CBFC
            return std::numeric_limits<float>::lowest();
        // 0x45CCCD to 0x45CD54: x outer, y inner, the loaded cells around but itself
        for (int x = water.mGridX - 1; x <= water.mGridX + 1; ++x)
            for (int y = water.mGridY - 1; y <= water.mGridY + 1; ++y)
                for (const auto& [id, other] : mWaters)
                    if (id != cell && !other.mInterior && other.mWorld == water.mWorld && other.mGridX == x
                        && other.mGridY == y && placedWater(other, point, out))
                        return out;
        return water.mHeight;
    }

    void FalloutNavMeshes::addWater(const OFWorld::ESMStore& store, const OFWorld::CellStore& cellStore, ESM::FormId id)
    {
        const OFWorld::Cell& cell = *cellStore.getCell();
        CellWater& water = mWaters[id];
        water.mInterior = !cell.isExterior();
        if (const ESM4::Cell* record = store.get<ESM4::Cell>().search(cell.getId()))
            water.mFlag = (record->mCellFlags & 0x02) != 0;
        // NV 0x5471E0: an exterior cell with the flag of water has its height of water or its world's
        if (cell.isExterior())
        {
            if (const ESM::FormId* world = cell.getWorldSpace().getIf<ESM::FormId>())
                water.mWorld = world->toUint32();
            water.mGridX = cell.getGridX();
            water.mGridY = cell.getGridY();
            if (cell.hasWater())
                water.mHeight = cell.getWaterHeight();
        }
        const OFWorld::Store<ESM4::PlaceableWater>& bases = store.get<ESM4::PlaceableWater>();
        for (const ESM4::Reference* reference : store.get<ESM4::Reference>().getByCell(cell.getId()))
        {
            // (0x5492B3: a reference whose base is a placeable water; one that is deleted or disabled has no 3D)
            if (reference == nullptr || (reference->mFlags & (ESM4::Rec_Deleted | ESM4::Rec_Disabled)) != 0)
                continue;
            const ESM4::PlaceableWater* base = bases.search(ESM::RefId(reference->mBaseObj));
            if (base == nullptr || base->mModel.empty())
                continue;
            const WaterModel& model = waterModel(base->mModel);
            if (!model.mFound)
                continue;
            // 0x56B2D0: the root takes the reference's place, turn and scale (0x56B91C, 0x56FA00, 0x56BB4E), and the
            // node is under it
            const ESM::Position& position = reference->mPos;
            const float scale = reference->mScale;
            const osg::Matrixf placed = osg::Matrixf::scale(osg::Vec3f(scale, scale, scale))
                * osg::Matrixf::rotate(Misc::Convert::makeOsgQuat(position))
                * osg::Matrixf::translate(position.asVec3());
            const osg::Matrixf node = model.mNode * placed;
            const osg::Vec3f translate = osg::Vec3f(0.f, 0.f, 0.f) * node;
            const osg::Vec3f middle = model.mChildCentre ? *model.mChildCentre * node : translate; // 0x57C04E
            // the node's world rotation as rows (osg keeps the images of the axes in its rows), and its scale
            const float nodeScale = node.getScale().x();
            FalloutScript::PlacedWater::Rotation rotation;
            for (int r = 0; r < 3; ++r)
                for (int col = 0; col < 3; ++col)
                    rotation[r][col] = static_cast<float>(node(col, r)) / nodeScale;
            water.mPlaced.push_back(FalloutScript::PlacedWater::box(rotation, { middle.x(), middle.y(), middle.z() },
                { model.mHalfExtents.x(), model.mHalfExtents.y(), model.mHalfExtents.z() }, nodeScale,
                position.pos[2]));
        }
    }

    const FalloutNavMeshes::WaterModel& FalloutNavMeshes::waterModel(const ESM::Path& path)
    {
        const std::string key(path.getNormalized().value());
        const auto [it, added] = mWaterModels.try_emplace(key);
        WaterModel& model = it->second;
        if (!added)
            return model;
        try
        {
            const Nif::NIFFilePtr file = OFBase::Environment::get().getResourceSystem()->getNifFileManager()->get(
                Misc::ResourceHelpers::correctMeshPath(path.getNormalized()));
            // 0x547343 to 0x54736E: the first child of the root, when it is a BSMultiBoundNode
            const auto* root = !file->mRoots.empty() ? dynamic_cast<const Nif::NiNode*>(file->mRoots.front()) : nullptr;
            if (root == nullptr || root->mChildren.empty() || root->mChildren[0].empty())
                return model;
            const auto* node = dynamic_cast<const Nif::BSMultiBoundNode*>(root->mChildren[0].getPtr());
            if (node == nullptr || node->mMultiBound.empty() || node->mMultiBound->mData.empty())
                return model;
            // the PWAT models of both games have a BSMultiBoundAABB (an OBB of the model or a sphere is not made by
            // 0x57BD80's casts at 0x57BE48 for a sphere; none is shipped)
            const auto* aabb = dynamic_cast<const Nif::BSMultiBoundAABB*>(node->mMultiBound->mData.getPtr());
            if (aabb == nullptr)
            {
                Log(Debug::Warning) << "Placed water " << key << " has no BSMultiBoundAABB: it holds no water";
                return model;
            }
            model.mFound = true;
            model.mNode = node->mTransform.toMatrix();
            model.mHalfExtents = aabb->mExtents;
            // 0x57C04E: with exactly one child, the centre of that child's world bound (its geometry's bound sphere)
            if (node->mChildren.size() == 1 && !node->mChildren[0].empty())
                if (const auto* geometry = dynamic_cast<const Nif::NiGeometry*>(node->mChildren[0].getPtr()))
                    if (!geometry->mData.empty())
                        model.mChildCentre
                            = geometry->mData->mBoundingSphere.center() * geometry->mTransform.toMatrix();
        }
        catch (const std::exception& e)
        {
            Log(Debug::Warning) << "Placed water " << key << " can not be read: " << e.what();
        }
        return model;
    }

    FalloutScript::NavMeshRoute::Infos FalloutNavMeshes::infos() const
    {
        return [this](std::uint32_t mesh) -> const FalloutScript::NavMeshRoute::Info* {
            const auto found = mInfos.find(mesh);
            return found != mInfos.end() ? &found->second : nullptr;
        };
    }

    FalloutScript::NavMeshPather::Spot FalloutNavMeshes::placeOf(std::uint32_t mesh) const
    {
        FalloutScript::NavMeshPather::Spot spot;
        const auto found = mLoaded.find(mesh);
        if (found == mLoaded.end())
        {
            // a mesh of a cell that is not loaded is in the space of its navigation data (NVMI +4)
            if (const auto info = mInfos.find(mesh); info != mInfos.end())
            {
                spot.mWorld = info->second.mWorld;
                spot.mInterior = info->second.mWorld == 0 ? info->second.mSpace : 0;
            }
            return spot;
        }
        spot.mCell = found->second.mCell.toUint32();
        spot.mWorld = found->second.mWorld;
        spot.mInterior = spot.mWorld == 0 ? spot.mCell : 0;
        return spot;
    }

    std::vector<const NavMeshSearch::Mesh*> FalloutNavMeshes::near(
        const FalloutScript::NavMeshPather::Spot& spot, float distance) const
    {
        std::vector<const NavMeshSearch::Mesh*> result;
        const Loaded* own = nullptr;
        for (const auto& [id, loaded] : mLoaded)
            if (loaded.mCell.toUint32() == spot.mCell)
                own = &loaded;
        if (own == nullptr)
            return result;
        constexpr float cellSize = 4096.f; // 0x1017A10
        constexpr float big = std::numeric_limits<float>::max();
        const NavMeshSearch::Point low{ spot.mPoint[0] - distance, spot.mPoint[1] - distance, -big };
        const NavMeshSearch::Point high{ spot.mPoint[0] + distance, spot.mPoint[1] + distance, big };
        for (const auto& [id, loaded] : mLoaded)
        {
            if (spot.mWorld == 0 || own->mWorld == 0)
            {
                if (loaded.mCell == own->mCell) // an interior: its own cell (0x425FD0)
                    result.push_back(&loaded.mMesh);
                continue;
            }
            if (loaded.mWorld != own->mWorld || std::abs(loaded.mGridX - own->mGridX) > 1
                || std::abs(loaded.mGridY - own->mGridY) > 1)
                continue;
            const NavMeshSearch::Point cellLow{ loaded.mGridX * cellSize, loaded.mGridY * cellSize, -big };
            const NavMeshSearch::Point cellHigh{ cellLow[0] + cellSize, cellLow[1] + cellSize, big };
            if (FalloutScript::NavMeshDoors::overlaps(cellLow, cellHigh, low, high)) // 0x6D93D0
                result.push_back(&loaded.mMesh);
        }
        return result;
    }

    bool FalloutNavMeshes::clearOfWalls(std::uint32_t mesh, const NavMeshSearch::Point& point, float radius) const
    {
        namespace NavMeshRoute = FalloutScript::NavMeshRoute;
        // 0x69AD00: loaded, and its data not marked not to be used (0x68F320)
        const auto usable = [this](std::uint32_t id) -> const Loaded* {
            const auto found = mLoaded.find(id);
            if (found == mLoaded.end())
                return nullptr;
            const auto info = mInfos.find(id);
            if (info != mInfos.end() && (info->second.mFlags & NavMeshRoute::InfoFlag_Unusable) != 0)
                return nullptr;
            return &found->second;
        };
        // 0x6D8DA5 to 0x6D8E2E: the location's own mesh first; none, nothing is tested and it is clear (0x6D976B)
        const Loaded* own = usable(mesh);
        if (own == nullptr)
            return true;
        std::vector<std::uint32_t> list{ mesh };
        // 0x6D8E45 to 0x6D90D1: the meshes the lists of each one in the list name (NVCI, info +0x24 then +0x34), each
        // once, loaded, with a cell, in the location's interior cell or else its world space, and whose box meets the
        // square round the point on the map (0x6D93D0, strictly)
        for (std::size_t i = 0; i < list.size(); ++i)
        {
            const auto info = mInfos.find(list[i]);
            if (info == mInfos.end())
                continue;
            for (const std::vector<std::uint32_t>* names : { &info->second.mNeighbours, &info->second.mNeighboursToo })
                for (const std::uint32_t id : *names)
                {
                    const Loaded* other = id != 0 ? usable(id) : nullptr;
                    if (other == nullptr || std::find(list.begin(), list.end(), id) != list.end()
                        || other->mCell.isZeroOrUnset())
                        continue;
                    if (own->mWorld == 0 ? other->mCell != own->mCell : other->mWorld != own->mWorld)
                        continue;
                    const FalloutScript::NavMeshSearch::Grid& grid = other->mMesh.mGrid;
                    if (grid.mMax[0] > point[0] - radius && grid.mMin[0] < point[0] + radius
                        && grid.mMax[1] > point[1] - radius && grid.mMin[1] < point[1] + radius)
                        list.push_back(id);
                }
        }
        for (const std::uint32_t id : list)
            if (NavMeshSearch::wallNear(mLoaded.at(id).mMesh, point, radius))
                return false;
        return true;
    }

    std::vector<std::uint32_t> FalloutNavMeshes::loadedMeshes() const
    {
        std::vector<std::uint32_t> result;
        for (const auto& [id, loaded] : mLoaded)
            result.push_back(id);
        return result;
    }

    void FalloutNavMeshes::setDoor(std::uint32_t door, ESM::FormId cell, const ESM::RefId& worldspace,
        const std::vector<FalloutScript::NavMeshDoors::Shape>& shapes, bool closed)
    {
        namespace NavMeshDoors = FalloutScript::NavMeshDoors;
        const auto marked = mDoorMarks.find(door);
        if (!closed)
        {
            if (marked == mDoorMarks.end())
                return;
            for (const std::uint32_t id : marked->second)
                if (NavMeshSearch::Mesh* mesh = find(id))
                    NavMeshDoors::open(*mesh, door);
            mDoorMarks.erase(marked);
            return;
        }
        std::vector<std::uint32_t>& meshes = mDoorMarks[door];
        constexpr float cellSize = 4096.f; // 0x1017A10
        constexpr float big = std::numeric_limits<float>::max();
        for (const NavMeshDoors::Shape& shape : shapes)
        {
            // NV 0x6C1EA0: an interior's own cell; outside, the loaded cells around the one under the body that its
            // box is over
            const int gx = static_cast<int>(shape.mOrigin[0]) >> 12;
            const int gy = static_cast<int>(shape.mOrigin[1]) >> 12;
            for (auto& [id, loaded] : mLoaded)
            {
                if (worldspace.empty() ? loaded.mCell != cell : loaded.mWorldspace != worldspace)
                    continue;
                if (!worldspace.empty())
                {
                    if (std::abs(loaded.mGridX - gx) > 1 || std::abs(loaded.mGridY - gy) > 1)
                        continue;
                    const NavMeshSearch::Point low{ loaded.mGridX * cellSize, loaded.mGridY * cellSize, -big };
                    const NavMeshSearch::Point high{ low[0] + cellSize, low[1] + cellSize, big };
                    if (!NavMeshDoors::overlaps(low, high, shape.mWorldMin, shape.mWorldMax))
                        continue;
                }
                // NV 0x6C2050: the meshes whose grid's box, 128 higher, it overlaps
                NavMeshSearch::Point top = loaded.mMesh.mGrid.mMax;
                top[2] += 128.f; // 0x102E430
                if (!NavMeshDoors::overlaps(loaded.mMesh.mGrid.mMin, top, shape.mWorldMin, shape.mWorldMax))
                    continue;
                NavMeshDoors::close(loaded.mMesh, door, shape);
                if (std::find(meshes.begin(), meshes.end(), id) == meshes.end())
                    meshes.push_back(id);
            }
        }
    }
}
