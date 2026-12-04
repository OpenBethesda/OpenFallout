#ifndef OPENFALLOUT_COMPONENTS_SCENEUTIL_KEYFRAME_HPP
#define OPENFALLOUT_COMPONENTS_SCENEUTIL_KEYFRAME_HPP

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <osg/Object>

#include <components/sceneutil/controller.hpp>
#include <components/sceneutil/textkeymap.hpp>

namespace SceneUtil
{
    /// @note Derived classes are expected to derive from osg::Callback and implement getAsCallback().
    class KeyframeController : public SceneUtil::Controller, public virtual osg::Object
    {
    public:
        KeyframeController() {}

        KeyframeController(const KeyframeController& copy, const osg::CopyOp& copyop)
            : SceneUtil::Controller(copy)
        {
        }

        std::shared_ptr<float> mTime = std::make_shared<float>(0.0f);

        struct KfTransform
        {
            std::optional<osg::Vec3f> mTranslation;
            std::optional<osg::Quat> mRotation;
            std::optional<float> mScale;
        };

        virtual osg::Vec3f getTranslation(float time) const { return osg::Vec3f(); }

        virtual KfTransform getCurrentTransformation(osg::NodeVisitor* nv) { return KfTransform(); }

        /// @note We could drop this function in favour of osg::Object::asCallback from OSG 3.6 on.
        virtual osg::Callback* getAsCallback() = 0;
    };

    /// Wrapper object containing the animation track and its KeyframeControllers.
    class KeyframeHolder : public osg::Object
    {
    public:
        KeyframeHolder() {}
        KeyframeHolder(const KeyframeHolder& copy, const osg::CopyOp& copyop)
            : mTextKeys(copy.mTextKeys)
            , mKeyframeControllers(copy.mKeyframeControllers)
            , mPriorities(copy.mPriorities)
        {
        }

        TextKeyMap mTextKeys;

        META_Object(SceneUtil, KeyframeHolder)

        /// Controllers mapped to node name.
        typedef std::map<std::string, osg::ref_ptr<const KeyframeController>> KeyframeControllerMap;
        KeyframeControllerMap mKeyframeControllers;

        /// The priority byte of each controlled block of the sequence (Bethesda's files), by the lower-case name of its
        /// node: FalloutNV.exe reads it into the block (0xA33950) and compares it per node (0x4EF9A0)
        std::map<std::string, std::uint8_t> mPriorities;
    };

    /// The animations that a model holds itself, as the NiControllerManager of its nif lists them: one holder to a
    /// sequence, whose only group is named after the sequence (a door that has Open and Close). It is kept in the user
    /// data of the root of the model.
    using EmbeddedSequences = std::vector<osg::ref_ptr<const KeyframeHolder>>;
}

#endif
