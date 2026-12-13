#include "falloutscripts.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <random>
#include <vector>

#include <components/debug/debuglog.hpp>
#include <components/esm4/loadammo.hpp>
#include <components/esm4/loadcell.hpp>
#include <components/esm4/loadcrea.hpp>
#include <components/esm4/loadexpl.hpp>
#include <components/esm4/loadfact.hpp>
#include <components/esm4/loadnpc.hpp>
#include <components/esm4/loadproj.hpp>
#include <components/esm4/loadrefr.hpp>
#include <components/esm4/loadweap.hpp>
#include <components/falloutscript/arguments.hpp>
#include <components/falloutscript/combatcommands.hpp>
#include <components/falloutscript/grabrules.hpp>
#include <components/falloutscript/placedexplosives.hpp>
#include <components/falloutscript/worldrules.hpp>
#include <components/nifosg/nifloader.hpp>
#include <components/sceneutil/positionattitudetransform.hpp>
#include <components/sceneutil/visitor.hpp>

#include "falloutlaw.hpp"

#include "../mwbase/environment.hpp"
#include "../mwbase/soundmanager.hpp"
#include "../mwbase/world.hpp"
#include "../mwmechanics/falloutactor.hpp"
#include "../mwworld/cellstore.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/ptr.hpp"

namespace OFScript
{
    namespace
    {
        namespace EX = FalloutScript::Explosives;

        ESM::RefId refId(FalloutScript::FormId id)
        {
            const ESM::FormId form = ESM::FormId::fromUint32(id);
            return form.isZeroOrUnset() ? ESM::RefId() : ESM::RefId::formIdRefId(form);
        }

        /// The perk entry point that changes the chance that the player sets a mine off (entry point 4 of the executable's
        /// list, "Calculate Mine Explode Chance"); the value it starts from is 100
        constexpr int mineChanceEntryPoint = 4;
        /// The actor value of the skill Explosives, in both games
        constexpr int explosivesSkill = 35;

        /// How far in front of a character a mine is laid, and how far a grenade with no target is thrown
        constexpr float layDistance = 70.f;
        constexpr float throwDistance = 400.f;

        osg::Vec3f forwardOf(const ESM::Position& position)
        {
            return osg::Vec3f(static_cast<float>(std::sin(position.rot[2])), static_cast<float>(std::cos(position.rot[2])), 0.f);
        }

        /// The number a form has in a saved game, 0 for none
        FalloutScript::FormId formNumber(const ESM::RefId& id)
        {
            const ESM::FormId* form = id.getIf<ESM::FormId>();
            return form == nullptr || form->isZeroOrUnset() || !form->hasContentFile() ? 0 : form->toUint32();
        }

        bool isCharacterOrCreature(const OFWorld::Ptr& ptr)
        {
            return !ptr.isEmpty()
                && (ptr.getType() == ESM4::Npc::sRecordId || ptr.getType() == ESM4::Creature::sRecordId);
        }

        /// What the record of a projectile says about one that is laid
        EX::Kind kindOf(const ESM4::Projectile::GameData& data)
        {
            EX::Kind kind;
            kind.mAltTrigger = (data.mFlags & EX::flagAltTrigger) != 0;
            kind.mDetonates = (data.mFlags & EX::flagDetonates) != 0;
            kind.mCanBeDisabled = (data.mFlags & EX::flagCanBeDisabled) != 0;
            kind.mHasExplosion = !data.mExplosion.isZeroOrUnset();
            kind.mProximity = data.mProximityFuse;
            kind.mFuseTimer = data.mFuseTimer;
            return kind;
        }

        /// The misc statistic "Mines Disarmed" (0x4D5C60(0xB) at 0x9C457E)
        constexpr int minesDisarmedStat = 11;
    }

    bool FalloutScripts::inSpaceOfLaid(const EX::Placed& laid, const OFWorld::Ptr& ptr)
    {
        if (ptr.isEmpty() || !ptr.isInCell())
            return false;
        const OFWorld::CellStore& cell = *ptr.getCell();
        if (cell.isExterior() != laid.mExterior)
            return false;
        // What the explosive was laid in: its cell for an interior, the worldspace of its cell outside
        FalloutScript::FormId space = laid.mCell;
        if (laid.mExterior && laid.mCell != 0)
        {
            const ESM4::Cell* record = mStore.get<ESM4::Cell>().search(ESM::FormId::fromUint32(laid.mCell));
            space = record != nullptr ? formNumber(record->mParent) : 0;
        }
        // (a cell that cannot be told stands for the one of its kind, as before the place was kept)
        if (space == 0)
            return true;
        const FalloutScript::FormId here = formNumber(cell.isExterior() ? cell.getCell()->getWorldSpace() : cell.getCell()->getId());
        return here == 0 || here == space;
    }

