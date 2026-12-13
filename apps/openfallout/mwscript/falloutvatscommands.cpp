#include "falloutdestruction.hpp"
#include "falloutscripts.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <optional>
#include <string_view>
#include <vector>

#include <components/debug/debuglog.hpp>
#include <components/esm4/loadcrea.hpp>
#include <components/esm4/loadnpc.hpp>
#include <components/esm4/loadweap.hpp>
#include <components/falloutscript/arguments.hpp>
#include <components/falloutscript/vatsvalue.hpp>
#include <components/sceneutil/nifbound.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/statemanager.hpp"
#include "../mwbase/world.hpp"
#include "../mwphysics/collisiontype.hpp"
#include "../mwphysics/raycasting.hpp"
#include "../mwrender/animation.hpp"
#include "../mwrender/camera.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/ptr.hpp"

namespace OFScript
{
    namespace
    {
        namespace VV = FalloutScript::VatsValue;

        ESM::RefId refId(FalloutScript::FormId id)
        {
            const ESM::FormId form = ESM::FormId::fromUint32(id);
            return form.isZeroOrUnset() ? ESM::RefId() : ESM::RefId::formIdRefId(form);
        }

        /// What an argument that is a form or a number is as the 32 bits the values compare (a part of -1 is 0xFFFFFFFF)
        std::uint32_t wordArgument(const FalloutScript::CallContext& call, std::size_t index)
        {
            const double value = FalloutScript::argument(call, index);
            if (std::isnan(value))
                return 0;
            if (value < 0)
                return static_cast<std::uint32_t>(static_cast<std::int32_t>(std::max(value, -2147483648.0)));
            return value < 4294967296.0 ? static_cast<std::uint32_t>(value) : 0u;
        }

        /// The forward direction of a heading (the angle about the vertical axis, in radians; 0 looks along +y)
        osg::Vec3f headingDirection(double heading)
        {
            return osg::Vec3f(static_cast<float>(std::sin(heading)), static_cast<float>(std::cos(heading)), 0.f);
        }

        /// How far the world lets a ray go from a point, up to `length`; `length` when it meets nothing
        float rayDistance(const osg::Vec3f& from, const osg::Vec3f& direction, float length)
        {
            return OFBase::Environment::get().getWorld()->getDistToNearestRayHit(from, direction, length);
        }

        /// The direction the camera looks in (its orientation turns +y, as the renderer's view matrix does)
        osg::Vec3f cameraDirection(const OFRender::Camera& camera)
        {
            const osg::Vec3d forward = camera.getOrient() * osg::Vec3d(0.0, 1.0, 0.0);
            return osg::Vec3f(static_cast<float>(forward.x()), static_cast<float>(forward.y()),
                static_cast<float>(forward.z()));
        }

        /// The farthest the camera ray of the reticle commands goes (the executable's limit, 50000 units)
        constexpr float maxReticleRange = 50000.f;

        bool isCharacterOrCreature(const OFWorld::Ptr& ptr)
        {
            return !ptr.isEmpty()
                && (ptr.getType() == ESM4::Npc::sRecordId || ptr.getType() == ESM4::Creature::sRecordId);
        }

        /// The 3D of the reference, read only: these run on the Lua worker too, where the other getAnimation would take
        /// a paged static out of its page and change the scene during the traversal. shortcut: a paged static answers
        /// as having no 3D; upgrade when the paged refs keep a bound of their own.
        const OFRender::Animation* animationOf(const OFWorld::Ptr& ptr)
        {
            const OFBase::World& world = *OFBase::Environment::get().getWorld();
            return world.getAnimation(OFWorld::ConstPtr(ptr));
        }

        /// Where a node of the reference's 3D is in the world (its world translate, 0x45BB80); none without it
        std::optional<osg::Vec3f> nodePosition(const OFWorld::Ptr& ptr, std::string_view name)
        {
            const OFRender::Animation* animation = animationOf(ptr);
            const osg::Node* node = animation != nullptr && !name.empty() ? animation->getNode(name) : nullptr;
            if (node == nullptr)
                return std::nullopt;
            const osg::NodePathList paths = node->getParentalNodePaths();
            if (paths.empty())
                return std::nullopt;
            return osg::Vec3f(osg::computeLocalToWorld(paths.front()).getTrans());
        }

