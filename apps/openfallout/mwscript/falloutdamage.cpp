#include "falloutdestruction.hpp"
#include "falloutscripts.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <random>
#include <type_traits>

#include <components/debug/debuglog.hpp>
#include <components/esm4/levelled.hpp>
#include <components/esm4/loadacti.hpp>
#include <components/esm4/loadalch.hpp>
#include <components/esm4/loadammo.hpp>
#include <components/esm4/loadarmo.hpp>
#include <components/esm4/loadbook.hpp>
#include <components/esm4/loadccrd.hpp>
#include <components/esm4/loadcmny.hpp>
#include <components/esm4/loadcont.hpp>
#include <components/esm4/loadcrea.hpp>
#include <components/esm4/loaddoor.hpp>
#include <components/esm4/loadfurn.hpp>
#include <components/esm4/loadimod.hpp>
#include <components/esm4/loadkeym.hpp>
#include <components/esm4/loadligh.hpp>
#include <components/esm4/loadmgef.hpp>
#include <components/esm4/loadmisc.hpp>
#include <components/esm4/loadmstt.hpp>
#include <components/esm4/loadnpc.hpp>
#include <components/esm4/loadsoun.hpp>
#include <components/esm4/loadtact.hpp>
#include <components/esm4/loadterm.hpp>
#include <components/esm4/loadweap.hpp>
#include <components/falloutscript/arguments.hpp>
#include <components/falloutscript/hitreactions.hpp>
#include <components/falloutscript/levelling.hpp>
#include <components/falloutscript/worldrules.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/mechanicsmanager.hpp"
#include "../mwbase/world.hpp"
#include "../mwclass/esm4base.hpp"
#include "../mwclass/esm4sources.hpp"
#include "../mwclass/modeloverride.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/ptr.hpp"

namespace OFScript
{
    namespace
    {
        ESM::RefId refId(FalloutScript::FormId id)
        {
            const ESM::FormId form = ESM::FormId::fromUint32(id);
            return form.isZeroOrUnset() ? ESM::RefId() : ESM::RefId::formIdRefId(form);
        }

        /// The local number of the weapon "Fists" in the first master
        constexpr FalloutScript::FormId fistsNumber = 0x1F4;

        /// The local number of the activator DefaultAshPile1 in the first master
        // DefaultAshPile1 and DefaultAshPile2, the activators the executables look up by these ids (0x46A7D4-0x46A8F4)
        constexpr FalloutScript::FormId defaultAshPileNumber = 0x1B;
        constexpr FalloutScript::FormId secondAshPileNumber = 0x22;

        /// The actor value of the skill Unarmed and of Bloody Mess
        constexpr int unarmedSkill = 45;
        constexpr int bloodyMessValue = 55;

        /// The name of an item that a script's AddItem and RemoveItem tell the player of, and the sound it makes on the
        /// way in or out
        struct ItemSound
        {
            bool mFound = false;
            std::string mItemName;
            ESM::FormId mRecord;
            std::string mName;
        };

        /// The sound is the one of the record, else that of the weapon's equip type, else the generic one (0x8ADCF0)
        template <class Record>
        void itemSoundOf(const OFWorld::ESMStore& store, const ESM::RefId& item, bool in, ItemSound& result)
        {
            const Record* record = result.mFound ? nullptr : store.get<Record>().search(item);
            if (record == nullptr)
                return;
            result.mFound = true;
            result.mItemName = record->mFullName;
            if constexpr (requires { record->mPickUpSound; })
                result.mRecord = in ? record->mPickUpSound : record->mDropSound;
            if constexpr (std::is_same_v<Record, ESM4::Weapon>)
            {
                if (record->mEquipType == 0)
                    result.mName = "UIItemGunsBig";
                else if (record->mEquipType == 2)
                    result.mName = "UIItemGunsSmall";
                else if (record->mEquipType == 3)
                    result.mName = "UIItemMelee";
            }
        }

        /// The record types here are the ones the games tell of (the tables 0x48266C and 0x5B5364): not clothes,
        /// ingredients or notes
        template <class... Records>
        ItemSound itemSoundOfAny(const OFWorld::ESMStore& store, const ESM::RefId& item, bool in)
        {
            ItemSound result;
            result.mName = "UIItemGeneric";
            (itemSoundOf<Records>(store, item, in, result), ...);
            result.mName += in ? "Up" : "Down";
            return result;
        }

        bool isActorRecord(const OFWorld::Ptr& ptr)
        {
            return !ptr.isEmpty() && (ptr.getType() == ESM4::Npc::sRecordId || ptr.getType() == ESM4::Creature::sRecordId);
        }
    }