    bool FalloutScripts::layExplosive(
        FalloutScript::FormId attacker, FalloutScript::FormId weapon, const OFWorld::Ptr& target, bool noDamage)
    {
        if (attacker == 0 || weapon == 0)
            return false;
        const ESM4::Weapon* record = mStore.get<ESM4::Weapon>().search(refId(weapon));
        if (record == nullptr || !record->mHasGameData)
            return false;
        const std::uint32_t type = record->mGame.mAnimationType;
        const bool mine = type == ESM4::Weapon::GameData::LandMine || type == ESM4::Weapon::GameData::MineThrown;
        const bool grenade = type == ESM4::Weapon::GameData::GrenadeThrown;
        // A grenade thrown at a target is the strike at that target; the one with none flies where the attacker looks
        if (!mine && !(grenade && target.isEmpty()))
            return false;
        const ESM4::Projectile* projectile = mStore.get<ESM4::Projectile>().search(record->mGame.mProjectile);
        if (projectile == nullptr)
            return false;
        const OFWorld::Ptr holder = findReference(attacker);
        if (holder.isEmpty() || !holder.isInCell())
            return false;
        const ESM4::Projectile::GameData data = projectile->gameData();
        EX::Placed placed;
        placed.mOwner = attacker;
        placed.mProjectile = projectile->mId.toUint32();
        placed.mKind = kindOf(data);
        const ESM::Position& at = holder.getRefData().getPosition();
        const osg::Vec3f spot = at.asVec3() + forwardOf(at) * (mine ? layDistance : throwDistance);
        placed.mPosition[0] = spot.x();
        placed.mPosition[1] = spot.y();
        placed.mPosition[2] = spot.z();
        placed.mCell = cellOf(attacker);
        placed.mExterior = holder.getCell()->isExterior();
        placed.mNoDamage = noDamage;
        placed.mWeapon = weapon;
        std::uint32_t id = 0;
        {
            const std::lock_guard lock(mExplosivesMutex);
            id = mLaid.plant(placed);
        }
        Log(Debug::Info) << "Explosive " << id << " of " << FalloutScript::hex(placed.mProjectile) << " laid by "
                         << FalloutScript::hex(attacker) << " at " << spot.x() << " " << spot.y() << " " << spot.z()
                         << (placed.mKind.mDetonates ? ", a charge that waits for a script"
                                 : placed.mKind.mProximity > 0 ? ", a mine"
                                                               : ", a timed charge");
        return true;
    }

