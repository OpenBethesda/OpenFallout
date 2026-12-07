#include "havokshape.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <numeric>
#include <tuple>

#include <BulletCollision/CollisionShapes/btBoxShape.h>
#include <BulletCollision/CollisionShapes/btBvhTriangleMeshShape.h>
#include <BulletCollision/CollisionShapes/btConvexHullShape.h>
#include <BulletCollision/CollisionShapes/btTriangleMesh.h>
#include <LinearMath/btConvexHullComputer.h>

#include <components/misc/convert.hpp>
#include <components/nif/data.hpp>
#include <components/nif/niffile.hpp>
#include <components/nif/node.hpp>
#include <components/nif/physics.hpp>
#include <components/resource/bulletshape.hpp>

namespace NifBullet
{
    namespace
    {
        // Havok shapes nest (a MOPP tree around a list around boxes), but not deeply
        constexpr int sMaxShapeDepth = 16;

        // Layers of Fallout 3 and New Vegas (`Fallout3Layer` of nif.xml)
        enum HavokLayer : std::uint8_t
        {
            Layer_Weapon = 5,
            Layer_Projectile = 6,
            Layer_Spell = 7,
            Layer_Biped = 8,
            Layer_Water = 11,
            Layer_Trigger = 12,
            Layer_Trap = 14,
            Layer_NonCollidable = 15,
            Layer_CloudTrap = 16,
            Layer_Portal = 18,
            Layer_DebrisSmall = 19,
            Layer_DebrisLarge = 20,
            Layer_AcousticSpace = 21,
            Layer_ActorZone = 22,
            Layer_ProjectileZone = 23,
            Layer_GasTrap = 24,
            Layer_ShellCasing = 25,
            Layer_DeadBiped = 29,
            Layer_CharController = 30,
            Layer_AvoidBox = 31,
            Layer_CameraSphere = 33,
            Layer_DoorDetection = 34,
            Layer_CameraPick = 35,
            Layer_ItemPick = 36,
            Layer_LineOfSight = 37,
            Layer_PathPick = 38,
            Layer_CustomPick1 = 39,
            Layer_CustomPick2 = 40,
            Layer_SpellExplosion = 41,
            Layer_DroppingPick = 42,
            Layer_Null = 43,
        };

        // The flag of a filter that turns the collision of a body or of a part of it off
        constexpr std::uint8_t sNoCollisionFlag = 0x40;

        btVector3 toBullet(const osg::Vec4f& value, float scale)
        {
            return btVector3(value.x() * scale, value.y() * scale, value.z() * scale);
        }

        // The hull of some points as a triangle mesh: the navigation mesh builder and the copies of collision shapes
        // know boxes and triangle meshes, so a convex hull is made into one, which costs nothing for a static object.
        // Null for points that make no hull.
        std::unique_ptr<btCollisionShape> makeConvexHullShape(const std::vector<btVector3>& points)
        {
            if (points.size() < 4)
                return nullptr;

            btConvexHullComputer hull;
            hull.compute(points[0].m_floats, sizeof(btVector3), static_cast<int>(points.size()), 0.f, 0.f);

            auto mesh = std::make_unique<btTriangleMesh>();
            for (int face = 0; face < hull.faces.size(); ++face)
            {
                // A face is a ring of edges, which a fan of triangles from its first vertex covers
                const btConvexHullComputer::Edge* edge = &hull.edges[hull.faces[face]];
                const int first = edge->getSourceVertex();
                int second = edge->getTargetVertex();
                edge = edge->getNextEdgeOfFace();
                int third = edge->getTargetVertex();
                while (third != first)
                {
                    mesh->addTriangle(hull.vertices[first], hull.vertices[second], hull.vertices[third]);
                    edge = edge->getNextEdgeOfFace();
                    second = third;
                    third = edge->getTargetVertex();
                }
            }

            if (mesh->getNumTriangles() == 0)
                return nullptr;

            auto shape = std::make_unique<Resource::TriangleMeshShape>(mesh.get(), true);
            std::ignore = mesh.release();
            return shape;
        }

        // Points on a sphere, as the corners, the middles of the edges and the middles of the faces of a cube (26
        // directions), which a hull makes into a sphere that is near enough for something that is only to be walked
        // into. A radius that is not above 0 adds nothing.
        void addSpherePoints(std::vector<btVector3>& points, const btVector3& centre, float radius)
        {
            if (!(radius > 0.f))
                return;
            for (int x = -1; x <= 1; ++x)
                for (int y = -1; y <= 1; ++y)
                    for (int z = -1; z <= 1; ++z)
                        if (x != 0 || y != 0 || z != 0)
                            points.push_back(centre + btVector3(x, y, z).normalized() * radius);
        }

