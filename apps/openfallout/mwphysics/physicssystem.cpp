#include "physicssystem.hpp"

#include <algorithm>
#include <cmath>
#include <memory>
#include <unordered_set>
#include <utility>
#include <vector>

#include <osg/Group>
#include <osg/MatrixTransform>
#include <osg/Stats>
#include <osg/Timer>

#include <BulletCollision/BroadphaseCollision/btDbvtBroadphase.h>
#include <BulletCollision/CollisionDispatch/btCollisionObject.h>
#include <BulletCollision/CollisionDispatch/btCollisionObjectWrapper.h>
#include <BulletCollision/CollisionDispatch/btCollisionWorld.h>
#include <BulletCollision/CollisionDispatch/btDefaultCollisionConfiguration.h>
#include <BulletCollision/CollisionShapes/btBoxShape.h>
#include <BulletCollision/CollisionShapes/btBvhTriangleMeshShape.h>
#include <BulletCollision/CollisionShapes/btConeShape.h>
#include <BulletCollision/CollisionShapes/btCylinderShape.h>
#include <BulletCollision/CollisionShapes/btSphereShape.h>
#include <BulletCollision/CollisionShapes/btStaticPlaneShape.h>
#include <BulletCollision/CollisionShapes/btTriangleMesh.h>
#include <BulletCollision/NarrowPhaseCollision/btPersistentManifold.h>

#include <BulletDynamics/ConstraintSolver/btSequentialImpulseConstraintSolver.h>
#include <BulletDynamics/Dynamics/btDiscreteDynamicsWorld.h>
#include <BulletDynamics/Dynamics/btRigidBody.h>

#include <LinearMath/btQuickprof.h>
#include <LinearMath/btVector3.h>

#include <components/debug/debuglog.hpp>
#include <components/esm3/loadgmst.hpp>
#include <components/esm3/loadmgef.hpp>
#include <components/falloutscript/movement.hpp>
#include <components/misc/constants.hpp>
#include <components/misc/convert.hpp>
#include <components/misc/mathutil.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/misc/strings/conversion.hpp>
#include <components/nif/physics.hpp>
#include <components/nifbullet/havokshape.hpp>
#include <components/resource/bulletshape.hpp>
#include <components/resource/bulletshapemanager.hpp>
#include <components/resource/niffilemanager.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/sceneutil/positionattitudetransform.hpp>
#include <components/settings/values.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/world.hpp"

#include "../mwmechanics/actorutil.hpp"
#include "../mwmechanics/falloutactor.hpp"
#include "../mwmechanics/movement.hpp"
#include "../mwscript/falloutscripts.hpp"

#include "../mwworld/cellstore.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/player.hpp"

#include "../mwrender/bulletdebugdraw.hpp"

#include "../mwworld/class.hpp"

#include "actor.hpp"
#include "collisiontype.hpp"
#include "constants.hpp"

#include "closestnotmerayresultcallback.hpp"
#include "contacttestresultcallback.hpp"
#include "grabspring.hpp"
#include "hasspherecollisioncallback.hpp"
#include "heightfield.hpp"
#include "movementsolver.hpp"
#include "mtphysics.hpp"
#include "object.hpp"
#include "projectile.hpp"
#include "ragdoll.hpp"

namespace
{
    /// The jump the player's actor asked for is taken by the simulation that runs now (the actor started it, with the
    /// speed of rule C.J1): the request is done
    void handleJump(const OFWorld::Ptr& ptr)
    {
        if (OFMechanics::Actor* actor = OFMechanics::findActor(ptr))
            actor->getMovement().mPosition[2] = 0;
    }
}

namespace OFPhysics
{
    PhysicsSystem::PhysicsSystem(Resource::ResourceSystem* resourceSystem, osg::ref_ptr<osg::Group> parentNode)
        : mPhysicsDt(1.f / 60.f)
        , mShapeManager(std::make_unique<Resource::BulletShapeManager>(resourceSystem->getVFS(),
              resourceSystem->getSceneManager(), resourceSystem->getNifFileManager(),
              Settings::cells().mCacheExpiryDelay))
        , mResourceSystem(resourceSystem)
        , mDebugDrawEnabled(false)
        , mTimeAccum(0.0f)
        , mProjectileId(0)
        , mWaterHeight(0)
        , mWaterEnabled(false)
        , mParentNode(std::move(parentNode))
    {
        mResourceSystem->addResourceManager(mShapeManager.get());
        mShapeManager->setHavokCollision(Settings::physics().mHavokCollision);

        mCollisionConfiguration = std::make_unique<btDefaultCollisionConfiguration>();
        mDispatcher = std::make_unique<btCollisionDispatcher>(mCollisionConfiguration.get());
        mBroadphase = std::make_unique<btDbvtBroadphase>();

        mCollisionWorld
            = std::make_unique<btCollisionWorld>(mDispatcher.get(), mBroadphase.get(), mCollisionConfiguration.get());

        // Don't update AABBs of all objects every frame. Most objects in MW are static, so we don't need this.
        // Should a "static" object ever be moved, we have to update its AABB manually using
        // DynamicsWorld::updateSingleAabb.
        mCollisionWorld->setForceUpdateAllAabbs(false);

        // The ragdolls have a world of their own, with Havok's gravity (the same as the characters')
        mRagdollConfiguration = std::make_unique<btDefaultCollisionConfiguration>();
        mRagdollDispatcher = std::make_unique<btCollisionDispatcher>(mRagdollConfiguration.get());
        mRagdollBroadphase = std::make_unique<btDbvtBroadphase>();
        mRagdollSolver = std::make_unique<btSequentialImpulseConstraintSolver>();
        mRagdollWorld = std::make_unique<btDiscreteDynamicsWorld>(
            mRagdollDispatcher.get(), mRagdollBroadphase.get(), mRagdollSolver.get(), mRagdollConfiguration.get());
        mRagdollWorld->setGravity(btVector3(0, 0, -Constants::GravityConst * Constants::UnitsPerMeter));

        // Check if a user decided to override a physics system FPS
        if (const char* env = getenv("OPENFALLOUT_PHYSICS_FPS"))
        {
            if (const auto physFramerate = Misc::StringUtils::toNumeric<float>(env);
                physFramerate.has_value() && *physFramerate > 0)
            {
                mPhysicsDt = 1.f / *physFramerate;
                Log(Debug::Warning) << "Warning: using custom physics framerate (" << *physFramerate << " FPS).";
            }
        }

        mDebugDrawer = std::make_unique<OFRender::DebugDrawer>(mParentNode, mCollisionWorld.get(), mDebugDrawEnabled);
        mTaskScheduler = std::make_unique<PhysicsTaskScheduler>(mPhysicsDt, mCollisionWorld.get(), mDebugDrawer.get());
    }

    PhysicsSystem::~PhysicsSystem()
    {
        mResourceSystem->removeResourceManager(mShapeManager.get());

        if (mWaterCollisionObject)
            mTaskScheduler->removeCollisionObject(mWaterCollisionObject.get());
        for (const auto& [position, tile] : mWaterTiles)
            mTaskScheduler->removeCollisionObject(tile.mObject.get());

        releaseGrab();
        mRagdolls.clear();
        for (auto& [source, mirror] : mRagdollMirrors)
            mRagdollWorld->removeCollisionObject(mirror.mObject.get());
        mRagdollMirrors.clear();

        mTaskScheduler->releaseSharedStates();
        mHeightFields.clear();
        mObjects.clear();
        mActors.clear();
        mProjectiles.clear();
    }

    Resource::BulletShapeManager* PhysicsSystem::getShapeManager()
    {
        return mShapeManager.get();
    }

    bool PhysicsSystem::toggleDebugRendering()
    {
        mDebugDrawEnabled = !mDebugDrawEnabled;

        mCollisionWorld->setDebugDrawer(mDebugDrawEnabled ? mDebugDrawer.get() : nullptr);
        mDebugDrawer->setDebugMode(mDebugDrawEnabled);
        return mDebugDrawEnabled;
    }

