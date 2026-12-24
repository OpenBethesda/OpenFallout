#include "worldimp.hpp"

#include <utility>

#include <components/debug/debuglog.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/rotationflags.hpp"
#include "../mwmechanics/actorutil.hpp"
#include "../mwphysics/actor.hpp"
#include "../mwphysics/physicssystem.hpp"
#include "../mwrender/animation.hpp"
#include "../mwrender/camera.hpp"
#include "../mwrender/renderingmanager.hpp"
#include "../mwscript/charactertype.hpp"
#include "../mwscript/falloutscripts.hpp"

#include "class.hpp"

// The player's grab of an object with the Z key (fallout-rules.md "Grab"): FalloutNV.exe 0x95F6C0 each frame of the
// player, 0x95F930 to start, 0x960520 to hold, 0x961280 to let go. The body is held by a spring (OFPhysics::GrabSpring)
// in the world of the bodies that Havok moves; an object's reference follows its bodies until they come to rest.

namespace OFWorld
{
    namespace
    {
        /// The ray of the grab (NV 0x8AFF80): from the Camera1st node of the first person's skeleton (0x94E557), plus
        /// the offset of the camera behind it in the third person ([player+0xD58], 0x94B863), which is where this
        /// engine puts the camera (FalloutPlayerBody::placeArms puts the arms so that their Camera1st is at the
        /// camera); it points along the player's heading and pitch in both views, not the camera's
        std::pair<osg::Vec3f, osg::Vec3f> cameraView(OFRender::RenderingManager& rendering, const OFWorld::Ptr& player)
        {
            const float* rot = player.getRefData().getPosition().rot;
            const osg::Quat facing = osg::Quat(rot[0], osg::Vec3f(-1, 0, 0)) * osg::Quat(rot[2], osg::Vec3f(0, 0, -1));
            return { osg::Vec3f(rendering.getCamera()->getPosition()), facing * osg::Vec3f(0, 1, 0) };
        }
    }

    bool World::playerGrabBlocksRunning()
    {
        OFScript::FalloutScripts* scripts = OFBase::Environment::get().getFalloutScripts();
        return scripts != nullptr && mGrabMass > 0.f
            && FalloutScript::Grab::blocksRunning(mGrabMass, scripts->grabSettings());
    }

    void World::releasePlayerGrab()
    {
        if (mPhysics->grabHold().mPtr.isEmpty())
            return;
        mPhysics->releaseGrab();
        mGrabMass = 0.f;
        mGrabDistance = 0.f;
        if (OFScript::FalloutScripts* scripts = OFBase::Environment::get().getFalloutScripts())
            scripts->playerReleased();
    }

    void World::playerJumpPressed()
    {
        OFScript::FalloutScripts* scripts = OFBase::Environment::get().getFalloutScripts();
        if (scripts == nullptr)
            return;
        const OFWorld::Ptr player = getPlayerPtr();
        // 0x947306 (vfunc 0x358, 0x954CC0): not while over the carry weight, unless in god mode (0x9526B0)
        if (scripts->overEncumbered(player) && !getGodModeState())
            return;
        // Not while a power attack, Counter or stomp plays (0x5F2670 on the group of slot 4) or while it dodges (action
        // 11, 0x8A7570)
        if (const auto activity = scripts->actorStatus().activity(scripts->playerReference());
            activity && (activity->mPowerAction || activity->mAnimAction == FalloutScript::AnimAction::dodge))
            return;
        // The two places that read the key: the player's update unless movement is off (0x942143, bit 1), and
        // 0x9466D0 unless fighting is off (0x9470B0, bit 8)
        if (scripts->playerControlOff(FalloutScript::PlayerControl::Movement)
            && scripts->playerControlOff(FalloutScript::PlayerControl::Fighting))
            return;
        releasePlayerGrab();
    }