        std::unique_ptr<btCollisionShape> makeCapsuleShape(const Nif::bhkCapsuleShape& capsule)
        {
            // The radius of each end is its own; the one of the convex shape is the same in the files that I know of
            const float radius1 = capsule.mRadius1 > 0.f ? capsule.mRadius1 : capsule.mRadius;
            const float radius2 = capsule.mRadius2 > 0.f ? capsule.mRadius2 : capsule.mRadius;

            std::vector<btVector3> points;
            points.reserve(52);
            addSpherePoints(points,
                btVector3(capsule.mPoint1.x(), capsule.mPoint1.y(), capsule.mPoint1.z()) * sHavokScale,
                radius1 * sHavokScale);
            addSpherePoints(points,
                btVector3(capsule.mPoint2.x(), capsule.mPoint2.y(), capsule.mPoint2.z()) * sHavokScale,
                radius2 * sHavokScale);
            return makeConvexHullShape(points);
        }

        std::unique_ptr<btCollisionShape> makeSphereShape(const Nif::bhkConvexShape& sphere)
        {
            std::vector<btVector3> points;
            points.reserve(26);
            addSpherePoints(points, btVector3(0, 0, 0), sphere.mRadius * sHavokScale);
            return makeConvexHullShape(points);
        }

        // The triangle strips of the data of a bhkNiTriStripsShape in one mesh. The vertices of an NiTriStripsData are
        // in game units already (only the packed data of a bhkPackedNiTriStripsShape is in Havok units), so only the
        // scale of the shape is applied. A data that has a filter that stops nothing is left out.
        std::unique_ptr<btCollisionShape> makeStripsShape(
            const Nif::bhkNiTriStripsShape& shape, std::vector<std::uint32_t>& keys)
        {
            osg::Vec3f scale(1.f, 1.f, 1.f);
            if (shape.mScale.x() > 0.f && shape.mScale.y() > 0.f && shape.mScale.z() > 0.f)
                scale = osg::Vec3f(shape.mScale.x(), shape.mScale.y(), shape.mScale.z());

            // The filters are for the data one by one; if they are not, all of the data is taken
            const bool hasFilters = shape.mHavokFilters.size() == shape.mData.size();

            auto mesh = std::make_unique<btTriangleMesh>();
            for (std::size_t i = 0; i < shape.mData.size(); ++i)
            {
                if (shape.mData[i].empty() || (hasFilters && !isSolidHavokFilter(shape.mHavokFilters[i])))
                    continue;

                const Nif::NiTriStripsData& data = shape.mData[i].get();
                std::vector<btVector3> vertices;
                vertices.reserve(data.mVertices.size());
                for (const osg::Vec3f& vertex : data.mVertices)
                    vertices.emplace_back(vertex.x() * scale.x(), vertex.y() * scale.y(), vertex.z() * scale.z());

                for (const std::vector<std::uint16_t>& strip : data.mStrips)
                {
                    // Each vertex after the second makes a triangle with the two before it, turned over every other
                    // time. Triangles that have a vertex twice, or a vertex that is not there, are left out.
                    for (std::size_t j = 2; j < strip.size(); ++j)
                    {
                        const std::uint16_t a = strip[j - 2];
                        const std::uint16_t b = strip[j - 1];
                        const std::uint16_t c = strip[j];
                        if (a == b || b == c || a == c || a >= vertices.size() || b >= vertices.size()
                            || c >= vertices.size())
                            continue;
                        if (j % 2 == 0)
                            mesh->addTriangle(vertices[a], vertices[b], vertices[c]);
                        else
                            mesh->addTriangle(vertices[a], vertices[c], vertices[b]);
                        // 0xCA68D0 reads only the data's number, in the top 12 bits
                        keys.push_back(static_cast<std::uint32_t>(i) << 20);
                    }
                }
            }

            if (mesh->getNumTriangles() == 0)
                return nullptr;

            auto result = std::make_unique<Resource::TriangleMeshShape>(mesh.get(), true);
            std::ignore = mesh.release();
            return result;
        }