    void FalloutScripts::explodeLaid(const EX::Placed& laid, FalloutScript::FormId cause)
    {
        namespace AV = FalloutScript::ActorValue;
        const ESM4::Projectile* projectile = mStore.get<ESM4::Projectile>().search(refId(laid.mProjectile));
        if (projectile == nullptr)
            return;
        const ESM4::Explosion* explosion = mStore.get<ESM4::Explosion>().search(projectile->gameData().mExplosion);
        if (explosion == nullptr)
            return;
        const ESM4::Explosion::GameData data = explosion->gameData();
        // (a blast of an attack that was to do no damage does none)
        const double damage = laid.mNoDamage ? 0.0 : std::max<double>(data.mDamage, 0.0);
        const double radius = std::max<double>(data.mRadius, 0.0);
        const osg::Vec3f centre(laid.mPosition[0], laid.mPosition[1], laid.mPosition[2]);
        const double buffer = gameSettingValue("fExplosionLOSBuffer");
        OFBase::World* world = OFBase::Environment::get().getWorld();
        // What stands in the way of the blast keeps it off (a ray from just above the explosion to the middle of the target).
        // The ray of a thing that is not a character ends inside the box of that thing, and what it hits within the length
        // it travels inside the box is the thing itself, not a wall (the ray cast has no reference to leave out, and a large
        // solid object would keep the blast off itself).
        const auto reaches = [&](const OFWorld::Ptr& target) {
            const osg::Vec3f at = target.getRefData().getPosition().asVec3();
            const osg::Vec3f from = centre + osg::Vec3f(0.f, 0.f, 8.f);
            // (a thing that is not a character is aimed at in the middle of its box, which is inside it however low it is)
            osg::Vec3f extents;
            const bool character = isCharacterOrCreature(target);
            // (the box of the model is as large as the scale of the reference makes it; its turn and its offset are not known)
            if (!character)
                extents = world->getHalfExtents(target) * target.getCellRef().getScale();
            const osg::Vec3f to = at + osg::Vec3f(0.f, 0.f, character ? 48.f : extents.z());
            const float apart = (to - from).length();
            if (apart < 1.f)
                return true;
            double inside = 0.0;
            if (!character)
            {
                inside = FalloutScript::World::depthInBox({ from.x(), from.y(), from.z() }, { to.x(), to.y(), to.z() },
                    { at.x() - extents.x(), at.y() - extents.y(), at.z() },
                    { at.x() + extents.x(), at.y() + extents.y(), at.z() + 2.0 * extents.z() });
            }
            return world->getDistToNearestRayHit(from, to - from, apart)
                >= apart - static_cast<float>(buffer) - static_cast<float>(inside);
        };
        int actorsHit = 0;
        int objectsHit = 0;
        std::vector<FalloutScript::FormId> actors;
        actors.push_back(mPlayer);
        for (const FalloutScript::FormId actor : mTriggerActors)
            if (actor != mPlayer)
                actors.push_back(actor);
        for (const FalloutScript::FormId victim : actors)
        {
            // A ghost takes no blow, a blast included (as in strike)
            if (victim == 0 || mActors.isDead(victim) || mObjectState.ghost(victim))
                continue;
            const OFWorld::Ptr ptr = findReference(victim);
            if (ptr.isEmpty() || !ptr.isInCell() || !ptr.getRefData().isEnabled())
                continue;
            if (!inSpaceOfLaid(laid, ptr))
                continue;
            const osg::Vec3f where = ptr.getRefData().getPosition().asVec3();
            if ((where - centre).length() > radius || !reaches(ptr))
                continue;
            // A blast of an attack that was to do no damage is still a hit (the victim hears of it, the law judges it and it
            // fights back, as for a blow); only its health and its destruction stay as they were
            if (damage > 0 || laid.mNoDamage)
            {
                // The god mode of the console keeps the health of the player
                if (victim == mPlayer && world->getGodModeState())
                    continue;
                const std::lock_guard strikeLock(mStrikeMutex);
                const auto transitions = mActors.holdTransitions();
                if (mActors.isDead(victim))
                    continue;
                FalloutScript::CombatState::Hit struck;
                struck.mAttacker = laid.mOwner;
                struck.mWeapon = laid.mWeapon;
                struck.mDamage = damage;
                // A blast of the player's that an ally or friend lets pass is not an attack on it (as for a blow)
                const bool tolerated = toleratesBlow(laid.mOwner, victim);
                const bool wasFighting = mCombat.inCombat(victim);
                mCombat.noteHit(victim, struck, tolerated);
                noteStruck(laid.mOwner, victim);
                // A blast of the player's that hurts a character is judged by the law as a blow is, whether the victim lets it
                // pass or not (one that ignores friendly hits has none); the kill is the death listener's
                if (laid.mOwner != 0 && laid.mOwner == mPlayer && victim != mPlayer && mLaw
                    && !(tolerated && mCombat.ignoresFriendlyHits(victim)))
                    mLaw->blow(victim, laid.mWeapon, wasFighting);
                if (damage > 0)
                {
                    const double healthBefore = mActorValues.current(victim, AV::health);
                    mActorValues.damage(victim, AV::health, damage);
                    // What the player's charge took off a character is the player's damage, whoever lands the last of it:
                    // the experience and the statistics of a kill follow it (as for a blow)
                    if (laid.mOwner == mPlayer && mPlayer != 0 && victim != mPlayer)
                    {
                        const double dealt
                            = std::max(0.0, healthBefore - std::max(mActorValues.current(victim, AV::health), 0.0));
                        const std::lock_guard damageLock(mPlayerDamageMutex);
                        mPlayerDamage[victim] += dealt;
                    }
                    mDestruction.damage(victim, damage, mActorValues.current(victim, AV::health));
                }
                if (damage > 0 && FalloutScript::outOfHealth(mActorValues.current(victim, AV::health))
                    && !fallsInsteadOfDying(victim))
                {
                    mActors.setDead(victim, true, laid.mOwner, -1, laid.mWeapon);
                    evaluatePackage(victim);
                }
                else if (!FalloutScript::outOfHealth(mActorValues.current(victim, AV::health)) && laid.mOwner != 0
                    && laid.mOwner != victim && !tolerated)
                {
                    // A character that survives a blast fights the one that laid it, and that one is in the fight too (as
                    // for a blow in strike; one with no package gets the one that is to fight)
                    if (!mCombat.inCombat(victim) && FalloutScript::startFight(mCombat, mActors, victim, laid.mOwner))
                        evaluatePackage(victim);
                    if (!mCombat.inCombat(laid.mOwner)
                        && FalloutScript::startFight(mCombat, mActors, laid.mOwner, victim))
                        evaluatePackage(laid.mOwner);
                }
            }
            ++actorsHit;
        }
        // Every thing that the blast reaches hears of it as of a blow (its script's OnHit blocks), and the things that can be
        // destroyed take the damage as a blow, by the rule of destruction. A blast of an attack that was to do no damage is
        // still a hit, as for the characters.
        if (damage > 0 || laid.mNoDamage)
        {
            std::vector<FalloutScript::FormId> objects;
            for (const auto& [reference, ptr] : mReferences)
            {
                if (ptr.isEmpty() || !ptr.isInCell() || isCharacterOrCreature(ptr) || !ptr.getRefData().isEnabled()
                    || ptr.mRef->isDeleted() || !inSpaceOfLaid(laid, ptr))
                    continue;
                if ((ptr.getRefData().getPosition().asVec3() - centre).length() <= radius)
                    objects.push_back(reference);
            }
            for (const FalloutScript::FormId reference : objects)
            {
                const OFWorld::Ptr ptr = findReference(reference);
                if (ptr.isEmpty() || !reaches(ptr))
                    continue;
                if (damage > 0)
                    mDestruction.damage(reference, damage);
                // An object has no health and is not attacked in the sense of GetAttacked (as for a blow of a weapon), but its
                // script hears of the blast
                FalloutScript::CombatState::Hit struck;
                struck.mAttacker = laid.mOwner;
                struck.mWeapon = laid.mWeapon;
                struck.mDamage = damage;
                mCombat.noteHit(reference, struck, true);
                ++objectsHit;
            }
        }
        Log(Debug::Info) << "Explosion of " << FalloutScript::hex(laid.mProjectile) << " laid by "
                         << FalloutScript::hex(laid.mOwner) << " at " << centre.x() << " " << centre.y() << " "
                         << centre.z() << ", set off by " << FalloutScript::hex(cause) << ": damage " << damage
                         << ", radius " << radius << ", " << actorsHit << " characters, " << objectsHit << " objects";
    }

