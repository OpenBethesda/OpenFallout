#ifndef OPENFALLOUT_MWPHYSICS_EDGE_H
#define OPENFALLOUT_MWPHYSICS_EDGE_H

namespace OFPhysics
{
    struct ActorTracer;

    /// The foot of a body (FalloutScript::CharacterBody::Body)
    struct Foot
    {
        float mHeight = 0.f;
        float mMaxEdge = 0.f;
        float mRadius = 0.f;
        /// From the feet to the point the solver moves
        float mMiddle = 0.f;
    };

    /// Whether what the body ran into is an edge it walks up although the contact is steep (FalloutNV.exe 0xC6EB00):
    /// the contact is at most Foot::mMaxEdge high, and nothing of the surface is ahead of it at the height of the foot.
    /// The look ahead is as long as a slope of 47 degrees takes to rise to the foot (controller +0x474, 0xC6C7A0), so
    /// a steeper slope is no edge.
    bool isEdge(const ActorTracer& contact, const Foot& foot);

    /// A surface holds the body up when it is not steeper than 47 degrees, or is an edge (0xC711D0 sets the flag 0x200
    /// for both, which 0xC73170 takes as standing)
    bool holdsUp(const ActorTracer& contact, const Foot& foot);
}

#endif
