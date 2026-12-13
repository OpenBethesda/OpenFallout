#include "grabspring.hpp"

#include <cmath>

#include <BulletDynamics/Dynamics/btRigidBody.h>

namespace OFPhysics
{
    GrabSpring::GrabSpring(
        btRigidBody& body, const btVector3& anchor, const FalloutScript::Grab::Spring& spring, float unit)
        : mBody(body)
        , mLocalAnchor(body.getWorldTransform().invXform(anchor))
        , mTarget(anchor)
        , mSpring(spring)
        , mUnit(unit)
    {
    }

    btVector3 GrabSpring::anchor() const
    {
        return mBody.getWorldTransform() * mLocalAnchor;
    }

    void GrabSpring::updateAction(btCollisionWorld*, btScalar step)
    {
        if (step <= 0)
            return;
        // 0xCBB203 to 0xCBB211: how far the point is from where it is pulled to
        const btVector3 point = anchor();
        const btVector3 offset = point - mTarget;
        // 0xCBB259 to 0xCBB2EB: the mass the point has, the matrix 1/m - [r] I⁻¹ [r] (0xCD4CC0 the cross matrix of r,
        // 0xCD55B0 the products, 0xCD5180 the difference)
        const btVector3 r = point - mBody.getCenterOfMassPosition();
        const btMatrix3x3 cross(0, -r.z(), r.y(), r.z(), 0, -r.x(), -r.y(), r.x(), 0);
        const btScalar inverseMass = mBody.getInvMass();
        btMatrix3x3 matrix(inverseMass, 0, 0, 0, inverseMass, 0, 0, 0, inverseMass);
        const btMatrix3x3 turned = cross * mBody.getInvInertiaTensorWorld() * cross;
        for (int i = 0; i < 3; ++i)
            matrix[i] -= turned[i];
        // 0xCD4F10 with 1e-7 (float 0x106C288): nothing happens when it can not be turned over
        if (std::abs(matrix.determinant()) < 1e-7f)
            return;
        const btMatrix3x3 massAtPoint = matrix.inverse();
        // 0xCBB30B to 0xCBB370: both speeds of the body are damped by the object damping each step
        mBody.setLinearVelocity(mBody.getLinearVelocity() * mSpring.mObjectDamping);
        mBody.setAngularVelocity(mBody.getAngularVelocity() * mSpring.mObjectDamping);
        // 0xCBB381 to 0xCBB3E5: the speed of the point after the damping, by the spring damping, and the offset by the
        // elasticity over the step, give the change of speed the impulse undoes
        const btVector3 change
            = mBody.getVelocityInLocalPoint(r) * mSpring.mDamping + offset * (mSpring.mElasticity / step);
        btVector3 impulse = -(massAtPoint * change);
        // 0xCBB40E to 0xCBB475: no more than the maximum force over the step for the mass of the body
        const btScalar mass = inverseMass > 0 ? 1 / inverseMass : 0;
        const btScalar most = step * mass * mSpring.mMaxForce * mUnit;
        const btScalar length2 = impulse.length2();
        if (length2 > most * most)
            impulse *= most / std::sqrt(length2);
        // 0xCBB480 to 0xCBB49E: the body is woken (0xC9C1D0) and the impulse is put at the point
        mBody.activate(true);
        mBody.applyImpulse(impulse, r);
    }
}