    void FalloutScripts::updateExplosives(float frametime)
    {
        std::vector<EX::Event> events;
        {
            const std::lock_guard lock(mExplosivesMutex);
            if (mLaid.count() == 0)
                return;
            const EX::Rules rules = EX::rules([this](std::string_view name) { return gameSetting(name); });
            EX::Surroundings around;
            const auto near = [this](const EX::Placed& laid, const OFWorld::Ptr& ptr, double radius) {
                if (ptr.isEmpty() || !ptr.isInCell() || !ptr.getRefData().isEnabled())
                    return false;
                if (!inSpaceOfLaid(laid, ptr))
                    return false;
                const osg::Vec3f centre(laid.mPosition[0], laid.mPosition[1], laid.mPosition[2]);
                return (ptr.getRefData().getPosition().asVec3() - centre).length() <= radius;
            };
            around.character = [&](const EX::Placed& laid, double radius) -> std::optional<std::uint32_t> {
                for (const FalloutScript::FormId actor : mTriggerActors)
                {
                    if (actor == mPlayer || actor == 0 || mActors.isDead(actor))
                        continue;
                    // (found the way the blast finds who it hits, not by the map of the references alone)
                    const OFWorld::Ptr ptr = findReference(actor);
                    if (ptr.isEmpty() || !near(laid, ptr, radius))
                        continue;
                    if (EX::triggers(rules, actor, layerOfLaid(laid, actor)))
                        return actor;
                }
                return std::nullopt;
            };
            around.player = [&](const EX::Placed& laid, double radius) {
                if (mPlayer == 0 || mActors.isDead(mPlayer))
                    return false;
                const OFWorld::Ptr player = OFBase::Environment::get().getWorld()->getPlayerPtr();
                return near(laid, player, radius) && EX::triggers(rules, mPlayer, layerOfLaid(laid, mPlayer));
            };
            around.playerChance = [this](const EX::Placed&) { return mPerks.apply(mineChanceEntryPoint, mPlayer, 100.0); };
            around.roll = [this] {
                const std::lock_guard lock(mCombatRandomMutex);
                return std::uniform_int_distribution<int>(0, 99)(mCombatRandom);
            };
            around.skill = [this] { return mActorValues.current(mPlayer, explosivesSkill); };
            events = mLaid.update(rules, frametime, around);
        }
        for (const EX::Event& event : events)
        {
            const FalloutScript::FormId reference = event.mPlaced.mReference;
            const ESM4::Projectile* projectile
                = mStore.get<ESM4::Projectile>().search(refId(event.mPlaced.mProjectile));
            if (event.mKind == EX::Event::Kind::Blink)
            {
                // The lights swap and the countdown sound plays (0x9C4EC0); one that the port laid without a reference
                // has neither a model nor a place in the world for the sound
                if (reference != 0)
                {
                    showMineLights(reference, event.mPlaced.mLightOn);
                    if (projectile != nullptr && !projectile->gameData().mCountdownSound.isZeroOrUnset())
                        playSound(projectile->gameData().mCountdownSound.toUint32(), reference);
                }
                continue;
            }
            // A placed reference of a plugin that is gone is disabled (0x9BC8F0 calls Disable 0x574400 for an id that
            // is not made in game), which the save keeps
            if (reference != 0)
                setDisabled(reference, true);
            if (event.mKind == EX::Event::Kind::Expire)
            {
                Log(Debug::Info) << "Explosive " << event.mId << " of " << FalloutScript::hex(event.mPlaced.mProjectile)
                                 << " has lain long enough and is gone";
                continue;
            }
            explodeLaid(event.mPlaced, event.mCause);
        }
    }