    void PhysicsSystem::markAsNonSolid(const OFWorld::ConstPtr& ptr)
    {
        ObjectMap::iterator found = mObjects.find(ptr.mRef);
        if (found == mObjects.end())
            return;

        found->second->setSolid(false);
    }

    bool PhysicsSystem::isOnSolidGround(const OFWorld::Ptr& actor) const
    {
        const Actor* physactor = getActor(actor);
        if (!physactor || !physactor->getOnGround() || !physactor->getCollisionMode())
            return false;

        const auto obj = physactor->getStandingOnPtr();
        if (obj.isEmpty())
            return true; // assume standing on terrain (which is a non-object, so not collision tracked)

        ObjectMap::const_iterator foundObj = mObjects.find(obj.mRef);
        if (foundObj == mObjects.end())
            return false;

        if (!foundObj->second->isSolid())
            return false;

        return true;
    }

    RayCastingResult PhysicsSystem::castRay(const osg::Vec3f& from, const osg::Vec3f& to,
        const std::vector<OFWorld::ConstPtr>& ignore, const std::vector<OFWorld::Ptr>& targets, int mask,
        int group) const
    {
        if (from == to)
        {
            RayCastingResult result;
            result.mHit = false;
            return result;
        }
        btVector3 btFrom = Misc::Convert::toBullet(from);
        btVector3 btTo = Misc::Convert::toBullet(to);

        std::vector<const btCollisionObject*> ignoreList;
        std::vector<const btCollisionObject*> targetCollisionObjects;

        for (const auto& ptr : ignore)
        {
            if (!ptr.isEmpty())
            {
                const Actor* actor = getActor(ptr);
                if (actor)
                    ignoreList.push_back(actor->getCollisionObject());
                else
                {
                    const Object* object = getObject(ptr);
                    if (object)
                        ignoreList.push_back(object->getCollisionObject());
                }
            }
        }

        if (!targets.empty())
        {
            for (const OFWorld::Ptr& target : targets)
            {
                const Actor* actor = getActor(target);
                if (actor)
                    targetCollisionObjects.push_back(actor->getCollisionObject());
            }
        }

        ClosestNotMeRayResultCallback resultCallback(ignoreList, targetCollisionObjects, btFrom, btTo);
        resultCallback.m_collisionFilterGroup = group;
        resultCallback.m_collisionFilterMask = mask;

        mTaskScheduler->rayTest(btFrom, btTo, resultCallback);

        RayCastingResult result;
        result.mHit = resultCallback.hasHit();
        if (resultCallback.hasHit())
        {
            result.mHitPos = Misc::Convert::toOsg(resultCallback.m_hitPointWorld);
            result.mHitNormal = Misc::Convert::toOsg(resultCallback.m_hitNormalWorld);
            if (PtrHolder* ptrHolder = static_cast<PtrHolder*>(resultCallback.m_collisionObject->getUserPointer()))
                result.mHitObject = ptrHolder->getPtr();
        }
        return result;
    }

    RayCastingResult PhysicsSystem::castSphere(
        const osg::Vec3f& from, const osg::Vec3f& to, float radius, int mask, int group) const
    {
        btCollisionWorld::ClosestConvexResultCallback callback(
            Misc::Convert::toBullet(from), Misc::Convert::toBullet(to));
        callback.m_collisionFilterGroup = group;
        callback.m_collisionFilterMask = mask;

        btSphereShape shape(radius);
        const btQuaternion btrot = btQuaternion::getIdentity();

        mTaskScheduler->convexSweepTest(&shape, btTransform(btrot, Misc::Convert::toBullet(from)),
            btTransform(btrot, Misc::Convert::toBullet(to)), callback);

        RayCastingResult result;
        result.mHit = callback.hasHit();
        if (result.mHit)
        {
            result.mHitPos = Misc::Convert::toOsg(callback.m_hitPointWorld);
            result.mHitNormal = Misc::Convert::toOsg(callback.m_hitNormalWorld);
            if (auto* ptrHolder = static_cast<PtrHolder*>(callback.m_hitCollisionObject->getUserPointer()))
                result.mHitObject = ptrHolder->getPtr();
        }
        return result;
    }

    bool PhysicsSystem::getLineOfSight(const OFWorld::ConstPtr& actor1, const OFWorld::ConstPtr& actor2) const
    {
        if (actor1 == actor2)
            return true;

        const auto it1 = mActors.find(actor1.mRef);
        const auto it2 = mActors.find(actor2.mRef);
        if (it1 == mActors.end() || it2 == mActors.end())
            return false;

        return mTaskScheduler->getLineOfSight(it1->second, it2->second);
    }

    bool PhysicsSystem::isOnGround(const OFWorld::Ptr& actor)
    {
        Actor* physactor = getActor(actor);
        return physactor && physactor->getOnGround() && physactor->getCollisionMode();
    }

    namespace
    {
        // The material NifBullet::setContactMaterials put on the shape a contact is on: up the wrappers from the leaf
        // (the triangle) to the mesh, whose triangle is `index`
        std::uint8_t contactMaterialOf(const btCollisionObjectWrapper* wrapper, int index)
        {
            for (const btCollisionObjectWrapper* at = wrapper; at != nullptr; at = at->m_parent)
            {
                const btCollisionShape* shape = at->getCollisionShape();
                if (shape->getShapeType() == SCALED_TRIANGLE_MESH_SHAPE_PROXYTYPE)
                    shape = static_cast<const btScaledBvhTriangleMeshShape*>(shape)->getChildShape();
                if (const auto* mesh = dynamic_cast<const Resource::TriangleMeshShape*>(shape))
                {
                    const std::vector<std::uint8_t>& materials = mesh->mContactMaterials;
                    if (materials.size() == 1)
                        return materials.front();
                    if (index >= 0 && static_cast<std::size_t>(index) < materials.size())
                        return materials[index];
                    return NifBullet::sNoContactMaterial;
                }
                if (shape->getShapeType() == BOX_SHAPE_PROXYTYPE && shape->getUserIndex() >= 0)
                    return static_cast<std::uint8_t>(shape->getUserIndex());
                if (shape->isCompound())
                    break;
            }
            return NifBullet::sNoContactMaterial;
        }

        struct ElevatorContacts : public btCollisionWorld::ContactResultCallback
        {
            const btCollisionObject* mMe;
            bool mAny = false;
            bool mElevator = false;

            explicit ElevatorContacts(const btCollisionObject* me)
                : mMe(me)
            {
            }

            btScalar addSingleResult(btManifoldPoint&, const btCollisionObjectWrapper* wrap0, int, int index0,
                const btCollisionObjectWrapper* wrap1, int, int index1) override
            {
                const bool first = wrap0->getCollisionObject() == mMe;
                mAny = true;
                if (contactMaterialOf(first ? wrap1 : wrap0, first ? index1 : index0) == 15) // ELEVATOR
                    mElevator = true;
                return 0.f;
            }
        };
    }

    std::optional<bool> PhysicsSystem::touchesElevator(const OFWorld::ConstPtr& actor) const
    {
        const Actor* physactor = getActor(actor);
        if (physactor == nullptr || !physactor->getCollisionMode())
            return std::nullopt;
        btCollisionObject* me = physactor->getCollisionObject();
        ElevatorContacts contacts(me);
        contacts.m_collisionFilterGroup = me->getBroadphaseHandle()->m_collisionFilterGroup;
        contacts.m_collisionFilterMask = me->getBroadphaseHandle()->m_collisionFilterMask;
        contacts.m_closestDistanceThreshold = static_cast<btScalar>(0.1 * sHavokUnit);
        mTaskScheduler->contactTest(me, contacts);
        if (!contacts.mAny)
            return std::nullopt;
        return contacts.mElevator;
    }

    bool PhysicsSystem::canMoveToWaterSurface(const OFWorld::ConstPtr& actor, const float waterlevel)
    {
        const auto* physactor = getActor(actor);
        return physactor && physactor->canMoveToWaterSurface(waterlevel, mCollisionWorld.get());
    }