        /// The middle of the world bound of the reference's 3D (the exe's [root+0x20], 0x43D450; the writers 0xA80710
        /// and 0xA5E2D0 make it the merge 0xA7F3F0 of the file spheres of the whole tree; the zero vector when it has
        /// none); none without 3D
        std::optional<osg::Vec3f> boundCentre(const OFWorld::Ptr& ptr)
        {
            // (getObjectRoot has no const form; nothing is changed through it)
            const OFRender::Animation* animation = animationOf(ptr);
            const osg::Group* root
                = animation != nullptr ? const_cast<OFRender::Animation*>(animation)->getObjectRoot() : nullptr;
            if (root == nullptr)
                return std::nullopt;
            return SceneUtil::nifWorldBound(*root).center();
        }
    }

    void FalloutScripts::setVatsValue(int mode, const VV::Action& action)
    {
        const std::lock_guard lock(mVatsValueMutex);
        mVatsValueMode = mode;
        mVatsValueAction = action;
    }

    void FalloutScripts::clearVatsValue()
    {
        const std::lock_guard lock(mVatsValueMutex);
        mVatsValueMode = VV::None;
        mVatsValueAction = VV::Action();
    }

    VV::Action FalloutScripts::vatsActionFor(
        const OFWorld::Ptr& target, FalloutScript::FormId weapon, int group, double distance)
    {
        VV::Action action;
        action.mHasTarget = !target.isEmpty();
        action.mPart = group;
        action.mWeapon = weapon;
        action.mDistance = distance;
        if (!target.isEmpty())
        {
            const FalloutScript::FormId reference = scriptReferenceOf(target);
            action.mTargetReference = reference;
            FalloutScript::FormId base = 0;
            if (reference != 0 && baseFormOf(reference, base))
                action.mTargetBase = base;
        }
        if (weapon != 0)
            if (const ESM4::Weapon* record = mStore.get<ESM4::Weapon>().search(refId(weapon));
                record != nullptr && record->mHasGameData)
                action.mWeaponKind = record->mGame.mAnimationType;
        // The menu reads the type as a signed byte (0x446390, Fallout3.exe 0x696016)
        action.mKind = VV::attackKindForWeaponType(static_cast<std::int8_t>(action.mWeaponKind & 0xFF),
            isNewVegas() ? FalloutScript::Game::NewVegas : FalloutScript::Game::Fallout3);
        action.mAmmo = weaponStats(mPlayer).mAmmo;
        return action;
    }