        // The sub-parts of packed strips: on Fallout 3 and New Vegas those of the data (0xCA3F10), on Oblivion the
        // shape's
        const std::vector<Nif::hkSubPartData>& subPartsOf(const Nif::bhkPackedNiTriStripsShape& shape)
        {
            return shape.mData.empty() || shape.mData.get().mSubshapes.empty() ? shape.mSubshapes
                                                                               : shape.mData.get().mSubshapes;
        }

        std::unique_ptr<btCollisionShape> makePackedStripsShape(
            const Nif::bhkPackedNiTriStripsShape& shape, std::vector<std::uint32_t>& keys)
        {
            if (shape.mData.empty())
                return nullptr;

            const Nif::hkPackedNiTriStripsData& data = shape.mData.get();

            // The shape can scale the vertices of its data too; it is 1 in the files that I know of
            osg::Vec3f scale(1.f, 1.f, 1.f);
            if (shape.mScale.x() > 0.f && shape.mScale.y() > 0.f && shape.mScale.z() > 0.f)
                scale = osg::Vec3f(shape.mScale.x(), shape.mScale.y(), shape.mScale.z());

            std::vector<btVector3> vertices;
            vertices.reserve(data.mVertices.size());
            for (const osg::Vec3f& vertex : data.mVertices)
                vertices.emplace_back(vertex.x() * scale.x() * sHavokScale, vertex.y() * scale.y() * sHavokScale,
                    vertex.z() * scale.z() * sHavokScale);

            // The subshapes take the vertices one after the other and have filters of their own: what is in a layer
            // that is not solid, or has the flag for no collision, stops nothing, though the body does. Subshapes that
            // do not add up to the vertices are not read.
            std::vector<bool> solidVertices(vertices.size(), true);
            const std::size_t verticesInSubshapes
                = std::accumulate(data.mSubshapes.begin(), data.mSubshapes.end(), std::size_t(0),
                    [](std::size_t sum, const Nif::hkSubPartData& part) { return sum + part.mNumVertices; });
            if (!data.mSubshapes.empty() && verticesInSubshapes == vertices.size())
            {
                std::size_t first = 0;
                for (const Nif::hkSubPartData& part : data.mSubshapes)
                {
                    std::fill_n(
                        solidVertices.begin() + first, part.mNumVertices, isSolidHavokFilter(part.mHavokFilter));
                    first += part.mNumVertices;
                }
            }

            // 0xCA35D0 (getNextKey): the part of a triangle is the last one, stepping at most one part a triangle,
            // whose running count of vertices is above the triangle's first vertex (0xCA364F to 0xCA3655)
            const std::vector<Nif::hkSubPartData>& parts = subPartsOf(shape);
            std::uint32_t part = 0;
            std::uint64_t total = parts.empty() ? 0 : parts[0].mNumVertices;
            auto mesh = std::make_unique<btTriangleMesh>();
            for (std::size_t t = 0; t < data.mTriangles.size(); ++t)
            {
                const auto& indices = data.mTriangles[t].mTriangle;
                if (!(indices[0] < total))
                {
                    ++part;
                    if (part < parts.size())
                        total += parts[part].mNumVertices;
                }
                const std::uint32_t key = (part << 24) | static_cast<std::uint32_t>(t);
                if (std::ranges::any_of(indices, [&](std::uint16_t index) { return index >= vertices.size(); }))
                    continue;
                // A triangle is in the subshape that its first vertex is in
                if (!solidVertices[indices[0]])
                    continue;
                mesh->addTriangle(vertices[indices[0]], vertices[indices[1]], vertices[indices[2]]);
                keys.push_back(key);
            }

            if (mesh->getNumTriangles() == 0)
                return nullptr;

            auto result = std::make_unique<Resource::TriangleMeshShape>(mesh.get(), true);
            std::ignore = mesh.release();
            return result;
        }

        std::string convert(const Nif::bhkShape& shape, const osg::Matrixf& transform, std::vector<HavokPiece>& pieces,
            int depth, std::uint32_t key);
        std::string convertLeaf(const Nif::bhkShape& shape, const osg::Matrixf& transform,
            std::vector<HavokPiece>& pieces, int depth, std::uint32_t key);

        // All the shapes of a list; the first one that is not read ends it. A contact on a convex child has the child's
        // index for its key (the list's collidables, 0xCF5840)
        std::string convertAll(
            const Nif::bhkShapeList& shapes, const osg::Matrixf& transform, std::vector<HavokPiece>& pieces, int depth)
        {
            for (std::size_t i = 0; i < shapes.size(); ++i)
            {
                const auto& child = shapes[i];
                if (child.empty())
                    continue;
                std::string unsupported
                    = convert(child.get(), transform, pieces, depth + 1, static_cast<std::uint32_t>(i));
                if (!unsupported.empty())
                    return unsupported;
            }
            return {};
        }