    osg::Vec3f PhysicsSystem::getHalfExtents(const OFWorld::ConstPtr& actor) const
    {
        const Actor* physactor = getActor(actor);
        if (physactor)
            return physactor->getHalfExtents();
        else
            return osg::Vec3f();
    }

    osg::Vec3f PhysicsSystem::getOriginalHalfExtents(const OFWorld::ConstPtr& actor) const
    {
        if (const Actor* physactor = getActor(actor))
            return physactor->getOriginalHalfExtents();
        else
            return osg::Vec3f();
    }

    osg::Vec3f PhysicsSystem::getRenderingHalfExtents(const OFWorld::ConstPtr& actor) const
    {
        const Actor* physactor = getActor(actor);
        if (physactor)
            return physactor->getRenderingHalfExtents();
        else
            return osg::Vec3f();
    }

    osg::BoundingBox PhysicsSystem::getBoundingBox(const OFWorld::ConstPtr& object) const
    {
        const Object* physobject = getObject(object);
        if (!physobject)
            return osg::BoundingBox();
        btVector3 min, max;
        mTaskScheduler->getAabb(physobject->getCollisionObject(), min, max);
        return osg::BoundingBox(Misc::Convert::toOsg(min), Misc::Convert::toOsg(max));
    }

    osg::Vec3f PhysicsSystem::getCollisionObjectPosition(const OFWorld::ConstPtr& actor) const
    {
        const Actor* physactor = getActor(actor);
        if (physactor)
            return physactor->getCollisionObjectPosition();
        else
            return osg::Vec3f();
    }

    std::vector<ContactPoint> PhysicsSystem::getCollisionsPoints(
        const OFWorld::ConstPtr& ptr, int collisionGroup, int collisionMask) const
    {
        btCollisionObject* me = nullptr;

        auto found = mObjects.find(ptr.mRef);
        if (found != mObjects.end())
            me = found->second->getCollisionObject();
        else
            return {};

        ContactTestResultCallback resultCallback(me);
        resultCallback.m_collisionFilterGroup = collisionGroup;
        resultCallback.m_collisionFilterMask = collisionMask;
        mTaskScheduler->contactTest(me, resultCallback);
        return resultCallback.mResult;
    }

    std::vector<OFWorld::Ptr> PhysicsSystem::getObjectsInBox(
        const osg::Vec3f& centre, const osg::Quat& rotation, const osg::Vec3f& halfExtents, int mask) const
    {
        btBoxShape shape(Misc::Convert::toBullet(halfExtents));
        btCollisionObject box;
        box.setCollisionShape(&shape);
        box.setWorldTransform(btTransform(Misc::Convert::toBullet(rotation), Misc::Convert::toBullet(centre)));
        ContactTestResultCallback resultCallback(&box);
        resultCallback.m_collisionFilterGroup = CollisionType_Actor;
        resultCallback.m_collisionFilterMask = mask;
        mTaskScheduler->contactTest(&box, resultCallback);
        std::vector<OFWorld::Ptr> objects;
        for (const ContactPoint& contact : resultCallback.mResult)
            if (std::find(objects.begin(), objects.end(), contact.mObject) == objects.end())
                objects.push_back(contact.mObject);
        return objects;
    }

    std::vector<OFWorld::Ptr> PhysicsSystem::getCollisions(
        const OFWorld::ConstPtr& ptr, int collisionGroup, int collisionMask) const
    {
        std::vector<OFWorld::Ptr> actors;
        for (auto& [actor, point, normal] : getCollisionsPoints(ptr, collisionGroup, collisionMask))
            actors.emplace_back(actor);
        return actors;
    }

    osg::Vec3f PhysicsSystem::traceDown(const OFWorld::Ptr& ptr, const osg::Vec3f& position, float maxHeight)
    {
        ActorMap::iterator found = mActors.find(ptr.mRef);
        if (found == mActors.end())
            return ptr.getRefData().getPosition().asVec3();
        return MovementSolver::traceDown(ptr, position, found->second.get(), mCollisionWorld.get(), maxHeight);
    }

    void PhysicsSystem::addHeightField(const float* heights, int x, int y, int size, int verts, float minH, float maxH,
        std::shared_ptr<const ESMTerrain::LandObject> holdObject)
    {
        mHeightFields[std::make_pair(x, y)] = std::make_unique<HeightField>(
            heights, x, y, size, verts, minH, maxH, std::move(holdObject), mTaskScheduler.get());
    }

    void PhysicsSystem::removeHeightField(int x, int y)
    {
        HeightFieldMap::iterator heightfield = mHeightFields.find(std::make_pair(x, y));
        if (heightfield != mHeightFields.end())
            mHeightFields.erase(heightfield);
    }

    const HeightField* PhysicsSystem::getHeightField(int x, int y) const
    {
        const auto heightField = mHeightFields.find(std::make_pair(x, y));
        if (heightField == mHeightFields.end())
            return nullptr;
        return heightField->second.get();
    }

    void PhysicsSystem::addObject(
        const OFWorld::Ptr& ptr, VFS::Path::NormalizedView mesh, osg::Quat rotation, int collisionType)
    {
        if (ptr.mRef->mData.mPhysicsPostponed)
            return;

        const VFS::Path::Normalized animationMesh = ptr.getClass().useAnim()
            ? Misc::ResourceHelpers::correctActorModelPath(mesh, mResourceSystem->getVFS())
            : VFS::Path::Normalized(mesh);
        std::shared_ptr<Resource::BulletShapeInstance> shapeInstance = mShapeManager->getInstance(animationMesh);
        if (!shapeInstance || !shapeInstance->mCollisionShape)
            return;

        assert(!getObject(ptr));

        // Override collision type based on shape content.
        switch (shapeInstance->mVisualCollisionType)
        {
            case Resource::VisualCollisionType::None:
                break;
            case Resource::VisualCollisionType::Default:
                collisionType = CollisionType_VisualOnly;
                break;
            case Resource::VisualCollisionType::Camera:
                collisionType = CollisionType_CameraOnly;
                break;
        }

        auto obj = std::make_shared<Object>(ptr, shapeInstance, rotation, collisionType, mTaskScheduler.get());
        mObjects.emplace(ptr.mRef, obj);

        if (obj->isAnimated())
            mAnimatedObjects.emplace(obj.get(), false);
    }

    void PhysicsSystem::remove(const OFWorld::Ptr& ptr)
    {
        if (auto foundObject = mObjects.find(ptr.mRef); foundObject != mObjects.end())
        {
            mAnimatedObjects.erase(foundObject->second.get());

            mObjects.erase(foundObject);
        }
        else if (auto foundActor = mActors.find(ptr.mRef); foundActor != mActors.end())
        {
            mActors.erase(foundActor);
        }
        // The 3D goes: a body that is down keeps where it lies (NV 0x570887, extra 0x3D)
        if (const auto found = mRagdolls.find(ptr.mRef); found != mRagdolls.end() && !found->second.mObject)
            if (OFScript::FalloutScripts* scripts = OFBase::Environment::get().getFalloutScripts())
                scripts->keepBodyPose(ptr, found->second.mRagdoll->pose());
        eraseRagdoll(ptr.mRef);
    }

    void PhysicsSystem::removeProjectile(const int projectileId)
    {
        ProjectileMap::iterator foundProjectile = mProjectiles.find(projectileId);
        if (foundProjectile != mProjectiles.end())
            mProjectiles.erase(foundProjectile);
    }

    void PhysicsSystem::updatePtr(const OFWorld::Ptr& old, const OFWorld::Ptr& updated)
    {
        if (auto foundObject = mObjects.find(old.mRef); foundObject != mObjects.end())
            foundObject->second->updatePtr(updated);
        else if (auto foundActor = mActors.find(old.mRef); foundActor != mActors.end())
            foundActor->second->updatePtr(updated);

        for (auto& [_, actor] : mActors)
        {
            if (actor->getStandingOnPtr() == old)
                actor->setStandingOnPtr(updated);
        }

        for (auto& [_, projectile] : mProjectiles)
        {
            if (projectile->getCaster() == old)
                projectile->setCaster(updated);
        }

        if (auto found = mRagdolls.find(old.mRef); found != mRagdolls.end())
            found->second.mPtr = updated;
        if (mGrabbed == old)
            mGrabbed = updated;
    }

