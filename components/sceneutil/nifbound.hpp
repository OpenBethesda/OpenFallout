#ifndef OPENFALLOUT_COMPONENTS_SCENEUTIL_NIFBOUND_H
#define OPENFALLOUT_COMPONENTS_SCENEUTIL_NIFBOUND_H

#include <osg/BoundingSphere>
#include <osg/Matrix>
#include <osg/ref_ptr>

#include <optional>
#include <vector>

namespace osg
{
    class Drawable;
    class Node;
    class Object;
}

namespace SceneUtil
{
    /// The world bound of Fallout models the way FalloutNV.exe makes it, from the bound spheres the shape data has in
    /// the file rather than from the vertices

    /// Grows a sphere to hold another (FalloutNV.exe 0xA7F3F0): the one already holding the other is kept as it is;
    /// otherwise the result is the smallest sphere through the far sides of both
    osg::BoundingSpheref mergeNifBound(const osg::BoundingSpheref& sphere, const osg::BoundingSpheref& other);

    /// A sphere moved by a transform (0xA7FDD0, 0xA7FEA0): the centre turned, scaled and moved, the radius scaled
    osg::BoundingSpheref transformNifBound(const osg::BoundingSpheref& sphere, const osg::Matrix& transform);

    /// The bound sphere of the file kept on a shape (Misc::OsgUserValues::sNifBound), in the space of the shape
    std::optional<osg::BoundingSpheref> getNifBound(const osg::Drawable& drawable);
    void setNifBound(osg::Drawable& drawable, const osg::BoundingSpheref& sphere);

    /// The world bound of a model root (the exe's [node+0x20] after 0xA5E2D0 and 0xA80710): a group takes the bound of
    /// its first child with a radius and merges the later ones with a radius into it in order; a shape takes its file
    /// sphere through its world transform, a skinned one the spheres of its bones (0xA86530). A radius of 0 when
    /// nothing under the root has a bound
    osg::BoundingSpheref nifWorldBound(const osg::Node& root);

    /// The tree of a model as the file has it, kept for nifWorldBound before the optimizer flattens transforms and
    /// merges shapes (which would change what the exe merges and in which order). Taken before the optimizer and
    /// stored on the root after it: nodes the optimizer kept (an animated bone, a skinned shape) are then read live,
    /// the rest from the record, and children attached to the model later are merged after the file's own
    class NifBoundRecording
    {
    public:
        explicit NifBoundRecording(const osg::Node& root);
        ~NifBoundRecording();

        void store(osg::Node& root);

    private:
        osg::ref_ptr<osg::Object> mLayout;
        std::vector<const osg::Node*> mOriginals;
    };
}

#endif