    bool FalloutScripts::destructionData(FalloutScript::FormId reference, FalloutScript::DestructionData& data)
    {
        ESM::FormId base;
        if (!baseOf(reference, base) || base.isZeroOrUnset())
            return false;
        const std::optional<ESM4::Destruction> source = destructionOfBase(mStore, base);
        if (!source)
            return false;
        data = FalloutScript::DestructionData();
        data.mHealth = source->mHeader.mHealth;
        data.mFlags = source->mHeader.mFlags;
        for (std::size_t i = 0; i < source->mStages.size(); ++i)
        {
            const ESM4::DestructionStage& stage = source->mStages[i];
            FalloutScript::DestructionStage made;
            made.mHealthPercent = stage.mHealthPercent;
            made.mDamageStage = stage.mDamageStage;
            made.mFlags = stage.mFlags;
            made.mSelfDamage = stage.mSelfDamagePerSecond;
            made.mExplosion = stage.mExplosion;
            made.mDebris = stage.mDebris;
            made.mDebrisCount = stage.mDebrisCount;
            if (i < source->mStageModels.size())
                made.mModel = source->mStageModels[i].mModel.getNormalized().value();
            data.mStages.push_back(std::move(made));
        }
        return true;
    }

    double FalloutScripts::destructionBaseHealth(FalloutScript::FormId reference)
    {
        // The most that a character or creature has is the health it starts with (the executable reads it as the actor
        // value, FalloutNV.exe 0x475B20)
        if (!isActor(reference))
            return -1.0;
        return mActorValues.permanent(reference, FalloutScript::ActorValue::health);
    }

    std::optional<double> FalloutScripts::destructionActorHealth(FalloutScript::FormId reference)
    {
        if (!isActor(reference))
            return std::nullopt;
        return mActorValues.current(reference, FalloutScript::ActorValue::health);
    }

    bool FalloutScripts::dismemberIsActor(FalloutScript::FormId reference)
    {
        return isActor(reference);
    }

    void FalloutScripts::criticalStageSet(FalloutScript::FormId actor, int stage)
    {
        // What a stage does to the body (goo, the body that wastes away) is the executable's 0x8A1A70; the port keeps the
        // stage and what the scripts ask about it, and shows nothing
        static std::atomic<int> sLogged{ 0 };
        if (sLogged.fetch_add(1) < 20)
            Log(Debug::Info) << "SetCriticalStage: " << FalloutScript::hex(actor) << " is in stage " << stage
                             << " (the state is kept, the body is not changed)";
    }

    namespace
    {
        /// The flag 0x80000000 of the base data (0x47C7F0), which a template can give
        bool isInvulnerable(const OFWorld::ESMStore& store, FalloutScript::FormId actor, ESM::FormId base)
        {
            const std::uint32_t seed = OFClass::ESM4Impl::actorSeed(ESM::FormId::fromUint32(actor), base);
            const ESM4::SpawnRoll roll
                = ESM4::spawnRollOf(ESM::FormId::fromUint32(actor), OFClass::ESM4Impl::sDefaultLevel);
            std::uint32_t flags = 0;
            if (const ESM4::Npc* npc = store.get<ESM4::Npc>().search(base))
            {
                const OFClass::StoreWornArmorSource source(store);
                const ESM4::Npc* owner
                    = ESM4::templateOwner(ESM4::templateChain(source, *npc, roll.mLevel, seed, nullptr, roll.mLevelMod),
                        ESM4::Npc::Template_UseBaseData);
                flags = (owner != nullptr ? owner : npc)->mBaseConfig.fo3.flags;
            }
            else if (const ESM4::Creature* creature = store.get<ESM4::Creature>().search(base))
            {
                const OFClass::StoreCreatureSource source(store);
                const ESM4::Creature* owner = ESM4::creatureTemplateOwner(
                    ESM4::creatureTemplateChain(source, *creature, roll.mLevel, seed, roll.mLevelMod),
                    ESM4::Creature::Template_UseBaseData);
                flags = (owner != nullptr ? owner : creature)->mBaseConfig.fo3.flags;
            }
            return (flags & ESM4::Creature::FO3_Invulnerable) != 0;
        }
    }