    bool World::startPlayerGrab(const OFWorld::Ptr& ref, std::optional<osg::Vec3f> anchor, float distance)
    {
        OFScript::FalloutScripts* scripts = OFBase::Environment::get().getFalloutScripts();
        if (scripts == nullptr || ref.isEmpty())
            return false;
        const FalloutScript::Grab::Settings settings = scripts->grabSettings();
        const bool actor = OFScript::isCharacterOrCreature(ref);
        const VFS::Path::Normalized model = ref.getClass().getCorrectedModel(ref);

        FalloutScript::Grab::Candidate candidate;
        candidate.mFound = true;
        candidate.mAshPile = scripts->isAshPile(ref);
        candidate.mHas3D
            = ref.getRefData().getBaseNode() != nullptr && ref.getRefData().isEnabled() && !ref.mRef->isDeleted();
        // An actor's body is its ragdoll (a body that is down); the bones of one that stands are not moved by Havok
        const OFPhysics::PhysicsSystem::GrabBody body = actor && !mPhysics->hasRagdoll(ref)
            ? OFPhysics::PhysicsSystem::GrabBody{}
            : mPhysics->grabBody(ref, model);
        candidate.mHasBody = body.mHasBody;
        candidate.mMass = body.mMass;
        candidate.mActor = actor;
        // The life state (0x8844F0): 2 dead, 3 unconscious, 0 alive (the port has no other)
        candidate.mLifeState = actor ? (scripts->isDead(ref) ? 2 : scripts->isUnconscious(ref) ? 3 : 0) : 0;
        // The projectile rule (Grab::keepsGrenade, 0x95F9B8) is for a grenade projectile in the scene: a placed one of
        // a plugin (the engine keeps those it lays without a reference, FalloutScripts::layExplosive)
        candidate.mHeldGrenade = scripts->keepsPlacedGrenade(ref);
        candidate.mInCell = ref.isInCell();
        candidate.mDynamic = body.mDynamic;
        const FalloutScript::Grab::Refusal refusal = FalloutScript::Grab::refusal(candidate, settings);
        if (refusal != FalloutScript::Grab::Refusal::None)
        {
            Log(Debug::Verbose) << "Grab: " << ref.getCellRef().getRefId() << " refused (" << static_cast<int>(refusal)
                                << ")";
            return false;
        }

        // The spring (0x9600C2) and where it takes hold
        const FalloutScript::Grab::Spring spring
            = FalloutScript::Grab::spring(settings, actor, body.mMass3D, body.mJoined, body.mLayer);
        const OFRender::Animation* animation = mRendering->getAnimation(ref);
        const auto findBone = [animation](std::string_view name) {
            return animation != nullptr ? animation->getBone(name) : osg::ref_ptr<osg::MatrixTransform>();
        };
        osg::Vec3f at = anchor.value_or(ref.getRefData().getPosition().asVec3());
        if (!mPhysics->startGrab(ref, model, findBone, at, spring))
            return false;
        // Without a hit the point is the body itself (0x95FE4F)
        if (!anchor)
            if (const OFPhysics::PhysicsSystem::GrabHold hold = mPhysics->grabHold(); !hold.mPtr.isEmpty())
                at = ref.getRefData().getPosition().asVec3();

        // The distance is no nearer than the player's controller and 5 (0x95FFCA)
        const float radius = mPhysics->getHalfExtents(getPlayerPtr()).x();
        mGrabDistance = FalloutScript::Grab::holdDistance(distance, radius);
        mGrabMass = body.mMass3D; // +0x640 (0x96046C, 0x62C300)
        scripts->playerGrabbed(ref, mGrabDistance);
        Log(Debug::Info) << "Grab: " << ref.getCellRef().getRefId() << " held at " << mGrabDistance << ", mass "
                         << mGrabMass;
        return true;
    }