        std::string convert(const Nif::bhkShape& shape, const osg::Matrixf& transform, std::vector<HavokPiece>& pieces,
            int depth, std::uint32_t key)
        {
            const std::size_t before = pieces.size();
            std::string result = convertLeaf(shape, transform, pieces, depth, key);
            for (std::size_t i = before; i < pieces.size(); ++i)
                if (pieces[i].mTriangleKeys.empty() && pieces[i].mKey == 0xFFFFFFFFu)
                    pieces[i].mKey = key;
            return result;
        }

        std::string convertLeaf(const Nif::bhkShape& shape, const osg::Matrixf& transform,
            std::vector<HavokPiece>& pieces, int depth, std::uint32_t key)
        {
            if (depth > sMaxShapeDepth)
                return "a shape nested too deeply";

            switch (shape.mRecordType)
            {
                case Nif::RC_bhkMoppBvTreeShape:
                {
                    const auto& mopp = static_cast<const Nif::bhkMoppBvTreeShape&>(shape);
                    if (mopp.mShape.empty())
                        return {};
                    return convert(mopp.mShape.get(), transform, pieces, depth + 1, key);
                }
                case Nif::RC_bhkListShape:
                    return convertAll(
                        static_cast<const Nif::bhkListShape&>(shape).mSubshapes, transform, pieces, depth);
                case Nif::RC_bhkConvexListShape:
                    // A list of convex shapes of one kind and material; its radius only rounds them
                    return convertAll(
                        static_cast<const Nif::bhkConvexListShape&>(shape).mSubShapes, transform, pieces, depth);
                case Nif::RC_bhkConvexTransformShape:
                {
                    // bhkTransformShape is the same record under another name. The matrix is read as OSG has it (the
                    // translation in its last row) and the translation is in Havok units like the rest.
                    const auto& transformShape = static_cast<const Nif::bhkConvexTransformShape&>(shape);
                    if (transformShape.mShape.empty())
                        return {};
                    osg::Matrixf local = transformShape.mTransform;
                    local.setTrans(local.getTrans() * sHavokScale);
                    // A bhkTransformShape (type 0xF) gives its child body the key 0; a bhkConvexTransformShape is a
                    // convex shape with no body of its own, so its key is its parent's
                    const std::uint32_t childKey = shape.mRecordName == "bhkTransformShape" ? 0u : key;
                    return convert(transformShape.mShape.get(), local * transform, pieces, depth + 1, childKey);
                }
                case Nif::RC_bhkBoxShape:
                {
                    // The extents of a box are its half extents
                    const auto& box = static_cast<const Nif::bhkBoxShape&>(shape);
                    pieces.push_back(
                        { std::make_unique<btBoxShape>(Misc::Convert::toBullet(box.mExtents * sHavokScale)),
                            transform });
                    return {};
                }
                case Nif::RC_bhkConvexVerticesShape:
                {
                    const auto& convex = static_cast<const Nif::bhkConvexVerticesShape&>(shape);
                    std::vector<btVector3> points;
                    points.reserve(convex.mVertices.size());
                    for (const osg::Vec4f& vertex : convex.mVertices)
                        points.push_back(toBullet(vertex, sHavokScale));
                    if (auto hull = makeConvexHullShape(points))
                        pieces.push_back({ std::move(hull), transform });
                    return {};
                }
                case Nif::RC_bhkPackedNiTriStripsShape:
                {
                    std::vector<std::uint32_t> keys;
                    if (auto strips
                        = makePackedStripsShape(static_cast<const Nif::bhkPackedNiTriStripsShape&>(shape), keys))
                        pieces.push_back({ std::move(strips), transform, 0xFFFFFFFFu, std::move(keys) });
                    return {};
                }
                case Nif::RC_bhkNiTriStripsShape:
                {
                    std::vector<std::uint32_t> keys;
                    if (auto strips = makeStripsShape(static_cast<const Nif::bhkNiTriStripsShape&>(shape), keys))
                        pieces.push_back({ std::move(strips), transform, 0xFFFFFFFFu, std::move(keys) });
                    return {};
                }
                case Nif::RC_bhkCapsuleShape:
                {
                    if (auto capsule = makeCapsuleShape(static_cast<const Nif::bhkCapsuleShape&>(shape)))
                        pieces.push_back({ std::move(capsule), transform });
                    return {};
                }
                case Nif::RC_bhkSphereShape:
                {
                    if (auto sphere = makeSphereShape(static_cast<const Nif::bhkConvexShape&>(shape)))
                        pieces.push_back({ std::move(sphere), transform });
                    return {};
                }
                default:
                    return shape.mRecordName.empty() ? "a shape of an unknown kind" : shape.mRecordName;
            }
        }
    }