    void FalloutScripts::setUpDamage()
    {
        FalloutScript::addDestructionCommands(mInterpreter, mDestruction);
        FalloutScript::addDismemberCommands(mInterpreter, mDismemberment, *this);
        mDestruction.setListener([this](FalloutScript::FormId reference, const FalloutScript::DestructionOutcome& outcome) {
            destructionChanged(reference, outcome);
        });
        // KillActor does nothing to a protected actor (0x5BE315-0x5BE332 -> 0x8BD700, Fallout3.exe 0x5220AE): one whose
        // base data has the flag 0x80000000, a ghost, or a child that is no creature. Then it pays the player for the
        // kill it is told to be the killer of, before the death and whatever share of the damage the player did
        // (0x5BE36A-0x5BE3F8; the death pays by its own rule on top, 0x89E6FE). Fallout 3's pays nothing (0x522030)
        if (FalloutScript::Handler kill = mInterpreter.handlerOf("KillActor"))
            mInterpreter.setHandler("KillActor", [this, kill](FalloutScript::CallContext& call) {
                ESM::FormId base;
                FalloutScript::ActorTraits traits;
                if (call.mReference != 0
                    && ((baseOf(call.mReference, base) && isInvulnerable(mStore, call.mReference, base))
                        || mObjectState.ghost(call.mReference)
                        || (traitsOf(call.mReference, traits) && !traits.mCreature && traits.mChild)))
                    return 0.0;
                if (isNewVegas() && call.mReference != 0 && isActor(call.mReference) && mPlayer != 0
                    && FalloutScript::formArgument(call, 0) == mPlayer && baseOf(call.mReference, base))
                {
                    ensureLevellingRules();
                    int level = 1;
                    levelOf(call.mReference, mProgress.level(), level);
                    const bool creature = mStore.get<ESM4::Creature>().search(base) != nullptr;
                    rewardExperience(
                        FalloutScript::Levelling::killExperience(mProgress.rules(), creature, level, gameDifficulty()));
                }
                return kill(call);
            });
        // A character that a script gives anything puts on the best armor it has (0x5B4E1A-0x5B4E60, Fallout3.exe
        // 0x530DC1-0x530DF6); creatures do not. The best weapon is #293's to choose
        if (FalloutScript::Handler give = mInterpreter.handlerOf("AddItem"))
            mInterpreter.setHandler("AddItem", [this, give](FalloutScript::CallContext& call) {
                const double result = give(call);
                ESM::FormId base;
                if (call.mReference != 0 && call.mReference != mPlayer && baseOf(call.mReference, base)
                    && mStore.get<ESM4::Npc>().search(base) != nullptr)
                    mEquipment.wearBestArmor(call.mReference);
                return result;
            });
        mDestruction.setRestoreListener([this](FalloutScript::FormId reference) { destructionRestored(reference); });
        // What scripts do with the items of the player is told on the head-up display for two seconds: "10 Stimpak(s)
        // added" with a gift box (AddItem 0x4824BF-0x48265B), "Stimpak removed" (RemoveItem 0x5B5160-0x5B52A7), "Vault
        // 21 Jumpsuit was equipped." (EquipItem 0x5D0215, UnequipItem 0x5D0422) shortcut: poker chips (CHIP) are quiet,
        // the record store has none; add them here when #290's store loads them
        mActors.setItemNotice([this](FalloutScript::FormId holder, FalloutScript::FormId item, int count,
                                  FalloutScript::ActorState::ItemNotice what) {
            using What = FalloutScript::ActorState::ItemNotice;
            if (holder != mPlayer)
                return;
            constexpr float seconds = 2.f;
            const auto text = [this](std::string_view name, std::string_view fallback) {
                const std::string found = gameSettingText(name);
                return found.empty() ? std::string(fallback) : found;
            };
            switch (what)
            {
                case What::Equipped:
                    return tellPlayer(
                        itemName(item) + " " + text("sEquipItemOnPlayer", "was equipped") + ".", 0, seconds);
                case What::Unequipped:
                    return tellPlayer(
                        itemName(item) + " " + text("sUnequipItemOnPlayer", "was unequipped") + ".", 0, seconds);
                case What::Broken:
                    return tellPlayer(gameSettingText("sCantEquipBrokenItem"), 2, seconds);
                default:
                    break;
            }
            const bool in = what == What::Added || what == What::PutOnSound;
            const ItemSound known
                = itemSoundOfAny<ESM4::Weapon, ESM4::Armor, ESM4::Ammunition, ESM4::Potion, ESM4::MiscItem, ESM4::Book,
                    ESM4::Light, ESM4::Key, ESM4::ItemMod, ESM4::CaravanCard, ESM4::CaravanMoney>(
                    mStore, refId(item), in);
            const ESM4::Sound* record = known.mRecord.isZeroOrUnset()
                ? nullptr
                : mStore.get<ESM4::Sound>().search(ESM::RefId::formIdRefId(known.mRecord));
            const std::string sound = record != nullptr ? record->mEditorId : known.mName;
            if (what == What::PutOnSound || what == What::TakenOffSound)
            {
                playInterfaceSound(sound);
                return;
            }
            if (!known.mFound)
                return;
            const std::string verb
                = in ? text("sAddItemtoInventory", "added") : text("sRemoveItemfromInventory", "removed");
            const std::string line = count > 1
                ? std::to_string(count) + " " + known.mItemName + text("sPlural", "(s)") + " " + verb
                : known.mItemName + " " + verb;
            mHudMessages.push(
                line, in ? "Interface/Icons/Message Icons/glow_message_giftbox.dds" : "", seconds, 0, sound);
        });
        // EquipItem on something that is not worn: a chem, food or drink is taken, and the player reads a book; it
        // makes the sound of its use (0x88CF28, 0x88CFC7, 0x88D156)
        mEquipment.setUseHandler([this](FalloutScript::FormId actor, FalloutScript::FormId item) {
            if (useItem(actor, item).mOutcome != FalloutScript::ItemUse::Outcome::Consumed || actor != mPlayer)
                return;
            const ESM4::Potion* potion = mStore.get<ESM4::Potion>().search(refId(item));
            const ESM4::Sound* sound = potion == nullptr || potion->mItem.sound == 0
                ? nullptr
                : mStore.get<ESM4::Sound>().search(refId(potion->mItem.sound));
            playInterfaceSound(sound != nullptr ? sound->mEditorId : "UIItemGenericUp");
        });

        // IsWeaponSkillType: the weapon that the reference is (or none: the hands) is used with the skill. FalloutNV.exe
        // 0x5A0AB0.
        mInterpreter.setHandler("IsWeaponSkillType", [this](FalloutScript::CallContext& call) {
            const int skill = FalloutScript::intArgument(call, 0);
            FalloutScript::FormId base = 0;
            const ESM4::Weapon* weapon = nullptr;
            if (call.mReference != 0 && baseFormOf(call.mReference, base) && base != 0)
                weapon = mStore.get<ESM4::Weapon>().search(refId(base));
            if (weapon == nullptr)
                return skill == unarmedSkill ? 1.0 : 0.0;
            return weapon->mHasGameData && static_cast<int>(weapon->mGame.mSkill) == skill ? 1.0 : 0.0;
        });
        // IsWeaponInList: the weapon the actor holds (the fists when it holds none) is in the list. 0x5A05E0: an actor
        // only (0x5A0608), its process's weapon (0x5A0654, a WEAP: 0x5A0687), else the fists (0x11CA278). Fallout3.exe
        // 0x514D30 has no fists: an actor without a weapon answers 0 (0x514D6D-0x514D7A)
        mInterpreter.setHandler("IsWeaponInList", [this](FalloutScript::CallContext& call) {
            const FalloutScript::FormId list = FalloutScript::formArgument(call, 0);
            if (list == 0 || call.mReference == 0 || !isActor(call.mReference))
                return 0.0;
            FalloutScript::FormId weapon = mEquipment.weapon(call.mReference);
            if (weapon == 0 || mStore.get<ESM4::Weapon>().search(refId(weapon)) == nullptr)
            {
                if (!isNewVegas())
                    return 0.0;
                weapon = masterForm(fistsNumber);
            }
            return mFormLists.contains(list, weapon) ? 1.0 : 0.0;
        });
        // GetConcussed: 1 only while the concussion effect's reaction runs (the byte 0x11DBE50, set at 0x80BEC9 and
        // cleared at 0x80BF82 within one call of 0x80BE40) and a concussion effect (archetype 33) is on the character
        // (0x5A506F). The engine has no such reaction (a missing feature), so outside it the answer is the exe's 0.
        mInterpreter.setHandler("GetConcussed", [](FalloutScript::CallContext&) { return 0.0; });
        // GetTimeDead: the hours since the character died (whole hours of the game, as the executable counts them: the
        // days passed with their fraction times 24, floored, which here is the days and the hour of the day), 0 for one
        // that is not dead. 0x5A3A30.
        mInterpreter.setHandler("GetTimeDead", [this](FalloutScript::CallContext& call) {
            if (call.mReference == 0 || !isActor(call.mReference) || !mActors.isDead(call.mReference))
                return 0.0;
            const double died = mDismemberment.deathHour(call.mReference);
            if (!(died > 0))
                return 0.0;
            return FalloutScript::DismemberRule::wholeHours(gameDaysPassed(), gameHour()) - died;
        });
        // IsKillerObject (FalloutNV.exe 0x5A3FA0, Fallout3.exe 0x515680): the character is dead and the list has the
        // base of whoever dealt the deadly blow. The base is the one the attacker was placed with (extra 0x2E +0xC,
        // else [ref+0x20]; 0x89BFF1-0x89C057); a death that no blow caused, as KillActor's, keeps none
        mInterpreter.setHandler("IsKillerObject", [this](FalloutScript::CallContext& call) {
            return call.mReference != 0 && isActor(call.mReference) && mActors.isDead(call.mReference)
                    && mFormLists.containsBaseOf(
                        FalloutScript::formArgument(call, 0), mDismemberment.killer(call.mReference))
                ? 1.0
                : 0.0;
        });
        // GetForceHitReaction answers the byte at +0x1B1 of the character, which the damage function 0x899CB0 sets (0x89BEE0)
        // for the length of the call that plays the reaction of a blow whose data has 1 at +0xC and clears again
        // (0x89C3BD); a script or a condition only ever sees it clear, which is what the port answers
        mInterpreter.setHandler("GetForceHitReaction", [](FalloutScript::CallContext&) { return 0.0; });
        // GetKnockedState answers 1 for the knock states 3 and 4 of the character's process (0x5A08C0): the port's throw
        mInterpreter.setHandler("GetKnockedState", [this](FalloutScript::CallContext& call) {
            return FalloutScript::HitReactions::knockedAnswer(mKnocks.stateOf(call.mReference)) ? 1.0 : 0.0;
        });
        // ResetFallDamageTimer only reads the timer of the character's process (FalloutNV.exe 0x5D10A0 and 0x5D10F0) and
        // changes nothing
        mInterpreter.setHandler("ResetFallDamageTimer", [](FalloutScript::CallContext&) { return 0.0; });
        // PushActorAway actor, force: the reference throws the character away from itself with the force that the
        // blows use (0x5D6B60 reads the force from the character's agility and the number, 0x646580)
        mInterpreter.setHandler("PushActorAway", [this](FalloutScript::CallContext& call) {
            const FalloutScript::FormId actor = FalloutScript::formArgument(call, 0);
            const double force = FalloutScript::argument(call, 1);
            if (call.mReference != 0 && actor != 0 && isActor(actor) && !std::isnan(force))
                pushActorAway(call.mReference, actor, force);
            return 0.0;
        });
        // FireWeapon weapon: the calling character fires the weapon once (0x5DA570: the player is given the action, a
        // character the shot of the weapon itself)
        mInterpreter.setHandler("FireWeapon", [this](FalloutScript::CallContext& call) {
            const FalloutScript::FormId weapon = FalloutScript::formArgument(call, 0);
            if (call.mReference != 0 && weapon != 0 && isActor(call.mReference))
                fireWeaponFor(call.mReference, weapon);
            return 0.0;
        });
        // KillAllActors [killer]: every High actor of the process lists dies (0x5BE4F0)
        mInterpreter.setHandler("KillAllActors", [this](FalloutScript::CallContext& call) {
            const FalloutScript::FormId killer = FalloutScript::formArgument(call, 0);
            runOnMainThread([this, killer] { killAllActors(killer); });
            return 0.0;
        });
        // AttachAshPile [number]: the ash pile is put where the character lies (0x5DB870). The optional number picks
        // the pile: 2 DefaultAshPile2, anything else DefaultAshPile1 (0x5DBCFD-0x5DBD1D). Missing feature: the ground
        // ray (z + 32 down to z - 256), the character's heading and the ash pile kept on the character (extra 0x89)
        mInterpreter.setHandler("AttachAshPile", [this](FalloutScript::CallContext& call) {
            if (call.mReference == 0 || !isActor(call.mReference))
                return 0.0;
            const FalloutScript::FormId pile
                = masterForm(FalloutScript::intArgument(call, 0) == 2 ? secondAshPileNumber : defaultAshPileNumber);
            if (mStore.get<ESM4::Activator>().search(refId(pile)) == nullptr)
            {
                Log(Debug::Info) << "AttachAshPile: " << FalloutScript::hex(pile) << " is no activator: no ash pile";
                return 0.0;
            }
            runOnMainThread([this, actor = call.mReference, pile] {
                const FalloutScript::FormId made = placeAtMe(actor, pile, 1, 0, 0);
                Log(Debug::Info) << "AttachAshPile: " << FalloutScript::hex(made) << " (the form "
                                 << FalloutScript::hex(pile) << ") is put at " << FalloutScript::hex(actor);
            });
            return 0.0;
        });
    }

