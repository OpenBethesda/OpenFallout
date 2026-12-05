#ifndef OPENFALLOUT_MWPHYSICS_GRABSPRING_H
#define OPENFALLOUT_MWPHYSICS_GRABSPRING_H

#include <BulletDynamics/Dynamics/btActionInterface.h>
#include <LinearMath/btVector3.h>

#include <components/falloutscript/grabrules.hpp>

class btRigidBody;

namespace OFPhysics
{
    /// The spring that holds the body the player grabbed (Havok's hkpMouseSpringAction, FalloutNV.exe vtable 0x10C8E94,
    /// each step 0xCBB1E0): a point of the body, the one the crosshair hit, is pulled to a point in the world. It sets
    /// no rotation: the body turns about the point as it hangs from it.
    class GrabSpring final : public btActionInterface
    {
    public:
        /// `anchor` is the point of the body that is held, in the world; `unit` the size of a Havok unit in units of
        /// the world (the maximum force of the settings is in Havok units)
        GrabSpring(btRigidBody& body, const btVector3& anchor, const FalloutScript::Grab::Spring& spring, float unit);

        void setTarget(const btVector3& target) { mTarget = target; }
        const btVector3& target() const { return mTarget; }
        btRigidBody& body() const { return mBody; }
        /// Where the point that is held is now
        btVector3 anchor() const;

        void updateAction(btCollisionWorld* world, btScalar step) override;
        void debugDraw(btIDebugDraw*) override {}

    private:
        btRigidBody& mBody;
        btVector3 mLocalAnchor; // in the frame of the body (0xCBB592, +0x20)
        btVector3 mTarget; // +0x30
        FalloutScript::Grab::Spring mSpring;
        float mUnit;
    };
}

#endif