    bool isSolidHavokLayer(std::uint8_t layer)
    {
        switch (layer)
        {
            case Layer_Weapon:
            case Layer_Projectile:
            case Layer_Spell:
            case Layer_Biped:
            case Layer_Water:
            case Layer_Trigger:
            case Layer_Trap:
            case Layer_NonCollidable:
            case Layer_CloudTrap:
            case Layer_Portal:
            case Layer_DebrisSmall:
            case Layer_DebrisLarge:
            case Layer_AcousticSpace:
            case Layer_ActorZone:
            case Layer_ProjectileZone:
            case Layer_GasTrap:
            case Layer_ShellCasing:
            case Layer_DeadBiped:
            case Layer_CharController:
            case Layer_AvoidBox:
            case Layer_CameraSphere:
            case Layer_DoorDetection:
            case Layer_CameraPick:
            case Layer_ItemPick:
            case Layer_LineOfSight:
            case Layer_PathPick:
            case Layer_CustomPick1:
            case Layer_CustomPick2:
            case Layer_SpellExplosion:
            case Layer_DroppingPick:
            case Layer_Null:
                return false;
            default:
                return true;
        }
    }

    bool isSolidHavokFilter(const Nif::HavokFilter& filter)
    {
        return (filter.mFlags & sNoCollisionFlag) == 0 && isSolidHavokLayer(filter.mLayer);
    }

    void makeMovable(HavokPiece& piece)
    {
        // Only the pieces made by makeConvexHullShape: a mesh of the file has a key for each triangle
        const auto* mesh = dynamic_cast<const btBvhTriangleMeshShape*>(piece.mShape.get());
        if (mesh == nullptr || !piece.mTriangleKeys.empty())
            return;
        auto hull = std::make_unique<btConvexHullShape>();
        const btStridingMeshInterface& data = *mesh->getMeshInterface();
        for (int part = 0; part < data.getNumSubParts(); ++part)
        {
            const unsigned char* vertices = nullptr;
            int count = 0;
            PHY_ScalarType type = PHY_FLOAT;
            int stride = 0;
            const unsigned char* indices = nullptr;
            int indexStride = 0;
            int faces = 0;
            PHY_ScalarType indexType = PHY_INTEGER;
            data.getLockedReadOnlyVertexIndexBase(
                &vertices, count, type, stride, &indices, indexStride, faces, indexType, part);
            for (int i = 0; i < count; ++i)
            {
                const unsigned char* at = vertices + static_cast<std::ptrdiff_t>(i) * stride;
                if (type == PHY_DOUBLE)
                {
                    const auto* point = reinterpret_cast<const double*>(at);
                    hull->addPoint(btVector3(btScalar(point[0]), btScalar(point[1]), btScalar(point[2])), false);
                }
                else
                {
                    const auto* point = reinterpret_cast<const float*>(at);
                    hull->addPoint(btVector3(point[0], point[1], point[2]), false);
                }
            }
            data.unLockReadOnlyVertexBase(part);
        }
        hull->recalcLocalAabb();
        piece.mShape = std::move(hull);
    }

    std::string convertHavokShape(
        const Nif::bhkShape& shape, const osg::Matrixf& transform, std::vector<HavokPiece>& pieces)
    {
        return convert(shape, transform, pieces, 0, 0xFFFFFFFFu);
    }

