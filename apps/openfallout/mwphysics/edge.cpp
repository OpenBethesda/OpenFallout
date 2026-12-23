#include "edge.hpp"

#include <cmath>

#include <BulletCollision/CollisionDispatch/btCollisionObject.h>
#include <BulletCollision/CollisionDispatch/btCollisionWorld.h>

#include <components/misc/constants.hpp>
#include <components/misc/convert.hpp>

#include "collisiontype.hpp"
#include "constants.hpp"
#include "contacttestwrapper.h"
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

        struct WallCallback : btCollisionWorld::ContactResultCallback
        {
            const btCollisionObject& mBody;
            const osg::Vec3f mPosition;
            const osg::Vec3f mAhead;
            const Foot& mFoot;
            bool mWall = false;

            WallCallback(
                const btCollisionObject& body, const osg::Vec3f& position, const osg::Vec3f& ahead, const Foot& foot)
                : mBody(body)
                , mPosition(position)
                , mAhead(ahead)
                , mFoot(foot)
            {
                m_collisionFilterGroup = body.getBroadphaseHandle()->m_collisionFilterGroup;
                m_collisionFilterMask = body.getBroadphaseHandle()->m_collisionFilterMask
                    & ~(CollisionType_Projectile | CollisionType_Actor);
            }

            btScalar addSingleResult(btManifoldPoint& point, const btCollisionObjectWrapper*, int, int,
                const btCollisionObjectWrapper* other, int part, int triangle) override
            {
                if (mWall || other->getCollisionObject() == &mBody || point.getDistance() > 0)
                    return 0;
                ActorTracer contact;
                contact.mEndPos = mPosition;
                contact.mPlaneNormal = Misc::Convert::toOsg(point.m_normalWorldOnB);
                contact.mHitPoint = Misc::Convert::toOsg(point.getPositionWorldOnB());
                contact.mHitObject = other->getCollisionObject();
                contact.mShapePart = part;
                contact.mTriangle = triangle;
                // (a face of a box that stands upright may lean over by a rounding)
                if (std::abs(contact.mPlaneNormal.z()) < 1e-3f)
                    contact.mPlaneNormal.z() = 0.f;
                mWall = contact.mPlaneNormal * mAhead < -1e-3f && !holdsUp(contact, mFoot);
                return 0;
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
        return !crosses(*contact.mHitObject, at - margin, at + ahead * reach, contact.mShapePart, contact.mTriangle);
    }

    bool meetsWall(const btCollisionObject& body, const btCollisionWorld& world, const ActorTracer& contact,
        const osg::Vec3f& movement, const Foot& foot)
    {
        osg::Vec3f ahead(movement.x(), movement.y(), 0.f);
        ahead.normalize();
        btTransform place = body.getWorldTransform();
        place.setOrigin(Misc::Convert::toBullet(contact.mEndPos + ahead * sKeepContactTolerance));
        btCollisionObject probe;
        probe.setCollisionShape(const_cast<btCollisionShape*>(body.getCollisionShape()));
        probe.setWorldTransform(place);
        WallCallback callback(body, contact.mEndPos, ahead, foot);
        ContactTestWrapper::contactTest(const_cast<btCollisionWorld*>(&world), &probe, callback);
        return callback.mWall;
    }

    bool holdsUp(const ActorTracer& contact, const Foot& foot)
    {
        return isWalkableSlope(contact.mPlaneNormal) || isEdge(contact, foot);
    }
}