    Actor* PhysicsSystem::getActor(const OFWorld::Ptr& ptr)
    {
        ActorMap::iterator found = mActors.find(ptr.mRef);
        if (found != mActors.end())
            return found->second.get();
        return nullptr;
    }

    const Actor* PhysicsSystem::getActor(const OFWorld::ConstPtr& ptr) const
    {
        ActorMap::const_iterator found = mActors.find(ptr.mRef);
        if (found != mActors.end())
            return found->second.get();
        return nullptr;
    }

    const Object* PhysicsSystem::getObject(const OFWorld::ConstPtr& ptr) const
    {
        ObjectMap::const_iterator found = mObjects.find(ptr.mRef);
        if (found != mObjects.end())
            return found->second.get();
        return nullptr;
    }

    Projectile* PhysicsSystem::getProjectile(int projectileId) const
    {
        ProjectileMap::const_iterator found = mProjectiles.find(projectileId);
        if (found != mProjectiles.end())
            return found->second.get();
        return nullptr;
    }

    void PhysicsSystem::updateScale(const OFWorld::Ptr& ptr)
    {
        if (auto foundObject = mObjects.find(ptr.mRef); foundObject != mObjects.end())
        {
            float scale = ptr.getCellRef().getScale();
            foundObject->second->setScale(scale);
            mTaskScheduler->updateSingleAabb(foundObject->second);
        }
        else if (auto foundActor = mActors.find(ptr.mRef); foundActor != mActors.end())
        {
            foundActor->second->updateScale();
            mTaskScheduler->updateSingleAabb(foundActor->second);
        }
    }

    void PhysicsSystem::updateRotation(const OFWorld::Ptr& ptr, osg::Quat rotate)
    {
        if (auto foundObject = mObjects.find(ptr.mRef); foundObject != mObjects.end())
        {
            foundObject->second->setRotation(rotate);
            mTaskScheduler->updateSingleAabb(foundObject->second);
        }
        else if (auto foundActor = mActors.find(ptr.mRef); foundActor != mActors.end())
        {
            if (!foundActor->second->isRotationallyInvariant())
            {
                foundActor->second->setRotation(rotate);
                mTaskScheduler->updateSingleAabb(foundActor->second);
            }
        }
    }

    void PhysicsSystem::updatePosition(const OFWorld::Ptr& ptr)
    {
        if (auto foundObject = mObjects.find(ptr.mRef); foundObject != mObjects.end())
        {
            foundObject->second->updatePosition();
            mTaskScheduler->updateSingleAabb(foundObject->second);
        }
        else if (auto foundActor = mActors.find(ptr.mRef); foundActor != mActors.end())
        {
            foundActor->second->updatePosition();
            mTaskScheduler->updateSingleAabb(foundActor->second, true);
        }
        // A body a script moves takes its ragdoll with it, turned about it as it turned
        if (auto found = mRagdolls.find(ptr.mRef); found != mRagdolls.end())
        {
            RagdollEntry& entry = found->second;
            const ESM::Position& position = ptr.getRefData().getPosition();
            const osg::Vec3f at = position.asVec3();
            if (at != entry.mAt || position.rot[2] != entry.mHeading)
            {
                const btTransform turn(btQuaternion(btVector3(0, 0, 1), entry.mHeading - position.rot[2]));
                const btTransform moved = btTransform(btQuaternion::getIdentity(), Misc::Convert::toBullet(at)) * turn
                    * btTransform(btQuaternion::getIdentity(), -Misc::Convert::toBullet(entry.mAt));
                entry.mRagdoll->moveBy(moved);
                entry.mAt = at;
                entry.mHeading = position.rot[2];
            }
        }
    }

    void PhysicsSystem::addCharacter(const OFWorld::Ptr& ptr, const CharacterShape& shape)
    {
        if (ptr.mRef->mData.mPhysicsPostponed || mActors.find(ptr.mRef) != mActors.end())
            return;
        auto actor = std::make_shared<Actor>(ptr, shape, mTaskScheduler.get());
        mActors.emplace(ptr.mRef, std::move(actor));
    }

    int PhysicsSystem::addProjectile(
        const OFWorld::Ptr& caster, const osg::Vec3f& position, VFS::Path::NormalizedView mesh, bool computeRadius)
    {
        std::shared_ptr<Resource::BulletShapeInstance> shapeInstance = mShapeManager->getInstance(mesh);
        assert(shapeInstance);
        float radius = computeRadius ? shapeInstance->mCollisionBox.mExtents.length() / 2.f : 1.f;

        mProjectileId++;

        auto projectile = std::make_shared<Projectile>(caster, position, radius, mTaskScheduler.get(), this);
        mProjectiles.emplace(mProjectileId, std::move(projectile));

        return mProjectileId;
    }

    void PhysicsSystem::setCaster(int projectileId, const OFWorld::Ptr& caster)
    {
        const auto foundProjectile = mProjectiles.find(projectileId);
        assert(foundProjectile != mProjectiles.end());
        auto* projectile = foundProjectile->second.get();

        projectile->setCaster(caster);
    }

    bool PhysicsSystem::toggleCollisionMode()
    {
        ActorMap::iterator found = mActors.find(OFMechanics::getPlayer().mRef);
        if (found != mActors.end())
        {
            bool cmode = found->second->getCollisionMode();
            cmode = !cmode;
            found->second->enableCollisionMode(cmode);
            // NB: Collision body isn't disabled for vanilla TCL compatibility
            return cmode;
        }

        return false;
    }

    void PhysicsSystem::queueObjectMovement(const OFWorld::Ptr& ptr, const osg::Vec3f& velocity)
    {
        ActorMap::iterator found = mActors.find(ptr.mRef);
        if (found != mActors.end())
            found->second->setVelocity(velocity);
    }

    void PhysicsSystem::clearQueuedMovement()
    {
        for (const auto& [_, actor] : mActors)
        {
            actor->setVelocity(osg::Vec3f());
            actor->setInertialForce(osg::Vec3f());
        }
    }

    void PhysicsSystem::prepareSimulation(bool willSimulate, std::vector<Simulation>& simulations)
    {
        assert(simulations.empty());
        simulations.reserve(mActors.size() + mProjectiles.size());
        const OFBase::World* world = OFBase::Environment::get().getWorld();
        for (const auto& [ref, physicActor] : mActors)
        {
            if (!physicActor->isActive())
                continue;

            auto ptr = physicActor->getPtr();

            const OFWorld::CellStore& cell = *ptr.getCell();

            // Nothing of Fallout walks on water or falls slowly
            float waterlevel = -std::numeric_limits<float>::max();
            const bool waterCollision = false;
            if (cell.getCell()->hasWater())
                waterlevel = cell.getWaterLevel();
            physicActor->setCanWaterWalk(waterCollision);
            const float slowFall = 1.f;
            const bool isPlayer = ptr == world->getPlayerConstPtr();
            // A dead actor moves no more by itself (a paralysed one is held by its actor)
            const OFScript::FalloutScripts* scripts = OFBase::Environment::get().getFalloutScripts();
            const bool inert = scripts != nullptr && scripts->isDead(ptr);

            simulations.emplace_back(ActorSimulation{
                physicActor, ActorFrameData{ *physicActor, inert, waterCollision, slowFall, waterlevel, isPlayer } });

            // if the simulation will run, a jump request will be fulfilled. Update mechanics accordingly.
            if (willSimulate)
                handleJump(ptr);
        }

        for (const auto& [id, projectile] : mProjectiles)
        {
            simulations.emplace_back(ProjectileSimulation{ projectile, ProjectileFrameData{ *projectile } });
        }
    }