    namespace
    {
        std::optional<std::uint32_t> materialOf(const Nif::bhkShape& shape, int depth)
        {
            if (depth > sMaxShapeDepth)
                return std::nullopt;
            const auto firstOf = [depth](const Nif::bhkShapeList& shapes) -> std::optional<std::uint32_t> {
                for (const auto& child : shapes)
                    if (!child.empty())
                        if (const auto material = materialOf(child.get(), depth + 1))
                            return material;
                return std::nullopt;
            };
            switch (shape.mRecordType)
            {
                case Nif::RC_bhkMoppBvTreeShape:
                {
                    const auto& mopp = static_cast<const Nif::bhkMoppBvTreeShape&>(shape);
                    return mopp.mShape.empty() ? std::nullopt : materialOf(mopp.mShape.get(), depth + 1);
                }
                case Nif::RC_bhkListShape:
                {
                    const auto& list = static_cast<const Nif::bhkListShape&>(shape);
                    if (const auto material = firstOf(list.mSubshapes))
                        return material;
                    return list.mHavokMaterial.mMaterial;
                }
                case Nif::RC_bhkConvexListShape:
                    return firstOf(static_cast<const Nif::bhkConvexListShape&>(shape).mSubShapes);
                case Nif::RC_bhkConvexTransformShape:
                {
                    const auto& transformShape = static_cast<const Nif::bhkConvexTransformShape&>(shape);
                    if (!transformShape.mShape.empty())
                        if (const auto material = materialOf(transformShape.mShape.get(), depth + 1))
                            return material;
                    return transformShape.mHavokMaterial.mMaterial;
                }
                case Nif::RC_bhkPackedNiTriStripsShape:
                {
                    const auto& strips = static_cast<const Nif::bhkPackedNiTriStripsShape&>(shape);
                    // What stops a foot is what the collision has: the subshapes of the data that are solid (the
                    // collision is made from that list and its filters), before the ones of the shape
                    if (!strips.mData.empty())
                        for (const Nif::hkSubPartData& part : strips.mData->mSubshapes)
                            if (isSolidHavokFilter(part.mHavokFilter))
                                return part.mHavokMaterial.mMaterial;
                    if (!strips.mSubshapes.empty())
                        return strips.mSubshapes.front().mHavokMaterial.mMaterial;
                    if (!strips.mData.empty() && !strips.mData->mSubshapes.empty())
                        return strips.mData->mSubshapes.front().mHavokMaterial.mMaterial;
                    return std::nullopt;
                }
                case Nif::RC_bhkNiTriStripsShape:
                    return static_cast<const Nif::bhkNiTriStripsShape&>(shape).mHavokMaterial.mMaterial;
                case Nif::RC_bhkBoxShape:
                case Nif::RC_bhkConvexVerticesShape:
                case Nif::RC_bhkCapsuleShape:
                case Nif::RC_bhkSphereShape:
                case Nif::RC_bhkCylinderShape:
                case Nif::RC_bhkMultiSphereShape:
                    return static_cast<const Nif::bhkSphereRepShape&>(shape).mHavokMaterial.mMaterial;
                default:
                    return std::nullopt;
            }
        }
    }

    std::optional<std::uint32_t> havokMaterialOf(const Nif::bhkShape& shape)
    {
        return materialOf(shape, 0);
    }

    namespace
    {
        // NV 0xC84D00: a shape's own material loads as 0 when it is not below 36 (signed); the readers take & 0x1F
        // (0xC6EA18, 0xCA5576, 0xC8B5CE, 0xCA68DC)
        std::uint32_t wrapperMaterial(std::uint32_t loaded)
        {
            return (static_cast<std::int32_t>(loaded) < 0x24 ? loaded : 0u) & 0x1Fu;
        }

        // The material a shape loads (0xC84D00, as the first field of each kind; packed strips: its user data)
        std::optional<std::uint32_t> ownMaterial(const Nif::bhkShape& shape)
        {
            switch (shape.mRecordType)
            {
                case Nif::RC_bhkListShape:
                    return static_cast<const Nif::bhkListShape&>(shape).mHavokMaterial.mMaterial;
                case Nif::RC_bhkConvexListShape:
                    return static_cast<const Nif::bhkConvexListShape&>(shape).mMaterial.mMaterial;
                case Nif::RC_bhkConvexTransformShape:
                    return static_cast<const Nif::bhkConvexTransformShape&>(shape).mHavokMaterial.mMaterial;
                case Nif::RC_bhkPackedNiTriStripsShape:
                    return static_cast<const Nif::bhkPackedNiTriStripsShape&>(shape).mUserData;
                case Nif::RC_bhkNiTriStripsShape:
                    return static_cast<const Nif::bhkNiTriStripsShape&>(shape).mHavokMaterial.mMaterial;
                case Nif::RC_bhkBoxShape:
                case Nif::RC_bhkSphereShape:
                case Nif::RC_bhkCapsuleShape:
                case Nif::RC_bhkConvexVerticesShape:
                case Nif::RC_bhkMultiSphereShape:
                    return static_cast<const Nif::bhkSphereRepShape&>(shape).mHavokMaterial.mMaterial;
                default:
                    return std::nullopt;
            }
        }

