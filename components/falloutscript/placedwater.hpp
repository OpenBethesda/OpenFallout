#ifndef OPENFALLOUT_COMPONENTS_FALLOUTSCRIPT_PLACEDWATER_H
#define OPENFALLOUT_COMPONENTS_FALLOUTSCRIPT_PLACEDWATER_H

#include <array>

namespace FalloutScript::PlacedWater
{
    using Vec = std::array<float, 3>;
    /// A rotation as the executables keep it (NiMatrix3): rows; column i is where the axis i of the model goes
    using Rotation = std::array<Vec, 3>;

    /// The box of a placed water reference (a PWAT base) in the world, made once when its 3D loads (FalloutNV.exe
    /// 0x57BD80, from 0x56C645)
    struct Box
    {
        /// An oriented box: the node is turned by an angle other than 0, 90 or 270 degrees (0x57BFB9, ctor 0xC36310)
        bool mOriented = false;
        Vec mCentre{};
        Vec mHalfExtents{};
        /// An oriented box's axes: the columns of the node's world rotation ([+0x24], 0xC37E00)
        std::array<Vec, 3> mAxes{};
        /// The height of the water: the z of the reference (0x5473F6)
        float mHeight = 0.f;
    };

    /// 0x57BD80 for the BSMultiBoundNode: `rotation` and `scale` are its world ones, `centre` its world translate (or
    /// the centre of the world bound of its only child, 0x57C04E), `halfExtents` those of its BSMultiBoundAABB. The
    /// angle is the one of the rotation's axis and angle (0xA58550, 0 to pi); within 1e-5 of pi/2 the x and y extents
    /// swap and the box stays axis-aligned (0x57BF69); any other angle above 1e-5 makes an oriented box (180 degrees
    /// too).
    Box box(const Rotation& rotation, const Vec& centre, const Vec& halfExtents, float scale, float height);

    /// Whether the box holds the point on the map: the point's height is taken as the centre's (0x54739D), and each
    /// axis has 0.01 of slack (0xC38A20 for an axis-aligned box, 0xC378C0 for an oriented one)
    bool holds(const Box& box, float x, float y);
}

#endif
