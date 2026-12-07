#ifndef OPENFALLOUT_COMPONENTS_MISC_OSGUSERVALUES_H
#define OPENFALLOUT_COMPONENTS_MISC_OSGUSERVALUES_H

#include <string>

namespace Misc
{
    struct OsgUserValues
    {
        static const std::string sFileHash;
        static const std::string sXSoftEffect;
        /// The name of the node of a skeleton that a model asks to be attached to (the extra data "Prn" of Fallout
        /// files)
        static const std::string sAttachTo;
        /// The turn (an osg::Quat) that the vertices of a Fallout model have in the file, up to the parent of the node
        /// with the extra data "Prn": the turn of that node and that of the first shape under it. The optimizer folds
        /// it into the meshes, so it is kept here for whoever puts the model on its bone
        static const std::string sAttachRotation;
        /// The bound sphere (an osg::Vec4f: centre, radius) that the data of a Fallout shape has in the file, in the
        /// space of the shape; the executable merges these, not the vertices, into the world bound of a model
        static const std::string sNifBound;
    };
}

#endif