        // 0xCA68D0: the entry of the key's data ([[hk+0x98] + 8 * index]) points at its NiTriStripsData, and the
        // material is bits 6..10 of the word read after its vertices (0xA680AD). Keys are only made for data that is
        // there.
        std::uint32_t stripMaterial(const Nif::bhkNiTriStripsShape& strips, std::uint32_t index)
        {
            if (index >= strips.mData.size() || strips.mData[index].empty())
                return sNoContactMaterial;
            return (strips.mData[index].get().mDataFlags >> 6) & 0x1Fu;
        }

        // Wrapper vfunc 0xCC: the collection a list child reads its material from; null for a convex one (0xACBB70)
        const Nif::bhkShape* collectionOf(const Nif::bhkShape& shape)
        {
            switch (shape.mRecordType)
            {
                case Nif::RC_bhkPackedNiTriStripsShape:
                case Nif::RC_bhkNiTriStripsShape:
                case Nif::RC_bhkListShape:
                    return &shape; // 0xE68810
                case Nif::RC_bhkMoppBvTreeShape: // 0x6223D0: its child collection
                {
                    const auto& mopp = static_cast<const Nif::bhkMoppBvTreeShape&>(shape);
                    return mopp.mShape.empty() ? nullptr : &mopp.mShape.get();
                }
                default:
                    return nullptr;
            }
        }

        // Wrapper vfunc 0xE0: the material of a key
        std::uint32_t materialOfKey(const Nif::bhkShape& shape, std::uint32_t key, int depth)
        {
            if (depth > sMaxShapeDepth)
                return sNoContactMaterial;
            switch (shape.mRecordType)
            {
                case Nif::RC_bhkPackedNiTriStripsShape: // 0xCA5540
                {
                    const auto& packed = static_cast<const Nif::bhkPackedNiTriStripsShape&>(shape);
                    const std::vector<Nif::hkSubPartData>& parts = subPartsOf(packed);
                    const std::uint32_t part = key >> 24;
                    if (key == 0xFFFFFFFFu || part >= parts.size())
                        return wrapperMaterial(packed.mUserData);
                    return parts[part].mHavokMaterial.mMaterial; // raw, not masked or clamped
                }
                case Nif::RC_bhkNiTriStripsShape: // 0xCA68D0
                {
                    const auto& strips = static_cast<const Nif::bhkNiTriStripsShape&>(shape);
                    if (key == 0xFFFFFFFFu)
                        return wrapperMaterial(strips.mHavokMaterial.mMaterial);
                    return stripMaterial(strips, key >> 20);
                }
                case Nif::RC_bhkListShape: // 0xC8B540
                {
                    const auto& list = static_cast<const Nif::bhkListShape&>(shape);
                    std::uint32_t result = sNoContactMaterial;
                    for (const auto& child : list.mSubshapes)
                    {
                        if (result != sNoContactMaterial)
                            break;
                        if (child.empty())
                            continue;
                        if (const Nif::bhkShape* collection = collectionOf(child.get()))
                            result = materialOfKey(*collection, key, depth + 1);
                    }
                    return result != sNoContactMaterial ? result : wrapperMaterial(list.mHavokMaterial.mMaterial);
                }
                default:
                    return sNoContactMaterial;
            }
        }

        // NV 0xC6E980 for a contact on a leaf of the body with the key `key` ([I+0x4C])
        std::uint32_t contactMaterial(const Nif::bhkShape& root, std::uint8_t layer, std::uint32_t key)
        {
            if (key == 0xFFFFFFFFu) // 0xC6EA08: the body's own shape
            {
                const std::optional<std::uint32_t> own = ownMaterial(root);
                return own ? wrapperMaterial(*own) : sNoContactMaterial;
            }
            if (layer == 0x11) // 0xC6EA1D
                return sNoContactMaterial;
            // 0xC7FFD0: a bv-tree (MOPP, type 0xA) gives its child collection, a list (9) itself, anything else none
            if (root.mRecordType == Nif::RC_bhkMoppBvTreeShape)
            {
                const Nif::bhkShape* collection = collectionOf(root);
                return collection != nullptr ? materialOfKey(*collection, key, 0) : sNoContactMaterial;
            }
            if (root.mRecordType == Nif::RC_bhkListShape)
                return materialOfKey(root, key, 0);
            return sNoContactMaterial;
        }