    void FalloutScripts::updateDamage(float frametime)
    {
        mDismemberment.newFrame();
        // shortcut: the exe keeps a queued actor while the 3D wait test 0x5AA8C0 holds (unread: vfunc 0x10 of the 3D
        // root, its flag 0x8000 and float +0xB8); here it is disabled on the next frame. 0x574400 refuses the player
        // and one disabled already.
        for (const FalloutScript::FormId actor : mActorStatus.takeDisableQueue())
            if (actor != mPlayer && !isDisabled(actor))
                setDisabled(actor, true);
        mDestruction.update(frametime);
        mKnocks.advance(frametime);
        // A teammate that lost health says how bad it is (0x898650). The other calls are made where they happen
        if (!isNewVegas())
            return;
        const std::int64_t now
            = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
                  .count();
        FalloutScript::TeammateBarks& barks = mActorStatus.barks();
        for (const FalloutScript::FormId actor : mObjectState.teammates())
        {
            const auto kind = barks.healthCall(actor, mActorValues.current(actor, FalloutScript::ActorValue::health),
                mActorValues.permanent(actor, FalloutScript::ActorValue::health));
            if (!kind || mActors.isDead(actor) || !barks.call(actor, *kind, now))
                continue;
            const FalloutScript::FormId topic = [&] {
                const std::lock_guard lock(mDialogueMutex);
                return mDialogue.findTopic(std::string(FalloutScript::TeammateBarks::rule(*kind).mTopic));
            }();
            if (topic != 0)
                sayTopic(actor, topic, mPlayer);
        }
    }