    void PhysicsSystem::stepSimulation(
        float dt, bool skipSimulation, osg::Timer_t frameStart, unsigned int frameNumber, osg::Stats& stats)
    {
        for (auto& [animatedObject, changed] : mAnimatedObjects)
        {
            if (animatedObject->animateCollisionShapes())
            {
                auto obj = mObjects.find(animatedObject->getPtr().mRef);
                assert(obj != mObjects.end());
                mTaskScheduler->updateSingleAabb(obj->second);
                changed = true;
            }
            else
            {
                changed = false;
            }
        }
        for (auto& [_, object] : mObjects)
            object->resetCollisions();

#ifndef BT_NO_PROFILE
        CProfileManager::Reset();
        CProfileManager::Increment_Frame_Counter();
#endif

        mTimeAccum += dt;

        if (!skipSimulation && dt > 0.f && !mRagdolls.empty())
        {
            // The ragdoll world reads the shapes of the objects around it, which a worker can still be scaling
            mTaskScheduler->waitForWorkers();
            stepRagdolls(dt);
        }

        if (skipSimulation)
            mTaskScheduler->resetSimulation(mActors);
        else
        {
            std::vector<Simulation>& simulations = mSimulations[mSimulationsCounter++ % mSimulations.size()];
            prepareSimulation(mTimeAccum >= mPhysicsDt, simulations);
            // modifies mTimeAccum
            mTaskScheduler->applyQueuedMovements(mTimeAccum, simulations, frameStart, frameNumber, stats);
        }
    }

    bool PhysicsSystem::startRagdoll(const OFWorld::Ptr& ptr, VFS::Path::NormalizedView model,
        const std::function<osg::ref_ptr<osg::MatrixTransform>(std::string_view)>& findBone)
    {
        if (model.value().empty())
            return false;
        const std::string path(model.value());
        auto data = mRagdollData.find(path);
        if (data == mRagdollData.end())
        {
            std::shared_ptr<const RagdollData> read;
            try
            {
                read = readRagdollData(
                    mResourceSystem->getNifFileManager()->get(Misc::ResourceHelpers::correctMeshPath(model)));
            }
            catch (const std::exception& e)
            {
                Log(Debug::Warning) << "Ragdoll: cannot read " << path << ": " << e.what();
            }
            data = mRagdollData.emplace(path, std::move(read)).first;
        }
        if (data->second == nullptr)
            return false;
        std::vector<osg::ref_ptr<osg::MatrixTransform>> bones;
        for (const RagdollData::Bone& bone : data->second->mBones)
            bones.push_back(findBone(bone.mName));
        // The settings of the water of Havok (the plugins', else the executable's)
        FalloutScript::Ragdoll::WaterSettings water;
        if (OFScript::FalloutScripts* scripts = OFBase::Environment::get().getFalloutScripts())
        {
            const std::pair<std::uint32_t, const char*> materials[] = { { 0, "fBuoyancyStone" },
                { 1, "fBuoyancyCloth" }, { 2, "fBuoyancyDirt" }, { 3, "fBuoyancyGlass" }, { 4, "fBuoyancyGrass" },
                { 5, "fBuoyancyMetal" }, { 6, "fBuoyancyOrganic" }, { 7, "fBuoyancySkin" }, { 8, "fBuoyancyWater" },
                { 9, "fBuoyancyWood" }, { 24, "fBuoyancyBottle" }, { 25, "fBuoyancySodaCan" } };
            for (const auto& [material, name] : materials)
                water.mMaterialBuoyancy[material] = static_cast<float>(scripts->gameSettingValue(name));
            water.mMultBody = static_cast<float>(scripts->gameSettingValue("fBuoyancyMultBody"));
            water.mMultExtremity = static_cast<float>(scripts->gameSettingValue("fBuoyancyMultExtremity"));
            water.mMaxSpeed = static_cast<float>(scripts->gameSettingValue("fSubmergedMaxSpeed"));
            water.mLinearDampingH = static_cast<float>(scripts->gameSettingValue("fSubmergedLinearDampingH"));
            water.mLinearDampingV = static_cast<float>(scripts->gameSettingValue("fSubmergedLinearDampingV"));
            water.mAngularDamping = static_cast<float>(scripts->gameSettingValue("fSubmergedAngularDamping"));
        }
        eraseRagdoll(ptr.mRef);
        auto ragdoll = std::make_unique<Ragdoll>(data->second, bones, *mRagdollWorld, *mTaskScheduler, water);
        if (!ragdoll->valid())
        {
            Log(Debug::Warning) << "Ragdoll: " << ptr.getCellRef().getRefId() << " has no bones for the bodies of "
                                << path;
            return false;
        }
        // One that was down when its cell was unloaded or the game was saved lies as it did (NV 0x562ED0)
        if (OFScript::FalloutScripts* scripts = OFBase::Environment::get().getFalloutScripts())
            if (const auto pose = scripts->takeBodyPose(ptr); !pose.empty() && ragdoll->setPose(pose))
                Log(Debug::Info) << "Ragdoll: " << ptr.getCellRef().getRefId() << " lies where it was";
        const btVector3 root = ragdoll->rootPosition();
        Log(Debug::Info) << "Ragdoll: " << ptr.getCellRef().getRefId() << " falls with " << data->second->mBones.size()
                         << " bodies and " << data->second->mJoints.size() << " constraints of " << path << " at "
                         << root.x() << " " << root.y() << " " << root.z();
        const ESM::Position& position = ptr.getRefData().getPosition();
        RagdollEntry entry;
        entry.mRagdoll = std::move(ragdoll);
        entry.mPtr = ptr;
        entry.mLabel = ptr.getCellRef().getRefId().toDebugString();
        entry.mAt = position.asVec3();
        entry.mHeading = position.rot[2];
        mRagdolls.emplace(ptr.mRef, std::move(entry));
        return true;
    }

    void PhysicsSystem::stopRagdoll(const OFWorld::Ptr& ptr)
    {
        eraseRagdoll(ptr.mRef);
    }

    void PhysicsSystem::eraseRagdoll(const OFWorld::LiveCellRefBase* ref)
    {
        auto found = mRagdolls.find(ref);
        if (found == mRagdolls.end())
            return;
        if (mGrabbed.mRef == ref)
            releaseGrab();
        if (found->second.mObject)
            endObjectBody(found->second);
        mRagdolls.erase(found);
    }

    void PhysicsSystem::endObjectBody(RagdollEntry& entry)
    {
        // The static collision of the object is back (the mask it is made with, Object::Object)
        if (auto object = mObjects.find(entry.mPtr.mRef); object != mObjects.end())
            mTaskScheduler->setCollisionFilterMask(object->second->getCollisionObject(),
                CollisionType_Actor | CollisionType_HeightMap | CollisionType_Projectile);
        if (osg::MatrixTransform* bone = entry.mRagdoll->firstBone())
            bone->setMatrix(entry.mBoneLocal);
    }

    PhysicsSystem::GrabBody PhysicsSystem::grabBody(const OFWorld::Ptr& ptr, VFS::Path::NormalizedView model)
    {
        GrabBody body;
        if (auto found = mRagdolls.find(ptr.mRef); found != mRagdolls.end())
        {
            const Ragdoll& ragdoll = *found->second.mRagdoll;
            const btRigidBody* first = ragdoll.firstBody();
            if (first == nullptr)
                return body;
            body.mHasBody = true;
            // A ragdoll's bodies are all moved by Havok
            body.mDynamic = !first->isStaticOrKinematicObject();
            body.mMass = first->getInvMass() > 0 ? 1.f / first->getInvMass() : 0.f;
            body.mMass3D = ragdoll.mass();
            body.mLayer = ragdoll.firstLayer();
            body.mJoined = ragdoll.firstBodyJoined();
            return body;
        }
        if (model.value().empty())
            return body;
        const std::string path(model.value());
        auto data = mRagdollData.find(path);
        if (data == mRagdollData.end())
        {
            std::shared_ptr<const RagdollData> read;
            try
            {
                read = readRagdollData(
                    mResourceSystem->getNifFileManager()->get(Misc::ResourceHelpers::correctMeshPath(model)));
            }
            catch (const std::exception& e)
            {
                Log(Debug::Warning) << "Grab: cannot read " << path << ": " << e.what();
            }
            data = mRagdollData.emplace(path, std::move(read)).first;
        }
        if (data->second == nullptr || data->second->mBones.empty())
            return body;
        const Nif::bhkRigidBodyCInfo& first = data->second->mBones.front().mBody->mInfo;
        body.mHasBody = true;
        // The motion of the file: keyframed (6) and fixed (7) are the KEYFRAMED (4) and FIXED (5) of the motion of
        // the running game (0x517670) that the grab lets go of at once
        body.mDynamic = first.mMotionType != Nif::HkMotionType::Motion_Keyframed
            && first.mMotionType != Nif::HkMotionType::Motion_Fixed;
        body.mMass = first.mMass;
        for (const RagdollData::Bone& bone : data->second->mBones)
            body.mMass3D += bone.mBody->mInfo.mMass;
        body.mLayer = data->second->mBones.front().mBody->mHavokFilter.mLayer;
        body.mJoined = std::any_of(data->second->mJoints.begin(), data->second->mJoints.end(),
            [](const RagdollData::Joint& joint) { return joint.mA == 0 || joint.mB == 0; });
        return body;
    }

