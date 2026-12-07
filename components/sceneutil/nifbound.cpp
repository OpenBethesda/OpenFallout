#include "nifbound.hpp"

#include <cmath>
#include <string>

#include <osg/Drawable>
#include <osg/Group>
#include <osg/MatrixTransform>
#include <osg/Transform>
#include <osg/UserDataContainer>
#include <osg/ValueObject>

#include <components/misc/osguservalues.hpp>

#include "riggeometry.hpp"
#include "skeleton.hpp"

namespace SceneUtil
{
    namespace
    {
        osg::Matrix worldOf(const osg::Node& node)
        {
            const osg::NodePathList paths = node.getParentalNodePaths();
            return paths.empty() ? osg::Matrix() : osg::computeLocalToWorld(paths.front());
        }

        const Skeleton* skeletonAbove(const osg::Node& node)
        {
            const osg::NodePathList paths = node.getParentalNodePaths();
            if (paths.empty())
                return nullptr;
            for (auto it = paths.front().rbegin(); it != paths.front().rend(); ++it)
                if (const auto* skeleton = dynamic_cast<const Skeleton*>(*it))
                    return skeleton;
            return nullptr;
        }

        /// The bound of a skinned shape (0xA86530, then 0xA7FEA0 by the shape's world transform at 0xA807BA)
        std::optional<osg::BoundingSpheref> skinBound(const RigGeometry& rig, const osg::Matrix& shapeWorld)
        {
            const Skeleton* skeleton = skeletonAbove(rig);
            const std::span<const RigGeometry::BoneInfo> bones = rig.getBoneInfo();
            if (skeleton == nullptr || bones.empty())
                return std::nullopt;
            Skeleton& bonesOf = const_cast<Skeleton&>(*skeleton);
            std::optional<osg::BoundingSpheref> bound;
            for (std::size_t i = 0; i < bones.size(); ++i)
            {
                const Bone* bone = bonesOf.getBone(bones[i].mName);
                if (bone == nullptr || bone->mNode == nullptr)
                    continue;
                const osg::Matrix boneWorld = worldOf(*bone->mNode);
                osg::BoundingSpheref sphere = bones[i].mBoundSphere;
                // Every bone after the first with a world scale of 1 only moves the sphere by its world translate, the
                // turn left out (0xA86574-0xA865DD); the exe keeps the scale as a number, a matrix gives it back with
                // float rounding
                if (i > 0 && std::abs(boneWorld.getScale().x() - 1.0) <= 1e-5)
                    sphere.center() += osg::Vec3f(boneWorld.getTrans());
                else
                    sphere = transformNifBound(sphere, boneWorld);
                bound = bound ? mergeNifBound(*bound, sphere) : sphere;
            }
            if (!bound)
                return std::nullopt;
            // Back from the world into the space of the shape: the inverse world transform of the skin's root parent
            // (0x8B42E0) under the skin transform of the data (0x62C250), then the shape's world transform
            const std::string root(rig.getRootBone());
            const Bone* rootBone = root.empty() ? nullptr : bonesOf.getBone(root);
            const osg::Matrix rootWorld
                = rootBone != nullptr && rootBone->mNode != nullptr ? worldOf(*rootBone->mNode) : worldOf(*skeleton);
            const osg::Matrix back = osg::Matrix::inverse(rootWorld) * osg::Matrix(rig.getSkinTransform());
            return transformNifBound(transformNifBound(*bound, back), shapeWorld);
        }

        /// The world bound of a node (0xA5E2D0) or shape (0xA80710); none when it has no radius
        std::optional<osg::BoundingSpheref> boundOf(const osg::Node& node, const osg::Matrix& parentWorld)
        {
            if (const osg::Drawable* drawable = node.asDrawable())
            {
                if (const auto* rig = dynamic_cast<const RigGeometry*>(drawable))
                    return skinBound(*rig, parentWorld);
                const std::optional<osg::BoundingSpheref> own = getNifBound(*drawable);
                if (!own || own->radius() == 0.f)
                    return std::nullopt;
                return transformNifBound(*own, parentWorld);
            }
            osg::Matrix world = parentWorld;
            if (const osg::Transform* transform = node.asTransform())
                transform->computeLocalToWorldMatrix(world, nullptr);
            const osg::Group* group = node.asGroup();
            if (group == nullptr)
                return std::nullopt;
            std::optional<osg::BoundingSpheref> bound;
            for (unsigned int i = 0; i < group->getNumChildren(); ++i)
            {
                const std::optional<osg::BoundingSpheref> child = boundOf(*group->getChild(i), world);
                if (child && child->radius() != 0.f)
                    bound = bound ? mergeNifBound(*bound, *child) : *child;
            }
            return bound;
        }
    }

    osg::BoundingSpheref mergeNifBound(const osg::BoundingSpheref& sphere, const osg::BoundingSpheref& other)
    {
        const osg::Vec3f between = sphere.center() - other.center();
        const float distance2 = between.length2();
        const float grow = other.radius() - sphere.radius();
        if (distance2 <= grow * grow)
            return grow >= 0.f ? other : sphere;
        const float distance = std::sqrt(distance2);
        osg::BoundingSpheref result = sphere;
        // 1e-6 is the float at 0x11AB3C0
        if (distance > 1e-6f)
            result.center() = other.center() + between * ((distance - grow) / (distance + distance));
        result.radius() = static_cast<float>((distance + other.radius() + sphere.radius()) * 0.5);
        return result;
    }

    osg::BoundingSpheref transformNifBound(const osg::BoundingSpheref& sphere, const osg::Matrix& transform)
    {
        return osg::BoundingSpheref(osg::Vec3f(osg::Vec3d(sphere.center()) * transform),
            static_cast<float>(sphere.radius() * transform.getScale().x()));
    }

    std::optional<osg::BoundingSpheref> getNifBound(const osg::Drawable& drawable)
    {
        osg::Vec4f value;
        if (!drawable.getUserValue(Misc::OsgUserValues::sNifBound, value))
            return std::nullopt;
        return osg::BoundingSpheref(osg::Vec3f(value.x(), value.y(), value.z()), value.w());
    }

    void setNifBound(osg::Drawable& drawable, const osg::BoundingSpheref& sphere)
    {
        // A copied shape shares the user data and its values with the one it came from, which keeps its own sphere:
        // the list is copied when shared and the value replaced, never changed in place
        osg::UserDataContainer* data = drawable.getOrCreateUserDataContainer();
        if (data->referenceCount() > 1)
        {
            drawable.setUserDataContainer(osg::clone(data, osg::CopyOp::SHALLOW_COPY));
            data = drawable.getUserDataContainer();
        }
        osg::ref_ptr<osg::Vec4fValueObject> value = new osg::Vec4fValueObject(Misc::OsgUserValues::sNifBound,
            osg::Vec4f(sphere.center().x(), sphere.center().y(), sphere.center().z(), sphere.radius()));
        const unsigned int index = data->getUserObjectIndex(Misc::OsgUserValues::sNifBound);
        if (index < data->getNumUserObjects())
            data->setUserObject(index, value);
        else
            data->addUserObject(value);
    }

    osg::BoundingSpheref nifWorldBound(const osg::Node& root)
    {
        const osg::NodePathList paths = root.getParentalNodePaths();
        osg::Matrix parentWorld;
        if (!paths.empty())
        {
            osg::NodePath path = paths.front();
            path.pop_back();
            parentWorld = osg::computeLocalToWorld(path);
        }
        return boundOf(root, parentWorld).value_or(osg::BoundingSpheref(osg::Vec3f(), 0.f));
    }
}