    EX::Layer FalloutScripts::layerOfLaid(const EX::Placed& laid, FalloutScript::FormId comer)
    {
        EX::Layer layer;
        layer.mActor = laid.mOwner;
        // 0x9C3A40 to 0x9C3AB7: the character that laid it, by what it makes of the one that comes
        if (laid.mOwner != 0)
        {
            if (laid.mOwner != comer)
            {
                switch (FalloutScript::relationOfActors(mCombat, mActors, *this, laid.mOwner, comer))
                {
                    case FalloutScript::CombatState::Relation::Ally:
                        layer.mReaction = EX::Ally;
                        break;
                    case FalloutScript::CombatState::Relation::Friend:
                        layer.mReaction = EX::Friend;
                        break;
                    case FalloutScript::CombatState::Relation::Enemy:
                        layer.mReaction = EX::Enemy;
                        break;
                    default:
                        layer.mReaction = EX::Neutral;
                        break;
                }
            }
        }
        // Else the faction that owns the placed reference spares its members (0x8B8290 is not -1, 0x9C3984)
        else if (laid.mFaction != 0)
            layer.mFactionMember = mActors.factionRank(comer, laid.mFaction) != -1;
        return layer;
    }

    void FalloutScripts::showMineLights(FalloutScript::FormId reference, bool lightOn)
    {
        runOnMainThread([this, reference, lightOn] {
            const OFWorld::Ptr ptr = findReference(reference);
            osg::Node* root = ptr.isEmpty() ? nullptr : ptr.getRefData().getBaseNode();
            if (root == nullptr)
                return;
            // 0x5726E0: the node of each name, if the model has one (0x450F90 sets or clears its "app culled" bit)
            for (const auto& [name, shown] : { std::pair{ "##LightOn", lightOn }, std::pair{ "##LightOff", !lightOn } })
            {
                SceneUtil::FindByNameVisitor visitor(name);
                root->accept(visitor);
                if (visitor.mFoundNode != nullptr)
                    visitor.mFoundNode->setNodeMask(shown ? ~0u : NifOsg::Loader::getHiddenNodeMask());
            }
        });
    }

