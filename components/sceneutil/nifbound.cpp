#include "nifbound.hpp"

#include <cmath>
#include <cstdint>
#include <string>
#include <unordered_map>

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
            // The exe holds the root as a pointer; the loader keeps only its name. A root the name does not find is
            // placed as RigGeometry::updateSkinToSkelMatrix draws it: everything up to the shape cancelled
            const osg::Matrix rootWorld
                = rootBone != nullptr && rootBone->mNode != nullptr ? worldOf(*rootBone->mNode) : shapeWorld;
            const osg::Matrix back = osg::Matrix::inverse(rootWorld) * osg::Matrix(rig.getSkinTransform());
            return transformNifBound(transformNifBound(*bound, back), shapeWorld);
        }

        const std::string sLayoutName = "nifBoundLayout";
        /// On a node of a model whose layout was stored: the entry of the layout it is (a node the optimizer made, or
        /// one whose transform it changed, has sNotInLayout)
        const std::string sSlotName = "nifBoundSlot";
        constexpr int sNotInLayout = -1;

        struct LayoutEntry
        {
            enum class Kind : std::uint8_t
            {
                Node,
                Shape,
                Skin,
            };
            Kind mKind = Kind::Node;
            /// The node's own transform in the file
            osg::Matrix mLocal;
            /// Whether the optimizer kept the node with that transform, so it is read live (an animated bone moves)
            bool mLive = false;
            /// Whether the model still had the node after the optimizer: when an instance has it no more, it was taken
            /// off (the shape of a hairstyle for no hat), and what was under it does not count
            bool mKept = false;
            osg::BoundingSpheref mSphere{ osg::Vec3f(), 0.f };
            std::vector<std::size_t> mChildren;
        };

        class BoundLayout : public osg::Object
        {
        public:
            BoundLayout() = default;
            BoundLayout(const BoundLayout& copy, const osg::CopyOp& copyop)
                : osg::Object(copy, copyop)
                , mEntries(copy.mEntries)
            {
            }

            META_Object(SceneUtil, BoundLayout)

            /// The root first, every node before its children
            std::vector<LayoutEntry> mEntries;
        };

        const BoundLayout* layoutOf(const osg::Node& node)
        {
            const osg::UserDataContainer* data = node.getUserDataContainer();
            return data != nullptr ? dynamic_cast<const BoundLayout*>(data->getUserObject(sLayoutName)) : nullptr;
        }

        /// Sets a user value on a node without changing one that a copy of the node shares
        void setOwnValue(osg::Object& object, const std::string& name, osg::Object* value)
        {
            value->setName(name);
            osg::UserDataContainer* data = object.getOrCreateUserDataContainer();
            if (data->referenceCount() > 1)
            {
                object.setUserDataContainer(osg::clone(data, osg::CopyOp::SHALLOW_COPY));
                data = object.getUserDataContainer();
            }
            const unsigned int index = data->getUserObjectIndex(name);
            if (index < data->getNumUserObjects())
                data->setUserObject(index, value);
            else
                data->addUserObject(value);
        }

        std::optional<osg::BoundingSpheref> boundOf(const osg::Node& node, const osg::Matrix& parentWorld);

        void mergeInto(std::optional<osg::BoundingSpheref>& bound, const std::optional<osg::BoundingSpheref>& child)
        {
            if (child && child->radius() != 0.f)
                bound = bound ? mergeNifBound(*bound, *child) : *child;
        }

        /// The nodes of a model's instance that its layout names, stopping at another model's root
        void collectLive(const osg::Node& node, bool root, std::vector<const osg::Node*>& live)
        {
            if (!root && layoutOf(node) != nullptr)
                return;
            int slot = sNotInLayout;
            if (node.getUserValue(sSlotName, slot) && slot >= 0 && static_cast<std::size_t>(slot) < live.size())
                live[slot] = &node;
            if (const osg::Group* group = node.asGroup())
                for (unsigned int i = 0; i < group->getNumChildren(); ++i)
                    collectLive(*group->getChild(i), false, live);
        }

        std::optional<osg::BoundingSpheref> entryBound(const BoundLayout& layout, std::size_t index,
            const std::vector<const osg::Node*>& live, const osg::Matrix& parentWorld)
        {
            const LayoutEntry& entry = layout.mEntries[index];
            const osg::Node* node = live[index];
            if (entry.mKept && node == nullptr)
                return std::nullopt;
            switch (entry.mKind)
            {
                case LayoutEntry::Kind::Shape:
                    if (entry.mSphere.radius() == 0.f)
                        return std::nullopt;
                    return transformNifBound(entry.mSphere, parentWorld);
                case LayoutEntry::Kind::Skin:
                {
                    const auto* rig = node != nullptr ? dynamic_cast<const RigGeometry*>(node) : nullptr;
                    return rig != nullptr ? skinBound(*rig, worldOf(*rig)) : std::nullopt;
                }
                case LayoutEntry::Kind::Node:
                    break;
            }
            const osg::Matrix world = node != nullptr && entry.mLive ? worldOf(*node) : entry.mLocal * parentWorld;
            std::optional<osg::BoundingSpheref> bound;
            for (const std::size_t child : entry.mChildren)
                mergeInto(bound, entryBound(layout, child, live, world));
            // What was attached to the node after the model was loaded (another model, or nodes of no model)
            if (const osg::Group* group = node != nullptr ? node->asGroup() : nullptr)
            {
                for (unsigned int i = 0; i < group->getNumChildren(); ++i)
                {
                    const osg::Node& child = *group->getChild(i);
                    int slot = sNotInLayout;
                    if (layoutOf(child) == nullptr && child.getUserValue(sSlotName, slot))
                        continue;
                    mergeInto(bound, boundOf(child, world));
                }
            }
            return bound;
        }

        /// The world bound of a node (0xA5E2D0) or shape (0xA80710); none when it has no radius
        std::optional<osg::BoundingSpheref> boundOf(const osg::Node& node, const osg::Matrix& parentWorld)
        {
            if (const BoundLayout* layout = layoutOf(node); layout != nullptr && !layout->mEntries.empty())
            {
                std::vector<const osg::Node*> live(layout->mEntries.size(), nullptr);
                collectLive(node, true, live);
                return entryBound(*layout, 0, live, parentWorld);
            }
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
                mergeInto(bound, boundOf(*group->getChild(i), world));
            return bound;
        }

        osg::Matrix localOf(const osg::Node& node)
        {
            osg::Matrix local;
            if (const osg::Transform* transform = node.asTransform())
                transform->computeLocalToWorldMatrix(local, nullptr);
            return local;
        }

        std::size_t record(const osg::Node& node, BoundLayout& layout, std::vector<const osg::Node*>& originals)
        {
            const std::size_t index = layout.mEntries.size();
            layout.mEntries.emplace_back();
            originals.push_back(&node);
            if (const osg::Drawable* drawable = node.asDrawable())
            {
                if (dynamic_cast<const RigGeometry*>(drawable) != nullptr)
                    layout.mEntries[index].mKind = LayoutEntry::Kind::Skin;
                else
                {
                    layout.mEntries[index].mKind = LayoutEntry::Kind::Shape;
                    if (const std::optional<osg::BoundingSpheref> sphere = getNifBound(*drawable))
                        layout.mEntries[index].mSphere = *sphere;
                }
                return index;
            }
            layout.mEntries[index].mLocal = localOf(node);
            if (const osg::Group* group = node.asGroup())
            {
                for (unsigned int i = 0; i < group->getNumChildren(); ++i)
                {
                    const std::size_t child = record(*group->getChild(i), layout, originals);
                    layout.mEntries[index].mChildren.push_back(child);
                }
            }
            return index;
        }

        void markSlots(
            osg::Node& node, BoundLayout& layout, const std::unordered_map<const osg::Node*, std::size_t>& originals)
        {
            const auto found = originals.find(&node);
            int slot = sNotInLayout;
            if (found != originals.end())
            {
                const std::size_t index = found->second;
                LayoutEntry& entry = layout.mEntries[index];
                // A node whose transform the optimizer changed is no longer the file's node
                if (entry.mKind != LayoutEntry::Kind::Node || localOf(node) == entry.mLocal)
                {
                    slot = static_cast<int>(index);
                    entry.mKept = true;
                    entry.mLive = node.asTransform() != nullptr;
                }
            }
            setOwnValue(node, sSlotName, new osg::IntValueObject(sSlotName, slot));
            if (osg::Group* group = node.asGroup())
                for (unsigned int i = 0; i < group->getNumChildren(); ++i)
                    markSlots(*group->getChild(i), layout, originals);
        }
    }

    NifBoundRecording::NifBoundRecording(const osg::Node& root)
    {
        osg::ref_ptr<BoundLayout> layout = new BoundLayout;
        record(root, *layout, mOriginals);
        mLayout = layout;
    }

    NifBoundRecording::~NifBoundRecording() = default;

    void NifBoundRecording::store(osg::Node& root)
    {
        auto& layout = static_cast<BoundLayout&>(*mLayout);
        std::unordered_map<const osg::Node*, std::size_t> originals;
        for (std::size_t i = 0; i < mOriginals.size(); ++i)
            originals.emplace(mOriginals[i], i);
        markSlots(root, layout, originals);
        setOwnValue(root, sLayoutName, mLayout.get());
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