    void FalloutScripts::noteDeathTime(FalloutScript::FormId actor)
    {
        mDismemberment.setDeathHour(actor, FalloutScript::DismemberRule::wholeHours(gameDaysPassed(), gameHour()));
    }

    void FalloutScripts::destructionChanged(
        FalloutScript::FormId reference, const FalloutScript::DestructionOutcome& outcome)
    {
        // The self-damage of a burning thing ticks every frame: only what changes the thing is told
        static std::atomic<int> sLogged{ 0 };
        const bool shows = !outcome.mCrossed.empty() || outcome.mModelStage >= 0 || outcome.mDisable || outcome.mDestroyed;
        if (shows && sLogged.fetch_add(1) < 200)
        {
            Log log(Debug::Info);
            log << "Destruction: " << FalloutScript::hex(reference) << " health " << outcome.mHealth << " of "
                << outcome.mMaxHealth << ", stage " << outcome.mStageBefore << " -> " << outcome.mStageAfter;
            if (!outcome.mCrossed.empty())
                log << ", crossed " << outcome.mCrossed.size() << " stage(s)";
            if (outcome.mModelStage >= 0)
                log << ", model of stage " << outcome.mModelStage;
            if (outcome.mDamageStage != 0)
                log << ", damage stage " << outcome.mDamageStage;
            if (outcome.mDisable)
                log << ", disabled";
            if (outcome.mDestroyed)
                log << ", destroyed";
        }
        runOnMainThread([this, reference, outcome] { showDestruction(reference, outcome); });
    }