    void FalloutScripts::placedProjectileLoaded(const OFWorld::Ptr& ptr, FalloutScript::FormId reference)
    {
        // A placed missile (PMIS) is not a grenade projectile, whose update this is (the files of neither game have
        // one)
        const ESM4::Reference* record = mStore.get<ESM4::Reference>().search(worldIdOf(reference));
        const ESM4::Projectile* projectile = mStore.get<ESM4::Projectile>().search(ptr.getCellRef().getRefId());
        // The cell's attach loop does not queue a disabled or deleted reference for its 3D (0x557340, 0x55734F, and
        // again at 0x440C17), so it is not laid
        if (record == nullptr || record->mPlacedMissile || projectile == nullptr || !ptr.isInCell()
            || !ptr.getRefData().isEnabled())
            return;
        bool lightOn = true;
        {
            const std::lock_guard lock(mExplosivesMutex);
            // One that is laid already shows the lights of its state when its model is made again (0x9BDEDA)
            if (const EX::Placed* known = mLaid.modelMade(reference))
                lightOn = known->mLightOn;
            else
            {
                // The attach of its cell (0x5571A0, 0x440BA0) gives a grenade projectile to its 3D set-up (0x451EF0 to
                // 0x9B40D0 and 0x9BDA10), which puts it with the projectiles that are updated each frame (0x96D450 at
                // 0x9BDCC0)
                const ESM4::Projectile::GameData data = projectile->gameData();
                EX::Placed placed;
                placed.mProjectile = projectile->mId.toUint32();
                placed.mKind = kindOf(data);
                const ESM::Position& at = ptr.getRefData().getPosition();
                placed.mPosition[0] = at.pos[0];
                placed.mPosition[1] = at.pos[1];
                placed.mPosition[2] = at.pos[2];
                placed.mCell = cellOf(reference);
                placed.mExterior = ptr.getCell()->isExterior();
                // Its source weapon is the record's default one (0x9BDA99 to 0x9BDF60)
                placed.mWeapon = data.mDefaultWeaponSource.toUint32();
                placed.mReference = reference;
                // The owner of the reference, when it is a faction (0x567790, form type 8)
                const FalloutScript::FormId owner = stampOwnerOf(reference);
                if (owner != 0 && mStore.get<ESM4::Faction>().search(refId(owner)) != nullptr)
                    placed.mFaction = owner;
                mLaid.plant(placed);
            }
        }
        showMineLights(reference, lightOn);
    }

    void FalloutScripts::disarmLaid(const EX::Placed& laid, FalloutScript::FormId actor)
    {
        const EX::Rules rules = EX::rules([this](std::string_view name) { return gameSetting(name); });
        // 0x9C3930 for the one that disarms it: not a dead one (vfunc 0x22C)
        const bool wouldTrigger = !mActors.isDead(actor) && EX::triggers(rules, actor, layerOfLaid(laid, actor));
        EX::Laid::Disarm result;
        {
            const std::lock_guard lock(mExplosivesMutex);
            result = mLaid.disable(rules, laid.mId, false, wouldTrigger);
        }
        if (!result.mDisabled)
            return;
        mineDisarmed(laid, false);
        // The player's statistic and experience, whoever disarmed it (0x9C457C to 0x9C45B5)
        if (result.mCounted)
        {
            mProgress.modifyMiscStat(minesDisarmedStat, 1);
            if (result.mExperience > 0)
                rewardExperience(result.mExperience);
        }
        Log(Debug::Info) << "Explosive " << laid.mId << " of " << FalloutScript::hex(laid.mProjectile)
                         << " disarmed by " << FalloutScript::hex(actor) << (result.mCounted ? ", counted" : "");
    }

    void FalloutScripts::mineDisarmed(const EX::Placed& laid, bool silent)
    {
        const FalloutScript::FormId reference = laid.mReference;
        if (reference == 0)
            return;
        if (const ESM4::Projectile* projectile = mStore.get<ESM4::Projectile>().search(refId(laid.mProjectile)))
        {
            const ESM4::Projectile::GameData data = projectile->gameData();
            // The countdown sound stops (0x9C4F90 at 0x9C4441), and unless it is silent the disable sound plays at it
            // (0x586150, 0x9C4458)
            if (!data.mCountdownSound.isZeroOrUnset())
                runOnMainThread([this, sound = data.mCountdownSound, reference] {
                    const OFWorld::Ptr ptr = findReference(reference);
                    if (OFBase::SoundManager* manager = OFBase::Environment::get().getSoundManager();
                        manager != nullptr && !ptr.isEmpty())
                        manager->stopFalloutSound(sound, ptr);
                });
            if (!silent && !data.mDisableSound.isZeroOrUnset())
                playSound(data.mDisableSound.toUint32(), reference);
        }
        // The disarmed lights (vfunc 0x30C after the disarm, 0x9B4725)
        showMineLights(reference, false);
    }

    FalloutScript::FormId FalloutScripts::defaultAmmoOf(const ESM4::Weapon& weapon)
    {
        // 0x474920 on the weapon's ammunition (+0xA4): an ammunition is itself (0x474A00); a form list gives its entry
        // at the number of forms scripts added (0x474966, [list+0x20]), which sit at its head (0x5AE3D0): the first
        // form of its record; a list of added forms only gives its first, the newest (0x4749D1)
        if (weapon.mAmmo.isZeroOrUnset())
            return 0;
        if (const ESM4::Ammunition* ammo = mStore.get<ESM4::Ammunition>().search(weapon.mAmmo))
            return ammo->mId.toUint32();
        const FalloutScript::FormId list = weapon.mAmmo.toUint32();
        std::vector<FalloutScript::FormId> entries;
        if (!formListEntries(list, entries))
            return 0;
        if (!entries.empty())
            return entries.front();
        // The newest added form is the head with #295's AddFormToFormList (0x590010), a line shared with #295
        mFormLists.members(list, entries);
        return entries.empty() ? 0 : entries.front();
    }