        std::uint8_t stored(std::uint32_t material)
        {
            // only 0xF (ELEVATOR) and 0x24 (none) are told apart by the reader; a larger value is neither
            return static_cast<std::uint8_t>(std::min<std::uint32_t>(material, 0xFE));
        }
    }

    void setContactMaterials(const Nif::bhkShape& root, std::uint8_t layer, std::vector<HavokPiece>& pieces)
    {
        for (HavokPiece& piece : pieces)
        {
            if (piece.mShape == nullptr)
                continue;
            std::vector<std::uint8_t> materials;
            if (piece.mTriangleKeys.empty())
                materials.push_back(stored(contactMaterial(root, layer, piece.mKey)));
            else
            {
                materials.reserve(piece.mTriangleKeys.size());
                for (const std::uint32_t key : piece.mTriangleKeys)
                    materials.push_back(stored(contactMaterial(root, layer, key)));
                if (std::ranges::all_of(materials, [&](std::uint8_t m) { return m == materials.front(); }))
                    materials.resize(1);
            }
            if (auto* mesh = dynamic_cast<Resource::TriangleMeshShape*>(piece.mShape.get()))
                mesh->mContactMaterials = std::move(materials);
            else
                piece.mShape->setUserIndex(materials.front());
        }
    }

    namespace
    {
        void collectBodyBoxes(const Nif::NiAVObject& node, const osg::Matrixf& parent, std::vector<HavokBodyBox>& out)
        {
            const osg::Matrixf world = node.mTransform.toMatrix() * parent;
            const auto* object = dynamic_cast<const Nif::bhkCollisionObject*>(node.mCollision.getPtr());
            const auto* body
                = object != nullptr ? dynamic_cast<const Nif::bhkRigidBody*>(object->mBody.getPtr()) : nullptr;
            if (body != nullptr && !body->mShape.empty())
            {
                // As the loader of the collision places a body (only a bhkRigidBodyT has a transform of its own)
                osg::Matrixf bodyTransform;
                if (body->mRecordType == Nif::RC_bhkRigidBodyT)
                {
                    const osg::Vec4f& translation = body->mInfo.mTranslation;
                    bodyTransform = osg::Matrixf::rotate(body->mInfo.mRotation)
                        * osg::Matrixf::translate(
                            osg::Vec3f(translation.x(), translation.y(), translation.z()) * sHavokScale);
                }
                std::vector<HavokPiece> pieces;
                if (convertHavokShape(body->mShape.get(), osg::Matrixf(), pieces).empty() && !pieces.empty())
                {
                    HavokBodyBox box;
                    box.mLayer = body->mHavokFilter.mLayer & 0x7F;
                    box.mTransform = bodyTransform * world;
                    btVector3 low(BT_LARGE_FLOAT, BT_LARGE_FLOAT, BT_LARGE_FLOAT);
                    btVector3 high = -low;
                    for (const HavokPiece& piece : pieces)
                    {
                        btVector3 min, max;
                        // as the loader turns a matrix into a Bullet transform (addChildShape)
                        btTransform transform;
                        transform.setOrigin(Misc::Convert::toBullet(piece.mTransform.getTrans()));
                        for (int i = 0; i < 3; ++i)
                            for (int j = 0; j < 3; ++j)
                                transform.getBasis()[i][j] = piece.mTransform(j, i);
                        piece.mShape->getAabb(transform, min, max);
                        low.setMin(min);
                        high.setMax(max);
                    }
                    box.mMin = osg::Vec3f(Misc::Convert::toOsg(low));
                    box.mMax = osg::Vec3f(Misc::Convert::toOsg(high));
                    out.push_back(box);
                }
            }
            if (const auto* ninode = dynamic_cast<const Nif::NiNode*>(&node))
                for (const auto& child : ninode->mChildren)
                {
                    if (!child.empty())
                        collectBodyBoxes(child.get(), world, out);
                    if (node.mRecordType == Nif::RC_NiSwitchNode || node.mRecordType == Nif::RC_NiFltAnimationNode)
                        break;
                }
        }
    }

    std::vector<HavokBodyBox> havokBodyBoxes(const Nif::NIFFile& file)
    {
        std::vector<HavokBodyBox> out;
        for (const Nif::Record* root : file.mRoots)
            if (const auto* node = dynamic_cast<const Nif::NiAVObject*>(root))
                collectBodyBoxes(*node, osg::Matrixf(), out);
        return out;
    }
}