    void FalloutScripts::showDestruction(
        FalloutScript::FormId reference, const FalloutScript::DestructionOutcome& outcome)
    {
        FalloutScript::DestructionData data;
        const bool known = mDestruction.dataOf(reference, data);
        bool modelChanged = false;
        if (known && outcome.mModelStage >= 0 && outcome.mModelStage < static_cast<int>(data.mStages.size()))
            modelChanged = OFClass::ModelOverrides::get().set(
                worldIdOf(reference), data.mStages[outcome.mModelStage].mModel);
        // The explosions and the debris of the stages that were crossed are not made: the port has no explosions
        for (const int stage : outcome.mCrossed)
        {
            if (!known || stage >= static_cast<int>(data.mStages.size()))
                continue;
            const FalloutScript::DestructionStage& crossed = data.mStages[stage];
            static std::atomic<int> sLogged{ 0 };
            if ((crossed.mExplosion != 0 || crossed.mDebris != 0) && sLogged.fetch_add(1) < 10)
                Log(Debug::Info) << "Destruction: stage " << stage << " of " << FalloutScript::hex(reference)
                                 << " has an explosion " << FalloutScript::hex(crossed.mExplosion) << " and "
                                 << crossed.mDebrisCount << " debris " << FalloutScript::hex(crossed.mDebris)
                                 << ": not made";
        }
        const OFWorld::Ptr ptr = findReference(reference);
        if (ptr.isEmpty() || !ptr.isInCell())
            return;
        if (outcome.mDisable)
        {
            if (setEnabled(ptr, false))
            {
                const std::lock_guard lock(mDamageMutex);
                mDisabledByDestruction.insert(reference);
            }
        }
        else if (modelChanged && ptr.getRefData().isEnabled() && !isActorRecord(ptr))
            reinsertObject(ptr);
    }

    void FalloutScripts::reinsertObject(const OFWorld::Ptr& ptr)
    {
        // The model of a reference is taken again when it goes into the scene: out and in again shows the model it has
        // now (the thing is not disabled for the scripts: they run on this thread, between the two)
        OFBase::World* world = OFBase::Environment::get().getWorld();
        if (world == nullptr || ptr == world->getPlayerPtr() || ptr.getCellRef().getCount() == 0)
            return;
        world->disable(ptr);
        world->enable(ptr);
    }

    void FalloutScripts::destructionRestored(FalloutScript::FormId reference)
    {
        // The model goes back and the mark of a disabled thing is taken in the queued action, in the order of the queue: a
        // blow of another thread that is still waiting there is undone by it, not left on top of it
        runOnMainThread([this, reference] {
            const bool changed = OFClass::ModelOverrides::get().set(worldIdOf(reference), {});
            bool wasDisabled = false;
            {
                const std::lock_guard lock(mDamageMutex);
                wasDisabled = mDisabledByDestruction.erase(reference) != 0;
            }
            const OFWorld::Ptr ptr = findReference(reference);
            if (ptr.isEmpty() || !ptr.isInCell())
                return;
            if (wasDisabled)
                setEnabled(ptr, true);
            else if (changed && ptr.getRefData().isEnabled() && !isActorRecord(ptr))
                reinsertObject(ptr);
        });
    }

    void FalloutScripts::showDamagedObjects()
    {
        // After a game is loaded the things that took damage show the models of their stages again: the models are given
        // before their cells are loaded, so the scene takes them
        for (const FalloutScript::FormId reference : mDestruction.damaged())
        {
            // What a stage took out of the world is told from the health, since the mark of it is not saved: a clear of
            // the destruction after a load puts the thing back
            if (mDestruction.disabledByStage(reference))
            {
                const std::lock_guard lock(mDamageMutex);
                mDisabledByDestruction.insert(reference);
            }
            // (what scripts made while the game was played is not known to the world yet: adoptObject shows it when it is)
            constexpr FalloutScript::FormId madeWhilePlaying = 0xFF000000u;
            if ((reference & madeWhilePlaying) != madeWhilePlaying)
                showSavedDamage(reference, OFWorld::Ptr());
        }
    }