    const OFMechanics::Actor* FalloutScripts::highProcessOf(FalloutScript::FormId actor)
    {
        const OFWorld::Ptr ptr
            = actor == mPlayer ? OFBase::Environment::get().getWorld()->getPlayerPtr() : findReference(actor);
        const OFMechanics::Actor* process = ptr.isEmpty() ? nullptr : OFMechanics::findActor(ptr);
        if (process == nullptr
            || (process->getProcessLevel() != FalloutScript::ProcessLevel::High
                && process->getProcessLevel() != FalloutScript::ProcessLevel::MiddleHigh))
            return nullptr;
        return process;
    }

    void FalloutScripts::noteStruck(FalloutScript::FormId attacker, FalloutScript::FormId victim)
    {
        // 0x89A7A7: a victim without a process stores nothing; 0x8A51F0: neither does an attacker without one, and the
        // Low and Middle Low processes have empty slots (0x4534F0, 0x483710)
        const OFWorld::Ptr ptr
            = victim == mPlayer ? OFBase::Environment::get().getWorld()->getPlayerPtr() : findReference(victim);
        if (ptr.isEmpty() || OFMechanics::findActor(ptr) == nullptr || highProcessOf(attacker) == nullptr)
            return;
        mCombat.noteStruck(attacker, victim);
    }

    FalloutScript::FormId FalloutScripts::processAmmoOf(FalloutScript::FormId actor)
    {
        // 0x525980: the entry of process vfunc 0x14C (+0x118 of a High or Middle High process, the ammunition the actor
        // has on: stored through slot 0x168 when ammunition is equipped, cleared when it is taken off) when its item is
        // an ammunition (0x525A46 cast to TESAmmo)
        if (highProcessOf(actor) == nullptr)
            return 0;
        const FalloutScript::FormId ammo = mEquipment.ammo(actor);
        return ammo != 0 && mStore.get<ESM4::Ammunition>().search(refId(ammo)) != nullptr ? ammo : 0;
    }

    FalloutScript::FormId FalloutScripts::pickedUpItemOf(FalloutScript::FormId weapon, FalloutScript::FormId taker)
    {
        // 0x574B30 for a projectile: its source weapon (0x574D49 to 0x574DBB); when the projectile that weapon fires
        // (0x525A90: the projectile of its default ammunition, 0x8D80E0, else its own, +0x118) names a default source
        // weapon (0x4FD400), that one instead
        const ESM4::Weapon* record = mStore.get<ESM4::Weapon>().search(refId(weapon));
        if (record == nullptr || !record->mHasGameData)
            return 0;
        ESM::FormId fired = record->mGame.mProjectile;
        if (const ESM4::Ammunition* ammo = mStore.get<ESM4::Ammunition>().search(refId(defaultAmmoOf(*record)));
            ammo != nullptr && !ammo->mData.mProjectile.isZeroOrUnset())
            fired = ammo->mData.mProjectile;
        if (const ESM4::Projectile* projectile = mStore.get<ESM4::Projectile>().search(fired); projectile != nullptr)
            if (const ESM::FormId source = projectile->gameData().mDefaultWeaponSource; !source.isZeroOrUnset())
                if (const ESM4::Weapon* other = mStore.get<ESM4::Weapon>().search(source);
                    other != nullptr && other->mHasGameData)
                    record = other;
        // A weapon that is thrown or laid (animation types 10 to 13, 0x4C0BF0) is the item
        const std::uint32_t type = record->mGame.mAnimationType;
        if (type >= 10 && type <= 13)
            return record->mId.toUint32();
        // Else its ammunition (0x525980 with the taker when it is an actor, 0x574D92): the ammunition of the taker's
        // process when that is an ammunition, else the weapon's default
        if (const FalloutScript::FormId loaded = processAmmoOf(taker); loaded != 0)
            return loaded;
        return defaultAmmoOf(*record);
    }