    void FalloutScripts::setUpVatsCommands()
    {
        // GetVATSValue (FalloutNV.exe 0x594E40): a question about the attack that V.A.T.S. is playing, or the one that the
        // player is choosing; 0 whenever there is none
        mInterpreter.setHandler("GetVATSValue", [this](FalloutScript::CallContext& call) {
            const int index = FalloutScript::intArgument(call, 0);
            const std::uint32_t form = wordArgument(call, 1);
            int mode = 0;
            VV::Action action;
            {
                const std::lock_guard lock(mVatsValueMutex);
                mode = mVatsValueMode;
                action = mVatsValueAction;
            }
            return VV::value(mode, &action, index, form, [this](std::uint32_t list, std::uint32_t item) {
                return mFormLists.contains(list, item);
            });
        });

        // SetVATSTarget (0x5DAAE0): the reference is made a target of V.A.T.S. (1) or not (0), whatever its record
        // says. It acts only on a reference whose base has a destruction stage that V.A.T.S. can show (the flag
        // 0x01000000, 0x5DAB23; 0x4753D0 -> 0x475A00); the record's answer is bit 0 of the flags of DEST (0x576100)
        mInterpreter.setHandler("SetVATSTarget", [this](FalloutScript::CallContext& call) {
            ESM::FormId base;
            if (call.mReference == 0 || !baseOf(call.mReference, base) || base.isZeroOrUnset())
                return 0.0;
            const std::optional<ESM4::Destruction> destruction = destructionOfBase(mStore, base);
            if (!destruction || !hasEffectStage(*destruction))
                return 0.0;
            const bool wanted = FalloutScript::intArgument(call, 0) != 0;
            const std::lock_guard lock(mVatsValueMutex);
            mVatsMarks.set(call.mReference, VV::targetMark(wanted, vatsTargetableRecord(*destruction)));
            return 0.0;
        });

        // GetVatsTargetHeight (0x5A25F0): in the playback of an attack, how high above the player the part that is
        // aimed at is. The point is the node of the part (the first of the first 15 parts of the body part data whose
        // actor value is the part, 0x5E5130; its BPNT node, 0x43B230) for a character or creature, else the middle of
        // the bound of its 3D, else its position (0x5A2664-0x5A2775)
        mInterpreter.setHandler("GetVatsTargetHeight", [this](FalloutScript::CallContext&) {
            int mode = 0;
            VV::Action action;
            {
                const std::lock_guard lock(mVatsValueMutex);
                mode = mVatsValueMode;
                action = mVatsValueAction;
            }
            if (mode != VV::Playback || !action.mHasTarget)
                return 0.0;
            const OFWorld::Ptr target = findReference(action.mTargetReference);
            const OFWorld::Ptr player = OFBase::Environment::get().getWorld()->getPlayerPtr();
            if (target.isEmpty() || player.isEmpty())
                return 0.0;
            std::optional<osg::Vec3f> point;
            std::vector<FalloutScript::BodyPart> parts;
            if (action.mPart != -1 && isCharacterOrCreature(target) && bodyParts(action.mTargetReference, parts))
            {
                const auto last = parts.begin() + std::min<std::size_t>(parts.size(), 15);
                const auto part = std::find_if(parts.begin(), last,
                    [&](const FalloutScript::BodyPart& entry) { return entry.mCondition == action.mPart; });
                if (part != last)
                    point = nodePosition(target, part->mTarget);
            }
            if (!point)
                point = boundCentre(target);
            if (!point)
                point = target.getRefData().getPosition().asVec3();
            return VV::targetHeight(mode,
                VV::isAttackKind(
                    action.mKind, isNewVegas() ? FalloutScript::Game::NewVegas : FalloutScript::Game::Fallout3),
                true, point->z(), player.getRefData().getPosition().pos[2]);
        });

        // The areas around an actor (0x8BD830, 0x8BDBD0): a ray from the actor's position raised by
        // fVATSSmartCameraCheckHeight, along its heading turned a quarter, a half or none, 10000 units long; the free
        // area is how far it goes before the world stops it
        const struct
        {
            const char* mFree;
            const char* mVisible;
            VV::Side mSide;
        } sides[] = {
            { "GetVATSFrontAreaFree", "GetVATSFrontTargetVisible", VV::Side::Front },
            { "GetVATSBackAreaFree", "GetVATSBackTargetVisible", VV::Side::Back },
            { "GetVATSLeftAreaFree", "GetVATSLeftTargetVisible", VV::Side::Left },
            { "GetVATSRightAreaFree", "GetVATSRightTargetVisible", VV::Side::Right },
        };
        for (const auto& entry : sides)
        {
            const VV::Side side = entry.mSide;
            mInterpreter.setHandler(entry.mFree, [this, side](FalloutScript::CallContext& call) {
                const OFWorld::Ptr actor = call.mReference != 0 ? findReference(call.mReference) : OFWorld::Ptr();
                if (actor.isEmpty() || !actor.isInCell())
                    return 0.0;
                const osg::Vec3f from = actor.getRefData().getPosition().asVec3()
                    + osg::Vec3f(0.f, 0.f, static_cast<float>(gameSettingValue("fVATSSmartCameraCheckHeight")));
                const double heading = actor.getRefData().getPosition().rot[2] + VV::sideAngle(side);
                const float length = static_cast<float>(VV::areaRayLength);
                const float reached = rayDistance(from, headingDirection(heading), length);
                // (the world answers the length for a ray that meets nothing)
                return VV::freeArea(reached >= length ? -1.0 : reached / length);
            });
            // 0x8BDBD0: rays from points along the side toward the middle of the target's bound (no height added,
            // 0x8BDCC5), on layer 35 with the actor's group (0x8BDDB9-0x8BDDE3): CollisionType_Default is that layer's
            // row of the pair table (0x1267F20, built at 0xC828F0). A hit blocks the step when it has a reference (a
            // terrain hit has none), is not the target, lies within 0.85 of the way (0x8BDFB0) and is not an actor more
            // than 256 units along (0x8BE01C)
            mInterpreter.setHandler(entry.mVisible, [this, side](FalloutScript::CallContext& call) {
                const OFWorld::Ptr actor = call.mReference != 0 ? findReference(call.mReference) : OFWorld::Ptr();
                const OFWorld::Ptr target = findReference(FalloutScript::formArgument(call, 0));
                if (actor.isEmpty() || !actor.isInCell() || !isCharacterOrCreature(actor) || target.isEmpty()
                    || !target.isInCell())
                    return 0.0;
                const std::optional<osg::Vec3f> goal = boundCentre(target);
                if (!goal)
                    return 0.0;
                const double height = gameSettingValue("fVATSSmartCameraCheckHeight");
                const double stepDistance = gameSettingValue("fVATSSmartCameraCheckStepDistance");
                const double stepCount = gameSettingValue("fVATSSmartCameraCheckStepCount");
                const osg::Vec3f start = actor.getRefData().getPosition().asVec3()
                    + osg::Vec3f(0.f, 0.f, static_cast<float>(height));
                const osg::Vec3f along = headingDirection(actor.getRefData().getPosition().rot[2] + VV::sideAngle(side));
                const OFPhysics::RayCastingInterface* rays = OFBase::Environment::get().getWorld()->getRayCasting();
                return VV::visibleDistance(stepDistance, stepCount, [&](int step) {
                    const osg::Vec3f from = start + along * static_cast<float>((step + 1) * stepDistance);
                    const osg::Vec3f toGoal = *goal - from;
                    const float total = toGoal.length();
                    if (total < 1e-3f)
                        return true;
                    const osg::Vec3f direction = toGoal / total;
                    std::vector<OFWorld::ConstPtr> ignore{ actor };
                    osg::Vec3f cursor = from;
                    // (the exe goes through every hit of one ray; the engine's ray gives the nearest, so it is cast
                    // again past each hit that does not block)
                    for (int hits = 0; hits < 16; ++hits)
                    {
                        const OFPhysics::RayCastingResult result
                            = rays->castRay(cursor, *goal, ignore, {}, OFPhysics::CollisionType_Default);
                        if (!result.mHit)
                            return true;
                        const float reached = (result.mHitPos - from).length();
                        if (reached > 0.85f * total)
                            return true;
                        if (result.mHitObject.isEmpty())
                        {
                            cursor = result.mHitPos + direction;
                            continue;
                        }
                        if (result.mHitObject == target
                            || (isCharacterOrCreature(result.mHitObject) && reached > 256.f))
                        {
                            ignore.push_back(result.mHitObject);
                            continue;
                        }
                        return false;
                    }
                    return false;
                });
            });
        }

        // GetThreatRatio (a reference command with an actor): how dangerous the actor is, by level, health and the
        // armor that stops part of a blow, over the other (FalloutNV.exe 0x5A4CD0: the actor's threat over the
        // target's)
        mInterpreter.setHandler("GetThreatRatio", [this](FalloutScript::CallContext& call) {
            namespace AV = FalloutScript::ActorValue;
            const auto threatOf = [this](FalloutScript::FormId actor) {
                int level = 0;
                levelOf(actor, mProgress.level(), level);
                return VV::threat(level, mActorValues.current(actor, AV::health), mEquipment.damageThreshold(actor));
            };
            const FalloutScript::FormId other = FalloutScript::formArgument(call, 0);
            if (call.mReference == 0 || other == 0)
                return 0.0;
            return VV::threatRatio(threatOf(call.mReference), threatOf(other));
        });

        // ObjectUnderReticle [min] [max]: the reference of the object the camera looks at within max (FalloutNV.exe
        // 0x5DF5D0): the first number is never read, max is capped at 50000 and an omitted one is a ray of no length
        // (0x5DF649-0x5DF661); a physics ray from the camera on layer 6 with the player's group (0x458420). Layer 6's
        // row of the pair table (0x1267F20, built at 0xC828F0) hits the world, doors, actors, the ground, projectiles
        // and water: CollisionType_AnyPhysical; water has no reference, so a ray that meets it first gives 0
        mInterpreter.setHandler("ObjectUnderReticle", [this](FalloutScript::CallContext& call) {
            const float range = static_cast<float>(std::min<double>(FalloutScript::argument(call, 1), maxReticleRange));
            OFBase::World* world = OFBase::Environment::get().getWorld();
            OFRender::Camera* camera = world->getCamera();
            if (camera == nullptr || !(range > 0))
                return 0.0;
            const osg::Vec3f direction = cameraDirection(*camera);
            const osg::Vec3f from(camera->getPosition().x(), camera->getPosition().y(), camera->getPosition().z());
            const OFWorld::Ptr player = world->getPlayerPtr();
            std::vector<OFWorld::ConstPtr> ignore;
            if (!player.isEmpty())
                ignore.push_back(player);
            const OFPhysics::RayCastingResult result = world->getRayCasting()->castRay(
                from, from + direction * range, ignore, {}, OFPhysics::CollisionType_AnyPhysical);
            if (!result.mHit || result.mHitObject.isEmpty())
                return 0.0;
            return static_cast<double>(referenceOf(result.mHitObject));
        });

        // PlaceAtReticle form [count]: makes the object where the camera looks. The port puts it in front of the player, at
        // the distance along the ground at which the ray meets the world (the second and third numbers are not read).
        mInterpreter.setHandler("PlaceAtReticle", [this](FalloutScript::CallContext& call) {
            const FalloutScript::FormId base = FalloutScript::formArgument(call, 0);
            const int count = std::max(call.mArguments.size() > 1 ? FalloutScript::intArgument(call, 1) : 1, 1);
            OFBase::World* world = OFBase::Environment::get().getWorld();
            OFRender::Camera* camera = world->getCamera();
            if (base == 0 || camera == nullptr || mPlayer == 0)
                return 0.0;
            const osg::Vec3f direction = cameraDirection(*camera);
            const osg::Vec3f from(camera->getPosition().x(), camera->getPosition().y(), camera->getPosition().z());
            const OFWorld::Ptr player = world->getPlayerPtr();
            std::vector<OFWorld::Ptr> ignore;
            if (!player.isEmpty())
                ignore.push_back(player);
            OFPhysics::RayCastingResult result;
            world->castRenderingRay(result, from, from + direction * maxReticleRange, false, false, false, ignore);
            const osg::Vec3f at = result.mHit ? result.mHitPos : from + direction * 300.f;
            const osg::Vec3f feet = player.isEmpty() ? from : player.getRefData().getPosition().asVec3();
            const double along = std::hypot(at.x() - feet.x(), at.y() - feet.y());
            return static_cast<double>(placeAtMe(mPlayer, base, count, along, 0));
        });

        // IsPlayerGrabbedRef ref / GetPlayerGrabbedRef: the port has no grabbing, so nothing is held (the executable
        // answers from the player's grab state)
        mInterpreter.setHandler("IsPlayerGrabbedRef", [](FalloutScript::CallContext&) { return 0.0; });
        mInterpreter.setHandler("GetPlayerGrabbedRef", [](FalloutScript::CallContext&) { return 0.0; });

        // ForceTakeCover actor distance: a stand-in. The AI of the port has no cover to take, so the order is told once
        // and the actor goes on as it was.
        mInterpreter.setHandler("ForceTakeCover", [this](FalloutScript::CallContext& call) {
            static std::atomic<int> sTold{ 0 };
            if (sTold.fetch_add(1) < 3)
                log("ForceTakeCover on " + FalloutScript::hex(call.mReference) + ": the AI has no cover, so it does nothing");
            return 0.0;
        });

        // EssentialDeathReload: the game offers to go back to the last save (what the death of an essential character does
        // in the executable's story scripts)
        mInterpreter.setHandler("EssentialDeathReload", [this](FalloutScript::CallContext&) {
            runOnMainThread([] {
                if (OFBase::StateManager* states = OFBase::Environment::get().getStateManager())
                    states->askLoadRecent();
            });
            return 0.0;
        });
    }
}