    void FalloutScripts::showSavedDamage(FalloutScript::FormId reference, const OFWorld::Ptr& placed)
    {
        const int stage = mDestruction.modelStage(reference);
        FalloutScript::DestructionData data;
        if (stage < 0 || !mDestruction.dataOf(reference, data) || stage >= static_cast<int>(data.mStages.size()))
            return;
        const bool changed = OFClass::ModelOverrides::get().set(worldIdOf(reference), data.mStages[stage].mModel);
        // A thing that is in the scene already (an object that a load made, in a cell that is loaded) shows the model it
        // had when it went in: out and in again takes the model of the stage
        if (changed && !placed.isEmpty() && placed.isInCell() && placed.getRefData().isEnabled() && !isActorRecord(placed))
            reinsertObject(placed);
    }

    void FalloutScripts::resetDamage()
    {
        mDestruction.clear();
        mDismemberment.clear();
        mKnocks.clear();
        OFClass::ModelOverrides::get().clear();
        const std::lock_guard lock(mDamageMutex);
        mDisabledByDestruction.clear();
    }

    FalloutScript::DismemberSettings FalloutScripts::dismemberSettings()
    {
        FalloutScript::DismemberSettings settings = FalloutScript::DismemberSettings::fromGameSettings(
            [this](std::string_view name) -> std::optional<double> { return gameSetting(name); });
        // bDisableAllGore (the byte at FalloutNV.exe 0x11DF7F8) ends the cutting off and bursting of parts, as it does the
        // gore commands (0x899CB0 and its neighbours ask it before they dismember)
        settings.mGoreOff = FalloutScript::World::goreDisabledBy(gameIniInteger("General", "bDisableAllGore"));
        return settings;
    }

    void FalloutScripts::goreOfKill(
        FalloutScript::FormId victim, FalloutScript::FormId attacker, FalloutScript::FormId weapon, int limb, bool melee)
    {
        namespace AV = FalloutScript::ActorValue;
        // The rule runs for the blow that killed (0x899CB0 calls it with what the actor's damage function answered)
        const FalloutScript::DismemberSettings settings = dismemberSettings();
        if (victim == 0)
            return;
        if (settings.mGoreOff || victim == mPlayer)
            return;
        const std::vector<FalloutScript::BodyPart> parts = mLimbs.partsOf(victim);
        // The blow's limb must have no condition left, or have none (the executable skips the rule for a limb that still
        // has some)
        const FalloutScript::BodyPart* hitPart = nullptr;
        for (const FalloutScript::BodyPart& part : parts)
            if (part.mType == limb)
                hitPart = &part;
        if (hitPart != nullptr && hitPart->mCondition != -1 && mActorValues.current(victim, hitPart->mCondition) > 0)
            return;
        if (!mDismemberment.takeSlot(settings.mPerFrame))
            return;
        // The cause and the killer are kept by the call that takes the limbs off (0x572FC0 from 0x8B4DBD and 0x8B5103),
        // which also runs when none comes off (0x8B4B7A) but not past the tests above (0x89C17F, 0x8B4418, 0x8B4468): a
        // shot is a projectile and a swing the weapon itself
        mDismemberment.recordDeath(
            victim, FalloutScript::DismemberRule::causeOf(false, !melee && weapon != 0, melee), attacker);

        FalloutScript::DismemberHit hit;
        hit.mLimb = limb;
        hit.mBloodyMess = attacker != 0 && mActorValues.current(attacker, bloodyMessValue) > 0;
        if (const ESM4::Weapon* record = weapon != 0 ? mStore.get<ESM4::Weapon>().search(refId(weapon)) : nullptr)
            if (record->mHasGameData)
                hit.mOnHit = static_cast<int>(record->mGame.mOnHit);
        const auto condition = [this, victim](int value) { return mActorValues.current(victim, value); };
        const auto isGone = [this, victim](int part) { return mDismemberment.isGone(victim, part); };
        const auto random = [this] {
            const std::lock_guard lock(mCombatRandomMutex);
            return std::uniform_int_distribution<int>(0, 99)(mCombatRandom);
        };
        const std::vector<FalloutScript::Cut> cuts
            = FalloutScript::DismemberRule::cuts(settings, parts, hit, condition, isGone, random);
        for (const FalloutScript::Cut& cut : cuts)
        {
            mDismemberment.markGone(victim, cut.mLimb, cut.mExploded);
            static std::atomic<int> sLogged{ 0 };
            if (sLogged.fetch_add(1) < 100)
                Log(Debug::Info) << "Dismember: " << FalloutScript::hex(victim) << " loses limb " << cut.mLimb
                                 << (cut.mExploded ? " (burst)" : "") << " (the part is not hidden in the model)";
        }
    }