    bool PhysicsSystem::startGrab(const OFWorld::Ptr& ptr, VFS::Path::NormalizedView model,
        const std::function<osg::ref_ptr<osg::MatrixTransform>(std::string_view)>& findBone, const osg::Vec3f& anchor,
        const FalloutScript::Grab::Spring& spring)
    {
        releaseGrab();
        auto found = mRagdolls.find(ptr.mRef);
        if (found == mRagdolls.end())
        {
            // An object: its bodies are moved by Havok from now on, and its static collision is put aside
            const SceneUtil::PositionAttitudeTransform* base = ptr.getRefData().getBaseNode();
            if (base == nullptr || base->getParentalNodePaths().empty() || !startRagdoll(ptr, model, findBone))
                return false;
            found = mRagdolls.find(ptr.mRef);
            RagdollEntry& entry = found->second;
            osg::MatrixTransform* bone = entry.mRagdoll->firstBone();
            if (bone == nullptr || bone->getParentalNodePaths().empty())
            {
                eraseRagdoll(ptr.mRef);
                return false;
            }
            entry.mObject = true;
            entry.mBoneLocal = bone->getMatrix();
            entry.mBoneInReference = osg::computeLocalToWorld(bone->getParentalNodePaths().front())
                * osg::Matrix::inverse(osg::computeLocalToWorld(base->getParentalNodePaths().front()));
            if (auto object = mObjects.find(ptr.mRef); object != mObjects.end())
            {
                mTaskScheduler->setCollisionFilterMask(object->second->getCollisionObject(), 0);
                // what touches the copies of the bodies touches the object
                entry.mRagdoll->setUserPointer(object->second.get());
            }
        }
        btRigidBody* body = found->second.mRagdoll->firstBody();
        if (body == nullptr)
            return false;
        mGrabSpring
            = std::make_unique<GrabSpring>(*body, Misc::Convert::toBullet(anchor), spring, NifBullet::sHavokScale);
        mRagdollWorld->addAction(mGrabSpring.get());
        mGrabbed = ptr;
        return true;
    }

    void PhysicsSystem::setGrabTarget(const osg::Vec3f& target)
    {
        if (mGrabSpring != nullptr)
            mGrabSpring->setTarget(Misc::Convert::toBullet(target));
    }

    PhysicsSystem::GrabHold PhysicsSystem::grabHold() const
    {
        GrabHold hold;
        if (mGrabSpring == nullptr)
            return hold;
        hold.mPtr = mGrabbed;
        if (auto found = mRagdolls.find(mGrabbed.mRef); found != mRagdolls.end())
            hold.mPulled = !found->second.mObject || (found->second.mRagdoll->data().mBsxFlags & 8) != 0;
        hold.mStretch = static_cast<float>((mGrabSpring->anchor() - mGrabSpring->target()).length());
        const btRigidBody& body = mGrabSpring->body();
        hold.mMass = body.getInvMass() > 0 ? 1.f / body.getInvMass() : 0.f;
        // The bodies the held body touches now (the contacts of its pairs in the world of the bodies)
        btDispatcher& dispatcher = *mRagdollWorld->getDispatcher();
        for (int i = 0; i < dispatcher.getNumManifolds(); ++i)
        {
            const btPersistentManifold& manifold = *dispatcher.getManifoldByIndexInternal(i);
            if (manifold.getNumContacts() == 0)
                continue;
            const btCollisionObject* other = nullptr;
            if (manifold.getBody0() == &body)
                other = manifold.getBody1();
            else if (manifold.getBody1() == &body)
                other = manifold.getBody0();
            if (other == nullptr)
                continue; // a contact of two other bodies
            if (const btRigidBody* touched = btRigidBody::upcast(other);
                touched != nullptr && touched->getInvMass() > 0)
                hold.mHeaviestTouched = std::max(hold.mHeaviestTouched, static_cast<float>(1 / touched->getInvMass()));
        }
        return hold;
    }

    void PhysicsSystem::pullGrab(float factor)
    {
        if (mGrabSpring == nullptr || factor == 0.f)
            return;
        const btVector3 change = (mGrabSpring->anchor() - mGrabSpring->target()) * factor;
        const auto found = mRagdolls.find(mGrabbed.mRef);
        if (found != mRagdolls.end()
            && (!found->second.mObject || (found->second.mRagdoll->data().mBsxFlags & 0x80) != 0))
        {
            found->second.mRagdoll->addVelocity(change);
            return;
        }
        btRigidBody& body = mGrabSpring->body();
        body.setLinearVelocity(body.getLinearVelocity() + change);
        body.activate(true);
    }

    void PhysicsSystem::releaseGrab()
    {
        if (mGrabSpring == nullptr)
            return;
        mRagdollWorld->removeAction(mGrabSpring.get());
        // 0x961317: the body is woken, and falls with the speed it has
        mGrabSpring->body().activate(true);
        mGrabSpring.reset();
        mGrabbed = OFWorld::Ptr();
    }

    std::vector<PhysicsSystem::BodyPlace> PhysicsSystem::takeObjectBodyPlaces()
    {
        return std::exchange(mObjectPlaces, {});
    }

    void PhysicsSystem::placedObjectBody(const OFWorld::Ptr& ptr, bool rested)
    {
        auto found = mRagdolls.find(ptr.mRef);
        if (found == mRagdolls.end())
            return;
        if (!found->second.mObject)
        {
            // the node of the character moved with its reference, the bones did not
            found->second.mRagdoll->sync();
            return;
        }
        if (rested && mGrabbed.mRef != ptr.mRef)
        {
            eraseRagdoll(ptr.mRef);
            return;
        }
        if (osg::MatrixTransform* bone = found->second.mRagdoll->firstBone())
            bone->setMatrix(found->second.mBoneLocal);
    }

    bool PhysicsSystem::hasRagdoll(const OFWorld::ConstPtr& ptr) const
    {
        return mRagdolls.count(ptr.mRef) != 0;
    }

    std::vector<std::pair<OFWorld::Ptr, std::vector<FalloutScript::Ragdoll::BodyPose>>>
    PhysicsSystem::ragdollPoses() const
    {
        std::vector<std::pair<OFWorld::Ptr, std::vector<FalloutScript::Ragdoll::BodyPose>>> result;
        for (const auto& [ref, entry] : mRagdolls)
            if (!entry.mObject)
                result.emplace_back(entry.mPtr, entry.mRagdoll->pose());
        return result;
    }

    std::optional<float> PhysicsSystem::waterHeightAt(const btVector3& position) const
    {
        if (mWaterEnabled)
            return mWaterHeight;
        for (const auto& [grid, tile] : mWaterTiles)
        {
            const float x = static_cast<float>(position.x()) / tile.mSize;
            const float y = static_cast<float>(position.y()) / tile.mSize;
            if (static_cast<int>(std::floor(x)) == tile.mX && static_cast<int>(std::floor(y)) == tile.mY)
                return tile.mHeight;
        }
        return std::nullopt;
    }