    void World::holdPlayerGrab(const OFWorld::Ptr& ref)
    {
        OFScript::FalloutScripts* scripts = OFBase::Environment::get().getFalloutScripts();
        const OFWorld::Ptr player = getPlayerPtr();
        // 0x960566: the reference is gone
        if (scripts == nullptr || ref.mRef->isDeleted() || !ref.getRefData().isEnabled()
            || ref.getRefData().getBaseNode() == nullptr)
        {
            releasePlayerGrab();
            return;
        }
        // 0x9605AA: the player stands on what it holds
        if (const OFPhysics::Actor* body = mPhysics->getActor(player);
            body != nullptr && body->getOnGround() && body->getStandingOnPtr() == ref)
        {
            releasePlayerGrab();
            return;
        }

        // 0x960609 to 0x9606DB: the target is the distance along the view of the camera; something else the ray from
        // the camera hits first (not the reference, not the player) brings it nearer (0x960731 to 0x960857)
        const auto [camera, view] = cameraView(*mRendering, getPlayerPtr());
        float distance = mGrabDistance;
        const std::vector<OFWorld::ConstPtr> ignore{ player, ref };
        const OFPhysics::RayCastingResult hit = mPhysics->castRay(camera, camera + view * distance, ignore);
        if (hit.mHit)
            distance = std::max(0.f, (hit.mHitPos - camera).length());
        osg::Vec3f target = camera + view * distance;
        // 0x961086 to 0x961133: looking down, the target is kept out of the player's controller across the ground
        if (view.z() < 0.f)
        {
            osg::Vec3f across = view * distance;
            across.z() = 0.f;
            const float length = across.length();
            const float least = mPhysics->getHalfExtents(player).x() + FalloutScript::Grab::controllerGap;
            if (length > 1e-6f && length < least)
                target += across * ((least - length) / length);
        }
        mPhysics->setGrabTarget(target);

        // 0x960A0B to 0x960C54: a stretched spring breaks the hold; then the helper pulls a ragdoll or a Complex model
        // along (0x960C70)
        const FalloutScript::Grab::Settings settings = scripts->grabSettings();
        const OFPhysics::PhysicsSystem::GrabHold hold = mPhysics->grabHold();
        if (FalloutScript::Grab::breaks(hold.mStretch, hold.mHeaviestTouched, hold.mMass, settings))
        {
            releasePlayerGrab();
            return;
        }
        if (hold.mPulled)
            mPhysics->pullGrab(FalloutScript::Grab::helperFactor(hold.mStretch, mGrabMass, settings));
    }

    void World::updatePlayerGrab()
    {
        OFScript::FalloutScripts* scripts = OFBase::Environment::get().getFalloutScripts();
        const bool pressed = std::exchange(mGrabPressed, false);
        if (scripts == nullptr)
            return;
        // A hold that a load brought back starts again at its distance, and holds without the key (0x95C730)
        if (const auto loaded = scripts->takeLoadedGrab())
        {
            if (startPlayerGrab(loaded->first, std::nullopt, loaded->second))
                mGrabToggle.restored();
            else
                scripts->playerReleased();
        }
        const OFWorld::Ptr held = mPhysics->grabHold().mPtr;
        // The body went with its reference (deleted, or out of the loaded cells): the next frame of the hold finds no
        // reference and lets go (0x960566)
        if (held.isEmpty() && mGrabMass > 0.f)
        {
            mGrabMass = 0.f;
            mGrabDistance = 0.f;
            scripts->playerReleased(false);
        }
        switch (mGrabToggle.step(pressed, !held.isEmpty()))
        {
            case FalloutScript::Grab::Toggle::Step::Start:
            {
                // The reference under the crosshair (HUD+0xFC, 0x95F7E9), held at the point the ray hit, its distance
                // from the camera (0x95FD3F, 0x95FD8D)
                const OFWorld::Ptr target = getFocusObject();
                if (target.isEmpty() || !mFocusRay.mHit)
                    break;
                const osg::Vec3f camera = cameraView(*mRendering, getPlayerPtr()).first;
                if (startPlayerGrab(target, mFocusRay.mHitPos, (mFocusRay.mHitPos - camera).length()))
                    mGrabToggle.started();
                break;
            }
            case FalloutScript::Grab::Toggle::Step::Hold:
                holdPlayerGrab(held);
                break;
            case FalloutScript::Grab::Toggle::Step::Release:
                releasePlayerGrab();
                break;
            case FalloutScript::Grab::Toggle::Step::None:
                break;
        }
    }

    void World::placeObjectBodies()
    {
        for (const OFPhysics::PhysicsSystem::BodyPlace& place : mPhysics->takeObjectBodyPlaces())
        {
            if (place.mPtr.isEmpty() || place.mPtr.mRef->isDeleted())
                continue;
            // The rotation first: the move then finds the reference turned already, and takes the bodies nowhere
            // (a character keeps its heading: its place has no rotation)
            if (!OFScript::isCharacterOrCreature(place.mPtr))
                rotateObject(place.mPtr, place.mRotation, OFBase::RotationFlag_none);
            const OFWorld::Ptr moved = moveObject(place.mPtr, place.mPosition);
            mPhysics->placedObjectBody(moved, place.mRested);
        }
    }
}