    bool FalloutScripts::keepsPlacedGrenade(const OFWorld::Ptr& object)
    {
        // A grenade projectile (type 3 of vfunc 0x304): a placed one (PGRE), not a placed missile
        if (object.isEmpty() || object.getType() != ESM4::Projectile::sRecordId)
            return false;
        const FalloutScript::FormId reference = referenceOf(object);
        const ESM4::Reference* record = mStore.get<ESM4::Reference>().search(worldIdOf(reference));
        const ESM4::Projectile* projectile = mStore.get<ESM4::Projectile>().search(object.getCellRef().getRefId());
        if (reference == 0 || record == nullptr || record->mPlacedMissile || projectile == nullptr)
            return false;
        bool disarmed = false;
        {
            const std::lock_guard lock(mExplosivesMutex);
            if (const EX::Placed* laid = mLaid.findReference(reference))
                disarmed = (laid->mState & EX::stateDisabled) != 0;
        }
        const ESM4::Projectile::GameData data = projectile->gameData();
        return FalloutScript::Grab::keepsGrenade(data.mFlags, data.mProximityFuse, disarmed);
    }

    bool FalloutScripts::activatePlacedProjectile(const OFWorld::Ptr& object, const OFWorld::Ptr& actor)
    {
        const FalloutScript::FormId reference = referenceOf(object);
        const FalloutScript::FormId activator
            = actor == OFBase::Environment::get().getWorld()->getPlayerPtr() ? mPlayer : referenceOf(actor);
        const ESM4::Projectile* projectile = mStore.get<ESM4::Projectile>().search(object.getCellRef().getRefId());
        // 0x4FDE40: an actor activates a projectile
        if (reference == 0 || activator == 0 || projectile == nullptr || !actor.getClass().isActor())
            return false;
        const ESM4::Projectile::GameData data = projectile->gameData();
        std::optional<EX::Placed> laid;
        {
            const std::lock_guard lock(mExplosivesMutex);
            if (const EX::Placed* found = mLaid.findReference(reference))
                laid = *found;
        }
        // One whose record can be disabled and that is not disarmed yet is disarmed (vfunc 0x320 = 0x9B4700)
        if ((data.mFlags & EX::flagCanBeDisabled) != 0 && laid && (laid->mState & EX::stateDisabled) == 0)
        {
            disarmLaid(*laid, activator);
            return true;
        }
        // Else one whose record can be picked up goes to the actor (0x4FDF40, 0x50F670, the player's 0x953FF0, which
        // makes no theft of a projectile: 0x9541CD skips 0x8BFA40)
        if ((data.mFlags & EX::flagCanBePickedUp) == 0)
            return false;
        const FalloutScript::FormId item
            = pickedUpItemOf(laid ? laid->mWeapon : data.mDefaultWeaponSource.toUint32(), activator);
        if (item == 0)
            return false;
        // One of it (the literal 1 that 0x574F18 passes to 0x4C29A0)
        mActors.addItem(activator, item, 1);
        if (laid)
        {
            const std::lock_guard lock(mExplosivesMutex);
            mLaid.remove(laid->mId);
        }
        // A reference of a file is marked deleted (0x572230), one made in game destroyed (vfunc 0x10)
        markForDelete(reference);
        return true;
    }

    void FalloutScripts::setUpExplosives()
    {
        // DisableAllMines (0x5DE110): every mine whose record can be disabled is switched off, without a sound
        mInterpreter.setHandler("DisableAllMines", [this](FalloutScript::CallContext&) {
            std::vector<EX::Placed> placed;
            {
                const std::lock_guard lock(mExplosivesMutex);
                std::vector<std::uint32_t> armed;
                for (const EX::Placed& laid : mLaid.all())
                    if (laid.mReference != 0 && (laid.mState & EX::stateDisabled) == 0)
                        armed.push_back(laid.mId);
                mLaid.disableAllMines();
                for (const std::uint32_t id : armed)
                    if (const EX::Placed* laid = mLaid.find(id);
                        laid != nullptr && (laid->mState & EX::stateDisabled) != 0)
                        placed.push_back(*laid);
            }
            // Each is disarmed silently (vfunc 0x320 with 1): no sound but the countdown's stopping, the disarmed
            // lights
            for (const EX::Placed& laid : placed)
                mineDisarmed(laid, true);
            return 0.0;
        });
        // DetonatePlacedExplosives (0x5DDF90): the explosives that the actor laid, whose record detonates, go off
        mInterpreter.setHandler("DetonatePlacedExplosives", [this](FalloutScript::CallContext& call) {
            const FalloutScript::FormId owner = call.mReference != 0 ? call.mReference : mPlayer;
            const std::lock_guard lock(mExplosivesMutex);
            mLaid.detonate(owner);
            return 0.0;
        });
        // GetPlantedExplosive: laid explosives of the port are not objects of the world, so there is no reference to give
        mInterpreter.setHandler("GetPlantedExplosive", [](FalloutScript::CallContext&) { return 0.0; });
    }
}