    void FalloutScripts::pushActorAway(
        FalloutScript::FormId origin, FalloutScript::FormId actor, double force)
    {
        runOnMainThread([this, origin, actor, force] {
            OFBase::World* world = OFBase::Environment::get().getWorld();
            const OFWorld::Ptr target = actor == mPlayer ? world->getPlayerPtr() : findReference(actor);
            const OFWorld::Ptr from = origin == mPlayer ? world->getPlayerPtr() : findReference(origin);
            if (target.isEmpty() || from.isEmpty() || !target.isInCell())
                return;
            const FalloutScript::HitReactions::Settings reaction
                = FalloutScript::HitReactions::Settings::fromGameSettings(
                    [this](std::string_view name) -> std::optional<double> { return gameSetting(name); });
            // The number goes the way a blow's damage does into the force: with the agility of the one pushed
            const double thrust = FalloutScript::HitReactions::knockbackForce(
                reaction, force, mActorValues.current(actor, FalloutScript::ActorValue::agility));
            osg::Vec3f away = target.getRefData().getPosition().asVec3() - from.getRefData().getPosition().asVec3();
            away.z() = 0.f;
            if (thrust <= 0 || away.length2() < 1.f)
            {
                Log(Debug::Info) << "PushActorAway: " << FalloutScript::hex(actor) << " is not pushed (force " << thrust
                                 << ")";
                return;
            }
            away.normalize();
            Log(Debug::Info) << "PushActorAway: " << FalloutScript::hex(actor) << " away from " << FalloutScript::hex(origin)
                             << " with force " << thrust;
            mKnocks.start(actor, reaction.mKnockbackTime);
            OFBase::Environment::get().getMechanicsManager()->knockFallout(
                target, away * static_cast<float>(thrust), static_cast<float>(reaction.mKnockbackTime));
        });
    }

    void FalloutScripts::fireWeaponFor(FalloutScript::FormId actor, FalloutScript::FormId weapon)
    {
        runOnMainThread([this, actor, weapon] {
            if (mStore.get<ESM4::Weapon>().search(refId(weapon)) == nullptr)
            {
                Log(Debug::Warning) << "FireWeapon: " << FalloutScript::hex(weapon) << " is no weapon";
                return;
            }
            OFBase::World* world = OFBase::Environment::get().getWorld();
            const OFWorld::Ptr shooter = actor == mPlayer ? world->getPlayerPtr() : findReference(actor);
            if (shooter.isEmpty() || !shooter.isInCell() || mActors.isDead(actor))
                return;
            // It shoots at whom it fights, and into the air when it has no one to
            const FalloutScript::FormId opponent = mCombat.target(actor);
            const OFWorld::Ptr target = opponent != 0 ? findReference(opponent) : OFWorld::Ptr();
            // The shot is the one of an order of UseWeapon that has one attack: it holds the weapon that was named and
            // takes no round of ammunition. An order the character has already (for another weapon, or for no damage)
            // is put aside for the shot and comes back after it, as it was.
            std::optional<ScriptedOrder> previous;
            if (const auto found = mScriptedAttacks.find(actor); found != mScriptedAttacks.end())
                previous = found->second;
            FalloutScript::UseWeaponOrder order;
            order.mWeapon = weapon;
            order.mAttacks = 1;
            order.mAlwaysHit = true;
            mScriptedAttacks[actor] = ScriptedOrder{ order, 0, ++mScriptedSerial };
            const FireResult result = fire(actor, target, -1, 1.0, true, false);
            if (previous)
                mScriptedAttacks[actor] = *previous;
            else
                mScriptedAttacks.erase(actor);
            Log(Debug::Info) << "FireWeapon: " << FalloutScript::hex(actor) << " fires " << FalloutScript::hex(weapon)
                             << (result.mFired ? "" : ", it did not fire") << (result.mHit ? ", it hit " : ", it hit no one")
                             << (result.mHit ? FalloutScript::hex(opponent) : std::string());
        });
    }

    void FalloutScripts::killAllActors(FalloutScript::FormId killer)
    {
        // The executables walk section 0 of the process lists (0x11E0E84) with no player test and kill each as Kill
        // does (0x89D900); no path puts the player there (readers G37 to G57), the lists decide
        std::vector<FalloutScript::FormId> actors;
        if (!highProcessActors(actors))
        {
            // shortcut: until the host gives the lists (#290's ProcessLists), the enabled characters and creatures of
            // the loaded cells but the player stand for section 0
            for (const auto& [reference, ptr] : mReferences)
                if (reference != mPlayer && isActorRecord(ptr) && ptr.isInCell() && !leftLoadedCells(reference)
                    && ptr.getRefData().isEnabled() && !ptr.mRef->isDeleted())
                    actors.push_back(reference);
        }
        int killed = 0;
        int dead = 0;
        for (const FalloutScript::FormId reference : actors)
        {
            // Kill skips a child that is not the player (0x89D96B-0x89D985): the child of traitsOf, the whole test of
            // vfunc 0x1A0 = 0x8D40E0 (race flag 4, "child" in a body model path, a 3D height below 110)
            FalloutScript::ActorTraits traits;
            if (reference != mPlayer && traitsOf(reference, traits) && traits.mChild)
                continue;
            if (mActors.isDead(reference))
                ++dead;
            else if (mActors.kill(reference, killer))
                ++killed;
        }
        Log(Debug::Info) << "KillAllActors: " << killed << " of " << actors.size() << " character(s) killed, " << dead
                         << " were dead";
    }
}