    void PhysicsSystem::stepRagdolls(float dt)
    {
        // What is near the bodies: the world, the ground, the doors and the living (whose bodies push them). An actor
        // that is down is its ragdoll and not its controller.
        struct Near
        {
            const btCollisionObject* mSource;
            const btCollisionShape* mShape;
            btTransform mTransform;
            bool mMoves;
        };
        std::vector<Near> near;
        std::unordered_set<const btCollisionObject*> seen;
        constexpr int solid = CollisionType_World | CollisionType_HeightMap | CollisionType_Door | CollisionType_Actor;
        for (const auto& [ref, entry] : mRagdolls)
        {
            btVector3 min, max;
            entry.mRagdoll->getAabb(min, max);
            const btVector3 margin(64, 64, 64);
            mTaskScheduler->forEachOverlap(min - margin, max + margin, [&](const btCollisionObject& object) {
                const int group = object.getBroadphaseHandle()->m_collisionFilterGroup;
                if ((group & solid) == 0 || !seen.insert(&object).second)
                    return;
                // the controller of a dead character that has no bodies is in nobody's way
                if (group == CollisionType_Actor
                    && (object.getBroadphaseHandle()->m_collisionFilterMask & CollisionType_Actor) == 0)
                    return;
                // the static collision of an object whose bodies Havok moves is not copied either
                if ((group & (CollisionType_Actor | CollisionType_World | CollisionType_Door)) != 0)
                    if (const auto* holder = static_cast<const PtrHolder*>(object.getUserPointer()))
                        if (mRagdolls.count(holder->getPtr().mRef) != 0)
                            return;
                near.push_back({ &object, object.getCollisionShape(), object.getWorldTransform(),
                    group == CollisionType_Actor || group == CollisionType_Door });
            });
        }
        // A copy of what is no longer near, or has another shape, goes
        std::unordered_map<const btCollisionObject*, const Near*> wanted;
        for (const Near& entry : near)
            wanted.emplace(entry.mSource, &entry);
        for (auto it = mRagdollMirrors.begin(); it != mRagdollMirrors.end();)
        {
            const auto found = wanted.find(it->first);
            if (found == wanted.end() || found->second->mShape != it->second.mShape)
            {
                mRagdollWorld->removeCollisionObject(it->second.mObject.get());
                it = mRagdollMirrors.erase(it);
            }
            else
                ++it;
        }
        for (const Near& entry : near)
        {
            auto found = mRagdollMirrors.find(entry.mSource);
            if (found == mRagdollMirrors.end())
            {
                RagdollMirror mirror;
                mirror.mObject = std::make_unique<btCollisionObject>();
                mirror.mObject->setCollisionShape(const_cast<btCollisionShape*>(entry.mShape));
                mirror.mShape = entry.mShape;
                if (entry.mMoves)
                    mirror.mObject->setCollisionFlags(
                        mirror.mObject->getCollisionFlags() | btCollisionObject::CF_KINEMATIC_OBJECT);
                mirror.mObject->setWorldTransform(entry.mTransform);
                mRagdollWorld->addCollisionObject(mirror.mObject.get(), 2, 1);
                mRagdollMirrors.emplace(entry.mSource, std::move(mirror));
            }
            // a script can move any object, not only actors and doors
            else if (!(found->second.mObject->getWorldTransform() == entry.mTransform))
            {
                found->second.mObject->setWorldTransform(entry.mTransform);
                mRagdollWorld->updateSingleAabb(found->second.mObject.get());
            }
        }

        const btVector3 gravity = mRagdollWorld->getGravity();
        const auto waterAt = [this](const btVector3& position) { return waterHeightAt(position); };
        for (const auto& [ref, entry] : mRagdolls)
            entry.mRagdoll->applyWater(waterAt, dt, gravity);
        mRagdollWorld->stepSimulation(dt, 4, 1.f / 60.f);
        for (auto& [ref, entry] : mRagdolls)
        {
            entry.mRagdoll->sync();
            entry.mAge += dt;
            // (for the rounds: a body comes to rest, fallout-rules.md A.K3)
            if (!entry.mRested && entry.mRagdoll->isAsleep())
            {
                entry.mRested = true;
                const btVector3 root = entry.mRagdoll->rootPosition();
                Log(Debug::Info) << "Ragdoll: " << entry.mLabel << " comes to rest after " << entry.mAge << " s at "
                                 << root.x() << " " << root.y() << " " << root.z();
            }
            else if (entry.mRested && !entry.mRagdoll->isAsleep())
                entry.mRested = false;
            if (entry.mPtr.isEmpty())
                continue;
            if (!entry.mObject)
            {
                // (not the player's: 0x886D4D)
                const osg::Vec3f at = Misc::Convert::toOsg(entry.mRagdoll->rootBonePosition());
                if (at == entry.mAt || entry.mPtr == OFMechanics::getPlayer())
                    continue;
                entry.mAt = at;
                BodyPlace place;
                place.mPtr = entry.mPtr;
                place.mPosition = at;
                mObjectPlaces.push_back(std::move(place));
                continue;
            }
            // The reference of an object follows its bodies: where the node of the first body is, less its place in
            // the model
            const osg::MatrixTransform* bone = entry.mRagdoll->firstBone();
            if (bone == nullptr || bone->getParentalNodePaths().empty())
                continue;
            const osg::Matrix reference = osg::Matrix::inverse(entry.mBoneInReference)
                * osg::computeLocalToWorld(bone->getParentalNodePaths().front());
            osg::Vec3d translation, scale;
            osg::Quat rotation, scaleOrientation;
            reference.decompose(translation, rotation, scale, scaleOrientation);
            BodyPlace place;
            place.mPtr = entry.mPtr;
            place.mPosition = osg::Vec3f(translation);
            place.mRotation = Misc::toEulerAnglesZYX(rotation);
            place.mRested = entry.mRagdoll->isAsleep() && mGrabbed.mRef != ref;
            // the move of the reference does not take the bodies along (updatePosition)
            entry.mAt = place.mPosition;
            entry.mHeading = place.mRotation.z();
            mObjectPlaces.push_back(std::move(place));
        }
    }

    void PhysicsSystem::moveActors()
    {
        auto* player = getActor(OFMechanics::getPlayer());
        const auto world = OFBase::Environment::get().getWorld();

        // copy new ptr position in temporary vector. player is handled separately as its movement might change active
        // cell.
        mActorsPositions.clear();
        if (!mActors.empty())
            mActorsPositions.reserve(mActors.size() - 1);
        for (const auto& [ptr, physicActor] : mActors)
        {
            if (physicActor.get() == player)
                continue;
            mActorsPositions.emplace_back(physicActor->getPtr(), physicActor->getSimulationPosition());
        }

        for (const auto& [ptr, pos] : mActorsPositions)
            world->moveObject(ptr, pos, false, false);

        if (player != nullptr)
            world->moveObject(player->getPtr(), player->getSimulationPosition(), false, false);
    }

    void PhysicsSystem::updateAnimatedCollisionShape(const OFWorld::Ptr& object)
    {
        ObjectMap::iterator found = mObjects.find(object.mRef);
        if (found != mObjects.end())
            if (found->second->animateCollisionShapes())
                mTaskScheduler->updateSingleAabb(found->second);
    }

    void PhysicsSystem::debugDraw()
    {
        if (mDebugDrawEnabled)
            mTaskScheduler->debugDraw();
    }

    bool PhysicsSystem::isActorStandingOn(const OFWorld::Ptr& actor, const OFWorld::ConstPtr& object) const
    {
        const auto physActor = mActors.find(actor.mRef);
        if (physActor != mActors.end())
            return physActor->second->getStandingOnPtr() == object;
        return false;
    }

    void PhysicsSystem::getActorsStandingOn(const OFWorld::ConstPtr& object, std::vector<OFWorld::Ptr>& out) const
    {
        for (const auto& [_, actor] : mActors)
        {
            if (actor->getStandingOnPtr() == object)
                out.emplace_back(actor->getPtr());
        }
    }

