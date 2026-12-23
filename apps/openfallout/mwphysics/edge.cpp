#include "edge.hpp"

#include <cmath>

#include <BulletCollision/CollisionDispatch/btCollisionObject.h>
#include <BulletCollision/CollisionDispatch/btCollisionWorld.h>

#include <components/misc/constants.hpp>
#include <components/misc/convert.hpp>

#include "constants.hpp"
#include "movementsolver.hpp"
#include "trace.h"

namespace OFPhysics
{
    namespace
    {
        struct PartRayCallback : btCollisionWorld::RayResultCallback
        {
            int mShapePart;
            int mTriangle;

            PartRayCallback(int shapePart, int triangle)
                : mShapePart(shapePart)
                , mTriangle(triangle)
            {
            }

            btScalar addSingleResult(btCollisionWorld::LocalRayResult& result, bool) override
            {
                const btCollisionWorld::LocalShapeInfo* part = result.m_localShapeInfo;
                if (mShapePart >= 0
                    && (part == nullptr || part->m_shapePart != mShapePart || part->m_triangleIndex != mTriangle))
                    return m_closestHitFraction;
                m_collisionObject = result.m_collisionObject;
                m_closestHitFraction = result.m_hitFraction;
                return m_closestHitFraction;
            }
        };

        bool crosses(
            const btCollisionObject& object, const osg::Vec3f& from, const osg::Vec3f& to, int shapePart, int triangle)
        {
            PartRayCallback callback(shapePart, triangle);
            const btTransform start(btQuaternion::getIdentity(), Misc::Convert::toBullet(from));
            const btTransform end(btQuaternion::getIdentity(), Misc::Convert::toBullet(to));
            btCollisionWorld::rayTestSingle(start, end, const_cast<btCollisionObject*>(&object),
                object.getCollisionShape(), object.getWorldTransform(), callback);
            return callback.hasHit();
        }
    }

    bool isEdge(const ActorTracer& contact, const Foot& foot)
    {
        if (contact.mHitObject == nullptr || contact.mPlaneNormal.z() < 0.f)
            return false;
        const float feet = contact.mEndPos.z() - foot.mMiddle;
        const float height = contact.mHitPoint.z() - feet;
        if (height > foot.mMaxEdge)
            return false;

        osg::Vec3f ahead = contact.mHitPoint - contact.mEndPos;
        ahead.z() = 0.f;
        // The tip of the foot has no radius here: ahead is into the surface
        if (ahead.length2() < 1e-4f)
            ahead = osg::Vec3f(-contact.mPlaneNormal.x(), -contact.mPlaneNormal.y(), 0.f);
        ahead.normalize();

        static const float cotangent = 1.f / std::tan(osg::DegreesToRadians(Constants::sMaxSlope));
        const float reach = foot.mHeight * cotangent;
        const float level = feet + foot.mHeight;
        // A convex shape: from the middle of the body (0xC6F0C8)
        if (contact.mShapePart < 0)
        {
            const osg::Vec3f from(contact.mEndPos.x(), contact.mEndPos.y(), level);
            return !crosses(*contact.mHitObject, from, from + ahead * (foot.mRadius + reach), -1, -1);
        }
        // A mesh: from the contact, against the triangle of the contact alone (0xC6EF65)
        const osg::Vec3f at(contact.mHitPoint.x(), contact.mHitPoint.y(), level);
        // (the exe casts a capsule of 0.05 Havok units, 0x10181BC, and adds the triangle's own radius, 0.1 in the
        // games' files: a slope just behind the contact counts too)
        const osg::Vec3f margin = ahead * (sCollisionMargin + static_cast<float>(0.1 * sHavokUnit));
        if (crosses(*contact.mHitObject, at - margin, at + ahead * reach, contact.mShapePart, contact.mTriangle))
            return false;
        // The exe judges every triangle the body touches and any that is no edge stops it. The sweep gives one: over
        // the foot, look for the face under it
        return height <= foot.mHeight
            || !crosses(*contact.mHitObject, at - margin, at + ahead * sKeepContactTolerance, -1, -1);
    }

    bool holdsUp(const ActorTracer& contact, const Foot& foot)
    {
        return isWalkableSlope(contact.mPlaneNormal) || isEdge(contact, foot);
    }
}