    bool PhysicsSystem::isObjectCollidingWith(const OFWorld::ConstPtr& object, ScriptedCollisionType type) const
    {
        auto found = mObjects.find(object.mRef);
        if (found != mObjects.end())
            return found->second->collidedWith(type);
        return false;
    }

    void PhysicsSystem::getActorsCollidingWith(const OFWorld::ConstPtr& object, std::vector<OFWorld::Ptr>& out) const
    {
        std::vector<OFWorld::Ptr> collisions = getCollisions(object, CollisionType_World, CollisionType_Actor);
        out.insert(out.end(), collisions.begin(), collisions.end());
    }

    void PhysicsSystem::disableWater()
    {
        if (mWaterEnabled)
        {
            mWaterEnabled = false;
            updateWater();
        }
    }

    void PhysicsSystem::enableWater(float height)
    {
        if (!mWaterEnabled || mWaterHeight != height)
        {
            mWaterEnabled = true;
            mWaterHeight = height;
            updateWater();
        }
    }

    void PhysicsSystem::setWaterHeight(float height)
    {
        if (mWaterHeight != height)
        {
            mWaterHeight = height;
            updateWater();
        }
    }

    void PhysicsSystem::updateWater()
    {
        if (mWaterCollisionObject)
        {
            mTaskScheduler->removeCollisionObject(mWaterCollisionObject.get());
        }

        if (!mWaterEnabled)
        {
            mWaterCollisionObject.reset();
            return;
        }

        mWaterCollisionObject = std::make_unique<btCollisionObject>();
        mWaterCollisionShape = std::make_unique<btStaticPlaneShape>(btVector3(0, 0, 1), mWaterHeight);
        mWaterCollisionObject->setCollisionShape(mWaterCollisionShape.get());
        mTaskScheduler->addCollisionObject(
            mWaterCollisionObject.get(), CollisionType_Water, CollisionType_Actor | CollisionType_Projectile);
    }

    void PhysicsSystem::addWaterTile(int gridX, int gridY, float height, float size)
    {
        removeWaterTile(gridX, gridY);

        // Only the surface, as the plane of water of the other worlds is for what hits it: a slab would be a wall at
        // the edge of the cell that a projectile under the surface runs into
        const float half = size / 2;
        WaterTile tile;
        tile.mMesh = std::make_unique<btTriangleMesh>();
        tile.mMesh->addTriangle(btVector3(-half, -half, 0), btVector3(half, -half, 0), btVector3(half, half, 0));
        tile.mMesh->addTriangle(btVector3(-half, -half, 0), btVector3(half, half, 0), btVector3(-half, half, 0));
        tile.mShape = std::make_unique<btBvhTriangleMeshShape>(tile.mMesh.get(), false);
        tile.mObject = std::make_unique<btCollisionObject>();
        tile.mObject->setCollisionShape(tile.mShape.get());
        tile.mObject->setWorldTransform(
            btTransform(btQuaternion::getIdentity(), btVector3((gridX + 0.5f) * size, (gridY + 0.5f) * size, height)));
        tile.mHeight = height;
        tile.mSize = size;
        tile.mX = gridX;
        tile.mY = gridY;
        mTaskScheduler->addCollisionObject(
            tile.mObject.get(), CollisionType_Water, CollisionType_Actor | CollisionType_Projectile);
        mWaterTiles.emplace(std::pair(gridX, gridY), std::move(tile));
    }

    void PhysicsSystem::removeWaterTile(int gridX, int gridY)
    {
        const auto found = mWaterTiles.find({ gridX, gridY });
        if (found == mWaterTiles.end())
            return;
        mTaskScheduler->removeCollisionObject(found->second.mObject.get());
        mWaterTiles.erase(found);
    }

    bool PhysicsSystem::isAreaOccupiedByOtherActor(
        const OFWorld::LiveCellRefBase* actor, const osg::Vec3f& position, const float radius) const
    {
        const btCollisionObject* ignoredObject = nullptr;
        if (const auto it = mActors.find(actor); it != mActors.end())
            ignoredObject = it->second->getCollisionObject();
        const btVector3 bulletPosition = Misc::Convert::toBullet(position);
        const btVector3 aabbMin = bulletPosition - btVector3(radius, radius, radius);
        const btVector3 aabbMax = bulletPosition + btVector3(radius, radius, radius);
        const int mask = OFPhysics::CollisionType_Actor;
        const int group = OFPhysics::CollisionType_AnyPhysical;
        HasSphereCollisionCallback callback(bulletPosition, radius, mask, group, ignoredObject);
        mTaskScheduler->aabbTest(aabbMin, aabbMax, callback);
        return callback.getResult();
    }

    void PhysicsSystem::reportStats(unsigned int frameNumber, osg::Stats& stats) const
    {
        stats.setAttribute(frameNumber, "Physics Actors", static_cast<double>(mActors.size()));
        stats.setAttribute(frameNumber, "Physics Objects", static_cast<double>(mObjects.size()));
        stats.setAttribute(frameNumber, "Physics Projectiles", static_cast<double>(mProjectiles.size()));
        stats.setAttribute(frameNumber, "Physics HeightFields", static_cast<double>(mHeightFields.size()));
    }

    void PhysicsSystem::reportCollision(const btVector3& position, const btVector3& normal)
    {
        if (mDebugDrawEnabled)
            mDebugDrawer->addCollision(position, normal);
    }

    ActorFrameData::ActorFrameData(
        Actor& actor, bool inert, bool waterCollision, float slowFall, float waterlevel, bool isPlayer)
        : mPosition()
        , mStandingOn(nullptr)
        , mIsOnGround(actor.getOnGround())
        , mIsOnSlope(actor.getOnSlope())
        , mWalkingOnWater(false)
        , mInert(inert)
        , mCollisionObject(actor.getCollisionObject())
        // The character swims when the water is above 0.7 of its height (rule C.W1, FalloutNV.exe 0x889946)
        , mSwimLevel(waterlevel
              - (actor.getRenderingHalfExtents().z() * 2 * static_cast<float>(FalloutScript::Movement::swimmingLine)))
        , mSlowFall(slowFall)
        , mRotation()
        , mMovement(actor.velocity())
        , mWaterlevel(waterlevel)
        , mHalfExtentsZ(actor.getHalfExtents().z())
        , mStepHeight(actor.getStepHeight())
        , mOldHeight(0)
        , mStuckFrames(0)
        , mFlying(OFBase::Environment::get().getWorld()->isFlying(actor.getPtr()))
        , mWasOnGround(actor.getOnGround())
        , mWaterCollision(waterCollision)
        , mSkipCollisionDetection(!actor.getCollisionMode())
        , mIsPlayer(isPlayer)
    {
    }

    ProjectileFrameData::ProjectileFrameData(Projectile& projectile)
        : mPosition(projectile.getPosition())
        , mMovement(projectile.velocity())
        , mCaster(projectile.getCasterCollisionObject())
        , mCollisionObject(projectile.getCollisionObject())
        , mProjectile(&projectile)
    {
    }

    LOSRequest::LOSRequest(const std::weak_ptr<Actor>& a1, const std::weak_ptr<Actor>& a2)
        : mResult(false)
        , mStale(false)
        , mAge(0)
    {
        // we use raw actor pointer pair to uniquely identify request
        // sort the pointer value in ascending order to not duplicate equivalent requests, eg. getLOS(A, B) and
        // getLOS(B, A)
        auto* raw1 = a1.lock().get();
        auto* raw2 = a2.lock().get();
        assert(raw1 != raw2);
        if (raw1 < raw2)
        {
            mActors = { a1, a2 };
            mRawActors = { raw1, raw2 };
        }
        else
        {
            mActors = { a2, a1 };
            mRawActors = { raw2, raw1 };
        }
    }

    bool operator==(const LOSRequest& lhs, const LOSRequest& rhs) noexcept
    {
        return lhs.mRawActors == rhs.mRawActors;
    }
}
