#include "falloutscripts.hpp"
#include "falloutlaw.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <sstream>

#include <components/debug/debuglog.hpp>
#include <components/esm/refid.hpp>
#include <components/esm/util.hpp>
#include <components/esm4/creaturemodel.hpp>
#include <components/esm4/levelled.hpp>
#include <components/esm4/loadachr.hpp>
#include <components/esm4/loadacti.hpp>
#include <components/esm4/loadalch.hpp>
#include <components/esm4/loadammo.hpp>
#include <components/esm4/loadarmo.hpp>
#include <components/esm4/loadavif.hpp>
#include <components/esm4/loadbook.hpp>
#include <components/esm4/loadcell.hpp>
#include <components/esm4/loadclas.hpp>
#include <components/esm4/loadcont.hpp>
#include <components/esm4/loadcrea.hpp>
#include <components/esm4/loadcsty.hpp>
#include <components/esm4/loaddobj.hpp>
#include <components/esm4/loaddoor.hpp>
#include <components/esm4/loadfact.hpp>
#include <components/esm4/loadflor.hpp>
#include <components/esm4/loadflst.hpp>
#include <components/esm4/loadfurn.hpp>
#include <components/esm4/loadglob.hpp>
#include <components/esm4/loadgmst.hpp>
#include <components/esm4/loadidle.hpp>
#include <components/esm4/loadimod.hpp>
#include <components/esm4/loadingr.hpp>
#include <components/esm4/loadkeym.hpp>
#include <components/esm4/loadligh.hpp>
#include <components/esm4/loadlvlc.hpp>
#include <components/esm4/loadlvln.hpp>
#include <components/esm4/loadmesg.hpp>
#include <components/esm4/loadmisc.hpp>
#include <components/esm4/loadmstt.hpp>
#include <components/esm4/loadnote.hpp>
#include <components/esm4/loadnpc.hpp>
#include <components/esm4/loadpack.hpp>
#include <components/esm4/loadperk.hpp>
#include <components/esm4/loadproj.hpp>
#include <components/esm4/loadqust.hpp>
#include <components/esm4/loadrace.hpp>
#include <components/esm4/loadrefr.hpp>
#include <components/esm4/loadregn.hpp>
#include <components/esm4/loadscol.hpp>
#include <components/esm4/loadscpt.hpp>
#include <components/esm4/loadsoun.hpp>
#include <components/esm4/loadspel.hpp>
#include <components/esm4/loadstat.hpp>
#include <components/esm4/loadtact.hpp>
#include <components/esm4/loadterm.hpp>
#include <components/esm4/loadtree.hpp>
#include <components/esm4/loadvtyp.hpp>
#include <components/esm4/loadwatr.hpp>
#include <components/esm4/loadweap.hpp>
#include <components/esm4/loadwrld.hpp>
#include <components/esm4/wornarmor.hpp>
#include <components/falloutscript/arguments.hpp>
#include <components/falloutscript/extendercommands.hpp>
#include <components/falloutscript/falldamage.hpp>
#include <components/falloutscript/fightai.hpp>
#include <components/falloutscript/hitreactions.hpp>
#include <components/falloutscript/messagetext.hpp>
#include <components/falloutscript/playercontrols.hpp>
#include <components/falloutscript/worldrules.hpp>
#include <components/misc/convert.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/misc/rng.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/misc/strings/lower.hpp>
#include <components/nif/extra.hpp>
#include <components/nif/node.hpp>
#include <components/nif/physics.hpp>
#include <components/resource/imagemanager.hpp>
#include <components/resource/niffilemanager.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/resource/scenemanager.hpp>
#include <components/sceneutil/positionattitudetransform.hpp>
#include <components/settings/values.hpp>
#include <components/vfs/manager.hpp>
#include <components/vfs/recursivedirectoryiterator.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/inputmanager.hpp"
#include "../mwbase/luamanager.hpp"
#include "../mwbase/mechanicsmanager.hpp"
#include "../mwbase/soundmanager.hpp"
#include "../mwbase/statemanager.hpp"
#include "../mwbase/windowmanager.hpp"
#include "../mwbase/world.hpp"
#include "../mwclass/esm4base.hpp"
#include "../mwclass/esm4creature.hpp"
#include "../mwclass/esm4npc.hpp"
#include "../mwclass/esm4sources.hpp"
#include "../mwinput/actions.hpp"
#include "../mwmechanics/falloutpackages.hpp"
#include "../mwphysics/collisiontype.hpp"
#include "../mwphysics/raycasting.hpp"
#include "../mwrender/animation.hpp"
#include "../mwrender/falloutactoranimation.hpp"
#include "../mwrender/falloutface.hpp"
#include "../mwsound/falloutsound.hpp"
#include "../mwworld/cellstore.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/datetimemanager.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/globals.hpp"
#include "../mwworld/manualref.hpp"
#include "../mwworld/player.hpp"
#include "../mwworld/ptr.hpp"
#include "../mwworld/scene.hpp"
#include "../mwworld/weather.hpp"
#include "../mwworld/worldmodel.hpp"

#include "falloutsavepending.hpp"

namespace OFScript
{
    namespace
    {
        /// NV 0x8D40E0 (Character vfunc 0x1A0): a child by its race, the flag 0x4 ([race+0x70], 0x8D41F0), or a body
        /// model of its sex (0x87F4C0) among the upper body and the two hands (INDX 0 to 2 after NAM1, 0x613A20) whose
        /// path has "child" in it, in any case (0x4B75A0 with 0x1086F50); a creature has no race (vfunc 0x37C)
        bool raceIsChild(const ESM4::Race& race, bool female)
        {
            if ((race.mRaceFlags & 0x4) != 0)
                return true;
            const std::vector<ESM4::Race::BodyPart>& parts = female ? race.mBodyPartsFemale : race.mBodyPartsMale;
            for (std::size_t i = 0; i < 3 && i < parts.size(); ++i)
            {
                std::string path = parts[i].mesh;
                std::transform(path.begin(), path.end(), path.begin(),
                    [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (path.find("child") != std::string::npos)
                    return true;
            }
            return false;
        }

        constexpr std::string_view newVegasMaster = "falloutnv.esm";
        constexpr std::string_view fallout3Master = "fallout3.esm";

        /// The commands the game's executable lists, and the few of a script extender that the engine knows by name
        FalloutScript::CommandTable commandsOf(FalloutScript::Game game)
        {
            FalloutScript::CommandTable table = FalloutScript::vanillaCommands(game);
            FalloutScript::addExtenderCommands(table, game);
            return table;
        }

        /// A character or creature of Fallout (their classes are not those of Morrowind's actors, so isActor does not
        /// tell them)
        bool isCharacterOrCreature(const OFWorld::Ptr& ptr)
        {
            return !ptr.isEmpty()
                && (ptr.getType() == ESM4::Npc::sRecordId || ptr.getType() == ESM4::Creature::sRecordId);
        }

        /// The id of the record as the store keys it, empty for ids that no record can have
        ESM::RefId refId(FalloutScript::FormId id)
        {
            const ESM::FormId form = ESM::FormId::fromUint32(id);
            return form.isZeroOrUnset() ? ESM::RefId() : ESM::RefId::formIdRefId(form);
        }

        /// A name of a content file as IsDLCInstalled compares it: lower case, without the spaces and the extension
        std::string pluginKey(std::string_view name)
        {
            std::string key;
            for (const char c : name)
                if (c != ' ')
                    key += Misc::StringUtils::toLower(c);
            const std::size_t dot = key.find_last_of('.');
            if (dot != std::string::npos
                && (key.compare(dot, std::string::npos, ".esm") == 0
                    || key.compare(dot, std::string::npos, ".esp") == 0))
                key.resize(dot);
            return key;
        }

        /// The number a script knows a form by. A form that has none (it is not set, it is one the world made for
        /// itself or its plugin is out of the range of the games) is 0, which names nothing, where converting it would
        /// throw and end the frame of every script after it.
        FalloutScript::FormId numberOf(const ESM::FormId& form)
        {
            if (form.isZeroOrUnset() || !form.hasContentFile() || form.mContentFile > 0xfe)
                return 0;
            return form.toUint32();
        }

        /// The value a global variable has: a short or a long is a whole number, the types are 's', 'l' and 'f'
        double fitToType(std::uint8_t type, double value)
        {
            if (std::isnan(value))
                return 0;
            if (type == 'f')
                return static_cast<float>(value);
            const double whole = std::trunc(value);
            if (type == 's')
                return static_cast<std::int16_t>(std::clamp(whole, -32768.0, 32767.0));
            return static_cast<std::int32_t>(std::clamp(whole, -2147483648.0, 2147483647.0));
        }
    }

    FalloutScript::Game chooseGame(const std::vector<std::string>& contentFiles)
    {
        bool newVegas = false;
        bool fallout3 = false;
        for (const std::string& file : contentFiles)
        {
            newVegas = newVegas || Misc::StringUtils::ciEqual(file, newVegasMaster);
            fallout3 = fallout3 || Misc::StringUtils::ciEqual(file, fallout3Master);
        }
        return fallout3 && !newVegas ? FalloutScript::Game::Fallout3 : FalloutScript::Game::NewVegas;
    }

    FalloutScript::FormId playerReferenceOf(const std::vector<std::string>& contentFiles)
    {
        const int plugin = OFMechanics::falloutFirstPlugin(contentFiles);
        return plugin >= 0 ? (static_cast<FalloutScript::FormId>(plugin) << 24) | FalloutScript::playerReference
                           : FalloutScript::playerReference;
    }

    FalloutScripts::FalloutScripts(
        const OFWorld::ESMStore& store, FalloutScript::Game game, FalloutScript::FormId player)
        : mStore(store)
        , mCommands(commandsOf(game))
        , mInterpreter(*this, mCommands)
        , mConditions(mInterpreter)
        , mQuests(mInterpreter, *this)
        , mObjects(mInterpreter, [this](FalloutScript::FormId id) { return findScript(id); })
        , mActors(*this)
        , mEquipment(*this, mActors)
        , mActorValues(this)
        , mReferenceState(*this)
        , mReputation(*this)
        , mObjectState(*this)
        , mMapMarkers(*this)
        , mFormLists(*this)
        , mPerks(*this, mProgress, mActorValues)
        , mItemUse(*this, mActors, mActorValues, mProgress)
        , mMagic(*this)
        , mChallengeRecords(store, mFormLists)
        , mChallenges(mChallengeRecords)
        , mHardcore([this](int need) { return hardcoreStages(need); }, mActorValues, mMagic)
        , mCrafting(*this, mActors, mActorValues)
        , mLimbs(*this, mActorValues)
        , mDestruction(*this, mReferenceState)
        , mChargen(game)
        , mDialogue(mInterpreter, mConditions, mQuests, *this)
        , mDialogueRandom(std::random_device()())
        , mPlayer(player)
        , mGame(game)
        , mMainThread(std::this_thread::get_id())
        , mRandom(std::random_device()())
        , mCombatRandom(std::random_device()())
        , mWeaponSoundRandom(std::random_device()())
    {
        mPendingSave = std::make_unique<PendingSave>();
        // However a character dies (a blow, KillActor, damage to its health), its fights are over at that moment; a
        // character whose health is gone and who is essential falls instead
        // What puts a reference in the changes map of a save (0x8457B0): its items (flag 0x20), its actor values, its
        // owner (0x40) and its death or revival (0x400), at the moment they change
        const auto markChanged = [this](FalloutScript::FormId reference) {
            if (reference == 0 || !OFBase::Environment::exists())
                return; // (the unit tests have no world)
            if (OFWorld::WorldModel* model = OFBase::Environment::get().getWorldModel(); model != nullptr)
                model->markChanged(worldIdOf(reference));
        };
        mActors.setChangeListener(markChanged);
        mActorValues.setChangeListener(markChanged);
        mObjectState.setChangeListener(markChanged);
        mActors.setDeathListener([this, markChanged](FalloutScript::FormId actor) {
            markChanged(actor);
            mCombat.withdraw(actor);
            noteDeathTime(actor);
            // What the player kills is judged (the murder, its karma and the flag that makes a murderer)
            if (mLaw && actor != mPlayer && mPlayer != 0 && mActors.killerOf(actor) == mPlayer)
                mLaw->killed(actor);
        });
        mActors.setReviveHandler([this, markChanged](FalloutScript::FormId actor) {
            markChanged(actor);
            mCombat.setUnconscious(actor, false);
        });
        mActors.setFallHandler([this](FalloutScript::FormId actor) { return fallsInsteadOfDying(actor); });
        mActors.setKillGuard([this](FalloutScript::FormId actor) { return guardedFromKill(actor); });
        FalloutScript::addQuestCommands(mInterpreter, mQuests);
        FalloutScript::addObjectCommands(
            mInterpreter, mObjects, *this, [this] { return std::uniform_int_distribution<int>(0, 99)(mRandom); });
        FalloutScript::addPackageCommands(mInterpreter, *this);
        FalloutScript::addPlacementCommands(mInterpreter, *this);
        FalloutScript::addQueryCommands(mInterpreter, *this);
        FalloutScript::addMessageCommands(mInterpreter, *this);
        FalloutScript::addPlayerControlCommands(mInterpreter, *this);
        FalloutScript::addActorCommands(mInterpreter, mActors, &mFormLists);
        FalloutScript::addEquipmentCommands(mInterpreter, mEquipment, &mFormLists, &mActorValues);
        mEquipment.setWearListener([this](FalloutScript::FormId holder, FalloutScript::FormId item, int before,
                                       int after) { itemWorn(holder, item, before, after); });
        mEquipment.setWearSettings([this]() -> const FalloutScript::Wear::Settings& { return wearSettings(); });
        mEquipment.setPlayer(mPlayer);
        mEquipment.setStampOwner([this](FalloutScript::FormId source) { return stampOwnerOf(source); },
            [this] {
                ESM::FormId base;
                return baseOf(mPlayer, base) ? numberOf(base) : FalloutScript::FormId(0);
            });
        mEquipment.setBaseContainer([this](FalloutScript::FormId holder) { return baseContainerItems(holder); });
        // NV 0x4CEAD7: what RemoveAllItems gives the player is told, "%i %s%s %s" or "%s %s", for the kinds the switch
        // there names (clothing, ingredients and notes have none)
        mEquipment.setItemAddedListener([this](FalloutScript::FormId item, int count) {
            const ESM::RefId id = refId(item);
            if (mStore.get<ESM4::Ingredient>().search(id) != nullptr || mStore.get<ESM4::Note>().search(id) != nullptr)
                return;
            const std::string word = gameSettingText("sAddItemtoInventory");
            const std::string name = itemName(item);
            tellPlayer(count > 1 ? std::to_string(count) + " " + name + gameSettingText("sPlural") + " " + word
                                 : name + " " + word);
        });
        mEquipment.setPowerArmorRefusedListener([this] {
            const std::string text = gameSettingText("sCantEquipPowerArmor");
            if (!text.empty())
                tellPlayer(text, 2, 2.f);
        });
        mEquipment.setLockRefusedListener([this] { tellPlayer(gameSettingText("sCantUnequipGeneric"), 0, 2.f); });
        FalloutScript::addCombatCommands(mInterpreter, mCombat, mActors, *this);
        FalloutScript::addAnimationCommands(mInterpreter, mOpenStates, *this, game);
        // The container of an item is the holder its script was last run for
        mInterpreter.setHandler("GetContainer", [this](FalloutScript::CallContext& call) {
            const auto found = mItemHolders.find(call.mReference);
            return found == mItemHolders.end() ? 0.0 : static_cast<double>(found->second);
        });
        // Whether the character moves with the stance of sneaking
        mInterpreter.setHandler("IsSneaking", [this](FalloutScript::CallContext& call) {
            // NV 0x4997B0 (FO3 0x515299): the movement word has 0x400 (sneaking) and not 0x800 (swimming)
            if (call.mReference == 0 || std::this_thread::get_id() != mMainThread)
                return 0.0;
            const OFWorld::Ptr body = call.mReference == mPlayer ? OFBase::Environment::get().getWorld()->getPlayerPtr()
                                                                 : findReference(call.mReference);
            return !body.isEmpty() && isActor(call.mReference)
                    && OFBase::Environment::get().getMechanicsManager()->isSneaking(body)
                ? 1.0
                : 0.0;
        });
        // The trigger it is called on runs its OnTriggerEnter block for the actor it names, as if that actor had walked
        // in
        mInterpreter.setHandler("EnterTrigger", [this](FalloutScript::CallContext& call) {
            const FalloutScript::FormId trigger = call.mReference;
            const FalloutScript::FormId actor = FalloutScript::formArgument(call, 0);
            if (trigger != 0 && actor != 0)
                runOnMainThread([this, trigger, actor] {
                    const FalloutScript::BlockFilter filter = [actor](const FalloutScript::Block& block) {
                        return FalloutScript::blockIsForForm(block, actor);
                    };
                    mObjects.trigger(trigger, FalloutScript::BlockType::OnTriggerEnter, actor, filter);
                });
            return 0.0;
        });
        FalloutScript::addReferenceStateCommands(mInterpreter, mReferenceState);
        setUpLocks();
        // NV 0x5A2330 (0x477BA0) and 0x5CE2F0 (0x484650): GetDestroyed reads the form flag that the record starts and
        // SetDestroyed sets or clears
        mInterpreter.setHandler("GetDestroyed", [this](FalloutScript::CallContext& call) {
            return call.mReference != 0 && destroyed(call.mReference) ? 1.0 : 0.0;
        });
        mInterpreter.setHandler(
            "SetDestroyed", [this, done = mInterpreter.handlerOf("SetDestroyed")](FalloutScript::CallContext& call) {
                const double result = done ? done(call) : 0.0;
                if (call.mReference != 0)
                {
                    const std::lock_guard lock(mDestroyedMutex);
                    if (FalloutScript::intArgument(call, 0) != 0)
                        mDestroyedCleared.erase(call.mReference);
                    else
                        mDestroyedCleared.insert(call.mReference);
                }
                return result;
            });
        FalloutScript::addReputationCommands(mInterpreter, mReputation,
            [this](const FalloutScript::Reputation::Bump& bump) { reputationChanged(bump); });
        FalloutScript::addObjectStateCommands(mInterpreter, mObjectState, *this);
        FalloutScript::addMapMarkerCommands(
            mInterpreter, mMapMarkers, [this](FalloutScript::FormId marker) { markerShown(marker); });
        FalloutScript::addPresentationCommands(mInterpreter, mPresentation, *this);
        FalloutScript::addSwitchCommands(mInterpreter, mSwitches);
        installWorldRules();
        // The crime and the standing of the game: their commands replace the stand-ins that were registered above
        mLaw = std::make_shared<LawGlue>(*this);
        mLaw->addCommands();
        // SetHardcore, IsHardcore, IsAlwaysHardcore and DisableHardcoreTracking: the mode and what a script turning it
        // off does to the needs
        FalloutScript::addHardcoreCommands(mInterpreter, mHardcoreMode, [this] { zeroNeeds(); });
        FalloutScript::addMagicCommands(mInterpreter, mMagic, *this);
        // NV 0x5C1E1B to 0x5C1EA5: a spell added to the player is told on the HUD, "<its name> <sAddItemtoSpellList>"
        // with the very happy face, 2.0 s, no sound
        mInterpreter.setHandler(
            "AddSpell", [this, done = mInterpreter.handlerOf("AddSpell")](FalloutScript::CallContext& call) {
                const double result = done ? done(call) : 0.0;
                if (result != 0.0 && call.mReference == mPlayer)
                {
                    const ESM4::Spell* spell = mStore.get<ESM4::Spell>().search(
                        ESM::FormId::fromUint32(FalloutScript::formArgument(call, 0)));
                    const std::string name = spell != nullptr ? spell->mFullName : std::string();
                    mHudMessages.push(name + " " + gameSettingText("sAddItemtoSpellList"),
                        "Interface\\Icons\\Message Icons\\glow_message_vaultboy_very_happy.dds", 2.f, 0, {});
                }
                return result;
            });
        FalloutScript::addFormListCommands(mInterpreter, mFormLists);
        setupSpawn();
        FalloutScript::addPlayerProgressCommands(mInterpreter, mProgress);
        FalloutScript::addActorStatusCommands(mInterpreter, mActorStatus, mCombat, mProgress, mActorValues, *this, game);
        // The perks that change what experience is gained apply to what scripts reward as well
        mInterpreter.setHandler("RewardXP", [this](FalloutScript::CallContext& call) {
            rewardExperience(FalloutScript::intArgument(call, 0));
            return 0.0;
        });
        // The menu of a workbench, a reloading bench or a campfire is for the player; the screen shows it
        mInterpreter.setHandler("ShowRecipeMenu", [this](FalloutScript::CallContext& call) {
            // NV 0x5DEB10: on an actor (the player too) or a talking activator that speaks for one
            if (speakingActorOf(call.mReference) == 0)
                return 0.0;
            return openRecipes(FalloutScript::formArgument(call, 0)) ? 1.0 : 0.0;
        });
        // The barter menu of a conversation: the character the script is called on trades with the player, and the
        // screen shows it. The argument is the percent the vendor gives (or asks for) on top of the prices.
        // The repair services of a conversation: the character the script is called on repairs for the player, and the
        // screen shows what it asks (FalloutNV.exe 0x5D5200). The command takes no argument and returns nothing.
        mInterpreter.setHandler("ShowRepairMenu", [this](FalloutScript::CallContext& call) {
            return openRepairServices(call.mReference) ? 1.0 : 0.0;
        });
        mInterpreter.setHandler("ShowBarterMenu", [this](FalloutScript::CallContext& call) {
            // NV 0x5CEEB0, FO3 0x52A230: not on the player; a talking activator stands for the actor it speaks for
            const FalloutScript::FormId vendor = call.mReference == mPlayer ? 0 : speakingActorOf(call.mReference);
            return openBarter(vendor, FalloutScript::intArgument(call, 0)) ? 1.0 : 0.0;
        });
        // The things a companion carries: the result of the wheel's trade topic calls this on the companion, and the
        // screen of the containers shows them (what the player puts into the pack of a companion is not made yet)
        // NV 0x5D9430: an actor, and only a teammate (+0x18D) unless the argument is not 0 (0x5D948B to 0x5D949B)
        mInterpreter.setHandler("OpenTeammateContainer", [this](FalloutScript::CallContext& call) {
            const FalloutScript::FormId teammate = call.mReference;
            if (teammate == 0 || !isActor(teammate)
                || (!isTeammate(teammate) && FalloutScript::intArgument(call, 0) == 0))
                return 0.0;
            runOnMainThread([this, teammate] { openTeammateContainer(teammate); });
            return 0.0;
        });
        // The casino games (FalloutNV.exe 0x5CF1A0): the casino, the least bet, the most and the winnings that the
        // player needs there (0 for none). The command says 1 whether the table opens or the player is told it cannot
        // play.
        mInterpreter.setHandler("ShowRouletteMenuParams", [this](FalloutScript::CallContext& call) {
            openCasino(CasinoGame::Roulette, FalloutScript::formArgument(call, 0), FalloutScript::intArgument(call, 1),
                FalloutScript::intArgument(call, 2), FalloutScript::intArgument(call, 3));
            return 1.0;
        });
        // The slot machine takes the same four arguments (FalloutNV.exe 0x5CF040)
        mInterpreter.setHandler("ShowSlotMachineMenuParams", [this](FalloutScript::CallContext& call) {
            openCasino(CasinoGame::Slots, FalloutScript::formArgument(call, 0), FalloutScript::intArgument(call, 1),
                FalloutScript::intArgument(call, 2), FalloutScript::intArgument(call, 3));
            return 1.0;
        });
        // Blackjack reads the winnings of the fourth argument and does not use them (FalloutNV.exe 0x5CF0F0)
        mInterpreter.setHandler("ShowBlackJackMenuParams", [this](FalloutScript::CallContext& call) {
            openCasino(CasinoGame::Blackjack, FalloutScript::formArgument(call, 0), FalloutScript::intArgument(call, 1),
                FalloutScript::intArgument(call, 2), 0);
            return 1.0;
        });
        // The card game Caravan (FalloutNV.exe 0x741060): the character the script is called on plays the player with
        // the cards of the deck record, as the kind of opponent that the integer says (0, or 1 for the four of the
        // tournament), and asks for the share of its money that the float is
        mInterpreter.setHandler("ShowCaravanMenu", [this](FalloutScript::CallContext& call) {
            if (call.mReference == 0 || call.mReference == mPlayer)
                return 0.0;
            return openCaravan(speakingActorOf(call.mReference), FalloutScript::formArgument(call, 0),
                       FalloutScript::intArgument(call, 1), static_cast<float>(FalloutScript::argument(call, 2)))
                ? 1.0
                : 0.0;
        });
        // The container a vendor sells from (FalloutNV.exe 0x56a9b0): given, or taken away
        mInterpreter.setHandler("SetMerchantContainer", [this](FalloutScript::CallContext& call) {
            setMerchantContainer(call.mReference, FalloutScript::formArgument(call, 0));
            return 0.0;
        });
        mInterpreter.setHandler("RemoveMerchantContainer", [this](FalloutScript::CallContext& call) {
            setMerchantContainer(call.mReference, 0);
            return 0.0;
        });
        // V.A.T.S. is open while the screen of Lua says so
        // 0x5A2590: the mode of V.A.T.S. (0x9C6C30): 1 while the player chooses, 4 while the attacks play. Its modes 2
        // and 3 (a target, a part of it seen near) are one with 1 in the screen here.
        mInterpreter.setHandler("GetVATSMode", [this](FalloutScript::CallContext&) {
            if (!mVatsOpen)
                return 0.0;
            const std::lock_guard lock(mVatsValueMutex);
            return mVatsValueMode == FalloutScript::VatsValue::Playback ? 4.0 : 1.0;
        });
        FalloutScript::addActorValueCommands(mInterpreter, mActorValues, mActors, mProgress);
        FalloutScript::addActorTraitCommands(mInterpreter, *this);
        FalloutScript::addDialogueCommands(mInterpreter, mDialogue);
        // NV 0x5A1150 (FO3 0x511490): an actor is in the player's conversation (+0x7D) or says a line (0x8F6FC0); of
        // anything else the actor that speaks through it is asked
        mInterpreter.setHandler(
            "IsTalking", [this](FalloutScript::CallContext& call) { return isTalking(call.mReference) ? 1.0 : 0.0; });
        // NV 0x5A4480 and 0x5A4540 (FO3 0x513310, 0x513390): the emotion of the line the character said last, -1 when
        // the response does not ask for the animation of it
        mInterpreter.setHandler("GetDialogueEmotion", [this](FalloutScript::CallContext& call) {
            const FalloutScript::LineEmotion emotion = emotionOf(call.mReference);
            return !isActor(call.mReference) ? 0.0 : emotion.mAnimation ? static_cast<double>(emotion.mType) : -1.0;
        });
        mInterpreter.setHandler("GetDialogueEmotionValue", [this](FalloutScript::CallContext& call) {
            return isActor(call.mReference) ? static_cast<double>(emotionOf(call.mReference).mValue) : 0.0;
        });
        FalloutScript::addChargenCommands(
            mInterpreter, mChargen, [this] { beginChargenPage(); },
            [this](FalloutScript::FormId reference) -> std::optional<FalloutScript::CharacterBase> {
                // NV vfunc 0x218: true for a Character and the player (0x8D0360), false for a creature and any other
                // object (0x47C850)
                ESM::FormId base;
                const ESM4::Npc* npc = baseOf(reference, base) ? mStore.get<ESM4::Npc>().search(base) : nullptr;
                if (npc == nullptr)
                    return std::nullopt;
                // 0x5F0CC0: the flag 1 of the base's own ACBS
                return FalloutScript::CharacterBase{ numberOf(base),
                    (npc->mBaseConfig.fo3.flags & ESM4::Npc::FO3_Female) != 0 };
            },
            [this](FalloutScript::FormId reference, bool newFace) {
                // (the player's body follows the revision of the making of the character): the face of the first
                // preset of its race and new sex (0x603280, 0x603790), which is the first one the face screen offers
                if (reference == mPlayer)
                {
                    if (newFace)
                        runOnMainThread([this] { lookSetPreset(1); });
                    return;
                }
                // 0x5C674C: the 3D of the character is made again (0x8D3FA0)
                runOnMainThread([this, reference] {
                    const OFWorld::Ptr ptr = findReference(reference);
                    if (!ptr.isEmpty())
                        OFBase::Environment::get().getWorld()->rebuildObject(ptr);
                });
            });
        mDialogue.setGameHours([this] { return std::floor(gameDaysPassed()) * 24.0 + gameHour(); });
        mDialogue.setRandom([this](std::size_t count) {
            return std::uniform_int_distribution<std::size_t>(0, count - 1)(mDialogueRandom);
        });
        // The speaker is the object the command is called on. It is given the conversation package (NV 0x5C8740 ->
        // actor vfunc 0x280 = 0x8B2170), walks up to the target and talks there (FalloutActors::startConversation).
        mInterpreter.setHandler("StartConversation", [this](FalloutScript::CallContext& call) {
            const FalloutScript::FormId speaker = call.mReference;
            const FalloutScript::FormId target = FalloutScript::formArgument(call, 0);
            const FalloutScript::FormId topic = FalloutScript::formArgument(call, 1);
            // the 5th argument, head tracking, is 1 when left out (0x5C8781)
            const bool headTrack = call.mArguments.size() <= 4 || FalloutScript::intArgument(call, 4) == 1;
            // NV 0x5C8740: neither may be disabled. When the player is the one to speak, or one of the two is no
            // character (a talking activator stands for the one it speaks for), the target activates the speaker.
            if (speaker == 0 || target == 0 || isDisabled(speaker) || isDisabled(target))
                return 0.0;
            const auto talks = [this](FalloutScript::FormId id) { return isActor(id); };
            const FalloutScript::FormId heard = talks(target) ? target : talkingActorOf(target);
            if (speaker == mPlayer)
            {
                activate(target, mPlayer, true); // 0x5C895C
                return 0.0;
            }
            if (!talks(speaker) || heard == 0 || isDisabled(heard))
            {
                activate(speaker, target, true); // 0x5C89FC
                return 0.0;
            }
            runOnMainThread([this, speaker, target = heard, topic, headTrack] {
                const OFWorld::Ptr ptr = findReference(speaker);
                if (ptr.isEmpty())
                    return;
                OFWorld::Ptr listener;
                if (target != mPlayer)
                {
                    listener = findReference(target);
                    if (listener.isEmpty())
                        return;
                }
                if (OFBase::MechanicsManager* mechanics = OFBase::Environment::get().getMechanicsManager())
                    mechanics->startFalloutConversation(ptr, listener, topic, headTrack);
            });
            return 0.0;
        });
        mInterpreter.setHandler("Autosave", [this](FalloutScript::CallContext&) {
            requestSave(SaveRequest::Autosave);
            return 1.0;
        });
        mInterpreter.setHandler("ForceSave", [this](FalloutScript::CallContext&) {
            requestSave(SaveRequest::ForceSave);
            return 1.0;
        });
        mInterpreter.setHandler("SystemSave", [this](FalloutScript::CallContext&) {
            requestSave(SaveRequest::SystemSave);
            return 1.0;
        });
        mInterpreter.setHandler("Say", [this](FalloutScript::CallContext& call) {
            // NV 0x5C8A50 (FO3 the same): a character that is dead or knocked out says nothing, and its SayToDone block
            // is told so (0x5AC750 with 0x40000); a thing speaks with the voice of the character the third argument
            // names (a reference made of it, 0x564480)
            const FalloutScript::FormId topic = FalloutScript::formArgument(call, 0);
            const bool actor = isActor(call.mReference);
            if (actor && topic != 0 && (mActors.isDead(call.mReference) || mCombat.unconscious(call.mReference)))
            {
                const std::lock_guard lock(mDialogueMutex);
                mNothingSaid.emplace_back(call.mReference, topic);
                return 0.0;
            }
            sayTopic(call.mReference, topic, 0, FalloutScript::intArgument(call, 1) > 0, false,
                actor ? 0 : FalloutScript::formArgument(call, 2));
            return 0.0;
        });
        // The radio: a station is on the air from the start when its record says it broadcasts all the time, and otherwise
        // when a script puts it there
        mInterpreter.setHandler("SetBroadcastState", [this](FalloutScript::CallContext& call) {
            setRadioBroadcast(call.mReference, FalloutScript::intArgument(call, 0) > 0); // 0x5D826A
            return 0.0;
        });
        mInterpreter.setHandler("GetBroadcastState",
            [this](FalloutScript::CallContext& call) { return radioBroadcast(call.mReference) ? 1.0 : 0.0; });
        mInterpreter.setHandler("PipBoyRadioOff", [this](FalloutScript::CallContext&) {
            runOnMainThread([this] { tuneRadio(0); });
            return 0.0;
        });
        // StreamMusic reads its argument and does nothing (FalloutNV.exe 0x5C2460: the handler parses the string into a
        // buffer and returns): a script that calls it plays no music
        mInterpreter.setHandler("StreamMusic", [](FalloutScript::CallContext&) { return 0.0; });
        // PipboyRadio turns the radio on or off, or tunes it, by the word of its first argument (FalloutNV.exe 0x5D7FB0)
        mInterpreter.setHandler("PipboyRadio", [this](FalloutScript::CallContext& call) {
            std::string word;
            if (!call.mArguments.empty())
                word = call.mArguments[0].mIsText ? call.mArguments[0].mText
                                                  : std::to_string(FalloutScript::intArgument(call, 0));
            const FalloutScript::Radio::PipboyAction action = FalloutScript::Radio::pipboyActionOf(word);
            const FalloutScript::FormId station = FalloutScript::formArgument(call, 1);
            runOnMainThread([this, action, station] { pipboyRadioNow(action, station); });
            return 0.0;
        });
        // SetRadioToDialogueOnlyMode: the radio says what is said and plays no songs (0x5E0020)
        mInterpreter.setHandler("SetRadioToDialogueOnlyMode", [this](FalloutScript::CallContext& call) {
            // Only 1 turns it on; any other number off (0x5E0020)
            const bool on = FalloutScript::intArgument(call, 0) == 1;
            runOnMainThread([this, on] {
                mRadioPlayback.mDialogueOnly = on;
                if (on)
                    dropWorldRadioSongs();
            });
            return 0.0;
        });
        // The station that the command is called on says the topic next (0x5D82A0 calls 0x835BE0: the topic is given, or
        // the first of the station)
        mInterpreter.setHandler("StartRadioConversation", [this](FalloutScript::CallContext& call) {
            const FalloutScript::FormId station = call.mReference;
            const FalloutScript::FormId topic = FalloutScript::formArgument(call, 0);
            runOnMainThread([this, station, topic] { startRadioConversationNow(station, topic); });
            return 0.0;
        });
        // A character has a station on, or turns it off (0x5D8100: the first argument is on or off, the second the
        // station) A reference that is no actor, or no station, does nothing (0x5D8175 returns false: the stop of the
        // script is #295's CallContext::mFailed); 1 is on, 0 off, any other number nothing
        mInterpreter.setHandler("SetNPCRadio", [this](FalloutScript::CallContext& call) {
            const FalloutScript::FormId actor = call.mReference;
            const int value = FalloutScript::intArgument(call, 0);
            const FalloutScript::FormId station = FalloutScript::formArgument(call, 1);
            if (actor == 0 || !isActor(actor) || station == 0)
                return 0.0;
            if (value == 0 || value == 1)
                runOnMainThread([this, actor, station, on = value == 1] { setNpcRadioNow(actor, station, on); });
            return 0.0;
        });
        mInterpreter.setHandler("ForceRadioStationUpdate", [this](FalloutScript::CallContext&) {
            runOnMainThread([this] { mRadioPlayback.mLookNow = true; });
            return 0.0;
        });
        mInterpreter.setHandler("SayTo", [this](FalloutScript::CallContext& call) {
            // 0x5C9100: not a character that is dead or knocked out (0x22C)
            if (isActor(call.mReference) && (mActors.isDead(call.mReference) || mCombat.unconscious(call.mReference)))
                return 0.0;
            sayTopic(call.mReference, FalloutScript::formArgument(call, 1), FalloutScript::formArgument(call, 0),
                FalloutScript::intArgument(call, 2) > 0);
            return 0.0;
        });
        // A talking activator (an intercom) speaks for the character it is set to, which is who conditions about it are
        // about: the lines of the intercom are those of that character, and the one that talks to it is talking to that
        // character. Without an argument the activator speaks for nobody.
        // NV 0x5D4CC0: the speaker is kept on the BASE form (+0x90, 0x4FF0E0), only of a talking activator (type 0x16,
        // 0x5D4D0A), and only an actor or none is kept: every reference of that base speaks for it
        mInterpreter.setHandler("SetTalkingActivatorActor", [this](FalloutScript::CallContext& call) {
            const FalloutScript::FormId activator = talkingActivatorBaseOf(call.mReference);
            const FalloutScript::FormId actor = FalloutScript::formArgument(call, 0);
            if (activator == 0 || (actor != 0 && !isActor(actor)))
                return 0.0;
            {
                const std::lock_guard lock(mTalkingActorMutex);
                if (actor == 0)
                    mTalkingActors.erase(activator);
                else
                    mTalkingActors[activator] = actor;
            }
            Log(Debug::Info) << "Talking activator " << std::hex << activator << " speaks for " << actor << std::dec;
            return 0.0;
        });
        // NV 0x5A3B90: the base's speaker is the argument (0x5A3BD0)
        mInterpreter.setHandler("IsTalkingActivatorActor", [this](FalloutScript::CallContext& call) {
            const FalloutScript::FormId actor = FalloutScript::formArgument(call, 0);
            return actor != 0 && talkingActorOf(call.mReference) == actor ? 1.0 : 0.0;
        });
        // IsDLCInstalled names a plugin ("Caravan Pack"), which is installed when the game loads it
        mInterpreter.setHandler("IsDLCInstalled", [this](FalloutScript::CallContext& call) {
            if (call.mArguments.empty() || !call.mArguments[0].mIsText)
                return 0.0;
            const std::string wanted = pluginKey(call.mArguments[0].mText);
            return !wanted.empty()
                    && std::any_of(mContentFiles.begin(), mContentFiles.end(),
                        [&wanted](const std::string& file) { return pluginKey(file) == wanted; })
                ? 1.0
                : 0.0;
        });
        FalloutScript::addConditionFunctions(mConditions);
        // NV 0x59E0F0: of a condition the subject is asked, when it has one, and only a character has talked; a script
        // gives the parameter alone (0x5C6F50)
        mConditions.setFunction(0xAC, [this](FalloutScript::ConditionCall& call) {
            const FalloutScript::FormId asked = call.mReference != 0 ? call.mReference : call.mFirst;
            return isActor(asked) && mDialogue.talkedToPlayer(asked) ? 1.0 : 0.0;
        });
        // PlayerInRegion is the condition 0x264 and IsPlayerInRegion the command 0x1260 of the games, which both ask
        // the list of regions of the player (the object it is run on is not looked at)
        mConditions.setFunction(
            0x264, [this](FalloutScript::ConditionCall& call) { return playerInRegion(call.mFirst) ? 1.0 : 0.0; });
        mInterpreter.setHandler("IsPlayerInRegion", [this](FalloutScript::CallContext& call) {
            return playerInRegion(FalloutScript::formArgument(call, 0)) ? 1.0 : 0.0;
        });
        // The games keep a record of the winnings of the player in a casino, which the menus of the slot machines,
        // blackjack and roulette make the first time they are opened. GetCasinoWinningStage (the condition 0x262) and
        // GetCasinoWinningsLevel (the command 0x125C) tell where the winnings are among the four quarters of the most
        // the casino lets the player win, 0 for a casino with no record; SetCasinoWinningsLevel (0x125D) sets the level
        // and the winnings that make it, for 0 to 4 and a casino with a record, and starts nothing (Mac round 12AQ B9).
        mConditions.setFunction(
            0x262, [this](FalloutScript::ConditionCall& call) { return casinoWinningsLevel(call.mFirst); });
        mInterpreter.setHandler("GetCasinoWinningsLevel", [this](FalloutScript::CallContext& call) {
            return casinoWinningsLevel(FalloutScript::formArgument(call, 0));
        });
        mInterpreter.setHandler("SetCasinoWinningsLevel", [this](FalloutScript::CallContext& call) {
            setCasinoWinningsLevel(FalloutScript::formArgument(call, 0), FalloutScript::intArgument(call, 1));
            return 1.0;
        });
        // Perks and the effects of items look at the conditions of their records, about the character who has them
        const auto conditionsHold
            = [this](const std::vector<ESM4::TargetCondition>& conditions,
                  const FalloutScript::ConditionContext& context) { return mConditions.holds(conditions, context); };
        mPerks.setConditions(conditionsHold);
        mPerks.setTeamAbility([this](FalloutScript::FormId teammate, FalloutScript::FormId spell, bool add) {
            if (add)
                mMagic.addSpell(teammate, spell);
            else
                mMagic.removeSpell(teammate, spell);
        });
        mProgress.setTeammates([this] { return mObjectState.teammates(); });
        mPerks.setQuestSetter([this](FalloutScript::FormId quest, int stage) { mQuests.setStage(quest, stage); });
        // A character that lived on the health of a perk that is gone is dead (or has fallen) once it is gone
        mPerks.setHealthLowered([this](FalloutScript::FormId owner) { mItemUse.checkHealth(owner); });
        mItemUse.setConditions(conditionsHold);
        mMagic.setConditions(conditionsHold);
        // The challenges of New Vegas, and the commands and the conditions that ask about them
        setUpChallenges();
        FalloutScript::addChallengeCommands(mInterpreter, mChallenges);
        FalloutScript::addChallengeConditionFunctions(mConditions, mChallenges);
        mProgress.setNoteNotice([this](FalloutScript::FormId note) { noteAdded(note); });
        // A change of karma is told in the message area, with a picture for the kind of change
        mProgress.setKarmaNotice([this](int amount) {
            const bool major = std::abs(amount) >= gameSettingValue("iKarmaChangeThreshold");
            const std::string kind = std::string(major ? "Major" : "Minor") + (amount < 0 ? "Lost" : "Gained");
            // The sound is UIKarmaUp or UIKarmaDown (FalloutNV.exe 0x94FD30)
            mHudMessages.push(gameSettingText("sKarma" + kind), gameSettingText("sKarma" + kind + "Image"),
                FalloutScript::Hud::messageSeconds, 0, amount < 0 ? "UIKarmaDown" : "UIKarmaUp");
        });
        mItemUse.setPerks(&mPerks);
        mItemUse.setPlayer(player);
        mItemUse.setFighting([this](FalloutScript::FormId actor) { return mCombat.inCombat(actor); });
        // What an item starts on a character, HasMagicEffect finds; what a spell cast on oneself does is done as an
        // item does it, and what an ability or a disease changes stays until it is taken away
        mItemUse.setEffectListener([this](FalloutScript::FormId actor, FalloutScript::FormId effect,
                                       FalloutScript::FormId source, double seconds, double magnitude) {
            mMagic.noteEffect(actor, effect, source, seconds, magnitude);
        });
        // An effect that is dispelled ends what the item or spell that started it did to the character
        mMagic.setEnder([this](FalloutScript::FormId actor, FalloutScript::FormId source,
                            FalloutScript::FormId effect) { mItemUse.end(actor, source, effect); });
        mMagic.setModifier([this](FalloutScript::FormId actor, int actorValue, double amount) {
            mActorValues.modify(actor, actorValue, amount);
        });
        mMagic.setCaster([this](FalloutScript::FormId actor, FalloutScript::FormId spell,
                             const std::vector<FalloutScript::SpellEffect>& kept) { castSpell(actor, spell, kept); });
        // A stage of a need of the hardcore mode that took all the health (the last one) kills the player
        mHardcore.setStageListener([this](FalloutScript::FormId actor) { mItemUse.checkHealth(actor); });
        // A need that changes its stage tells the player (the sentences of the executable's settings)
        mHardcore.setNoticeListener(
            [this](const FalloutScript::HardcoreNeeds::Notice& notice) { needNotice(notice); });
        // An effect that runs a script (the well rested bonus of a bed) has its blocks run for the character
        mMagic.setScriptRunner([this](FalloutScript::FormId actor, FalloutScript::FormId script,
                                   FalloutScript::Magic::ScriptStage stage, FalloutScript::Magic::EffectId effect,
                                   double seconds) {
            using Stage = FalloutScript::Magic::ScriptStage;
            // An update runs for the seconds it covers (a frame, an hour of rest, or what was left of the effect),
            // which GetSecondsPassed tells the script; the value of the frame comes back after
            const float frameSeconds = mObjects.secondsPassed();
            if (stage == Stage::Update && seconds > 0)
                mObjects.setSecondsPassed(static_cast<float>(seconds));
            // ScriptEffectElapsedSeconds tells the same seconds in an update and 0 in the start and the end. A script of an
            // update can end or start another effect, whose blocks run inside this one: the seconds of this update are
            // put back after them.
            const double effectSeconds = mObjects.effectSeconds();
            mObjects.setEffectSeconds(stage == Stage::Update ? seconds : 0.0);
            mObjects.runEffect(actor, script,
                stage == Stage::Start        ? FalloutScript::BlockType::ScriptEffectStart
                    : stage == Stage::Update ? FalloutScript::BlockType::ScriptEffectUpdate
                                             : FalloutScript::BlockType::ScriptEffectFinish,
                effect);
            mObjects.setSecondsPassed(frameSeconds);
            mObjects.setEffectSeconds(effectSeconds);
        });
        // The conditions of a log entry of a stage are about the player, who nobody else is in the way of
        mQuests.setConditionCheck([this](const std::vector<ESM4::TargetCondition>& conditions) {
            return mConditions.holds(conditions, FalloutScript::ConditionContext());
        });
        // What the player reads of a quest: the text of the log entry of each stage that is reached
        // (the display does not print it: the Pip-Boy has it; the display shows the objectives and the quests that are
        // added, completed or failed, below)
        mQuests.setJournalListener([this](FalloutScript::FormId quest, const FalloutScript::JournalEntry& entry) {
            Log(Debug::Info) << "Journal: " << editorId(quest) << " stage " << entry.mStage << ": " << entry.mText;
        });
        mQuests.setEventListener([this](const FalloutScript::QuestEvent& event) {
            using Kind = FalloutScript::QuestEvent::Kind;
            switch (event.mKind)
            {
                case Kind::ObjectiveShown:
                    mHudQuestText.push(FalloutScript::Hud::ObjectiveLine{ event.mText, false, false });
                    return;
                case Kind::ObjectiveDone:
                    // The word of the games' settings comes in front of the text, joined as the executable does
                    mHudQuestText.push(FalloutScript::Hud::ObjectiveLine{
                        gameSettingText("sHUDQuestCompleted") + event.mText, true, false });
                    return;
                default:
                    break;
            }
            const FalloutScript::QuestState* state = mQuests.state(event.mQuest);
            if (state == nullptr || state->mRecord == nullptr)
                return;
            FalloutScript::Hud::QuestText text;
            text.mName = state->mRecord->mQuestName;
            switch (event.mKind)
            {
                case Kind::Added:
                    text.mHeading = gameSettingText("sQuestAddedText");
                    text.mSound = "UIPopUpQuestNew";
                    break;
                case Kind::Completed:
                    text.mHeading = gameSettingText("sQuestCompletedText");
                    text.mSound = "UIPopUpQuestComplete";
                    text.mKind = 1;
                    playStinger(Stinger::Success);
                    break;
                default:
                    text.mHeading = gameSettingText("sQuestFailed");
                    text.mSound = "UIPopUpQuestComplete";
                    text.mKind = 2;
                    break;
            }
            mHudQuestText.push(std::move(text));
        });
        // KillQuestUpdates: what the display holds of quest updates is thrown away (0x77F500 and 0x77F5E0 empty its two
        // queues at the next frame)
        mQuests.setUpdatesKiller([this] {
            mHudQuestText.takeTexts();
            mHudQuestText.takeObjectives();
        });
        // The rules of damage and destruction register last, so that their commands are the ones that answer
        setUpDamage();
        setUpVatsCommands();
        setUpExplosives();
    }

    FalloutScripts::~FalloutScripts()
    {
        // The two hooks of the levelled lists capture this object and are process wide, so they go with it
        ESM4::setLevelledAdditions({});
        ESM4::setSpawnRollProvider({});
        reportMissingCommands();
    }

    void FalloutScripts::reportMissingCommands()
    {
        mMissingTimer = 0;
        const std::string summary = mInterpreter.takeMissingSummary();
        if (!summary.empty())
            log("Commands that scripts reached and that are not implemented, with how often: " + summary);
    }

    void FalloutScripts::setContentFiles(std::vector<std::string> files)
    {
        mContentFiles = std::move(files);
    }

    void FalloutScripts::setGameIni(Files::GameIni ini)
    {
        mGameIni = std::move(ini);
    }

    std::optional<int> FalloutScripts::gameIniInteger(std::string_view section, std::string_view key) const
    {
        const std::optional<std::string> text = mGameIni.get(section, key);
        return text ? FalloutScript::World::iniInteger(*text) : std::nullopt;
    }

    FalloutScript::FormId FalloutScripts::newGameQuest() const
    {
        // A list with the master of Fallout 3 starts in Vault 101 as Fallout 3 does (Tale of Two Wastelands has both
        // masters); New Vegas has the quest of its own, and still holds the CG00 of Fallout 3 in its records
        const bool fallout3 = std::any_of(mContentFiles.begin(), mContentFiles.end(),
            [](const std::string& file) { return Misc::StringUtils::ciEqual(file, fallout3Master); });
        if (!fallout3)
            if (const FalloutScript::FormId quest = mQuests.findByEditorId("VCG00"))
                return quest;
        return mQuests.findByEditorId("CG00");
    }

    void FalloutScripts::startNewGame()
    {
        const FalloutScript::FormId quest = newGameQuest();
        if (quest == 0)
            return;
        log("New game: the quest of character creation is " + editorId(quest));
        mQuests.start(quest);
        // The main menu is a menu, so the menu mode block of the script of the quest runs and sets its first stage
        const FalloutScript::BlockFilter filter
            = [this](const FalloutScript::Block& block) { return menuBlockRuns(block); };
        mQuests.runBlock(quest, FalloutScript::BlockType::MenuMode, filter);
    }

    void FalloutScripts::reset()
    {
        reportMissingCommands();
        mConvertOldSkills = false;
        mGlobals.clear();
        mDisabled.clear();
        mGrabbedRef = 0;
        mGrabDistance = 0.f;
        mGrabLoaded = false;
        // A quick save that a script asked for in the game that ends is not made in the next one
        mQuickSaveRequested = false;
        {
            const std::lock_guard lock(mTalkingActorMutex);
            mTalkingActors.clear();
        }
        mPendingToggle.clear();
        mPendingLoad.clear();
        mPendingDropped.clear();
        mLoadWhenEnabled.clear();
        mPendingEnabledLoad.clear();
        mPendingMoves.clear();
        mRelocations.clear();
        {
            const std::lock_guard lock(mInCellMutex);
            mInCellAsked = {};
            mInCellAnswer = false;
        }
        {
            const std::lock_guard lock(mOpenedByOwnerMutex);
            mOpenedByOwner.clear();
        }
        mSneakingLogged = false;
        {
            const std::lock_guard lock(mScalesMutex);
            mScales.clear();
        }
        mMade.clear();
        mMadeIds.clear();
        {
            const std::lock_guard lock(mMadeMutex);
            mPendingMade.clear();
            mMadeBases.clear();
            mMadeCount = 0;
        }
        {
            // What scripts gave a vendor to sell from, and the menu that was open, are not for the next game
            const std::lock_guard merchants(mBarterMutex);
            mMerchantContainers.clear();
            mBarter.reset();
        }
        {
            const std::lock_guard repair(mRepairMutex);
            mRepairServices.reset();
        }
        // Made characters get the same numbers again in the next game: what was kept for a number is not theirs
        mFightTraits.clear();
        {
            const std::lock_guard lock(mFireMutex);
            mFireCooldowns.clear();
        }
        mWeaponLoops.clear();
        mWeaponIdles.clear();
        mHudMessages.clear();
        mHudSubtitles.clear();
        mHudQuestText.clear();
        {
            // The first look at the regions in the next game announces the one the player is in
            const std::lock_guard lock(mRegionMutex);
            mRegionLine.reset();
            mRegionCellKnown = false;
        }
        mWatchers.clear();
        mReferences.clear();
        mTriggerShapes.clear();
        mTriggers.clear();
        mTriggerActors.clear();
        mScriptPackages.clear();
        {
            const std::lock_guard lock(mLineEmotionMutex);
            mLineEmotions.clear();
        }
        {
            // a load or a new game makes new processes (0x8D7510 zeroes the height)
            const std::lock_guard lock(mHeightCacheMutex);
            mHeightCache.clear();
        }
        mScriptedAttacks.clear();
        mAi.clear();
        mActorStatus.clear();
        mPlayerForcesSneak = false;
        mPlayerForcesRun = false;
        // A save asked for by the game that is left must not be made in the one that is loaded or started
        mSaveRequests.store(0);
        *mPendingSave = PendingSave();
        {
            const std::lock_guard lock(mFurnitureMutex);
            mFurniture.clear();
        }
        {
            const std::lock_guard lock(mCalendarMutex);
            mCalendarShift = 0;
        }
        mActors.clear();
        mEquipment.clear();
        mCombat.clear();
        {
            const std::lock_guard lock(mExplosivesMutex);
            mLaid.clear();
        }
        {
            const std::lock_guard lock(mVatsValueMutex);
            mVatsMarks.clear();
            mVatsValueMode = 0;
            mVatsValueAction = FalloutScript::VatsValue::Action();
        }
        resetMusic();
        resetAmbient();
        resetRadio();
        {
            const std::lock_guard lock(mRadioMutex);
            mRadioBroadcast.clear();
        }
        mOpenStates.clear();
        mDoorsWithoutCollision.clear();
        mItemHolders.clear();
        mAttachedCells.clear();
        mActorValues.clear();
        mLimbs.clear();
        resetDamage();
        mVatsOpen = false;
        mBreathLeft = -1.0;
        mHeadUnder = false;
        mReferenceState.clear();
        mReputation.clear();
        mObjectState.clear();
        if (mLaw)
        {
            mLaw->clear();
            mLaw->frameEnded();
        }
        mMapMarkers.clear();
        mHotKeys.reset();
        mPresentation.clear();
        mSwitches.clear();
        mWorldState.clear();
        mStartsToTake.clear();
        mStartTaken.clear();
        {
            const std::lock_guard lock(mAshPileMutex);
            mAshPiles.clear();
        }
        {
            const std::lock_guard lock(mDestroyedMutex);
            mDestroyedCleared.clear();
        }
        {
            const std::lock_guard lock(mPlaceMarkMutex);
            mPlaceMarks.clear();
        }
        {
            const std::lock_guard lock(mActivationChildrenMutex);
            mActivationChildren.clear();
        }
        {
            const std::lock_guard lock(mFatigueLossMutex);
            mFatigueLoss.clear();
        }
        mMagic.clear();
        mMagicOn.clear();
        mMagicWanted.clear();
        // The needs of the hardcore mode count from the game that is loaded or started, not from the one that is left:
        // the days between two saves are not time the player lived through
        mHardcore.clear();
        mHardcoreOn.store(false);
        // A game that begins is not hardcore, and nothing has turned the mode off yet; a game that is loaded gets its
        // own state from its save
        mHardcoreMode.reset();
        {
            // A new game and a loaded game are both told to the scripts once; the program was started only once
            const std::lock_guard lock(mSessionMutex);
            mLoadAsked.clear();
        }
        mFormLists.clear();
        clearSpawn();
        mProgress.clear();
        mChallenges.reset();
        {
            const std::lock_guard lock(mLootMutex);
            mLoot.reset();
        }
        {
            const std::lock_guard lock(mRecipeMutex);
            mRecipeMenu.reset();
        }
        {
            // The screens of a lock and a terminal, a rest that runs and the door that waits to be activated belong to
            // the game that is gone. The numbers go on, so that a screen of that game is not taken for one of the next.
            const std::lock_guard lock(mInteractionMutex);
            mLockScreen.reset();
            mLockExperienceGiven.clear();
            mLockBreaks.clear();
            mTerminal.reset();
            mTerminalStates.clear();
            mBodyPoses.clear();
            mHackGate = 0;
            mReactivate.reset();
            mDiscoveryTimer = 0;
            mPlayerSleeping = false;
            mPlayerMoving = false;
            mPlayerMoveDone = false;
            RestState rest;
            rest.mSerial = mRest.mSerial;
            rest.mEnded = mRest.mEnded;
            mRest = rest;
        }
        {
            // The wheel of a companion of the game that is gone must not open in the next one (the numbers go on)
            const std::lock_guard lock(mCompanionMutex);
            mCompanion.reset();
        }
        {
            // A table of a casino does not go on in the next game; what was won in the casinos is not kept either
            const std::lock_guard lock(mCasinoMutex);
            mCasino.reset();
        }
        {
            // A match of Caravan is not taken into the next game either, and is not settled: nothing was staked yet
            const std::lock_guard lock(mCaravanMutex);
            mCaravan.reset();
        }
        mCasinoLedger.reset();
        mCaravanRecord.reset();
        mPerks.clear();
        mItemUse.clear();
        mPerkOwners.clear();
        {
            const std::lock_guard lock(mLevelUpMutex);
            mLevelUps.clear();
            mLevelUpOpen = false;
        }
        {
            const std::lock_guard lock(mPlayerDamageMutex);
            mPlayerDamage.clear();
        }
        mChargen.clear();
        mChargenSeeded = 0;
        // The four tag places start as the player's class has them (its CLAS DATA; the class is [base+0x130] of the
        // player's record, 0x7); a loaded game's own tags come over them
        if (const ESM4::Npc* player = mStore.get<ESM4::Npc>().search(ESM::FormId::fromUint32(masterForm(0x7))))
            if (const ESM4::Class* playerClass = mStore.get<ESM4::Class>().search(player->mClass))
                mChargen.setClassTags(playerClass->mTagSkills);
        mObjects.clear();
        mScriptPlaces.clear();
        mScriptFront = 0;
        mScriptBack = 0;
        {
            const std::lock_guard lock(mDeferredMutex);
            mDeferred.clear();
            mDeferredDisabled.clear();
            mDeferredPlaces.clear();
        }
        mQuests.reset();
        mMessageQueue.clear();
        mReputationBox.reset();
        mMessageOpen = false;
        mOpenByLua = false;
        mLuaPressed = -1;
        mOpenNumbers.clear();
        mOpenOwner = 0;
        mMessageBoxCount = 0;
        mLastOpenSpace = 0;
        mMapSpaceTold = 0;
        // The script of the next game is the first to say that it draws the boxes again (its first claim has the long
        // lease, see luaClaimIsFresh)
        mMessageClaims = 0;
        mAnswer.clear();
        {
            const std::lock_guard lock(mOpenMessageMutex);
            mOpenMessage.reset();
        }
        // A game starts with the player in control, whatever the one before took away
        for (std::size_t i = 0; i < FalloutScript::playerControlCount; ++i)
            if ((mControlsOff.load() & (1u << i)) != 0)
                setPlayerControl(static_cast<FalloutScript::PlayerControl>(i), true);
        {
            const std::lock_guard lock(mDialogueMutex);
            mDialogue.reset();
            mSpeakerName.clear();
            // What was being said belongs to the game that is gone: the references would name other objects in the
            // next one
            mConversationVoiceFile.clear();
            mConversationVoiceSpeaker = 0;
            mConversationVoice = static_cast<int>(VoiceState::None);
        }
        mSayings.clear();
        mQueuedSayings.clear();
        mSayLogged.clear();
        mNothingSaid.clear();
    }

    void FalloutScripts::update(float frametime, bool paused)
    {
        // NV 0x86E650 ends every frame with 0x86F670, also while a menu is open; FO3's main loop 0x6EDBE0 calls
        // 0x6E4900 on every pass
        struct FrameEnd
        {
            FalloutScripts& mHost;
            ~FrameEnd()
            {
                if (mHost.mLaw)
                    mHost.mLaw->frameEnded();
                // 0x5A38E0 (0x86F68C) forgets GetInCell's kept answer; FO3 0x512BA0 (from 0x6E4900)
                const std::lock_guard lock(mHost.mInCellMutex);
                mHost.mInCellAsked = {};
                mHost.mInCellAnswer = false;
            }
        } frameEnd{ *this };
        updateTriggerFeel();
        runPending();
        updateReputationBox();
        updateMessageBoxes();
        updateVoices(frametime);
        raiseNothingSaid();
        runSaveRequests();
        // The screens of locks, terminals and rest, and the time they run, go on while a screen stops the world
        updateInteraction(frametime);
        if (paused)
        {
            // The game is stopped with no window open (a script of Lua paused the world): nothing runs
            if (!menuOpen(0))
                return;
            // A menu is open: the scripts that wait for one, or are to go on while it is open, have their MenuMode
            // blocks run in place of GameMode
            mObjects.setSecondsPassed(frametime);
            // What the blocks of the menu did to the items is told while it is open, not when it is closed
            raiseItemEvents();
            updateProgress(0);
            const FalloutScript::BlockFilter filter
                = [this](const FalloutScript::Block& block) { return menuBlockRuns(block); };
            // The order of a frame (0x86E650): the characters, the quests, then the objects of the cells
            runScripts(actorScriptOrder(withCarriers(mObjects.menuUpdating())), FalloutScript::BlockType::MenuMode,
                filter, false);
            mQuests.updateMenu(frametime, filter);
            runScripts(cellScriptOrder(withCarriers(mObjects.menuUpdating())), FalloutScript::BlockType::MenuMode,
                filter, true);
            // The radio goes on while a menu is open (the Pip-Boy is where it is tuned): a line that ends is followed by the
            // next
            updateRadio(frametime);
            return;
        }
        // A move of the player that was made since the last pass is over for the scripts when this pass has run
        struct MoveSettled
        {
            FalloutScripts& mHost;
            ~MoveSettled()
            {
                if (mHost.mPlayerMoveDone.exchange(false))
                    mHost.mPlayerMoving = false;
            }
        } moveSettled{ *this };
        // A game can be left at any time, so what has not been implemented shows up in the log while it is played
        constexpr float missingReportInterval = 30.f;
        mMissingTimer += frametime;
        if (mMissingTimer >= missingReportInterval)
            reportMissingCommands();
        dropObjectsThatLeft();
        settleMagic();
        mObjects.setSecondsPassed(frametime);
        updateWorldRules(frametime);
        updateFurniture();
        updateExplosives(frametime);
        updateDoors();
        applyPlayerStance();
        // What the items did since the last frame is told before any block of this frame runs, so that an AddItem or
        // EquipItem of a trigger block is told in the next frame
        raiseItemEvents();
        // The actors that came in or went out since the last frame, before the scripts of the frame look at the world
        updateTriggers();
        // NV 0x888CB5: the update of each loaded character with 3D (0x888C5A-0x888C88, frame time above 0) asks itself
        // whether it trespasses (vf 0x44C = 0x8D2A40, Character and PlayerCharacter only, not Creature)
        if (const FalloutScript::CommandInfo* command = mInterpreter.commands().find("IsTrespassing"))
        {
            if (mPlayer != 0)
                mInterpreter.call(command->mOpcode, mPlayer, true, {});
            for (const FalloutScript::FormId reference : mTriggerActors)
            {
                const auto found = mReferences.find(reference);
                if (found != mReferences.end() && reference != mPlayer && !leftLoadedCells(reference)
                    && found->second.getType() == ESM4::Npc::sRecordId
                    && found->second.getRefData().getBaseNode() != nullptr)
                    mInterpreter.call(command->mOpcode, reference, true, {});
            }
        }
        // The action points of the player come back while V.A.T.S. is not open
        if (mPlayer != 0 && !mVatsOpen)
        {
            namespace AV = FalloutScript::ActorValue;
            // New Vegas lets the perks change the share that comes back, as long as a weapon is held
            std::function<double(double)> perks;
            if (const FalloutScript::FormId held = mEquipment.weapon(mPlayer); held != 0)
            {
                FalloutScript::PerkEngine::Context holding;
                holding.mWeapon = held;
                perks = [this, holding](double share) {
                    return mPerks.apply(FalloutScript::EntryPoint::actionPointRegen, mPlayer, share, holding);
                };
            }
            const double gain = FalloutScript::Vats::restored(
                vatsRules(), mActorValues.permanent(mPlayer, AV::actionPoints), frametime, perks);
            if (gain > 0)
                mActorValues.restore(mPlayer, AV::actionPoints, gain);
        }
        // The health of the player comes back by its heal rate, a little each simulated second (fallout-rules.md D.R1:
        // healRate / 3600 per second, FalloutNV.exe 0x88B510; only damage is healed). The perk term of entry point 0xC
        // (from 0, in points a second) is added by ItemUse::update. The other actors heal in regenerate().
        if (mPlayer != 0 && !mActors.isDead(mPlayer))
        {
            namespace AV = FalloutScript::ActorValue;
            const double gain
                = FalloutScript::DerivedStats::regeneration(mActorValues.current(mPlayer, AV::healRate), frametime);
            if (gain > 0)
                mActorValues.restore(mPlayer, AV::health, gain);
        }
        updateBreath(frametime);
        updateMusic(frametime);
        updateAmbient(frametime);
        updateRadio(frametime);
        if (mLaw)
            mLaw->update(frametime);
        mHudTime += frametime;
        raiseCombatEvents(frametime);
        updateDamage(frametime);
        updateSpawn();
        updateProgress(frametime);
        runAttachedCells();
        // The order of a frame (0x86E650): the characters, the quests, then the objects of the cells
        runScripts(actorScriptOrder(withCarriers(mObjects.updating())), FalloutScript::BlockType::GameMode, {}, false);
        mQuests.update(frametime);
        runCells(frametime);
    }

    void FalloutScripts::runOnMainThread(std::function<void()> action)
    {
        if (std::this_thread::get_id() == mMainThread)
        {
            action();
            return;
        }
        const std::lock_guard lock(mDeferredMutex);
        mDeferred.push_back(std::move(action));
    }

    FalloutScript::FormId FalloutScripts::referenceOf(const OFWorld::Ptr& ptr) const
    {
        return referenceOf(ptr.getCellRef().getRefNum());
    }

    FalloutScript::FormId FalloutScripts::referenceOf(const ESM::RefNum& refNum) const
    {
        if (refNum.hasContentFile())
            return numberOf(refNum);
        // An object made while the game runs has a number of the world's own; scripts know it by the one it was given
        const auto made = mMadeIds.find(refNum);
        return made != mMadeIds.end() ? made->second : 0;
    }

    ESM::FormId FalloutScripts::worldIdOf(FalloutScript::FormId reference) const
    {
        const auto made = mMade.find(reference);
        return made != mMade.end() ? made->second : ESM::FormId::fromUint32(reference);
    }

    void FalloutScripts::takeSavedChanges(FalloutScript::FormId reference)
    {
        // An object that scripts moved while its cell was not loaded is put where they wanted it
        if (const auto moved = mRelocations.find(reference); moved != mRelocations.end())
        {
            // The place is the whole place the object was given, of which scripts named the parts in the mask
            Move move = moved->second;
            // Whatever a script asked for since then comes after it
            if (const auto asked = mPendingMoves.find(reference); asked != mPendingMoves.end())
                move.add(asked->second);
            mPendingMoves[reference] = move;
            mRelocations.erase(moved);
        }
        // An object that scripts enabled or disabled while its cell was not loaded is so now, whatever its record
        // says; from here on the state is that of the object
        if (const auto state = mDisabled.find(reference); state != mDisabled.end())
        {
            mPendingToggle.emplace_back(reference, state->second);
            mDisabled.erase(state);
        }
    }

    void FalloutScripts::cellLoaded(OFWorld::CellStore& cell)
    {
        // This runs while the scene is being changed, which scripts must not change in turn (enabling or disabling an
        // object takes it out of the scene or puts it in): what they do waits for the next frame
        const std::size_t volumesBefore = mTriggerShapes.size();
        cell.forEach([&](const OFWorld::Ptr& ptr) {
            const FalloutScript::FormId reference = referenceOf(ptr);
            if (reference == 0)
                return true;
            mReferences[reference] = ptr;
            // One that the loaded game had deleted is deleted at the start of the next frame: it does not run
            if (savedReferenceLoaded(reference, ptr))
                return true;
            takeSavedChanges(reference);
            if (!mStartTaken.contains(reference))
                mStartsToTake.push_back(reference);
            registerActivationChild(reference);
            mOpenStates.referenceLoaded(reference, *this);
            if (isCharacterOrCreature(ptr))
                mTriggerActors.insert(reference);
            else if (ptr.getType() == ESM4::Projectile::sRecordId)
                placedProjectileLoaded(ptr, reference);
            const FalloutScript::FormId script = scriptOf(ptr, reference);
            if (script != 0 && mObjects.add(reference, script) != nullptr)
            {
                mPendingLoad.push_back(reference);
                registerTrigger(ptr, reference);
            }
            return true;
        });
        if (mTriggerShapes.size() != volumesBefore)
            Log(Debug::Info) << "Trigger volumes: " << (mTriggerShapes.size() - volumesBefore) << " in a loaded cell, "
                             << mTriggerShapes.size() << " in all";
        listScripts(cell);
        mAttachedCells.push_back(cell.getCell()->getId());
        spawnCellLoaded(cell);
    }

    void FalloutScripts::listScripts(OFWorld::CellStore& cell)
    {
        const OFWorld::WorldModel& model = *OFBase::Environment::get().getWorldModel();
        std::vector<std::tuple<std::uint64_t, std::uint64_t, FalloutScript::FormId>> pushes;
        cell.forEach([&](const OFWorld::Ptr& ptr) {
            const FalloutScript::FormId reference = referenceOf(ptr);
            // 0x5656D0: what has a script, or is a container that holds an item with one
            if (reference != 0 && !isCharacterOrCreature(ptr)
                && (mObjects.has(reference)
                    || (ptr.getType() == ESM4::Container::sRecordId && !mActors.scriptCopies(reference).empty())))
            {
                const ESM::RefNum ref = ptr.getCellRef().getRefNum();
                pushes.emplace_back(model.listKey(ref, !cell.isExterior()), model.pushStamp(ref), reference);
            }
            return true;
        });
        std::sort(pushes.begin(), pushes.end());
        for (const auto& [key, stamp, reference] : pushes)
            mScriptPlaces[reference] = { stamp <= model.scriptListStamp() ? ++mScriptBack : --mScriptFront, stamp };
    }

    std::vector<FalloutScript::FormId> FalloutScripts::actorScriptOrder(
        const std::vector<FalloutScript::FormId>& running)
    {
        std::set<FalloutScript::FormId> left;
        for (const FalloutScript::FormId reference : running)
            if (mTriggerActors.contains(reference) && !isDisabled(reference))
                left.insert(reference);
        std::vector<FalloutScript::FormId> order;
        if (left.empty())
            return order;
        for (const OFWorld::Ptr& ptr : OFBase::Environment::get().getMechanicsManager()->highActors())
            if (const FalloutScript::FormId reference = referenceOf(ptr); left.erase(reference) != 0)
                order.push_back(reference);
        order.insert(order.end(), left.begin(), left.end());
        return order;
    }

    std::vector<FalloutScript::FormId> FalloutScripts::withCarriers(std::vector<FalloutScript::FormId> running)
    {
        const std::set<FalloutScript::FormId> own(running.begin(), running.end());
        for (const FalloutScript::FormId holder : mActors.scriptHolders())
            if (holder != mPlayer && !own.contains(holder) && mReferences.contains(holder))
                running.push_back(holder);
        return running;
    }

    bool FalloutScripts::runScripts(const std::vector<FalloutScript::FormId>& order, std::uint16_t blockType,
        const FalloutScript::BlockFilter& filter, bool stops)
    {
        for (const FalloutScript::FormId reference : order)
        {
            const bool carried = runCarried(reference, blockType, filter);
            const bool own = blockType == FalloutScript::BlockType::MenuMode
                ? mObjects.updateMenu({ reference }, filter, true)
                : mObjects.update({ reference }, true);
            if (!stops || !(carried || own))
                continue;
            // The scripts of the player are run all the same (0x4555DF)
            if (reference != mPlayer && order.back() == mPlayer)
                runScripts({ mPlayer }, blockType, filter, false);
            return true;
        }
        return false;
    }

    void FalloutScripts::runCells(float frametime)
    {
        // NV 0x4554E0: the interior, or the squares of the grid from the west and in each column from the south
        const std::vector<FalloutScript::FormId> order = cellScriptOrder(withCarriers(mObjects.updating()));
        struct Pass
        {
            FalloutScript::FormId mCell = 0;
            std::vector<FalloutScript::FormId> mReferences;
        };
        std::map<std::pair<int, int>, Pass> passes;
        const auto placeOf = [](const OFWorld::CellStore* cell) {
            return cell != nullptr && cell->isExterior()
                ? std::pair(cell->getCell()->getGridX(), cell->getCell()->getGridY())
                : std::pair(0, 0);
        };
        for (const OFWorld::CellStore* cell : OFBase::Environment::get().getWorldScene()->getActiveCells())
            passes[placeOf(cell)].mCell = cellForm(*cell);
        bool player = false;
        for (const FalloutScript::FormId reference : order)
            if (reference == mPlayer)
                player = true;
            else
                passes[placeOf(mReferences.at(reference).getCell())].mReferences.push_back(reference);
        // The frame timer holds the frame to 10 to 166 ms before its scale (0xAA4EE0)
        const float scale = OFBase::Environment::get().getWorld()->getTimeManager()->getSimulationTimeScale();
        const float seconds = scale > 0 ? std::clamp(frametime / scale, 0.010f, 0.166f) * scale : 0.f;
        for (const auto& [place, pass] : passes)
        {
            // 0x54C7D6 to 0x54C7EA: scripts that end the pass keep this cell from its tick and end the walk
            if (runScripts(pass.mReferences, FalloutScript::BlockType::GameMode, {}, true))
                break;
            if (pass.mCell != 0)
                mOpenStates.tickDelayedChildren(pass.mCell, seconds, *this);
        }
        // The scripts of the player are run all the same (0x4555DF)
        if (player)
            runScripts({ mPlayer }, FalloutScript::BlockType::GameMode, {}, false);
    }

    void FalloutScripts::runAttachedCells()
    {
        const std::vector<ESM::RefId> cells = std::exchange(mAttachedCells, {});
        for (const ESM::RefId& cell : cells)
        {
            std::vector<FalloutScript::FormId> inside;
            for (const FalloutScript::FormId reference : cellScriptOrder(withCarriers(mObjects.updating())))
            {
                const auto object = mReferences.find(reference);
                if (reference != mPlayer && object != mReferences.end() && object->second.isInCell()
                    && object->second.getCell()->getCell()->getId() == cell)
                    inside.push_back(reference);
            }
            for (const FalloutScript::FormId reference : inside)
                if (const bool carried = runCarried(reference, FalloutScript::BlockType::GameMode, {});
                    mObjects.update({ reference }, true) || carried)
                    break;
        }
    }

    bool FalloutScripts::runCarried(
        FalloutScript::FormId holder, std::uint16_t blockType, const FalloutScript::BlockFilter& filter)
    {
        bool stirred = false;
        std::vector<FalloutScript::ActorState::ScriptCopy> copies = mActors.scriptCopies(holder);
        for (std::size_t i = 0; i < copies.size();)
        {
            const FalloutScript::FormId item = copies[i].mItem;
            const std::uint32_t removals = mActors.removals(holder);
            mItemHolders[item] = holder;
            stirred |= mObjects.runCopy(copies[i].mScript, item, itemScript(item), blockType, 0, filter).mStirred;
            ++i;
            if (mActors.removals(holder) == removals)
                continue;
            // Something was taken from the holder: the walk goes on with the next item, as the list is now
            while (i < copies.size() && copies[i].mItem == item)
                ++i;
            const std::vector<FalloutScript::ActorState::ScriptCopy> now = mActors.scriptCopies(holder);
            std::erase_if(copies, [&, at = std::size_t(0)](const auto& copy) mutable {
                return at++ >= i && std::ranges::none_of(now, [&](const auto& left) {
                    return left.mItem == copy.mItem && left.mScript == copy.mScript;
                });
            });
        }
        return stirred;
    }

    std::vector<FalloutScript::FormId> FalloutScripts::cellScriptOrder(
        const std::vector<FalloutScript::FormId>& running)
    {
        const OFWorld::WorldModel& model = *OFBase::Environment::get().getWorldModel();
        // An object that was pushed again (made, or moved into the cell) is at the front, the last one first
        std::vector<std::pair<std::uint64_t, FalloutScript::FormId>> pushed;
        std::vector<FalloutScript::FormId> listed;
        for (const FalloutScript::FormId reference : running)
        {
            const auto object = mReferences.find(reference);
            if (reference == mPlayer || object == mReferences.end())
                continue;
            const auto place = mScriptPlaces.find(reference);
            if (place == mScriptPlaces.end() && mTriggerActors.contains(reference))
                continue;
            listed.push_back(reference);
            const std::uint64_t stamp = model.pushStamp(object->second.getCellRef().getRefNum());
            if (place == mScriptPlaces.end() || place->second.mStamp != stamp)
                pushed.emplace_back(stamp, reference);
        }
        std::sort(pushed.begin(), pushed.end());
        for (const auto& [stamp, reference] : pushed)
            mScriptPlaces[reference] = { --mScriptFront, stamp };
        // The squares outside from the west, and in each column from the south (0x455542 to 0x4555D8; [grid+0x10] is
        // filled from the lowest x and y, 0x452FF0)
        std::vector<std::tuple<int, int, std::int64_t, FalloutScript::FormId>> places;
        for (const FalloutScript::FormId reference : listed)
        {
            const OFWorld::CellStore* cell = mReferences.at(reference).getCell();
            const bool outside = cell != nullptr && cell->isExterior();
            places.emplace_back(outside ? cell->getCell()->getGridX() : 0, outside ? cell->getCell()->getGridY() : 0,
                mScriptPlaces.at(reference).mRank, reference);
        }
        std::sort(places.begin(), places.end());
        std::vector<FalloutScript::FormId> order;
        order.reserve(places.size() + 1);
        for (const auto& [x, y, rank, reference] : places)
            order.push_back(reference);
        // The player's own script is the last (0x4555DF)
        order.push_back(mPlayer);
        return order;
    }

    void FalloutScripts::registerTrigger(const OFWorld::Ptr& ptr, FalloutScript::FormId reference)
    {
        // Only the objects whose scripts have a block that a volume runs, and whose record has a volume (the others are
        // markers, or have no volume in the plugin)
        namespace BlockType = FalloutScript::BlockType;
        if (!mObjects.hasBlock(reference, BlockType::OnTrigger)
            && !mObjects.hasBlock(reference, BlockType::OnTriggerEnter)
            && !mObjects.hasBlock(reference, BlockType::OnTriggerLeave))
            return;
        const ESM4::Reference* record = mStore.get<ESM4::Reference>().search(worldIdOf(reference));
        if (record == nullptr || !record->mPrimitive || record->mPrimitive->mType == ESM4::Primitive::None)
            return;
        FalloutScript::Volume volume;
        switch (record->mPrimitive->mType)
        {
            case ESM4::Primitive::Sphere:
                volume.mShape = FalloutScript::VolumeShape::Sphere;
                break;
            case ESM4::Primitive::Plane:
                volume.mShape = FalloutScript::VolumeShape::Plane;
                break;
            default:
                volume.mShape = FalloutScript::VolumeShape::Box;
                break;
        }
        const float scale = ptr.getCellRef().getScale();
        volume.mExtents = { record->mPrimitive->mBounds[0] * scale, record->mPrimitive->mBounds[1] * scale,
            record->mPrimitive->mBounds[2] * scale };
        mTriggerShapes[reference] = volume;
    }

    void FalloutScripts::updateTriggers()
    {
        if (mTriggerShapes.empty())
            return;
        OFBase::World* world = OFBase::Environment::get().getWorld();
        if (world == nullptr)
            return;
        // Where the triggers stand now, in case a script moved one
        std::vector<FalloutScript::FormId> gone;
        for (auto& [reference, volume] : mTriggerShapes)
        {
            const auto found = mReferences.find(reference);
            if (found == mReferences.end() || found->second.isEmpty())
            {
                gone.push_back(reference);
                continue;
            }
            const ESM::Position& position = found->second.getRefData().getPosition();
            const osg::Quat rotation = Misc::Convert::makeOsgQuat(position);
            const osg::Vec3f x = rotation * osg::Vec3f(1, 0, 0);
            const osg::Vec3f y = rotation * osg::Vec3f(0, 1, 0);
            const osg::Vec3f z = rotation * osg::Vec3f(0, 0, 1);
            volume.mCenter = { position.pos[0], position.pos[1], position.pos[2] };
            volume.mAxisX = { x.x(), x.y(), x.z() };
            volume.mAxisY = { y.x(), y.y(), y.z() };
            volume.mAxisZ = { z.x(), z.y(), z.z() };
            const bool known = mTriggers.has(reference);
            mTriggers.set(reference, volume);
            if (!known)
                restoreSavedTrigger(reference);
        }
        for (const FalloutScript::FormId reference : gone)
        {
            mTriggers.remove(reference);
            mTriggerShapes.erase(reference);
        }

        // The actors that can set a trigger off: the player and the characters and creatures of the loaded cells that
        // are there and alive
        std::vector<FalloutScript::TriggerBody> bodies;
        const auto addBody = [&](const OFWorld::Ptr& ptr, FalloutScript::FormId reference) {
            if (ptr.isEmpty() || !ptr.getRefData().isEnabled() || ptr.mRef->isDeleted())
                return;
            if (mActors.isDead(reference))
                return;
            const ESM::Position& position = ptr.getRefData().getPosition();
            // The characters and creatures of Fallout are solid as their character bodies (the body of the executables
            // from the bound of the skeleton, FalloutScript::CharacterBody::body), which the world does not tell (it
            // gives the bounds of their models); the player is an actor of the engine
            osg::Vec3f half;
            if (ptr.getType() == ESM4::Npc::sRecordId || ptr.getType() == ESM4::Creature::sRecordId)
            {
                namespace Body = FalloutScript::CharacterBody;
                const auto bound = OFClass::ESM4Impl::skeletonBound(ptr);
                const Body::Body shape = bound ? Body::body(*bound, sizeOf(ptr)) : Body::body(Body::noModelBound(), 1);
                half = osg::Vec3f(static_cast<float>(shape.mHalfWidth), static_cast<float>(shape.mHalfLength),
                    static_cast<float>(shape.mHeight / 2));
            }
            else
                half = world->getHalfExtents(ptr);
            // An actor the physics has no body for yet stands about as tall as a person
            FalloutScript::TriggerBody body;
            body.mReference = reference;
            body.mFeet = { position.pos[0], position.pos[1], position.pos[2] };
            body.mHeight = half.z() > 0 ? 2 * half.z() : 128.f;
            body.mRadius = std::max(half.x(), half.y()) > 0 ? std::max(half.x(), half.y()) : 20.f;
            bodies.push_back(body);
        };
        addBody(world->getPlayerPtr(), mPlayer);
        for (const FalloutScript::FormId reference : mTriggerActors)
        {
            const auto found = mReferences.find(reference);
            // An actor that was made or moved to a cell that is not loaded is not in a volume of the loaded cells
            if (found != mReferences.end() && reference != mPlayer && !leftLoadedCells(reference))
                addBody(found->second, reference);
        }

        const auto active = [this](FalloutScript::FormId reference) {
            if (!mObjects.loaded(reference))
                return false;
            const auto found = mReferences.find(reference);
            return found != mReferences.end() && !found->second.isEmpty() && found->second.getRefData().isEnabled()
                && !found->second.mRef->isDeleted();
        };
        const FalloutScript::TriggerVolumes::Raise raise
            = [this](FalloutScript::FormId trigger, std::uint16_t blockType, FalloutScript::FormId actor) {
                  // A block that names a form is for that actor only; one that names nothing is for any
                  const FalloutScript::BlockFilter filter = [actor](const FalloutScript::Block& block) {
                      return FalloutScript::blockIsForForm(block, actor);
                  };
                  // OnTrigger repeats every pass, so only the changes are told
                  if (blockType != FalloutScript::BlockType::OnTrigger)
                      Log(Debug::Info) << (blockType == FalloutScript::BlockType::OnTriggerEnter ? "Trigger enter: "
                                                                                                 : "Trigger leave: ")
                                       << std::hex << trigger << " by " << actor << std::dec;
                  mObjects.trigger(trigger, blockType, actor, filter);
              };
        mTriggers.update(bodies, active, raise);
    }

    void FalloutScripts::runPending()
    {
        std::vector<std::function<void()>> deferred;
        {
            const std::lock_guard lock(mDeferredMutex);
            deferred.swap(mDeferred);
        }
        for (const auto& action : deferred)
            action();
        if (!deferred.empty())
        {
            const std::lock_guard lock(mDeferredMutex);
            // Every toggle and move that was asked for has been made now, and the state of the objects is theirs again
            if (mDeferred.empty())
            {
                mDeferredDisabled.clear();
                mDeferredPlaces.clear();
            }
        }
        // The objects that PlaceAtMe asked for, before anything else is done to them
        std::map<FalloutScript::FormId, MadeObject> made;
        {
            const std::lock_guard lock(mMadeMutex);
            made.swap(mPendingMade);
        }
        for (const auto& [id, request] : made)
            makeObject(id, request);
        // The objects that a loaded game had made, and what it did to the references of the cells that are loaded now.
        // The save's order of the changes is what the lists of the cells and the map of the changes get from them
        // (0x847DF0 marks nothing while it loads, and pushes in the order of the save).
        std::optional<std::vector<FalloutScript::FormId>> changesOrder;
        changesOrder.swap(mPendingSave->mChangesOrder);
        std::optional<OFWorld::WorldModel::ChangeTrackingPause> pauseChanges;
        if (changesOrder)
            pauseChanges.emplace(*OFBase::Environment::get().getWorldModel());
        applySaved();
        // Where scripts put objects. A cell that this loads asks for more, which is for the next frame.
        std::map<FalloutScript::FormId, Move> moves;
        moves.swap(mPendingMoves);
        for (const auto& [reference, move] : moves)
            applyMove(reference, move);
        if (changesOrder)
        {
            std::vector<ESM::RefNum> order;
            order.reserve(changesOrder->size());
            for (const FalloutScript::FormId reference : *changesOrder)
                order.push_back(worldIdOf(reference));
            OFBase::Environment::get().getWorldModel()->loadChanges(order);
        }
        // vf 0x88: the start of the objects of the cells that loaded (takeStart)
        std::vector<FalloutScript::FormId> starts;
        starts.swap(mStartsToTake);
        for (const FalloutScript::FormId reference : starts)
            if (const OFWorld::Ptr ptr = findReference(reference); !ptr.isEmpty())
                takeStart(reference, ptr);
        // The objects that were given a scale while their cell was not loaded, whose cell is loaded now
        std::vector<std::pair<FalloutScript::FormId, double>> scales;
        {
            const std::lock_guard lock(mScalesMutex);
            for (auto it = mScales.begin(); it != mScales.end();)
            {
                if (!findReference(it->first).isEmpty())
                {
                    scales.emplace_back(it->first, it->second);
                    it = mScales.erase(it);
                }
                else
                    ++it;
            }
        }
        for (const auto& [reference, scale] : scales)
            if (const OFWorld::Ptr ptr = findReference(reference); !ptr.isEmpty())
                OFBase::Environment::get().getWorld()->scaleObject(ptr, static_cast<float>(scale));
        // Every object has its script before any of them runs OnLoad, so that they can reach each other
        std::vector<std::pair<FalloutScript::FormId, bool>> toggle;
        toggle.swap(mPendingToggle);
        for (const auto& [reference, disabled] : toggle)
        {
            const OFWorld::Ptr ptr = findReference(reference);
            if (ptr.isEmpty())
                continue;
            if (disabled)
                OFBase::Environment::get().getWorld()->disable(ptr);
            else
            {
                OFBase::Environment::get().getWorld()->enable(ptr);
                if (mLoadWhenEnabled.erase(reference) != 0)
                    mPendingEnabledLoad.push_back(reference);
            }
        }
        std::vector<FalloutScript::FormId> load;
        load.swap(mPendingLoad);
        for (const FalloutScript::FormId reference : load)
        {
            // Not if the cell has been unloaded since, or the object has been moved out of the loaded cells
            if (mReferences.count(reference) == 0)
                continue;
            if (leftLoadedCells(reference))
                mReferences.erase(reference);
            else if (isDisabled(reference))
            {
                // A disabled object has no model in the world: its OnLoad blocks run when it is enabled, but its
                // GameMode and MenuMode blocks run from now on
                mObjects.setLoaded(reference, true, false);
                mLoadWhenEnabled.insert(reference);
            }
            else
                mObjects.setLoaded(reference, true);
        }
        // The objects that a dropped stack became have their script now: the OnDrop block of it runs after its OnLoad, for
        // the holder that dropped it. A block that names a container is for that container, or for a character made from
        // that record.
        std::vector<std::pair<FalloutScript::FormId, FalloutScript::FormId>> dropped;
        dropped.swap(mPendingDropped);
        for (const auto& [object, holder] : dropped)
        {
            FalloutScript::FormId base = 0;
            baseFormOf(holder, base);
            mObjects.trigger(object, FalloutScript::BlockType::OnDrop, holder,
                [holder, base](const FalloutScript::Block& block) {
                    return block.mNames != FalloutScript::BlockNames::Form || block.mForm == holder
                        || block.mForm == base;
                });
        }
        std::vector<FalloutScript::FormId> enabled;
        enabled.swap(mPendingEnabledLoad);
        for (const FalloutScript::FormId reference : enabled)
        {
            if (mReferences.count(reference) == 0 || !mObjects.loaded(reference))
                continue;
            if (isDisabled(reference))
                mLoadWhenEnabled.insert(reference);
            else
                mObjects.trigger(reference, FalloutScript::BlockType::OnLoad);
        }
    }

    void FalloutScripts::cellUnloaded(OFWorld::CellStore& cell)
    {
        mOpenStates.releaseCell(cellForm(cell));
        cell.forEach([&](const OFWorld::Ptr& ptr) {
            if (const FalloutScript::FormId reference = referenceOf(ptr); reference != 0)
            {
                {
                    const std::lock_guard lock(mHeightCacheMutex);
                    mHeightCache.erase(reference);
                }
                switchRadioStation(reference, false);
                mObjects.setLoaded(reference, false);
                mScriptPlaces.erase(reference);
                mLoadWhenEnabled.erase(reference);
                mReferences.erase(reference);
                mTriggerShapes.erase(reference);
                mTriggers.remove(reference);
                mTriggerActors.erase(reference);
                // A reference of a file that is not persistent is made again when its cell comes back (R80 §3)
                if (ptr.getCellRef().hasContentFile())
                {
                    const ESM::FormId id = worldIdOf(reference);
                    std::optional<std::uint32_t> flags;
                    if (const ESM4::Reference* record = mStore.get<ESM4::Reference>().search(id))
                        flags = record->mFlags;
                    else if (const ESM4::ActorCharacter* record = mStore.get<ESM4::ActorCharacter>().search(id))
                        flags = record->mFlags;
                    else if (const ESM4::ActorCreature* record = mStore.get<ESM4::ActorCreature>().search(id))
                        flags = record->mFlags;
                    if (flags && (*flags & ESM4::Rec_Persistent) == 0)
                    {
                        mStartTaken.erase(reference);
                        mWorldState.starts().forget(reference);
                    }
                }
            }
            return true;
        });
        spawnCellUnloaded(cell);
    }

    bool FalloutScripts::activated(const OFWorld::Ptr& object, const OFWorld::Ptr& actor)
    {
        const FalloutScript::FormId reference = referenceOf(object);
        if (reference == 0)
            return false;
        const FalloutScript::FormId activator
            = actor == OFBase::Environment::get().getWorld()->getPlayerPtr() ? mPlayer : referenceOf(actor);
        return mObjects.trigger(reference, FalloutScript::BlockType::OnActivate, activator);
    }

    OFWorld::Ptr FalloutScripts::findReference(FalloutScript::FormId reference)
    {
        OFBase::World* world = OFBase::Environment::get().getWorld();
        if (reference == mPlayer)
            return world->getPlayerPtr();
        if (const auto found = mReferences.find(reference); found != mReferences.end())
        {
            // An object that was moved to another cell has another Ptr, which the world keeps up to date for those
            // that are in the scene
            const OFWorld::Ptr moved = OFBase::Environment::get().getWorldModel()->getPtr(worldIdOf(reference));
            if (!moved.isEmpty() && moved.isInCell() && moved.getCell() != found->second.getCell())
                found->second = moved;
            return found->second;
        }
        // Objects made while the game runs are only known to the world
        const OFWorld::Ptr ptr = OFBase::Environment::get().getWorldModel()->getPtr(worldIdOf(reference));
        return !ptr.isEmpty() && ptr.isInCell() ? ptr : OFWorld::Ptr();
    }

    bool FalloutScripts::isDisabled(FalloutScript::FormId reference)
    {
        {
            // What another thread asked for is not done yet, but it is what the script sees
            const std::lock_guard lock(mDeferredMutex);
            if (const auto asked = mDeferredDisabled.find(reference); asked != mDeferredDisabled.end())
                return asked->second;
        }
        return isDisabledNow(reference);
    }

    bool FalloutScripts::isDisabledNow(FalloutScript::FormId reference)
    {
        const OFWorld::Ptr ptr = findReference(reference);
        if (!ptr.isEmpty())
            return !ptr.getRefData().isEnabled();
        const auto state = mDisabled.find(reference);
        return state != mDisabled.end() && state->second;
    }

    void FalloutScripts::setDisabled(FalloutScript::FormId reference, bool disabled)
    {
        if (reference == mPlayer)
            return;
        if (std::this_thread::get_id() != mMainThread)
        {
            {
                const std::lock_guard lock(mDeferredMutex);
                mDeferredDisabled[reference] = disabled;
            }
            runOnMainThread([this, reference, disabled] { applyDisabled(reference, disabled); });
            return;
        }
        applyDisabled(reference, disabled);
    }

    void FalloutScripts::markForDelete(FalloutScript::FormId reference)
    {
        // 0x5D8E20: never the player
        if (reference == mPlayer)
            return;
        if (std::this_thread::get_id() != mMainThread)
        {
            runOnMainThread([this, reference] { markForDelete(reference); });
            return;
        }
        // A reference made while the game runs (0x484E60 finds no file; its form id is 0xFF..., 0x469860) is queued and
        // destroyed in the next frame (0x5AA720, from the main loop at 0x86EE6A)
        if ((reference & 0xFF000000u) == 0xFF000000u)
        {
            {
                // One the world has not made yet is never made
                const std::lock_guard lock(mMadeMutex);
                if (mPendingMade.erase(reference) != 0)
                    return;
            }
            mPendingSave->mToDelete.push_back(reference);
            return;
        }
        // One of a plugin only gets the deleted flag (0x484530), which the save keeps: it stays where it is until its
        // cell is loaded again, which does not load it
        mPendingSave->mReferences[reference].mDeleted = true;
    }

    void FalloutScripts::applyDisabledAlone(FalloutScript::FormId reference, bool disabled)
    {
        // A placed grenade that is disabled is no longer updated: Disable (0x574400) takes it out of its process list
        // (0x96D470 at 0x5745CB), and Enable does not put it back (0x573F40 adds it to another, 0x5740C7)
        if (disabled && !isDisabledNow(reference))
        {
            const std::lock_guard lock(mExplosivesMutex);
            if (const FalloutScript::Explosives::Placed* laid = mLaid.findReference(reference))
                mLaid.remove(laid->mId);
        }
        const OFWorld::Ptr ptr = findReference(reference);
        if (ptr.isEmpty())
        {
            // Not in a loaded cell: it is so when the cell is loaded
            mDisabled[reference] = disabled;
            return;
        }
        if (mTriggerActors.contains(reference))
        {
            if (!disabled)
                mScriptPlaces.erase(reference); // 0x545590
            else if (ptr.getRefData().isEnabled() && mObjects.has(reference))
                mScriptPlaces[reference] = { --mScriptFront,
                    OFBase::Environment::get().getWorldModel()->pushStamp(ptr.getCellRef().getRefNum()) };
        }
        if (disabled)
            OFBase::Environment::get().getWorld()->disable(ptr);
        else
        {
            OFBase::Environment::get().getWorld()->enable(ptr);
            if (mLoadWhenEnabled.erase(reference) != 0)
                mPendingEnabledLoad.push_back(reference);
        }
    }

    void FalloutScripts::applyDisabled(FalloutScript::FormId reference, bool disabled)
    {
        // A script that disables the same object every frame is told once, not every time
        const bool changed = isDisabledNow(reference) != disabled;
        applyDisabledAlone(reference, disabled);
        // The objects that have this one for their enable parent follow it, and theirs follow them
        std::size_t followed = 0;
        for (const auto& [follower, followerDisabled] : enableParents().followers(reference, disabled))
        {
            applyDisabledAlone(follower, followerDisabled);
            ++followed;
        }
        if (followed > 0 && changed)
            Log(Debug::Info) << "Enable parent " << std::hex << reference << std::dec << " "
                             << (disabled ? "disabled" : "enabled") << ": " << followed << " objects follow";
    }

    const FalloutScript::EnableParents& FalloutScripts::enableParents()
    {
        if (mEnableParentsRead)
            return mEnableParents;
        mEnableParentsRead = true;
        const auto read = [this](const auto& ref) {
            if (!ref.mEsp.parent.isZeroOrUnset())
                mEnableParents.add(numberOf(ref.mId), numberOf(ref.mEsp.parent),
                    (ref.mEsp.flags & ESM4::EnableParent::Flag_Inversed) != 0);
        };
        mStore.get<ESM4::Reference>().forEachPlaced(read);
        mStore.get<ESM4::ActorCharacter>().forEachPlaced(read);
        mStore.get<ESM4::ActorCreature>().forEachPlaced(read);
        return mEnableParents;
    }

    void FalloutScripts::quickNote(bool save, bool denied)
    {
        const char* name
            = denied ? (save ? "sCantQuickSave" : "sCantQuickLoad") : (save ? "sQuickSaving" : "sQuickLoading");
        tellPlayer(gameSettingText(name), denied ? 2 : 0, 2.f);
    }

    void FalloutScripts::tellPlayer(const std::string& text, int kind, float seconds)
    {
        // Not in the dialogue window: the window of Fallout's conversations is a script's, and the one that takes these
        // notes during a conversation of Morrowind is hidden
        // The head-up display prints it in the corner (the display of Fallout takes what is said from the line)
        mHudMessages.push(text, {}, seconds, kind);
    }

    bool FalloutScripts::leftLoadedCells(FalloutScript::FormId reference)
    {
        const OFWorld::Ptr ptr = findReference(reference);
        if (ptr.isEmpty() || ptr.getCell() == nullptr || reference == mPlayer)
            return false;
        const OFWorld::Scene::CellStoreCollection& active
            = OFBase::Environment::get().getWorldScene()->getActiveCells();
        return active.find(const_cast<OFWorld::CellStore*>(ptr.getCell())) == active.end();
    }

    void FalloutScripts::dropObjectsThatLeft()
    {
        // An object that was moved to a cell that is not loaded is not in a loaded cell to be unloaded with it
        for (const FalloutScript::FormId reference : mObjects.loadedReferences())
        {
            if (!leftLoadedCells(reference))
                continue;
            mObjects.setLoaded(reference, false);
            mScriptPlaces.erase(reference);
            mReferences.erase(reference);
            mTriggerShapes.erase(reference);
            mTriggers.remove(reference);
            mTriggerActors.erase(reference);
        }
    }

    bool FalloutScripts::distance(FalloutScript::FormId first, FalloutScript::FormId second, double& result)
    {
        // Where the script has put the references counts, though the world has not done it yet
        Place a;
        Place b;
        if (!whereIs(first, a) || !whereIs(second, b))
            return false;
        if (!inOneSpace(a, b))
            return false;
        result = (a.mPosition - b.mPosition).length();
        return true;
    }

    bool FalloutScripts::inOneSpace(const Place& a, const Place& b)
    {
        // In the same cell, or in exterior cells of one worldspace
        if (a.mCell == b.mCell)
            return true;
        const OFWorld::WorldModel* model = OFBase::Environment::get().getWorldModel();
        const OFWorld::CellStore* cellA = model->findCell(a.mCell);
        const OFWorld::CellStore* cellB = model->findCell(b.mCell);
        return cellA != nullptr && cellB != nullptr && cellA->isExterior() && cellB->isExterior()
            && cellA->getCell()->getWorldSpace() == cellB->getCell()->getWorldSpace();
    }

    namespace
    {
        constexpr int messageBoxMenu = 1001;
        constexpr int dialogueMenu = 1009;
        // The flag of a message that is a box with buttons and not a note on the screen
        constexpr std::uint32_t messageBoxFlag = 0x1;

        /// The text of the interface shows `#` as the start of a colour, and a message can have it in its words
        std::string escapeTags(const std::string& text)
        {
            std::string result;
            result.reserve(text.size());
            for (const char c : text)
            {
                result += c;
                if (c == '#')
                    result += c;
            }
            return result;
        }
    }

    std::optional<std::string> FalloutScripts::messageToken(std::string_view name)
    {
        // `&-name;` is the form of the games that asks for the bare text: the key of a control without the words that
        // `&name;` puts before it (FalloutNV.exe 0x7070C0)
        const bool bare = name.starts_with('-');
        if (bare)
            name.remove_prefix(1);
        if (name == "PCName")
            return mChargen.name();
        // The sex and race are those of the player now: the ones picked in the making of the character or, before that,
        // those of the player's record
        FalloutScript::ActorTraits traits;
        if (name == "PCSex" || name == "PCRace")
            traitsOf(mPlayer, traits);
        if (name == "PCSex")
            return traits.mFemale ? "Female" : "Male";
        if (name == "PCRace")
        {
            const ESM4::Race* race = mStore.get<ESM4::Race>().search(refId(traits.mRace));
            return race != nullptr ? race->mFullName : std::string();
        }

        // The names of keys and buttons: the setting of the files when it has one, else the name the games set
        const auto deviceName = [this](std::string_view setting) -> std::optional<std::string> {
            std::string text = gameSettingText(setting);
            if (!text.empty() && text.front() != '\\')
                return text;
            static const std::pair<std::string_view, std::string_view> buttons[] = {
                { "sMouseLeftButton", "Mouse1" },
                { "sMouseRightButton", "Mouse2" },
                { "sMouseMiddleButton", "Wheel" },
                { "sMouseButton3", "Button 3" },
                { "sMouseButton4", "Button 4" },
                { "sMouseButton5", "Button 5" },
                { "sMouseButton6", "Button 6" },
                { "sMouseButton7", "Button 7" },
                { "sMouseButton8", "Button 8" },
                { "sDeviceMouse", "Mouse" },
                { "sXBABtn", "A" },
                { "sXBBBtn", "B" },
                { "sXBXBtn", "X" },
                { "sXBYBtn", "Y" },
                { "sXBLStick", "Left Stick" },
                { "sXBLThumb", "Left Stick" },
                { "sXBRStick", "Right Stick" },
                { "sXBRThumb", "Right Stick" },
                { "sXBLBumper", "LB" },
                { "sXBRBumper", "RB" },
                { "sXBDPad", "D-Pad" },
                { "sXBDPadUp", "D-Pad Up" },
                { "sXBDPadDown", "D-Pad Down" },
                { "sXBDPadLeft", "D-Pad Left" },
                { "sXBDPadRight", "D-Pad Right" },
            };
            for (const auto& [token, button] : buttons)
                if (setting == token)
                    return std::string(button);
            // sKBSpace, sKBE: the key is named after the rest of the id
            if (setting.starts_with("sKB") && setting.size() > 3)
                return std::string(setting.substr(3));
            return std::nullopt;
        };

        // The keys of the controls: the key that is bound to the action, as the settings screen lists it, in the words
        // of the games (the executables take a mouse button before a key, which the settings of OpenFallout do not
        // order). The games have no key for blocking in the controls of OpenFallout, so its token is the name of the
        // action.
        struct Control
        {
            std::string_view mName;
            int mAction;
        };
        static const Control actions[] = {
            { "sUActnForward", OFInput::A_MoveForward },
            { "sUActnBack", OFInput::A_MoveBackward },
            { "sUActnSldleft", OFInput::A_MoveLeft },
            { "sUActnSldright", OFInput::A_MoveRight },
            { "sUActnJump", OFInput::A_Jump },
            { "sUActnRun", OFInput::A_Run },
            { "sUActnToggleRun", OFInput::A_AlwaysRun },
            { "sUActnCrouch", OFInput::A_Sneak },
            { "sUActnUse", OFInput::A_Use },
            { "sUActnGrab", OFInput::A_Activate },
            { "sUActnActivate", OFInput::A_Activate },
            { "sUActnMenumode", OFInput::A_Inventory },
            { "sUActnRdyitem", OFInput::A_ToggleWeapon },
            { "sUActnTogglepov", OFInput::A_TogglePOV },
            { "sUActnAutomove", OFInput::A_AutoMove },
            { "sUActnRestmenu", OFInput::A_Rest },
            { "sUActnQuickload", OFInput::A_QuickLoad },
            { "sUActnQuicksave", OFInput::A_QuickSave },
        };
        OFBase::InputManager* input = OFBase::Environment::get().getInputManager();
        // The key (or the pad's button) that is bound to an action, as the settings screen lists it
        const auto bindingText = [&](int action, bool pad) {
            std::string binding
                = pad ? input->getActionControllerBindingName(action) : input->getActionKeyBindingName(action);
            // The settings screen localises its names: here a mouse button is named by the setting of the games, a
            // control with no key has no text, and the escaped `#` of the tags is the key itself
            if (binding.starts_with("#{sMouse} "))
            {
                const unsigned button = static_cast<unsigned>(std::max(0, std::atoi(binding.c_str() + 10)));
                const std::string_view setting = FalloutScript::mouseButtonSetting(button);
                binding = setting.empty() ? std::string() : deviceName(setting).value_or(std::string());
            }
            else if (binding.starts_with("#{"))
                binding.clear();
            else
                for (std::size_t at = binding.find("##"); at != std::string::npos; at = binding.find("##", at + 1))
                    binding.erase(at, 1);
            return binding;
        };
        std::optional<std::string> key;
        for (const auto& [token, action] : actions)
            if (Misc::StringUtils::ciEqual(name, token))
            {
                if (input == nullptr)
                    return std::nullopt;
                key = bindingText(action, input->joystickLastUsed());
                break;
            }
        // The hot keys are the keys of the eight quick key actions (the number keys unless the player moved them: the
        // hot key wheel and falloutvats.lua read the actions), the second of them is the swap of the ammunition, and
        // V.A.T.S. is opened by the V key
        if (!key)
        {
            const auto hotKey = [&](int number) {
                std::string text = input != nullptr ? bindingText(OFInput::A_QuickKey1 + number - 1, false) : "";
                return text.empty() ? std::to_string(number) : text;
            };
            if (Misc::StringUtils::ciEqual(name, "sUActnVats"))
                key = "V";
            else if (Misc::StringUtils::ciEqual(name, "sUActnBlock"))
                key = "Block";
            else if (Misc::StringUtils::ciEqual(name, "sUActnAMmoSwap"))
                key = hotKey(2);
            else if (name.size() == 13 && Misc::StringUtils::ciEqual(name.substr(0, 12), "sUActnHotKey")
                && name[12] >= '1' && name[12] <= '8')
                key = hotKey(name[12] - '0');
        }
        if (key)
        {
            // The words that the games set before the key (`sPCControlsTextPrefix`; for a button of a trigger
            // `sPCControlsTriggerPrefix`) and for a control that has none
            const bool trigger = Misc::StringUtils::lowerCase(*key).find("trigger") != std::string::npos;
            return FalloutScript::controlText(
                gameSettingText(trigger ? "sPCControlsTriggerPrefix" : "sPCControlsTextPrefix"), *key,
                gameSettingText("sPCControlsTextNone"), bare);
        }

        // The names of keys and buttons: the setting of the files when it has one, else the name the games set
        if (name.starts_with("sKB") || name.starts_with("sMouse") || name.starts_with("sDevice")
            || name.starts_with("sXB"))
            return deviceName(name);
        return std::nullopt;
    }

    void FalloutScripts::showMessage(
        FalloutScript::FormId message, const std::vector<double>& values, FalloutScript::FormId owner)
    {
        const ESM4::Message* record = mStore.get<ESM4::Message>().search(refId(message));
        if (record == nullptr)
        {
            log("ShowMessage: the message " + FalloutScript::hex(message) + " is not known");
            return;
        }
        // The answer to the message before is gone as soon as another is shown (the answer to this one is its owner's
        // to read once the player closes the box)
        mAnswer.forget();
        // The conditions before the first button are those of the message, and the ones after a button are its own;
        // they are about the player
        if (!mConditions.holds(record->mConditions, FalloutScript::ConditionContext()))
            return;
        const auto token = [this](std::string_view name) { return messageToken(name); };
        std::string text = FalloutScript::formatMessage(record->mDescription, values, token);
        const bool isBox = (record->mMessageFlags & messageBoxFlag) != 0;
        if (text.empty() && !isBox)
            return;
        Log(Debug::Info) << "Message: " << text;

        MessageBox box;
        box.mOwner = owner;
        box.mForm = refId(message).serializeText();
        for (std::size_t i = 0; i < record->mButtons.size(); ++i)
        {
            const ESM4::Message::Button& button = record->mButtons[i];
            if (!mConditions.holds(button.mConditions, FalloutScript::ConditionContext()))
                continue;
            std::string label = FalloutScript::formatMessage(button.mText, values, token);
            box.mButtons.push_back(escapeTags(label));
            box.mPlainButtons.push_back(std::move(label));
            box.mNumbers.push_back(static_cast<int>(i));
        }
        // A message with buttons is a question to the player, and one that is a box is shown as one even when there is
        // nothing to pick: it has the button that closes it
        if (box.mButtons.empty() && !isBox)
        {
            // (the notification stays as long as the message says, its TNAM in seconds: a tutorial's stays longer
            // than the time that the length of its words gives)
            tellPlayer(escapeTags(text), 0, std::min(static_cast<float>(record->mDisplayTime), 30.f));
            return;
        }
        Log(Debug::Info) << "Message buttons: " << box.mButtons.size();
        box.mPlainText = record->mFullName.empty() ? text : record->mFullName + "\n\n" + text;
        box.mText = escapeTags(box.mPlainText);
        box.mTitle = record->mFullName;
        box.mBody = text;
        // The display time of a message (TNAM) is the one of the notification at the corner of the screen; the box of a
        // message with the box flag is made with the time 0 (the executable's ShowMessage, round 12AE), which no
        // closing by time follows: a box with no button has the button "OK" and stays until it is picked
        // The count is up at once, so that MenuMode tells of the box also when this runs on another thread and the box
        // is queued in the next frame
        ++mMessageBoxCount;
        runOnMainThread([this, box = std::move(box)]() mutable {
            mMessageQueue.push_back(std::move(box));
            updateMessageBoxes();
        });
    }

    void FalloutScripts::essentialDeathReload(const std::string& text)
    {
        MessageBox box;
        box.mPlainText = text;
        box.mText = escapeTags(text);
        box.mBody = text;
        // One button, the setting sOk (0x11D38B8), no time (0x5B45A8 to 0x5B460C)
        const std::string ok = gameSettingText("sOk");
        if (!ok.empty())
        {
            box.mButtons.push_back(escapeTags(ok));
            box.mPlainButtons.push_back(ok);
            box.mNumbers.push_back(0);
        }
        box.mOnClosed = [this] {
            if (mSaveLoadedThisRun)
                OFBase::Environment::get().getWindowManager()->pushGuiMode(OFGui::GM_MainMenu);
            else
                OFBase::Environment::get().getStateManager()->endGame();
        };
        ++mMessageBoxCount;
        runOnMainThread([this, box = std::move(box)]() mutable {
            mMessageQueue.push_back(std::move(box));
            updateMessageBoxes();
        });
    }

    void FalloutScripts::showNotice(const std::string& text, double seconds)
    {
        if (text.empty())
            return;
        MessageBox box;
        box.mPlainText = text;
        box.mText = escapeTags(text);
        box.mBody = text;
        if (seconds > 0)
        {
            box.mTimed = true;
            box.mTime = seconds;
        }
        ++mMessageBoxCount;
        runOnMainThread([this, box = std::move(box)]() mutable {
            mMessageQueue.push_back(std::move(box));
            updateMessageBoxes();
        });
    }

    void FalloutScripts::reputationChanged(const FalloutScript::Reputation::Bump& bump)
    {
        // The line under the name of the reputation tells which side went up
        // (a removal has the lines of a loss: sRepPositiveLoss and sRepNegativeLoss)
        const std::string gain = gameSettingText(bump.mLoss ? (bump.mSide == 1 ? "sRepPositiveLoss" : "sRepNegativeLoss")
                                                            : (bump.mSide == 1 ? "sRepPositiveGain" : "sRepNegativeGain"));
        std::string text = bump.mName;
        if (!gain.empty())
            text += (text.empty() ? "" : "\n") + gain;
        if (!text.empty())
        {
            Log(Debug::Info) << "Reputation: " << text;
            // The picture is a setting's, whose default face is very happy (1) or sad (2); the plugins set none. A gain
            // has sRepPositiveGainIcon (happy) or sRepNegativeGainIcon (sad) (0x615C90, 0x615730); a loss on the
            // positive side sRepPositiveLossIcon (sad); one on the negative side sRepNegativeLossIcon (happy) by points
            // (0x615A00), but sRepNegativeGainIcon (sad) by steps (RemoveReputation, 0x6161FE)
            const bool happy = bump.mLoss ? (bump.mSide != 1 && !bump.mStep) : bump.mSide == 1;
            tellPlayer(escapeTags(text), happy ? 1 : 2);
        }
        if (!bump.mLevelChanged)
            return;
        // A side that reached its next level also gets a box, which is named by the levels of both sides
        static constexpr std::array<const char*, 4> levels{ "None", "One", "Two", "Three" };
        const std::string key = std::string("sRepTitlePos") + levels[std::clamp(bump.mPositiveLevel, 0, 3)] + "Neg"
            + levels[std::clamp(bump.mNegativeLevel, 0, 3)];
        const std::string title = gameSettingText(key);
        const std::string description = gameSettingText(key + "Desc");
        if (title.empty() && description.empty())
            return;
        MessageBox box;
        box.mPlainText = title.empty() ? description : description.empty() ? title : title + "\n\n" + description;
        box.mText = escapeTags(box.mPlainText);
        box.mTitle = title;
        box.mBody = description;
        Log(Debug::Info) << "Reputation level: " << key;
        runOnMainThread([this, box = std::move(box)]() mutable {
            // At once when there is no fight and no talk (0x7050D0); else it waits (updateReputationBox)
            const bool waits
                = OFBase::Environment::get().getWorld()->getPlayer().isInCombat() || menuOpen(dialogueMenu);
            mReputationBox = std::move(box);
            if (!waits)
                showReputationBox();
        });
    }

    void FalloutScripts::showReputationBox()
    {
        ++mMessageBoxCount;
        mMessageQueue.push_back(std::move(*mReputationBox));
        mReputationBox.reset();
        updateMessageBoxes();
    }

    void FalloutScripts::updateReputationBox()
    {
        // 0x9439F2-0x943A4B: until there is no fight, no talk, no V.A.T.S. and no menu
        if (mReputationBox && !mVatsOpen && !menuOpen(0)
            && !OFBase::Environment::get().getWorld()->getPlayer().isInCombat())
            showReputationBox();
    }

    void FalloutScripts::updateMessageBoxes()
    {
        OFBase::WindowManager* windows = OFBase::Environment::get().getWindowManager();
        if (windows == nullptr)
            return;
        if (mMessageOpen)
        {
            // The window tells the button once it is closed; a box that went away without one (the game was loaded)
            // picked nothing
            // A box that another part of the game opened in its place (a message of Lua, a question of the menu) was
            // not answered by the player, and the answer that box gets is not ours to take
            const std::uint64_t current = windows->interactiveMessageBoxId();
            bool replaced = false;
            int pressed = -1;
            if (mOpenByLua)
            {
                // Lua draws this box: the button it picks is the answer, and nothing else closes the box
                pressed = mLuaPressed.exchange(-1);
                if (pressed < 0)
                {
                    // A script that gave the boxes back, or that has not said for five seconds that it draws them
                    // (it stopped), leaves the player with no window: the window manager makes one now
                    if (!luaClaimIsFresh(5000))
                    {
                        mOpenByLua = false;
                        {
                            // The window is the manager's from now on: a script that draws the boxes lets go of this
                            // one
                            const std::lock_guard lock(mOpenMessageMutex);
                            if (mOpenMessage)
                                mOpenMessage->mLua = false;
                        }
                        windows->interactiveMessageBox(mOpenBox.mText, mOpenBox.mButtons, false, 0);
                        mOpenBoxId = windows->interactiveMessageBoxId();
                    }
                    return;
                }
            }
            else
            {
                replaced = current != 0 && current != mOpenBoxId;
                pressed = replaced ? -1 : windows->readPressedButton();
                if (!replaced && pressed < 0 && current != 0)
                    return;
            }
            mOpenByLua = false;
            mMessageOpen = false;
            --mMessageBoxCount;
            {
                const std::lock_guard lock(mOpenMessageMutex);
                mOpenMessage.reset();
            }
            const std::function<void()> onClosed = std::exchange(mOpenOnClosed, {});
            if (pressed >= 0 && static_cast<std::size_t>(pressed) < mOpenNumbers.size())
            {
                const int number = mOpenNumbers[static_cast<std::size_t>(pressed)];
                mAnswer.picked(mOpenOwner, number);
                Log(Debug::Info) << "Message button: " << number;
                if (onClosed)
                    onClosed();
            }
            mOpenNumbers.clear();
            mOpenOwner = 0;
        }
        // Another box (the main menu asking something) is not ours to replace
        if (mMessageQueue.empty() || windows->isInteractiveMessageBoxActive())
            return;
        MessageBox box = std::move(mMessageQueue.front());
        mMessageQueue.pop_front();
        // A box with nothing to pick has the button that closes it, and that is the button 0. The executable adds it
        // for a message with the box flag that has no button (ShowMessage, round 12AE) with the literal "OK", in
        // capitals, and not with the word of the setting sOk
        if (box.mButtons.empty())
        {
            box.mButtons.emplace_back("OK");
            box.mPlainButtons.push_back(box.mButtons.back());
            box.mNumbers.push_back(0);
        }
        mOpenNumbers = box.mNumbers;
        mOpenOwner = box.mOwner;
        mOpenOnClosed = std::move(box.mOnClosed);
        // A script that says it draws the boxes (and said it a moment ago) has this one; otherwise the window
        // manager's window is made for it, and a script that draws is told so (OpenMessage::mLua)
        const bool byLua = luaClaimIsFresh(1000);
        {
            OpenMessage open;
            open.mSerial = ++mMessageSerial;
            open.mText = box.mPlainText;
            open.mButtons = box.mPlainButtons;
            open.mForm = box.mForm;
            open.mTitle = box.mTitle;
            open.mBody = box.mBody;
            open.mTimed = box.mTimed;
            open.mTime = box.mTime;
            open.mLua = byLua;
            const std::lock_guard lock(mOpenMessageMutex);
            mOpenMessage = std::move(open);
        }
        mMessageOpen = true;
        if (byLua)
        {
            // The box is Lua's: the window manager makes none, and the button is what Lua presses
            mOpenByLua = true;
            mLuaPressed = -1;
            mOpenBox = std::move(box);
            mOpenBoxId = 0;
            return;
        }
        // The first button has the focus, so that Enter picks it
        windows->interactiveMessageBox(box.mText, box.mButtons, false, 0);
        mOpenBoxId = windows->interactiveMessageBoxId();
    }

    void FalloutScripts::setMessagesDrawnByLua(bool drawn)
    {
        if (drawn)
        {
            mMessagesClaimedAt = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch())
                                     .count();
            ++mMessageClaims;
        }
        else
            mMessageClaims = 0;
        // A box that Lua had open and gave back is made by the window manager in the next frame (updateMessageBoxes)
        mMessagesDrawnByLua = drawn;
    }

    bool FalloutScripts::luaClaimIsFresh(std::int64_t leaseMilliseconds) const
    {
        if (!mMessagesDrawnByLua)
            return false;
        const std::int64_t since
            = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
                  .count()
            - mMessagesClaimedAt.load();
        // A script says it every frame. The claim that it makes when it is loaded is the only one until its first
        // frame, and a world that is loading can take longer than the lease to come to that frame: the boxes that the
        // game opens in its first frames (the items of a pack that are added at the start) were the window manager's
        // for that reason, and are the script's now
        return since < leaseMilliseconds || (mMessageClaims.load() == 1 && since < 30000);
    }

    int FalloutScripts::takeButtonPressed(FalloutScript::FormId owner)
    {
        return mAnswer.take(owner);
    }

    std::optional<FalloutScripts::OpenMessage> FalloutScripts::openMessage() const
    {
        const std::lock_guard lock(mOpenMessageMutex);
        return mOpenMessage;
    }

    bool FalloutScripts::luaMessageOpen() const
    {
        {
            const std::lock_guard lock(mOpenMessageMutex);
            if (mOpenMessage && mOpenMessage->mLua)
                return true;
        }
        const std::int64_t askedAt = mLuaQuestionAt.load();
        if (askedAt == 0)
            return false;
        const std::int64_t since
            = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
                  .count()
            - askedAt;
        return since < 1000;
    }

    bool FalloutScripts::conversationHeld() const
    {
        const std::lock_guard lock(mDialogueMutex);
        return mDialogue.active() && !mDialogue.canLeave();
    }

    void FalloutScripts::setLuaQuestion(bool open)
    {
        mLuaQuestionAt = open
            ? std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
                  .count()
            : 0;
    }

    void FalloutScripts::setLuaEscapeClaim(bool claimed)
    {
        mLuaEscapeAt = claimed
            ? std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
                  .count()
            : 0;
    }

    bool FalloutScripts::luaEscapeClaimed() const
    {
        const std::int64_t claimedAt = mLuaEscapeAt.load();
        if (claimedAt == 0)
            return false;
        const std::int64_t since
            = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
                  .count()
            - claimedAt;
        return since < 1000;
    }

    bool FalloutScripts::pressMessageButton(std::size_t button)
    {
        std::uint32_t serial = 0;
        {
            const std::lock_guard lock(mOpenMessageMutex);
            if (!mOpenMessage || button >= mOpenMessage->mButtons.size())
                return false;
            serial = mOpenMessage->mSerial;
        }
        runOnMainThread([this, button, serial] {
            {
                // A press that waited for the frame is for the box that was open when it was asked for: that box may
                // have been answered since, and another one opened
                const std::lock_guard lock(mOpenMessageMutex);
                if (!mOpenMessage || mOpenMessage->mSerial != serial)
                    return;
            }
            if (mOpenByLua)
            {
                // The answer of a box that Lua draws; the frame takes it (updateMessageBoxes)
                mLuaPressed = static_cast<int>(button);
                return;
            }
            // The box that is open must be the one that was asked for: another one can have taken its place
            OFBase::WindowManager* windows = OFBase::Environment::get().getWindowManager();
            if (windows != nullptr && windows->interactiveMessageBoxId() == mOpenBoxId)
                windows->pressInteractiveMessageBoxButton(button);
        });
        return true;
    }

    void FalloutScripts::setPlayerControl(FalloutScript::PlayerControl control, bool enabled)
    {
        const unsigned bit = 1u << static_cast<std::size_t>(control);
        const unsigned before = enabled ? mControlsOff.fetch_and(~bit) : mControlsOff.fetch_or(bit);
        // The log tells what the scripts changed. The switches are set in any case: a Lua script or a loaded save can
        // have turned one since, and the script asks for the state it names.
        if (((before & bit) == 0) != enabled)
        {
            static constexpr const char* names[]
                = { "movement", "pipboy", "fighting", "point of view", "looking", "rollover", "sneaking" };
            Log(Debug::Info) << "Player controls: " << names[static_cast<std::size_t>(control)]
                             << (enabled ? " on" : " off");
        }
        // The switches of the engine are those of Morrowind: movement is the one that gates every control of the player
        // (it lets the player activate things, fight and open the inventory too, so a call that takes movement alone
        // takes those as well; the scripts of the games always take it with fighting and the Pip-Boy), and the
        // controls that no switch stands for (the Pip-Boy, rollover, sneaking) have nothing to turn yet
        std::vector<std::string_view> switches;
        switch (control)
        {
            case FalloutScript::PlayerControl::Movement:
                switches = { "playercontrols", "playerjumping" };
                break;
            case FalloutScript::PlayerControl::Fighting:
                switches = { "playerfighting", "playermagic" };
                break;
            case FalloutScript::PlayerControl::PointOfView:
                switches = { "playerviewswitch", "vanitymode" };
                break;
            case FalloutScript::PlayerControl::Looking:
                switches = { "playerlooking" };
                break;
            default:
                return;
        }
        runOnMainThread([control, enabled, switches = std::move(switches)] {
            OFBase::InputManager* input = OFBase::Environment::get().getInputManager();
            if (input == nullptr)
                return;
            // Taking looking away turns the player to the front in Morrowind, which would undo the way the player was
            // put to face (a move to a marker turns the player, and the scenes begin with looking taken away)
            OFBase::World* world = OFBase::Environment::get().getWorld();
            OFWorld::Ptr player;
            osg::Vec3f facing;
            if (control == FalloutScript::PlayerControl::Looking && !enabled && world != nullptr)
            {
                player = world->getPlayerPtr();
                if (!player.isEmpty())
                    facing = player.getRefData().getPosition().asRotationVec3();
            }
            for (const std::string_view name : switches)
                input->toggleControlSwitch(name, enabled);
            if (!player.isEmpty())
                world->rotateObject(player, facing);
            // The switches only keep the player from drawing a weapon or readying a spell: one that is already out
            // would go on attacking, so taking fighting away puts it away
            if (control == FalloutScript::PlayerControl::Fighting && !enabled && world != nullptr)
            {
                world->getPlayer().setDrawState(OFMechanics::DrawState::Nothing);
            }
        });
    }

    bool FalloutScripts::menuOpen(int menu)
    {
        const bool message = mMessageBoxCount.load() > 0;
        const bool dialogue = [this] {
            const std::lock_guard lock(mDialogueMutex);
            return mDialogue.active();
        }();
        switch (menu)
        {
            case 0:
            {
                OFBase::WindowManager* windows = OFBase::Environment::get().getWindowManager();
                return message || dialogue || mChargen.menuOpen() || (windows != nullptr && windows->isGuiMode());
            }
            case messageBoxMenu:
                return message;
            case dialogueMenu:
                return dialogue;
            case 1:
                // Any page of the Pip-Boy (0x702680)
                return menuOpen(1003) || menuOpen(1002) || menuOpen(1035) || menuOpen(1061) || menuOpen(1023);
            default:
            {
                // The screens of making a character have the numbers of the menus they stand for
                if (mChargen.menu() == menu)
                    return true;
                // The byte that the `visible` trait of the menu's root tile sets (0xA1F2FC, 0x11F308F)
                const std::lock_guard lock(mMenusMutex);
                return std::any_of(
                    mMenus.begin(), mMenus.end(), [menu](const auto& shown) { return shown.second == menu; });
            }
        }
    }

    void FalloutScripts::noteMenu(const void* key, int number)
    {
        const std::lock_guard lock(mMenusMutex);
        if (number != 0)
            mMenus[key] = number;
        else
            mMenus.erase(key);
    }

    bool FalloutScripts::menuBlockRuns(const FalloutScript::Block& block)
    {
        return block.mNames != FalloutScript::BlockNames::Number || menuOpen(block.mNumber);
    }

    namespace
    {
        /// What the world made an object of: the base of a character, creature or container, else the form it is a
        /// reference to. Unset for an object that is none of those.
        ESM::FormId baseOfObject(const OFWorld::Ptr& ptr)
        {
            if (ptr.getType() == ESM4::Npc::sRecordId)
                return ptr.get<ESM4::Npc>()->mBase->mId;
            if (ptr.getType() == ESM4::Creature::sRecordId)
                return ptr.get<ESM4::Creature>()->mBase->mId;
            if (ptr.getType() == ESM4::Container::sRecordId)
                return ptr.get<ESM4::Container>()->mBase->mId;
            // getRefId gives a copy: the pointer into it needs the copy to stay alive
            const ESM::RefId id = ptr.getCellRef().getRefId();
            if (const ESM::FormId* placed = id.getIf<ESM::FormId>())
                return *placed;
            return ESM::FormId();
        }

        /// The record that a character or creature takes something from, which is the first of its templates that does
        /// not: the flag says what is taken. Null when a template is not a record of the same kind (a levelled list
        /// of characters), which can not be followed here.
        template <class Record>
        const Record* templateOwner(const OFWorld::ESMStore& store, const Record* record, std::uint16_t flag)
        {
            // A chain of templates that is longer is a cycle or a mistake (the limit of the model and the worn armor)
            constexpr int maxTemplateDepth = 16;
            for (int step = 0; record != nullptr && record->takesFromTemplate(flag); ++step)
            {
                if (record->mBaseTemplate.isZeroOrUnset() || step >= maxTemplateDepth)
                    return nullptr;
                record = store.get<Record>().search(record->mBaseTemplate);
            }
            return record;
        }

        /// The record that has what a flag of the template says a character takes from its template (its stats, its
        /// inventory, its AI data): the end of its chain of templates. A levelled list in the place of a template gives
        /// one of its characters, the one that the cell shows for this reference (the chain is followed with the seed
        /// of the reference, as for the level). The record itself when the chain ends without a record that has them.
        const ESM4::Npc& templateRecordOf(const OFWorld::ESMStore& store, const ESM4::Npc& npc, std::uint16_t flag,
            std::uint32_t seed, const ESM4::SpawnRoll& roll = ESM4::SpawnRoll{ OFClass::ESM4Impl::sDefaultLevel, 0 })
        {
            const OFClass::StoreWornArmorSource source(store);
            const ESM4::Npc* owner = ESM4::templateOwner(
                ESM4::templateChain(source, npc, roll.mLevel, seed, nullptr, roll.mLevelMod), flag);
            return owner != nullptr ? *owner : npc;
        }

        /// As above, for a creature
        const ESM4::Creature& templateRecordOf(const OFWorld::ESMStore& store, const ESM4::Creature& creature,
            std::uint16_t flag, std::uint32_t seed,
            const ESM4::SpawnRoll& roll = ESM4::SpawnRoll{ OFClass::ESM4Impl::sDefaultLevel, 0 })
        {
            const OFClass::StoreCreatureSource source(store);
            const ESM4::Creature* owner = ESM4::creatureTemplateOwner(
                ESM4::creatureTemplateChain(source, creature, roll.mLevel, seed, roll.mLevelMod), flag);
            return owner != nullptr ? *owner : creature;
        }

        /// The level and level modifier that the levelled lists of an actor are rolled for: those of its placement
        /// when scripts placed it (PlaceLeveledActorAtMe), else the level the cells use
        ESM4::SpawnRoll rollOf(FalloutScript::FormId reference)
        {
            return ESM4::spawnRollOf(ESM::FormId::fromUint32(reference), OFClass::ESM4Impl::sDefaultLevel);
        }

        /// The record that has the stats of a character
        template <class Record>
        const Record& statsRecordOf(
            const OFWorld::ESMStore& store, const Record& record, std::uint32_t seed, const ESM4::SpawnRoll& roll)
        {
            return templateRecordOf(store, record, Record::Template_UseStats, seed, roll);
        }

        /// The local number, in the first master, of the weapon "Fists" of both games, which the executables take for a
        /// blow that has no weapon
        constexpr FalloutScript::FormId fistsNumber = 0x1F4;

        /// The attributes of DATA, which are the actor values from strength to luck
        void addAttributes(std::vector<std::pair<int, double>>& values, const ESM4::FalloutStats& stats)
        {
            for (std::size_t i = 0; i < stats.mAttributes.size(); ++i)
                values.emplace_back(FalloutScript::ActorValue::strength + static_cast<int>(i), stats.mAttributes[i]);
        }

        /// What ACBS says: the speed and the karma
        void addConfig(std::vector<std::pair<int, double>>& values, const ESM4::ActorBaseConfig& config)
        {
            if (config.fo3.speedMultiplier > 0)
                values.emplace_back(FalloutScript::ActorValue::speedMult, config.fo3.speedMultiplier);
            values.emplace_back(FalloutScript::ActorValue::karma, config.fo3.karma);
        }
    }

    FalloutScript::FormId FalloutScripts::scriptOf(const OFWorld::Ptr& ptr, FalloutScript::FormId reference)
    {
        const FalloutScript::FormId own = ptr.getClass().getFalloutScript(ptr);
        ESM::FormId base;
        if (!baseOf(reference, base) || base.isZeroOrUnset())
            return own;
        const auto scriptIdOf = [](const auto* record) -> FalloutScript::FormId {
            return record == nullptr ? 0 : numberOf(record->mScriptId);
        };
        // A record that takes its script from a template has the script of the template, and none when the template
        // can not be followed (it is a levelled list of characters)
        if (const ESM4::Npc* npc = mStore.get<ESM4::Npc>().search(base))
        {
            if (!npc->takesFromTemplate(ESM4::Npc::Template_UseScript))
                return own;
            return scriptIdOf(templateOwner(mStore, npc, ESM4::Npc::Template_UseScript));
        }
        if (const ESM4::Creature* creature = mStore.get<ESM4::Creature>().search(base))
        {
            if (!creature->takesFromTemplate(ESM4::Creature::Template_UseScript))
                return own;
            return scriptIdOf(templateOwner(mStore, creature, ESM4::Creature::Template_UseScript));
        }
        return own;
    }

    bool FalloutScripts::baseOf(FalloutScript::FormId reference, ESM::FormId& base)
    {
        base = ESM::FormId();
        // An object that PlaceAtMe asked for is of the base it was asked for, before and after the world makes it
        {
            const std::lock_guard lock(mMadeMutex);
            if (const auto asked = mMadeBases.find(reference); asked != mMadeBases.end())
            {
                base = ESM::FormId::fromUint32(asked->second);
                return true;
            }
        }
        if (reference == mPlayer)
        {
            // The record of PlayerRef names the character that the player is; without it that is form 7 of the same
            // plugin, which is where the games keep it
            if (const ESM4::ActorCharacter* record
                = mStore.get<ESM4::ActorCharacter>().search(ESM::FormId::fromUint32(reference)))
                base = OFWorld::placedActorBaseOf(mStore, *record);
            else
                base = ESM::FormId::fromUint32((reference & 0xFF000000u) | 0x7u);
            return true;
        }
        // The records of the content files say what a reference is, whether or not its cell is loaded and from any
        // thread: the objects of the loaded cells are for the thread of the frame
        const ESM::FormId form = ESM::FormId::fromUint32(reference);
        if (form.isZeroOrUnset())
            return true;
        // A levelled list in the place of the base of a character or creature stands for the one it gives, as in the
        // cell
        if (const ESM4::ActorCharacter* character = mStore.get<ESM4::ActorCharacter>().search(form))
            base = OFWorld::placedActorBaseOf(mStore, *character);
        else if (const ESM4::ActorCreature* creature = mStore.get<ESM4::ActorCreature>().search(form))
            base = OFWorld::placedActorBaseOf(mStore, *creature);
        else if (const ESM4::Reference* object = mStore.get<ESM4::Reference>().search(form))
            base = object->mBaseObj;
        else
        {
            // Made while the game runs: only the world knows it, and only the thread of the frame may ask
            if (std::this_thread::get_id() != mMainThread)
                return false;
            const OFWorld::Ptr ptr = findReference(reference);
            if (ptr.isEmpty())
                return false;
            base = baseOfObject(ptr);
        }
        return true;
    }

    namespace
    {
        // What a levelled list gave goes with the first entry of the same item, or after the rest
        void addGiven(
            std::vector<std::pair<FalloutScript::FormId, int>>& items, FalloutScript::FormId piece, std::int64_t copies)
        {
            const auto count = static_cast<std::int32_t>(std::min<std::int64_t>(copies, 0x7FFFFFFF));
            const auto listed
                = std::find_if(items.begin(), items.end(), [piece](const auto& item) { return item.first == piece; });
            if (listed == items.end())
                items.emplace_back(piece, count);
            else
                listed->second = static_cast<std::int32_t>(
                    std::min<std::int64_t>(std::int64_t(listed->second) + count, 0x7FFFFFFF));
        }
    }

    bool FalloutScripts::initialItems(
        FalloutScript::FormId holder, std::vector<std::pair<FalloutScript::FormId, int>>& items)
    {
        std::vector<std::pair<FalloutScript::FormId, int>> given;
        if (!containerItems(holder, items, given))
            return false;
        for (const auto& [piece, count] : given)
            addGiven(items, piece, count);
        return true;
    }

    std::vector<FalloutScript::FormId> FalloutScripts::baseContainerItems(FalloutScript::FormId holder)
    {
        std::vector<std::pair<FalloutScript::FormId, int>> listed;
        std::vector<std::pair<FalloutScript::FormId, int>> given;
        std::vector<FalloutScript::FormId> items;
        if (!containerItems(holder, listed, given))
            return items;
        for (const auto& [item, count] : listed)
            if (std::none_of(given.begin(), given.end(), [item](const auto& piece) { return piece.first == item; }))
                items.push_back(item);
        return items;
    }

    bool FalloutScripts::containerItems(FalloutScript::FormId holder,
        std::vector<std::pair<FalloutScript::FormId, int>>& items,
        std::vector<std::pair<FalloutScript::FormId, int>>& given)
    {
        // The player starts with nothing; what the player carries is for the inventory of the game
        if (holder == mPlayer)
            return true;
        ESM::FormId base;
        if (!baseOf(holder, base))
            return false;
        // A levelled list among the entries is not an item: what it gives is added below
        const auto take = [this, &items](const std::vector<ESM4::InventoryItem>& inventory) {
            for (const ESM4::InventoryItem& item : inventory)
                if (mStore.get<ESM4::LevelledItem>().search(ESM::FormId::fromUint32(item.item)) == nullptr)
                    items.emplace_back(item.item, static_cast<std::int32_t>(item.count));
        };
        const auto give
            = [&given](FalloutScript::FormId piece, std::uint32_t copies) { addGiven(given, piece, copies); };
        if (base.isZeroOrUnset())
            return true;
        // A placed actor is rolled for the level it was placed at, and an inventory that was rebuilt is rolled again
        const ESM4::SpawnRoll roll = rollOf(holder);
        const std::uint32_t seed = OFClass::ESM4Impl::actorSeed(ESM::FormId::fromUint32(holder), base);
        const std::uint32_t itemSeed = seed + inventoryGeneration(holder) * 2246822519u;
        if (const ESM4::Npc* npc = mStore.get<ESM4::Npc>().search(base))
        {
            // The inventory is the one of the record that has it: a template that a levelled list of characters gives
            // is followed with the seed of the reference, as the armor the character is shown wearing is
            take(templateRecordOf(mStore, *npc, ESM4::Npc::Template_UseInventory, seed, roll).mInventory);
            // What the levelled lists of the inventory give is carried as well, as many of each as they gave: armor,
            // whether the character can wear it or not (what is worn is for startingArmor to say), and weapons,
            // ammunition and the rest. The pieces that the inventory lists itself are in it already.
            if (npc->mIsFONV)
            {
                const OFClass::StoreWornArmorSource source(mStore);
                const ESM4::CharacterArmor given
                    = ESM4::characterArmor(source, *npc, roll.mLevel, seed, nullptr, roll.mLevelMod, itemSeed);
                for (const ESM4::ListedArmor& piece : given.mFromLists)
                    give(numberOf(piece.mArmor->mId), piece.mCount);
                for (const ESM4::ListedItem& item : given.mOtherFromLists)
                    if (const FalloutScript::FormId form = numberOf(item.mItem); form != 0)
                        give(form, item.mCount);
            }
        }
        else if (const ESM4::Creature* creature = mStore.get<ESM4::Creature>().search(base))
        {
            const std::vector<ESM4::InventoryItem>& inventory
                = templateRecordOf(mStore, *creature, ESM4::Creature::Template_UseInventory, seed, roll)
                      .mInventory;
            take(inventory);
            const OFClass::StoreWornArmorSource source(mStore);
            const ESM4::CharacterArmor given
                = ESM4::inventoryArmor(source, inventory, roll.mLevel, itemSeed);
            for (const ESM4::ListedArmor& piece : given.mFromLists)
                give(numberOf(piece.mArmor->mId), piece.mCount);
            for (const ESM4::ListedItem& item : given.mOtherFromLists)
                if (const FalloutScript::FormId form = numberOf(item.mItem); form != 0)
                    give(form, item.mCount);
        }
        else if (const ESM4::Container* container = mStore.get<ESM4::Container>().search(base))
        {
            // The contents of a container are the same: a list gives what it gives, once
            take(container->mInventory);
            const OFClass::StoreWornArmorSource source(mStore);
            const ESM4::CharacterArmor given
                = ESM4::inventoryArmor(source, container->mInventory, roll.mLevel, itemSeed);
            for (const ESM4::ListedArmor& piece : given.mFromLists)
                give(numberOf(piece.mArmor->mId), piece.mCount);
            for (const ESM4::ListedItem& item : given.mOtherFromLists)
                if (const FalloutScript::FormId form = numberOf(item.mItem); form != 0)
                    give(form, item.mCount);
        }
        return true;
    }

    bool FalloutScripts::itemInfo(FalloutScript::FormId item, FalloutScript::ItemInfo& info)
    {
        const ESM::RefId id = refId(item);
        info = FalloutScript::ItemInfo();
        // NV vfunc 0x94 (0x401190): the quest item flag 0x400 of the record
        const auto quest = [&info](std::uint32_t flags) {
            info.mQuestItem = (flags & ESM4::Rec_Persistent) != 0;
            return true;
        };
        if (const ESM4::Weapon* weapon = mStore.get<ESM4::Weapon>().search(id))
        {
            info.mKind = FalloutScript::ItemKind::Weapon;
            info.mAnimationType = weapon->mHasGameData ? weapon->mGame.mAnimationType : 0;
            info.mWeight = weapon->mData.weight;
            info.mHealth = weapon->mData.health;
            return quest(weapon->mFlags);
        }
        if (const ESM4::Armor* armor = mStore.get<ESM4::Armor>().search(id))
        {
            info.mKind = FalloutScript::ItemKind::Armor;
            info.mSlots = armor->mArmorFlags;
            info.mPowerArmor = (armor->mGeneralFlags & ESM4::Armor::FO3_PowerArmor) != 0;
            info.mNonPlayable = (armor->mGeneralFlags & ESM4::Armor::FO3_NonPlayable) != 0;
            info.mGeneralFlags = static_cast<std::uint8_t>(armor->mGeneralFlags);
            // The rating of a piece is a whole number: the executables cut the fraction off (a rating of 45.5 is 45)
            info.mRating = armor->mHasRating ? std::trunc(armor->mRating) : 0.0;
            info.mThreshold = armor->mDamageThreshold;
            info.mWeight = armor->mData.weight;
            info.mHealth = armor->mData.health;
            return quest(armor->mFlags);
        }
        if (const ESM4::Ammunition* ammo = mStore.get<ESM4::Ammunition>().search(id))
        {
            info.mKind = FalloutScript::ItemKind::Ammo;
            // Ammunition weighs only in the hardcore mode (FalloutNV.exe 0x48EBC0)
            info.mWeight = FalloutScript::carriedAmmoWeight(hardcoreMode(), ammo->mData.mWeight);
            return quest(ammo->mFlags);
        }
        if (const ESM4::Potion* potion = mStore.get<ESM4::Potion>().search(id))
        {
            info.mKind = FalloutScript::ItemKind::Aid;
            info.mWeight = potion->mData.weight;
            return quest(potion->mFlags);
        }
        if (const ESM4::MiscItem* misc = mStore.get<ESM4::MiscItem>().search(id))
        {
            info.mWeight = misc->mData.weight;
            return quest(misc->mFlags);
        }
        if (const ESM4::Book* book = mStore.get<ESM4::Book>().search(id))
        {
            info.mWeight = book->mData.weight;
            return quest(book->mFlags);
        }
        if (const ESM4::Ingredient* ingredient = mStore.get<ESM4::Ingredient>().search(id))
        {
            info.mWeight = ingredient->mData.weight;
            return quest(ingredient->mFlags);
        }
        if (const ESM4::ItemMod* mod = mStore.get<ESM4::ItemMod>().search(id))
        {
            info.mWeight = mod->mData.mWeight;
            return quest(mod->mFlags);
        }
        if (const ESM4::Key* key = mStore.get<ESM4::Key>().search(id))
        {
            info.mWeight = key->mData.weight;
            return quest(key->mFlags);
        }
        if (const ESM4::Light* light = mStore.get<ESM4::Light>().search(id))
        {
            info.mWeight = light->mData.weight;
            return quest(light->mFlags);
        }
        if (const ESM4::Note* note = mStore.get<ESM4::Note>().search(id))
            return quest(note->mFlags);
        return false;
    }

    bool FalloutScripts::startingArmor(FalloutScript::FormId actor, std::vector<FalloutScript::FormId>& armor)
    {
        // The player starts with nothing (see initialItems)
        if (actor == mPlayer)
            return true;
        ESM::FormId base;
        if (!baseOf(actor, base))
            return false;
        if (base.isZeroOrUnset())
            return true;
        const ESM4::Npc* npc = mStore.get<ESM4::Npc>().search(base);
        if (npc == nullptr || !npc->mIsFONV)
            return true;
        // What the character is shown wearing: the armor of its inventory and of the lists in it, chosen with the seed
        // of the reference and the level that the cell uses, of which the pieces that show are worn (one that covers
        // no part of the body, or has no model for its sex, is not)
        const ESM4::SpawnRoll roll = rollOf(actor);
        const std::uint32_t seed = OFClass::ESM4Impl::actorSeed(ESM::FormId::fromUint32(actor), base);
        const std::uint32_t itemSeed = seed + inventoryGeneration(actor) * 2246822519u;
        const OFClass::StoreWornArmorSource source(mStore);
        const auto chain = ESM4::templateChain(source, *npc, roll.mLevel, seed, nullptr, roll.mLevelMod);
        const ESM4::Npc* traitsOwner = ESM4::templateOwner(chain, ESM4::Npc::Template_UseTraits);
        if (traitsOwner == nullptr)
            traitsOwner = npc;
        const bool female = (traitsOwner->mBaseConfig.fo3.flags & ESM4::Npc::FO3_Female) != 0;
        const ESM4::WornPieces worn = ESM4::wornPieces(
            ESM4::wornArmor(source, *npc, roll.mLevel, seed, nullptr, roll.mLevelMod, itemSeed), female);
        for (const ESM4::WornPiece& piece : worn.mPieces)
            armor.push_back(numberOf(piece.mArmor->mId));
        return true;
    }

    FalloutScript::FormId FalloutScripts::itemScript(FalloutScript::FormId item)
    {
        const ESM::RefId id = refId(item);
        const auto scriptOfRecord
            = [](const auto* record) { return record == nullptr ? 0 : numberOf(record->mScriptId); };
        if (const ESM4::Weapon* weapon = mStore.get<ESM4::Weapon>().search(id))
            return scriptOfRecord(weapon);
        if (const ESM4::Armor* armor = mStore.get<ESM4::Armor>().search(id))
            return scriptOfRecord(armor);
        if (const ESM4::Ammunition* ammo = mStore.get<ESM4::Ammunition>().search(id))
            return numberOf(ammo->mScript);
        if (const ESM4::Potion* potion = mStore.get<ESM4::Potion>().search(id))
            return scriptOfRecord(potion);
        if (const ESM4::MiscItem* misc = mStore.get<ESM4::MiscItem>().search(id))
            return scriptOfRecord(misc);
        if (const ESM4::Book* book = mStore.get<ESM4::Book>().search(id))
            return scriptOfRecord(book);
        if (const ESM4::Ingredient* ingredient = mStore.get<ESM4::Ingredient>().search(id))
            return scriptOfRecord(ingredient);
        if (const ESM4::ItemMod* mod = mStore.get<ESM4::ItemMod>().search(id))
            return scriptOfRecord(mod);
        return 0;
    }

    void FalloutScripts::raiseItemEvents()
    {
        namespace BlockType = FalloutScript::BlockType;
        const auto raise = [this](FalloutScript::FormId item, FalloutScript::FormId holder, std::uint32_t copy,
                               std::uint16_t blockType) {
            const FalloutScript::FormId script = itemScript(item);
            if (script == 0)
                return;
            mItemHolders[item] = holder;
            // A block that names a container is for that container, or for a character made from that record
            FalloutScript::FormId base = 0;
            baseFormOf(holder, base);
            mObjects.runCopy(copy, item, script, blockType, holder, [holder, base](const FalloutScript::Block& block) {
                return block.mNames != FalloutScript::BlockNames::Form || block.mForm == holder || block.mForm == base;
            });
        };
        // Both lists are taken before a block runs, so that what the blocks do (an OnAdd that equips the item) is told
        // at the next frame and not in this one
        const std::vector<FalloutScript::Equipment::WornChange> worn = mEquipment.takeChanges();
        const std::vector<FalloutScript::ActorState::ItemChange> added = mActors.takeChanges();
        // A script takes items away without a drop (RemoveItem): the OnDrop blocks run when something is dropped
        for (const FalloutScript::ActorState::ItemChange& change : added)
        {
            for (const std::uint32_t copy : change.mScripts)
                raise(change.mItem, change.mHolder, copy, BlockType::OnAdd);
            if (change.mHolder == mPlayer)
                noteChallengeAcquired(change.mItem, change.mCount);
        }
        for (const FalloutScript::Equipment::WornChange& change : worn)
            raise(change.mItem, change.mActor,
                change.mScript != 0 ? change.mScript : mActors.scriptOn(change.mActor, change.mItem),
                change.mWorn ? BlockType::OnEquip : BlockType::OnUnequip);
        for (const std::uint32_t copy : mActors.takeGone())
            mObjects.forgetCopy(copy);
    }

    bool FalloutScripts::pickUp(const OFWorld::Ptr& item, const OFWorld::Ptr& actor)
    {
        const FalloutScript::FormId reference = referenceOf(item);
        const FalloutScript::FormId holder
            = actor == OFBase::Environment::get().getWorld()->getPlayerPtr() ? mPlayer : referenceOf(actor);
        ESM::FormId base;
        if (reference == 0 || holder == 0 || !baseOf(reference, base) || base.isZeroOrUnset())
            return false;
        const FalloutScript::FormId form = numberOf(base);
        FalloutScript::ItemInfo info;
        if (!itemInfo(form, info))
            return false;
        // A weapon or armor lying in the world is as worn as it was when it was dropped (or placed)
        if (itemScript(form) != 0)
            mObjects.referenceToCopy(reference, mActors.giveMoved(form), form);
        mActors.addItem(holder, form, std::max(item.getCellRef().getCount(), 1), mReferenceState.condition(reference),
            mReferenceState.mods(reference));
        setDisabled(reference, true);
        if (holder == mPlayer && mLaw)
            mLaw->pickedUp(reference, form, std::max(item.getCellRef().getCount(), 1));
        return true;
    }

    bool FalloutScripts::givePlayerItem(FalloutScript::FormId item, int count)
    {
        FalloutScript::ItemInfo info;
        if (mPlayer == 0 || count <= 0 || !itemInfo(item, info))
            return false;
        mActors.addItem(mPlayer, item, count);
        return true;
    }

    double FalloutScripts::gameSettingValue(std::string_view name)
    {
        const std::lock_guard lock(mDerivedSettingsMutex);
        const std::map<std::string, double>& settings = gameSettingValues();
        std::string key = Misc::StringUtils::lowerCase(name);
        const auto found = settings.find(key);
        if (found != settings.end())
            return found->second;
        if (mMissingSettings.insert(std::move(key)).second)
            Log(Debug::Error) << "Game setting " << name
                              << " is in neither the plugins nor the executable of the game: 0 is used";
        return 0.0;
    }

    double FalloutScripts::gameSettingOr(std::string_view name, double fallback)
    {
        const std::lock_guard lock(mDerivedSettingsMutex);
        const std::map<std::string, double>& settings = gameSettingValues();
        const auto found = settings.find(Misc::StringUtils::lowerCase(name));
        return found != settings.end() ? found->second : fallback;
    }

    void FalloutScripts::setExecutableNumbers(std::map<std::string, double> numbers)
    {
        const std::lock_guard lock(mDerivedSettingsMutex);
        mExecutableNumbers = std::move(numbers);
        // The settings by name are made again with the defaults of the executable under those of the plugins
        mGameSettingValues.reset();
        mMissingSettings.clear();
    }

    bool FalloutScripts::detects(FalloutScript::FormId viewer, FalloutScript::FormId target)
    {
        if (viewer == 0 || target == 0 || mActors.isDead(viewer) || mActors.isDead(target)
            || mCombat.unconscious(viewer))
            return false;
        // Whoever fights the target knows where it is
        if (mCombat.target(viewer) == target)
            return true;
        // In the world the games' equation says; otherwise (a reference that is not in a loaded cell) the distance does
        if (std::this_thread::get_id() == mMainThread)
        {
            const OFWorld::Ptr watcher = findReference(viewer);
            const OFWorld::Ptr seen = findReference(target);
            if (!watcher.isEmpty() && watcher.isInCell() && !seen.isEmpty() && seen.isInCell())
                return sightOf(watcher, seen) == FalloutScript::Detection::Sighting::Seen;
        }
        double apart = 0;
        return distance(viewer, target, apart) && apart <= sightDistance();
    }

    double FalloutScripts::sightDistance()
    {
        // The games work how far a character sees from the sneak of the target and the light, which nothing here knows
        // yet: they stop looking for a sneaking one at fSneakMaxDistance
        constexpr double defaultDistance = 2500.0;
        const std::lock_guard lock(mDerivedSettingsMutex);
        const std::map<std::string, double>& settings = gameSettingValues();
        const auto found = settings.find("fsneakmaxdistance");
        return found != settings.end() && found->second > 0 ? found->second : defaultDistance;
    }

    std::optional<std::uint32_t> FalloutScripts::baseDataFlags(FalloutScript::FormId actor)
    {
        ESM::FormId base;
        if (actor == 0 || !baseOf(actor, base) || base.isZeroOrUnset())
            return std::nullopt;
        // The flags are part of the base data, which a template can give (a levelled list of characters gives the one
        // that the cell shows for this reference)
        const std::uint32_t seed = OFClass::ESM4Impl::actorSeed(ESM::FormId::fromUint32(actor), base);
        if (const ESM4::Npc* npc = mStore.get<ESM4::Npc>().search(base))
            return templateRecordOf(mStore, *npc, ESM4::Npc::Template_UseBaseData, seed, rollOf(actor))
                .mBaseConfig.fo3.flags;
        if (const ESM4::Creature* creature = mStore.get<ESM4::Creature>().search(base))
            return templateRecordOf(mStore, *creature, ESM4::Creature::Template_UseBaseData, seed, rollOf(actor))
                .mBaseConfig.fo3.flags;
        return std::nullopt;
    }

    bool FalloutScripts::essentialByRecord(FalloutScript::FormId actor)
    {
        if (actor == mPlayer)
            return false;
        const std::optional<std::uint32_t> flags = baseDataFlags(actor);
        return flags && (*flags & ESM4::Npc::FO3_Essential) != 0;
    }

    bool FalloutScripts::guardedFromKill(FalloutScript::FormId actor)
    {
        // NV 0x8BD700: the base data's flag 0x80000000 (0x47C7F0); then a creature (vfunc 0x21C, 0x8D0360) is kept
        // only as a ghost (0x8ACE90, what GetIsGhost reads), a character as a ghost or a child (vfunc 0x1A0 with 0)
        const std::optional<std::uint32_t> flags = baseDataFlags(actor);
        if (flags && (*flags & 0x80000000u) != 0)
            return true;
        if (mObjectState.ghost(actor))
            return true;
        FalloutScript::ActorTraits traits;
        return traitsOf(actor, traits) && !traits.mCreature && traits.mChild;
    }

    bool FalloutScripts::respawnsAsRecord(const ESM4::Npc& record, FalloutScript::FormId reference)
    {
        if (!record.mIsFONV)
            return false;
        // The seed and the roll are those of essentialByRecord: a levelled list of characters gives the one that the
        // cell shows for this reference
        const std::uint32_t seed = OFClass::ESM4Impl::actorSeed(ESM::FormId::fromUint32(reference), record.mId);
        return (templateRecordOf(mStore, record, ESM4::Npc::Template_UseBaseData, seed, rollOf(reference))
                       .mBaseConfig.fo3.flags
                   & ESM4::Npc::FO3_Respawn)
            != 0;
    }

    bool FalloutScripts::respawnsAsRecord(const ESM4::Creature& record, FalloutScript::FormId reference)
    {
        if (!record.mIsFONV)
            return false;
        const std::uint32_t seed = OFClass::ESM4Impl::actorSeed(ESM::FormId::fromUint32(reference), record.mId);
        return (templateRecordOf(mStore, record, ESM4::Creature::Template_UseBaseData, seed, rollOf(reference))
                       .mBaseConfig.fo3.flags
                   & ESM4::Creature::FO3_Respawn)
            != 0;
    }

    std::optional<FalloutScript::CombatState::Relation> FalloutScripts::recordedRelation(
        FalloutScript::FormId first, FalloutScript::FormId second)
    {
        using Relation = FalloutScript::CombatState::Relation;
        // What the faction says about the other: the reaction of its members to a fight that involves it
        const auto reactionOf
            = [this](FalloutScript::FormId from, FalloutScript::FormId to) -> std::optional<Relation> {
            const ESM4::Faction* faction = mStore.get<ESM4::Faction>().search(refId(from));
            if (faction == nullptr)
                return std::nullopt;
            const ESM::FormId target = ESM::FormId::fromUint32(to);
            for (const ESM4::Faction::Relation& relation : faction->mRelations)
            {
                if (relation.mTarget != target)
                    continue;
                switch (relation.mGroupCombatReaction)
                {
                    case ESM4::Faction::Reaction_Enemy:
                        return Relation::Enemy;
                    case ESM4::Faction::Reaction_Ally:
                        return Relation::Ally;
                    case ESM4::Faction::Reaction_Friend:
                        return Relation::Friend;
                    default:
                        return Relation::Neutral;
                }
            }
            return std::nullopt;
        };
        // The record of a faction says how it stands to the other, not the other way round
        return reactionOf(first, second);
    }

    FalloutScript::WeaponDamage FalloutScripts::describeWeapon(
        FalloutScript::FormId weapon, FalloutScript::FormId attacker, int condition, int mods)
    {
        namespace AV = FalloutScript::ActorValue;
        FalloutScript::WeaponDamage damage;
        // The copy in the hands does as much as its condition lets it (a weapon that is not in the hands is whole) and has
        // the mods that are installed in it
        if (condition < 0 && weapon != 0 && attacker != 0)
        {
            condition = mEquipment.equippedCondition(attacker, weapon);
            mods = mEquipment.equippedMods(attacker, weapon);
        }
        if (condition >= 0)
            damage.mCondition = FalloutScript::conditionShare(condition);
        const ESM4::Weapon* record = weapon != 0 ? mStore.get<ESM4::Weapon>().search(refId(weapon)) : nullptr;
        // The skill of the hands is unarmed
        int skill = AV::lastSkill;
        if (record == nullptr)
        {
            // Bare hands are the weapon "Fists" of the files (form 0x1F4), which the executables take for a blow that
            // has no weapon. A file without it: a point and the strength bonus.
            damage.mDamage = 1;
            damage.mMelee = true;
            // A creature fights with the attack of its record, and its combat skill is its skill
            ESM::FormId base;
            if (attacker != 0 && baseOf(attacker, base) && !base.isZeroOrUnset())
                if (const ESM4::Creature* creature = mStore.get<ESM4::Creature>().search(base))
                {
                    const ESM4::FalloutStats& stats = statsRecordOf(mStore, *creature,
                        OFClass::ESM4Impl::actorSeed(ESM::FormId::fromUint32(attacker), base), rollOf(attacker))
                                                          .mFalloutStats;
                    if (stats.mKnown)
                    {
                        damage.mDamage = std::max<double>(stats.mDamage, 1.0);
                        damage.mSkill = stats.mCombatSkill;
                        return damage;
                    }
                }
            record = mStore.get<ESM4::Weapon>().search(refId(masterForm(fistsNumber)));
        }
        if (record != nullptr)
        {
            damage.mDamage = record->mData.damage;
            // The mods add to the damage of the record, and the one of the effect 12 multiplies the sum (FalloutNV.exe
            // 0x645380, Mac round 12AX R3b)
            if (mods != 0)
            {
                FalloutScript::ItemMods::Slots slots;
                if (modSlotsOf(weapon, slots))
                {
                    if (const std::optional<double> added
                        = FalloutScript::ItemMods::installedValue(mods, slots, FalloutScript::ItemMods::Damage))
                        damage.mDamage += *added;
                    if (FalloutScript::ItemMods::installedValue(mods, slots, FalloutScript::ItemMods::DamageMultiplied))
                        damage.mDamage *= 1.3;
                }
            }
            if (record->mHasCritical)
            {
                damage.mCriticalDamage = record->mCritical.mDamage;
                damage.mCriticalChanceMultiplier = record->mCritical.mChanceMultiplier;
            }
            if (record->mHasGameData)
            {
                damage.mMelee = record->mGame.mAnimationType <= ESM4::Weapon::GameData::Melee2Hand;
                skill = static_cast<int>(record->mGame.mSkill);
            }
            else
                skill = -1;
        }
        if (attacker != 0 && skill >= AV::firstSkill && skill <= AV::lastSkill)
            damage.mSkill = mActorValues.current(attacker, skill);
        return damage;
    }

    double FalloutScripts::weaponCardDamage(FalloutScript::FormId weapon, int condition, int mods)
    {
        // A shot with no armor in the way and no critical hit; the perks of the player work on it as they do in a fight
        const FalloutScript::WeaponDamage blow = describeWeapon(weapon, mPlayer, condition, mods);
        const FalloutScript::PerkEngine::Context context{ 0, weapon };
        if (mGame != FalloutScript::Game::NewVegas)
        {
            // The card of Fallout 3 shows the damage of the weapon at its condition (the settings of the guns and of the
            // melee weapons, as in a fight), and not the skill of the player. The perks change the damage of the weapon
            // when the blow is built, before the condition takes its share, as in strike()
            const double built = mPerks.apply(FalloutScript::EntryPoint::weaponDamage, mPlayer, blow.mDamage, context);
            return std::max(
                std::max(built, 0.0) * FalloutScript::Damage::conditionFactor(damageSettings(), blow), 0.0);
        }
        const double dealt
            = FalloutScript::Damage::resolve(damageSettings(), blow, 0.0, 0.0, FalloutScript::Defense(), 100.0).mDamage;
        return std::max(mPerks.apply(FalloutScript::EntryPoint::weaponDamage, mPlayer, dealt, context), 0.0);
    }

    bool FalloutScripts::weaponTakesAmmo(const ESM4::Weapon& weapon, FalloutScript::FormId ammo)
    {
        if (ammo == 0 || weapon.mAmmo.isZeroOrUnset())
            return false;
        if (weapon.mAmmo.toUint32() == ammo)
            return true;
        const ESM4::FormIdList* list = mStore.get<ESM4::FormIdList>().search(weapon.mAmmo);
        return list != nullptr
            && std::any_of(list->mObjects.begin(), list->mObjects.end(),
                [ammo](const ESM::FormId& object) { return object.toUint32() == ammo; });
    }

    FalloutScript::FormId FalloutScripts::ammoOfWeapon(const ESM4::Weapon& weapon, FalloutScript::FormId holder)
    {
        const FalloutScript::FormId chosen = holder != 0 ? mEquipment.ammo(holder) : 0;
        if (weaponTakesAmmo(weapon, chosen))
            return chosen;
        if (mStore.get<ESM4::Ammunition>().search(weapon.mAmmo) != nullptr)
            return weapon.mAmmo.toUint32();
        const ESM4::FormIdList* list = mStore.get<ESM4::FormIdList>().search(weapon.mAmmo);
        if (list == nullptr)
            return 0;
        FalloutScript::FormId first = 0;
        for (const ESM::FormId& object : list->mObjects)
        {
            const FalloutScript::FormId candidate = object.toUint32();
            if (first == 0)
                first = candidate;
            if (holder != 0 && mActors.itemCount(holder, candidate) > 0)
                return candidate;
        }
        return first;
    }

    double FalloutScripts::carriedWeight(double unit, bool packRat)
    {
        if (packRat && unit > 0 && unit <= gameSettingValue("fPackRatThreshold"))
            return unit * gameSettingValue("fPackRatModifier");
        return unit;
    }

    FalloutScripts::StrikeResult FalloutScripts::strike(FalloutScript::FormId attacker, FalloutScript::FormId victim,
        FalloutScript::FormId weapon, int limb, double roll, int condition, int mods, bool noDamage)
    {
        namespace AV = FalloutScript::ActorValue;
        StrikeResult result;
        // The dead and the unconscious strike no blows
        const auto cannotStrike = [this](FalloutScript::FormId actor) {
            return actor != 0 && (mActors.isDead(actor) || mCombat.unconscious(actor));
        };
        // A ghost is hit by nothing: the function that deals a blow skips it
        if (victim == 0 || victim == attacker || mActors.isDead(victim) || mObjectState.ghost(victim)
            || cannotStrike(attacker))
            return result;
        // 0x89A7F2 to 0x89A812: the player takes nothing of a hit on the weapon it holds (the limb [hit+0x10] is 0xE,
        // the Weapon part of the names at 0x104523C)
        constexpr int weaponLimb = 14;
        if (victim == mPlayer && limb == weaponLimb)
            return result;
        if (weapon == 0 && attacker != 0)
            weapon = mEquipment.weapon(attacker);
        FalloutScript::WeaponDamage blow = describeWeapon(weapon, attacker, condition, mods);
        if (roll < 0)
        {
            const std::lock_guard lock(mCombatRandomMutex);
            roll = std::uniform_real_distribution<double>(0.0, 100.0)(mCombatRandom);
        }
        FalloutScript::Defense defense;
        defense.mThreshold = mEquipment.damageThreshold(victim);
        defense.mResistance = mEquipment.armorRating(victim);
        double chance = attacker != 0 ? mActorValues.current(attacker, AV::criticalChance) : 0.0;
        const double bonus = attacker != 0 ? mActorValues.current(attacker, AV::meleeDamage) : 0.0;
        // What the perks of the two change: the attacker's the damage and the chance of a critical hit, the
        // defender's the chance of a critical hit against it, and the threshold of the armor (the points that the
        // perks of the attacker take off it and those that the perks of the defender add, both start at 0). The damage
        // is changed when the blow is built in Fallout 3, after the armor in New Vegas.
        namespace Entry = FalloutScript::EntryPoint;
        const bool damageAfterArmor = mGame == FalloutScript::Game::NewVegas;
        // The perks see the weapon "Fists" in the place of none, as the executables take it for a blow without a weapon
        const FalloutScript::FormId fists = masterForm(fistsNumber);
        const FalloutScript::FormId perkWeapon
            = weapon != 0 || mStore.get<ESM4::Weapon>().search(refId(fists)) == nullptr ? weapon : fists;
        const FalloutScript::PerkEngine::Context towardsVictim{ victim, perkWeapon };
        const FalloutScript::PerkEngine::Context towardsAttacker{ attacker, perkWeapon };
        double thresholdTaken = 0;
        if (attacker != 0)
        {
            if (!damageAfterArmor)
                blow.mDamage = mPerks.apply(Entry::weaponDamage, attacker, blow.mDamage, towardsVictim);
            blow.mCriticalDamage = mPerks.apply(Entry::criticalDamage, attacker, blow.mCriticalDamage, towardsVictim);
            chance = mPerks.apply(Entry::criticalChance, attacker, chance, towardsVictim);
            thresholdTaken = mPerks.apply(Entry::thresholdAttacker, attacker, 0.0, towardsVictim);
        }
        chance = mPerks.apply(Entry::enemyCriticalChance, victim, chance, towardsAttacker);
        defense.mThreshold += mPerks.apply(Entry::thresholdDefender, victim, 0.0, towardsAttacker) - thresholdTaken;
        FalloutScript::HitResult hit
            = FalloutScript::Damage::resolve(damageSettings(), blow, chance, bonus, defense, roll);
        if (attacker != 0 && damageAfterArmor)
        {
            // The perks work on what is left after the armor; the bonus of a critical blow is part of the blow that the
            // armor works on (the executable adds it to the damage before the armor), so it is part of that too
            hit.mDamage = std::max(mPerks.apply(Entry::weaponDamage, attacker, hit.mDamage, towardsVictim), 0.0);
        }
        // A player who is in V.A.T.S. takes only a share of a blow (fVATSPlayerDamageMult: 0.75 in New Vegas, 0.1 in
        // Fallout 3), after the armor and before the part of the body
        if (victim == mPlayer && mVatsOpen)
            hit.mDamage *= std::max(gameSettingValue("fVATSPlayerDamageMult"), 0.0);
        // The damage to the health: a blow at a part of the body does more or less than one at the body (a head shot
        // more), after the armor, and only a shot or a throw does (hands and melee weapons, and a blow with no weapon,
        // count the part as 1); a part that does not say anything (0) leaves the damage as it is
        double dealt = hit.mDamage;
        if (limb >= 0 && !blow.mMelee)
            if (const double multiplier = mLimbs.damageMultiplier(victim, limb); multiplier > 0)
                dealt *= multiplier;
        // The difficulty of the game scales the damage that reaches the health, by who is the player: what the player
        // takes from another, and what the player does to another (the executables' helper that every blow passes
        // before the health; the part of the body took its share before, and the condition of a limb goes by the damage
        // before the difficulty, as a fall does)
        dealt *= FalloutScript::FallDamage::blowMultiplier(gameDifficulty(), attacker != 0 && attacker == mPlayer,
            victim == mPlayer);
        // The god mode of the console keeps the health, the limbs and the armor of the player (a fall and the other hurts
        // of the world honour it already), and the blow still lands: the character that struck is not told that it
        // missed. A script that must not lose the player (the checks of the project) turns it on.
        if (victim == mPlayer && OFBase::Environment::get().getWorld()->getGodModeState())
            noDamage = true;
        // A shot of UseWeapon that does no damage has its damage number zeroed in the executable, and the rest of the
        // hit runs (round 10N: FalloutNV.exe 0x89a706 zeroes the float of the hit and goes on): the victim is hit, its
        // blocks hear of it, and it fights back, but its health, its limbs and the armor it wears keep what they have
        if (noDamage)
        {
            dealt = 0;
            hit.mDamage = 0;
            hit.mEntering = 0;
            hit.mAfterThreshold = 0;
        }

        // The blows come one after the other from here, and no death or revival comes between the checks and the blow:
        // a blow that comes late for a death changes nothing
        const std::lock_guard strikeLock(mStrikeMutex);
        const auto transitions = mActors.holdTransitions();
        if (mActors.isDead(victim) || cannotStrike(attacker))
            return result;
        result.mHit = true;
        result.mDamage = dealt;
        result.mCritical = hit.mCritical;

        FalloutScript::CombatState::Hit struck;
        struck.mAttacker = attacker;
        struck.mWeapon = weapon;
        struck.mDamage = dealt;
        struck.mCritical = hit.mCritical;
        struck.mLimb = limb;
        // A blow of the player that an ally or friend of the victim lets pass does not turn the victim on the player,
        // and does not count as an attack on it
        const bool tolerated = toleratesBlow(attacker, victim);
        const bool wasFighting = mCombat.inCombat(victim);
        mCombat.noteHit(victim, struck, tolerated);
        noteStruck(attacker, victim);
        // A blow of the player at a character is judged by the law, whether the victim lets it pass or not: the executable's
        // hit routine makes the attack crime (0x898E26) inside the block that it enters for a victim that is a friend or ally
        // of the attacker (0x898CAB), after the tolerance of that blow was weighed at 0x898D56 and without reading its answer
        // (the answer, [ebp-0x55], only goes to the victim's reaction at 0x898E87). A victim that fought already is only
        // thought less of (the law's own step). A character that ignores friendly hits (SetIgnoreFriendlyHits) has none.
        if (attacker != 0 && attacker == mPlayer && victim != mPlayer && mLaw
            && !(tolerated && mCombat.ignoresFriendlyHits(victim)))
            mLaw->blow(victim, weapon, wasFighting);

        mActorValues.damage(victim, AV::health, dealt);
        // A character that has destruction data (a turret, a robot) goes through its stages as its health goes down
        mDestruction.damage(victim, dealt, mActorValues.current(victim, AV::health));
        // The blow leaves its impact on the body (blood, or what the weapon's impact data set has for the body)
        showImpact(victim, attacker, weapon, limb);
        // The armor that the player wears is worn out by what it stopped (the resistance by the share of the blow it took,
        // the threshold by what it took of the rest), by less in V.A.T.S. as the blow is
        if (victim == mPlayer)
            wearArmorOfHit(victim, limb, hit.mEntering, defense.mResistance, defense.mThreshold, hit.mAfterThreshold,
                mVatsOpen ? std::max(gameSettingValue("fVATSPlayerDamageMult"), 0.0) : 1.0);
        // The blow that hurts the player flashes the screen red, as the fall of the engine does
        if (victim == mPlayer && dealt > 0)
        {
            runOnMainThread([this] {
                if (OFBase::WindowManager* windows = OFBase::Environment::get().getWindowManager())
                    windows->activateHitOverlay();
                painRumble();
            });
        }
        // A blow that lands makes the pad shake: the one the player takes (0x89CEF1, not in V.A.T.S.) and the player's own
        // with no projectile, a blow of the hand or of a melee weapon (0x89CF90)
        if (victim == mPlayer && !mVatsOpen)
            runOnMainThread([this] { struckRumble(); });
        else if (attacker == mPlayer && blow.mMelee)
            runOnMainThread([this] { hitRumble(); });
        if (limb >= 0)
        {
            // The condition of the part goes down by the damage after the armor and before the multiplier of the part,
            // as a share of the part's health; half as much for the player, as much as the weapon says it hurts limbs,
            // and a perk of the one that is hurt may change that (its limbs take half with Adamantium Skeleton)
            double limbDamage = mLimbs.limbDamage(victim, limb, hit.mDamage);
            if (victim == mPlayer)
            {
                // Half of it when the settings say nothing (fCombatPlayerLimbDamageMult of both executables)
                limbDamage *= gameSettingValue("fCombatPlayerLimbDamageMult");
            }
            if (const ESM4::Weapon* record = weapon != 0 ? mStore.get<ESM4::Weapon>().search(refId(weapon)) : nullptr)
                if (record->mHasGameData && record->mGame.mLimbDamageMultiplier > 0)
                    limbDamage *= record->mGame.mLimbDamageMultiplier;
            limbDamage = mPerks.apply(Entry::limbDamage, victim, limbDamage, towardsAttacker);
            // (a perk of the limb damage can add to the nothing that a blow with no damage leaves: no hurt then)
            if (!noDamage)
                result.mCrippled = mLimbs.hurt(victim, limb, limbDamage).mCrippled;
            // 0x89D154 to 0x89D170: both kinds are called, the second only counts within the 1.8 seconds of the first
            if (result.mCrippled)
                runOnMainThread([this, victim] {
                    callOut(victim, FalloutScript::TeammateBarks::Kind::Crippled);
                    callOut(victim, FalloutScript::TeammateBarks::Kind::CrippledAgain);
                });
        }
        // Who did the damage decides whether a kill by someone else pays the player
        if (attacker == mPlayer && attacker != 0)
        {
            const std::lock_guard lock(mPlayerDamageMutex);
            mPlayerDamage[victim] += dealt;
        }
        // The blow throws the one that is hit back, by the force that the executables work out from the damage and the agility
        // of the one that is hit (0x646580, used at 0x89C8CF), along the line from the one that struck. The executables' use
        // of it has no test of the health that I could find (the tests before it are of the victim's speed value and of
        // states of the blow), so a blow that kills throws the body as well; the body goes on by the throw as it falls.
        if (dealt > 0 && victim != mPlayer && attacker != 0)
        {
            const FalloutScript::HitReactions::Settings reaction = FalloutScript::HitReactions::Settings::fromGameSettings(
                [this](std::string_view name) -> std::optional<double> { return gameSetting(name); });
            const double force = FalloutScript::HitReactions::knockbackForce(
                reaction, dealt, mActorValues.current(victim, AV::agility));
            if (force > 0)
                runOnMainThread([this, victim, attacker, force, seconds = reaction.mKnockbackTime] {
                    OFBase::World* world = OFBase::Environment::get().getWorld();
                    const OFWorld::Ptr target = findReference(victim);
                    const OFWorld::Ptr striker = attacker == mPlayer ? world->getPlayerPtr() : findReference(attacker);
                    if (target.isEmpty() || striker.isEmpty() || !target.isInCell())
                        return;
                    osg::Vec3f away = target.getRefData().getPosition().asVec3() - striker.getRefData().getPosition().asVec3();
                    away.z() = 0.f;
                    if (away.length2() < 1.f)
                        return;
                    away.normalize();
                    mKnocks.start(victim, seconds);
                    OFBase::Environment::get().getMechanicsManager()->knockFallout(
                        target, away * static_cast<float>(force), static_cast<float>(seconds));
                });
        }
        if (!FalloutScript::outOfHealth(mActorValues.current(victim, AV::health)))
        {
            // A character that is hit reels, when its files have an animation for it
            if (dealt > 0 && victim != mPlayer)
                runOnMainThread([this, victim] {
                    const OFWorld::Ptr ptr = findReference(victim);
                    if (ptr.isEmpty())
                        return;
                    if (auto* animation = dynamic_cast<OFRender::FalloutActorAnimation*>(
                            OFBase::Environment::get().getWorld()->getAnimation(ptr)))
                        animation->flinch();
                });
            // A character that is hit fights back, and the attacker is in the fight too
            if (attacker != 0 && !tolerated)
            {
                // (a character with no package has no mind until it has one that is to fight: round 14D, a fight that
                // was started stood still for want of one)
                if (!mCombat.inCombat(victim) && FalloutScript::startFight(mCombat, mActors, victim, attacker))
                    evaluatePackage(victim);
                if (!mCombat.inCombat(attacker) && FalloutScript::startFight(mCombat, mActors, attacker, victim))
                    evaluatePackage(attacker);
            }
            return result;
        }

        if (fallsInsteadOfDying(victim))
            result.mDowned = true;
        else
        {
            // Of two blows that kill at once, the one that marks the death is the killing blow
            result.mKilled = mActors.setDead(victim, true, attacker, limb, weapon);
            // The rule of dismemberment runs for the blow that killed
            if (result.mKilled)
                goreOfKill(victim, attacker, weapon, limb, blow.mMelee);
            // The body falls by the mind of the character, which one with no package has not got until it is dead
            // (round 14D: shot dead, two characters stood upright with their weapons out)
            if (result.mKilled)
                evaluatePackage(victim);
        }
        return result;
    }

    void FalloutScripts::showImpact(
        FalloutScript::FormId victim, FalloutScript::FormId attacker, FalloutScript::FormId weapon, int limb)
    {
        // (the body of the player is not a character of the world that has a skeleton to put the impact on)
        if (victim == 0 || victim == mPlayer || weapon == 0)
            return;
        runOnMainThread([this, victim, attacker, weapon, limb] {
            static std::atomic<int> sMissed{ 0 };
            const OFWorld::Ptr ptr = findReference(victim);
            auto* animation = ptr.isEmpty() ? nullptr
                                            : dynamic_cast<OFRender::FalloutActorAnimation*>(
                                                OFBase::Environment::get().getWorld()->getAnimation(ptr));
            if (animation == nullptr)
            {
                if (sMissed.fetch_add(1) < 4)
                    Log(Debug::Info) << "No impact on 0x" << std::hex << victim << std::dec << ": "
                                     << (ptr.isEmpty() ? "the reference is not found" : "it has no body of the actors' kind");
                return;
            }
            // The node of the part that was hit; a blow at the body (no part) lands on the torso
            std::string node;
            std::vector<FalloutScript::BodyPart> parts;
            if (bodyParts(victim, parts))
            {
                const int wanted = limb >= 0 ? limb : 0;
                for (const FalloutScript::BodyPart& part : parts)
                    if (part.mType == wanted)
                    {
                        node = part.mNode;
                        break;
                    }
            }
            // The way to the one that struck (the surface of the body faces it); one that cannot be found is straight up
            osg::Vec3f toward(0.f, 0.f, 1.f);
            const OFWorld::Ptr striker = attacker == 0 ? OFWorld::Ptr()
                : attacker == mPlayer                    ? OFBase::Environment::get().getWorld()->getPlayerPtr()
                                                         : findReference(attacker);
            if (!striker.isEmpty() && !ptr.isEmpty())
            {
                osg::Vec3f way = striker.getRefData().getPosition().asVec3() - ptr.getRefData().getPosition().asVec3();
                if (way.length2() > 1.f)
                {
                    way.normalize();
                    toward = way;
                }
            }
            animation->showImpact(weapon, node, toward);
        });
    }

    bool FalloutScripts::toleratesBlow(FalloutScript::FormId attacker, FalloutScript::FormId victim)
    {
        // Only the blows of the player are weighed; the blow of anyone else turns the victim on the attacker. The
        // standing is that of the factions of the victim toward those of the attacker.
        if (attacker == 0 || attacker != mPlayer || victim == mPlayer)
            return false;
        const FalloutScript::CombatState::Relation relation
            = FalloutScript::relationOfActors(mCombat, mActors, *this, victim, attacker);
        using Relation = FalloutScript::CombatState::Relation;
        if (relation != Relation::Ally && relation != Relation::Friend)
            return false;
        // A character that ignores friendly hits (SetIgnoreFriendlyHits) lets the blow of an ally or friend pass and
        // counts none (the executables skip the count for it; that the blow then also turns it on nobody is the
        // meaning of the command, not something read from them)
        if (mCombat.ignoresFriendlyHits(victim))
            return true;
        const FalloutScript::DamageSettings& settings = damageSettings();
        const bool fighting = mCombat.inCombat(victim);
        const int allowed = relation == Relation::Friend
            ? (fighting ? settings.mFriendHitCombatAllowed : settings.mFriendHitNonCombatAllowed)
            : (fighting ? settings.mAllyHitCombatAllowed : settings.mAllyHitNonCombatAllowed);
        // No blow is let pass when the allowance is none, and then none is counted either
        if (allowed <= 0)
            return false;
        return mCombat.countFriendHit(victim, attacker, allowed) <= allowed;
    }

    bool FalloutScripts::fallsInsteadOfDying(FalloutScript::FormId victim)
    {
        // NV 0x89DE28 to 0x89DE4A: the INI setting bEssentialTakeNoDamage:GamePlay (0x11E0888, 1 by default,
        // 0xFA8773) and IsEssential (0x87F3D0)
        if (gameIniInteger("GamePlay", "bEssentialTakeNoDamage").value_or(1) == 0
            || !FalloutScript::isEssential(mCombat, mActors, *this, victim))
            return false;
        // The character is out before the fights end, so none starts in between, and no death or revival comes
        // between the two steps
        const auto transitions = mActors.holdTransitions();
        if (mCombat.unconscious(victim) || mCombat.restrained(victim))
        {
            // One that is unconscious (3) or restrained (5) already is not put down again: its health becomes
            // fEssentialHealthPercentReGain (0x11D0144, 0.3) times the whole number of its BASE health (0x89DE72:
            // slot 0 of the values, read as an integer), the current value moved by the difference (0x89DEB4 to
            // 0x89DEFB, vfunc 0x3AC)
            namespace AV = FalloutScript::ActorValue;
            const double target
                = gameSettingValue("fEssentialHealthPercentReGain") * std::trunc(mActorValues.base(victim, AV::health));
            mActorValues.damage(victim, AV::health, mActorValues.current(victim, AV::health) - target);
            return true;
        }
        // How long an essential character lies unconscious before it gets up is fEssentialDeathTime (read from the
        // executables of both games: 10 seconds).
        mCombat.setUnconscious(victim, true, static_cast<float>(gameSettingValue("fEssentialDeathTime")));
        mCombat.withdraw(victim);
        return true;
    }

    namespace
    {
        // A grenade or a mine is not fired from anything: the one that is thrown or laid is what a use takes
        bool isUsedUp(const ESM4::Weapon::GameData& game)
        {
            return game.mAnimationType == ESM4::Weapon::GameData::GrenadeThrown
                || game.mAnimationType == ESM4::Weapon::GameData::LandMine
                || game.mAnimationType == ESM4::Weapon::GameData::MineThrown;
        }
    }

    double FalloutScripts::unarmedReach(FalloutScript::FormId attacker)
    {
        // A creature reaches as far as the reach of its record says (RNAM, in game units as it is, twice that for a
        // giant), a person half of fCombatDistance (fHandReachMult), read from the executables of both games
        ESM::FormId base;
        if (attacker != 0 && baseOf(attacker, base) && !base.isZeroOrUnset())
            if (const ESM4::Creature* creature = mStore.get<ESM4::Creature>().search(base))
            {
                constexpr std::uint8_t giantType = 7;
                const double giant
                    = creature->mCreatureType == giantType ? gameSettingValue("fCombatGiantCreatureReachMult") : 1.0;
                return static_cast<double>(creature->mAttackReach) * giant;
            }
        return gameSettingValue("fHandReachMult") * gameSettingValue("fCombatDistance");
    }

    FalloutScripts::WeaponStats FalloutScripts::weaponStats(FalloutScript::FormId attacker)
    {
        // A blow of a melee weapon reaches its reach times fCombatDistance (128 in both executables); the hands reach
        // as far as the character does (unarmedReach)
        const double combatDistance = gameSettingValue("fCombatDistance");
        WeaponStats stats;
        stats.mWeapon = attacker != 0 ? mEquipment.weapon(attacker) : 0;
        // A character that a script told to shoot (UseWeapon) holds the weapon the script names and uses no ammunition
        // (the orders are kept by the thread of the frame, and the player never has one)
        const bool mayBeOrdered = attacker != 0 && std::this_thread::get_id() == mMainThread;
        const auto ordered = mayBeOrdered ? mScriptedAttacks.find(attacker) : mScriptedAttacks.end();
        if (ordered != mScriptedAttacks.end())
            stats.mWeapon = ordered->second.mOrder.mWeapon;
        const ESM4::Weapon* record
            = stats.mWeapon != 0 ? mStore.get<ESM4::Weapon>().search(refId(stats.mWeapon)) : nullptr;
        if (record == nullptr || !record->mHasGameData)
        {
            stats.mRange = unarmedReach(attacker);
            return stats;
        }
        const ESM4::Weapon::GameData& game = record->mGame;
        stats.mMelee = game.mAnimationType <= ESM4::Weapon::GameData::Melee2Hand;
        stats.mAutomatic = (game.mFlags1 & ESM4::Weapon::GameData::Automatic) != 0;
        // The time between two attacks: the fire rate of an automatic weapon, else its attacks a second (the games'
        // numbers: the BB gun 0.75, which is 1.33 seconds)
        const double perSecond = stats.mAutomatic ? std::max<double>(game.mFireRate, game.mAttacksPerSecond)
                                                  : static_cast<double>(game.mAttacksPerSecond);
        stats.mInterval = perSecond > 0 ? 1.0 / perSecond : 0.5;
        if (stats.mMelee)
        {
            stats.mRange = combatDistance * std::max<double>(game.mReach, 0.0);
            return stats;
        }
        // The shots are not flown: a weapon reaches as far as its projectile does
        stats.mRange = std::max<double>(game.mMaxRange, 0.0);
        if (const ESM4::Projectile* projectile = mStore.get<ESM4::Projectile>().search(game.mProjectile))
            stats.mRange = std::max<double>(projectile->gameData().mRange, stats.mRange);
        stats.mAmmoUse = std::max<int>(game.mAmmoUse, 1);
        // The ammunition it was given, or else the one of the record. The player shoots what the item list shows for
        // the weapon, which for a list of ammunition is the first of it that the player carries. A character the
        // player does not play fires a weapon with a list as if it had rounds (prepareFight takes it so too).
        const FalloutScript::FormId chosen = mEquipment.ammo(attacker);
        if (isUsedUp(game))
        {
            stats.mAmmo = stats.mWeapon;
            stats.mAmmoUse = 1;
        }
        else if (attacker == mPlayer)
            stats.mAmmo = ammoOfWeapon(*record, attacker);
        else if (chosen != 0)
            stats.mAmmo = chosen;
        else if (mStore.get<ESM4::Ammunition>().search(record->mAmmo) != nullptr)
            stats.mAmmo = record->mAmmo.toUint32();
        if (stats.mAmmo != 0 && ordered == mScriptedAttacks.end())
            stats.mRounds = mActors.itemCount(attacker, stats.mAmmo);
        else
            stats.mAmmoUse = 0;
        return stats;
    }

    FalloutScripts::FireResult FalloutScripts::fire(FalloutScript::FormId attacker, const OFWorld::Ptr& target,
        int limb, double chance, bool ignoreCooldown, bool noDamage)
    {
        FireResult result;
        if (attacker == 0)
            return result;
        const WeaponStats stats = weaponStats(attacker);
        if (!ignoreCooldown)
        {
            const std::lock_guard lock(mFireMutex);
            if (mFireCooldowns.count(attacker) != 0)
                return result;
        }
        if (stats.mAmmoUse > 0)
        {
            if (stats.mRounds < stats.mAmmoUse)
            {
                result.mOutOfAmmo = true;
                // The player's weapon clicks, as often as it could fire (a trigger that is held down is not heard a
                // click on every frame); the attack of V.A.T.S. says it is out of ammunition in words
                if (attacker == mPlayer && !ignoreCooldown)
                {
                    {
                        const std::lock_guard lock(mFireMutex);
                        mFireCooldowns[attacker] = static_cast<float>(stats.mInterval);
                    }
                    playWeaponSound(attacker, stats.mWeapon, true);
                }
                return result;
            }
            mActors.removeItem(attacker, stats.mAmmo, stats.mAmmoUse);
        }
        result.mFired = true;
        if (attacker == mPlayer)
        {
            ++mPlayerShots;
            if (OFBase::InputManager* input = OFBase::Environment::get().getInputManager())
                input->weaponFired();
        }
        {
            const std::lock_guard lock(mFireMutex);
            mFireCooldowns[attacker] = static_cast<float>(stats.mInterval);
        }
        // The copy in the hands as it is before this shot: the blow works out with it, also when the shot is the one that
        // breaks the weapon (a weapon that is used up comes out of the hands at once)
        const int conditionBefore = mEquipment.equippedCondition(attacker, stats.mWeapon);
        const int modsBefore = mEquipment.equippedMods(attacker, stats.mWeapon);
        // A gun loses health with a shot, whether or not it hits (once for a shot, whatever the number of pellets)
        if (!stats.mMelee)
            wearWeaponOfShot(attacker, stats);
        // A weapon with a sound for its loop (a minigun, a flamer) plays that for as long as it fires
        if (!keepWeaponLoop(attacker, stats.mWeapon, stats.mInterval))
            playWeaponSound(attacker, stats.mWeapon, false);
        // A mine, and a grenade with no target, is laid where the attacker stands and not struck at anything
        if (layExplosive(attacker, stats.mWeapon, target, noDamage))
            return result;
        const FalloutScript::FormId victim = target.isEmpty() ? 0 : scriptReferenceOf(target);
        if (victim == 0 || victim == attacker)
            return result;
        if (chance < 1.0)
        {
            // The shot went wide
            bool missed = false;
            {
                const std::lock_guard lock(mCombatRandomMutex);
                missed = std::uniform_real_distribution<double>(0.0, 1.0)(mCombatRandom) >= chance;
            }
            if (missed)
            {
                // A weapon in hand has a sound for a blow that finds nothing (the same one as the click of a gun
                // without rounds, which is what its data call a failed attack)
                if (stats.mMelee)
                    playWeaponSound(attacker, stats.mWeapon, true);
                return result;
            }
        }
        result.mHit = true;
        // A swing loses health when it reaches something
        if (stats.mMelee)
            wearWeaponOfShot(attacker, stats);
        if (victim == mPlayer || isCharacterOrCreature(target))
        {
            // A shot that is told to do no damage still hits: it takes nothing from the victim (strike zeroes the
            // damage)
            result.mStrike = strike(attacker, victim, stats.mWeapon, limb, -1.0, conditionBefore, modsBefore, noDamage);
            return result;
        }
        // A thing that can be destroyed takes the damage of the weapon as a blow (the stages it goes through are
        // told by the rule of destruction)
        if (!noDamage)
            mDestruction.damage(victim, describeWeapon(stats.mWeapon, attacker, conditionBefore, modsBefore).mDamage);
        // An object has no health, but its script hears of the blow. It is not attacked in the sense of GetAttacked,
        // which is the flag of an actor in a fight that nothing would ever clear on an object.
        FalloutScript::CombatState::Hit struck;
        struck.mAttacker = attacker;
        struck.mWeapon = stats.mWeapon;
        struck.mLimb = limb;
        mCombat.noteHit(victim, struck, true);
        return result;
    }

    void FalloutScripts::playWeaponSound(FalloutScript::FormId attacker, FalloutScript::FormId weapon, bool dryFire)
    {
        if (weapon == 0)
            return;
        const ESM4::Weapon* record = mStore.get<ESM4::Weapon>().search(refId(weapon));
        OFBase::SoundManager* sound = OFBase::Environment::get().getSoundManager();
        if (record == nullptr || sound == nullptr)
            return;
        ESM::FormId id = dryFire ? record->mDryFireSound : record->mShotSound;
        if (!dryFire && attacker == mPlayer && !record->mShotSound2D.isZeroOrUnset())
            id = record->mShotSound2D;
        if (id.isZeroOrUnset())
            return;
        const std::vector<std::string> files = soundFilesOf(id.toUint32());
        if (mWeaponSoundsLogged.emplace(weapon, dryFire, id.toUint32()).second)
        {
            // Said once for each weapon and sound: what the data gives, as the file that the game would play
            if (files.empty())
                Log(Debug::Warning) << "Weapon " << record->mEditorId << ": the "
                                    << (dryFire ? "click or miss" : "shot") << " sound " << id.toString()
                                    << " has no file";
            else
                Log(Debug::Info) << "Weapon " << record->mEditorId << ": " << (dryFire ? "click or miss" : "shot")
                                 << " sound " << id.toString() << " has " << files.size() << " file(s), the first is "
                                 << files[0];
        }
        if (files.empty())
            return;
        // A weapon that fires faster than its sound lasts does not cut the shot before off. The record says how far the
        // shot is heard and how loud it is there.
        if (attacker == mPlayer)
            sound->playFalloutSound(id, OFWorld::ConstPtr(), 1.f, OFSound::Type::Sfx, OFSound::PlayMode::OverlapNoEnv);
        else if (const OFWorld::Ptr reference = findReference(attacker); !reference.isEmpty())
            sound->playFalloutSound(id, reference, 1.f, OFSound::Type::Sfx, OFSound::PlayMode::Overlap);
    }

    bool FalloutScripts::keepWeaponLoop(FalloutScript::FormId attacker, FalloutScript::FormId weapon, double interval)
    {
        if (weapon == 0)
            return false;
        // It stays a little longer than the time between two shots, so that the shots of a character that does not
        // lose its target do not leave gaps in it
        const float keep = static_cast<float>(std::max(2.0 * interval, 0.25));
        const auto running = mWeaponLoops.find(attacker);
        if (running != mWeaponLoops.end())
        {
            if (running->second.mWeapon == weapon)
            {
                running->second.mRemaining = keep;
                return true;
            }
            stopWeaponLoop(attacker);
        }
        const ESM4::Weapon* record = mStore.get<ESM4::Weapon>().search(refId(weapon));
        OFBase::SoundManager* sound = OFBase::Environment::get().getSoundManager();
        if (record == nullptr || sound == nullptr || record->mLoopSound.isZeroOrUnset())
            return false;
        const std::uint32_t id = record->mLoopSound.toUint32();
        const std::vector<std::string> files = soundFilesOf(id);
        if (mWeaponSoundsLogged.emplace(weapon, false, id).second)
        {
            if (files.empty())
                Log(Debug::Warning) << "Weapon " << record->mEditorId << ": the loop sound "
                                    << record->mLoopSound.toString() << " has no file";
            else
                Log(Debug::Info) << "Weapon " << record->mEditorId << ": loop sound " << record->mLoopSound.toString()
                                 << " has " << files.size() << " file(s), the first is " << files[0];
        }
        if (files.empty())
            return false;
        OFBase::World& world = *OFBase::Environment::get().getWorld();
        const OFWorld::Ptr reference = attacker == mPlayer ? world.getPlayerPtr() : findReference(attacker);
        if (reference.isEmpty())
            return false;
        // The player hears its own weapon in 2D, which the sound manager does for the reference of the player. The sound is
        // the record's: its volume, its curve over the distance and its pitch count.
        const OFSound::PlayMode mode = attacker == mPlayer ? OFSound::PlayMode::LoopNoEnv : OFSound::PlayMode::Loop;
        if (sound->playFalloutSound(record->mLoopSound, reference, 1.f, OFSound::Type::Sfx, mode) == nullptr)
            return false;
        WeaponLoop loop;
        loop.mWeapon = weapon;
        loop.mSound = id;
        loop.mRemaining = keep;
        mWeaponLoops[attacker] = std::move(loop);
        return true;
    }

    void FalloutScripts::stopWeaponLoop(FalloutScript::FormId attacker)
    {
        const auto found = mWeaponLoops.find(attacker);
        if (found == mWeaponLoops.end())
            return;
        OFBase::SoundManager* sound = OFBase::Environment::get().getSoundManager();
        OFBase::World* world = OFBase::Environment::get().getWorld();
        if (sound != nullptr && world != nullptr)
        {
            const OFWorld::Ptr reference = attacker == mPlayer ? world->getPlayerPtr() : findReference(attacker);
            if (!reference.isEmpty())
                sound->stopFalloutSound(ESM::FormId::fromUint32(found->second.mSound), reference);
        }
        mWeaponLoops.erase(found);
    }

    void FalloutScripts::weaponHandled(const OFWorld::Ptr& actor, FalloutScript::FormId weapon, bool equip)
    {
        if (weapon == 0 || actor.isEmpty() || !actor.isInCell() || std::this_thread::get_id() != mMainThread)
            return;
        const ESM4::Weapon* record = mStore.get<ESM4::Weapon>().search(refId(weapon));
        OFBase::SoundManager* sound = OFBase::Environment::get().getSoundManager();
        if (record == nullptr || sound == nullptr || !sound->isEnabled())
            return;
        const ESM::FormId id = equip ? record->mEquipSound : record->mUnequipSound;
        if (id.isZeroOrUnset())
            return;
        // It is heard from where the character stands, at the record's own volume (the executable passes volume 1)
        const osg::Vec3f position = actor.getRefData().getPosition().asVec3();
        static int sLogged = 0;
        if (sLogged < 20)
        {
            ++sLogged;
            Log(Debug::Info) << "Weapon " << record->mEditorId << ": the sound of " << (equip ? "taking it out" : "putting it away")
                             << " " << id.toString() << (sound->falloutSoundData(id) ? " plays" : " has no file");
        }
        sound->playFalloutSoundAt(id, position, 1.f, OFSound::Type::Sfx, OFSound::PlayMode::Overlap);
    }

    void FalloutScripts::weaponHeld(const OFWorld::Ptr& actor, FalloutScript::FormId weapon, bool held)
    {
        if (actor.isEmpty() || std::this_thread::get_id() != mMainThread)
            return;
        const FalloutScript::FormId reference = scriptReferenceOf(actor);
        if (reference == 0)
            return;
        OFBase::SoundManager* sound = OFBase::Environment::get().getSoundManager();
        if (sound == nullptr)
            return;
        const auto running = mWeaponIdles.find(reference);
        if (running != mWeaponIdles.end())
        {
            // The same weapon held out again (the body and the arms of the player both say so) leaves it as it is
            if (held && running->second == weapon)
                return;
            if (const ESM4::Weapon* old = mStore.get<ESM4::Weapon>().search(refId(running->second)))
                sound->stopFalloutSound(old->mIdleSound, actor);
            mWeaponIdles.erase(running);
        }
        if (!held || weapon == 0)
            return;
        const ESM4::Weapon* record = mStore.get<ESM4::Weapon>().search(refId(weapon));
        if (record == nullptr || record->mIdleSound.isZeroOrUnset() || !actor.isInCell())
            return;
        // The player hears its own weapon as it is, the others from where they are
        const OFSound::PlayMode mode = reference == mPlayer ? OFSound::PlayMode::LoopNoEnv : OFSound::PlayMode::Loop;
        if (sound->playFalloutSound(record->mIdleSound, actor, 1.f, OFSound::Type::Sfx, mode) == nullptr)
            return;
        mWeaponIdles[reference] = weapon;
        static int sLogged = 0;
        if (sLogged < 20)
        {
            ++sLogged;
            Log(Debug::Info) << "Weapon " << record->mEditorId << ": the sound " << record->mIdleSound.toString()
                             << " goes on while it is held out";
        }
    }

    const FalloutScripts::FightTraits& FalloutScripts::fightTraitsOf(const OFWorld::Ptr& actor)
    {
        static const FightTraits unaggressive;
        const FalloutScript::FormId reference = scriptReferenceOf(actor);
        if (reference == 0)
            return unaggressive;
        const auto found = mFightTraits.find(reference);
        if (found != mFightTraits.end())
            return found->second;
        FightTraits traits;
        const auto read = [&traits](const ESM4::FalloutAIData& ai) {
            if (!ai.mKnown)
                return;
            traits.mAggression = ai.mAggression;
            traits.mConfidence = ai.mConfidence;
            if ((ai.mAggroRadiusFlags & 1) != 0 && ai.mAggroRadius > 0)
                traits.mRadius = static_cast<float>(ai.mAggroRadius);
        };
        ESM::FormId base;
        if (baseOf(reference, base) && !base.isZeroOrUnset())
        {
            // The AI data are part of the template that a record takes them from
            const std::uint32_t seed = OFClass::ESM4Impl::actorSeed(ESM::FormId::fromUint32(reference), base);
            if (const ESM4::Npc* npc = mStore.get<ESM4::Npc>().search(base))
                read(templateRecordOf(mStore, *npc, ESM4::Npc::Template_UseAIData, seed, rollOf(reference)).mFalloutAI);
            else if (const ESM4::Creature* creature = mStore.get<ESM4::Creature>().search(base))
                read(templateRecordOf(mStore, *creature, ESM4::Creature::Template_UseAIData, seed, rollOf(reference))
                         .mFalloutAI);
        }
        return mFightTraits.emplace(reference, traits).first->second;
    }

    FalloutScripts::FightStance FalloutScripts::fightStance(const OFWorld::Ptr& actor)
    {
        namespace AV = FalloutScript::ActorValue;
        FightStance stance;
        const FalloutScript::FormId self = scriptReferenceOf(actor);
        if (self == 0)
            return stance;
        const FalloutScript::FormId targetId = mCombat.target(self);
        if (targetId == 0)
            return stance;
        // A character that is down fights no more, though the fight is not over for the one it fights
        if (mActors.isDead(self) || mCombat.unconscious(self) || mCombat.restrained(self))
            return stance;
        OFBase::World& world = *OFBase::Environment::get().getWorld();
        const OFWorld::Ptr target = targetId == mPlayer ? world.getPlayerPtr() : findReference(targetId);
        // A ghost is not a target, and a fight with a character that became one ends
        if (target.isEmpty() || !target.isInCell() || !target.getRefData().isEnabled() || mActors.isDead(targetId)
            || mCombat.unconscious(targetId) || mObjectState.ghost(targetId))
        {
            // Nobody goes for a target that is gone (round 14A: a fight started from a script was over half a second
            // later, and nothing said why)
            Log(Debug::Info) << FalloutScript::hex(self) << " ends its fight: its target " << FalloutScript::hex(targetId)
                             << (target.isEmpty() ? " is not found" : (!target.isInCell() ? " is in no cell" : ""))
                             << (!target.isEmpty() && !target.getRefData().isEnabled() ? " is disabled" : "")
                             << (mActors.isDead(targetId) ? " is dead" : "")
                             << (mCombat.unconscious(targetId) ? " is unconscious" : "")
                             << (mObjectState.ghost(targetId) ? " is a ghost" : "");
            mCombat.stop(self);
            return stance;
        }
        stance.mTarget = target;
        const WeaponStats weapon = weaponStats(self);
        stance.mMelee = weapon.mMelee;
        stance.mEngage = FalloutScript::FightAI::engageDistance(weapon.mMelee, weapon.mRange);
        if (weapon.mMelee)
        {
            // A blow is struck from within the two radii and half the reach, middle to middle (FalloutNV.exe 0x9A6830
            // at 0x9CE7D1, the radius of the path goal of the melee procedure; Fallout3.exe 0x7B8E70), the reach times
            // the scale of the fighter (0x9A69C0)
            namespace Body = FalloutScript::CharacterBody;
            const auto radius = [&](const OFWorld::Ptr& ptr) {
                const auto bound = OFClass::ESM4Impl::skeletonBound(ptr);
                return bound ? Body::meleeRadius(*bound, sizeOf(ptr)) : 0.0;
            };
            stance.mEngage = Body::meleeDistance(radius(actor), radius(target), weapon.mRange * sizeOf(actor));
        }
        else
        {
            // How far off where it faces it fires (FalloutNV.exe 0x9D0ADA and 0x9D11A6): the Aim Arc of the weapon
            // (DNAM +0x64, the weapon at +0x158) and the Max Targeting FOV of its combat style (CSSD +0x30)
            if (const ESM4::Weapon* record
                = weapon.mWeapon != 0 ? mStore.get<ESM4::Weapon>().search(refId(weapon.mWeapon)) : nullptr;
                record != nullptr && record->mHasGameData)
                stance.mAimArc = record->mGame.mAimArc;
            stance.mTargetingFov = targetingFov(actor);
            stance.mStationaryArcShare
                = gameSettingOr("fCombatFiringArcStationaryTurnMult", FalloutScript::FightAI::stationaryFiringArcShare);
            stance.mLosBuffer = gameSettingOr("fCombatLOSBufferTime", FalloutScript::FightAI::lineOfSightBuffer);
            stance.mDetectionBuffer
                = gameSettingOr("fCombatDetectionBufferTime", FalloutScript::FightAI::detectionBuffer);
        }
        const double health = mActorValues.permanent(self, AV::health);
        const double share = health > 0 ? std::clamp(mActorValues.current(self, AV::health) / health, 0.0, 1.0) : 1.0;
        stance.mFlee = FalloutScript::FightAI::runsAway(fightTraitsOf(actor).mConfidence, share);
        return stance;
    }

    double FalloutScripts::targetingFov(const OFWorld::Ptr& actor)
    {
        const FalloutScript::FormId reference = scriptReferenceOf(actor);
        if (reference == 0)
            return 0;
        FalloutScript::FormId style = mObjectState.combatStyle(reference);
        ESM::FormId base;
        if (style == 0 && baseOf(reference, base) && !base.isZeroOrUnset())
        {
            // The combat style is part of the AI data, which a record may take from its template
            const std::uint32_t seed = OFClass::ESM4Impl::actorSeed(ESM::FormId::fromUint32(reference), base);
            if (const ESM4::Npc* npc = mStore.get<ESM4::Npc>().search(base))
                style = templateRecordOf(mStore, *npc, ESM4::Npc::Template_UseAIData, seed, rollOf(reference))
                            .mCombatStyle.toUint32();
            else if (const ESM4::Creature* creature = mStore.get<ESM4::Creature>().search(base))
                style = templateRecordOf(mStore, *creature, ESM4::Creature::Template_UseAIData, seed, rollOf(reference))
                            .mCombatStyle.toUint32();
        }
        const ESM4::CombatStyle* record = style != 0 ? mStore.get<ESM4::CombatStyle>().search(refId(style)) : nullptr;
        if (record == nullptr)
            return 0;
        // Max Targeting FOV is the float at +0x30 of the CSSD subrecord (FalloutNV.exe reads it at +0x48 of the
        // combat style, whose CSSD is at +0x18: the save and load of 0x5053C0)
        float fov = 0.f;
        std::memcpy(&fov, record->mSimple.data() + 0x30, sizeof(fov));
        return std::isfinite(fov) ? fov : 0.0;
    }

    void FalloutScripts::prepareFight(const OFWorld::Ptr& actor, bool say)
    {
        const FalloutScript::FormId self = scriptReferenceOf(actor);
        // Only a character carries weapons around; a creature fights with what it has
        if (self == 0 || self == mPlayer || actor.getType() != ESM4::Npc::sRecordId)
            return;
        const WeaponStats held = weaponStats(self);
        // What the weapon is worth for a fight, and whether the character has the rounds for it
        const auto describe
            = [&](FalloutScript::FormId item) -> std::optional<FalloutScript::FightAI::WeaponCandidate> {
            const ESM4::Weapon* record = mStore.get<ESM4::Weapon>().search(refId(item));
            if (record == nullptr || !record->mHasGameData)
                return std::nullopt;
            FalloutScript::FightAI::WeaponCandidate candidate;
            candidate.mWeapon = item;
            candidate.mDamage = record->mData.damage;
            candidate.mMelee = record->mGame.mAnimationType <= ESM4::Weapon::GameData::Melee2Hand;
            if (candidate.mMelee)
                return candidate;
            if (item == held.mWeapon)
            {
                // The weapon in the hands has the ammunition it was given, which may not be the one of the record
                candidate.mAmmoUse = std::max(held.mAmmoUse, 1);
                candidate.mRounds = held.mAmmoUse > 0 ? held.mRounds : std::numeric_limits<int>::max();
                return candidate;
            }
            if (isUsedUp(record->mGame))
            {
                // The ones it carries are what it has to throw
                candidate.mAmmoUse = 1;
                candidate.mRounds = mActors.itemCount(self, item);
                return candidate;
            }
            candidate.mAmmoUse = std::max<int>(record->mGame.mAmmoUse, 1);
            // A weapon whose ammunition is no record of the files (a list of them) needs none, as it does when it is
            // fired
            candidate.mRounds = mStore.get<ESM4::Ammunition>().search(record->mAmmo) != nullptr
                ? mActors.itemCount(self, record->mAmmo.toUint32())
                : std::numeric_limits<int>::max();
            return candidate;
        };
        // The weapon in the hands takes part in the choice, first so that it stays in the hands when another does as
        // much damage
        std::vector<FalloutScript::FightAI::WeaponCandidate> candidates;
        if (held.mWeapon != 0)
            if (const auto candidate = describe(held.mWeapon))
                candidates.push_back(*candidate);
        std::vector<std::pair<FalloutScript::FormId, int>> items;
        if (mActors.items(self, items))
            for (const auto& [item, count] : items)
                if (count > 0 && item != held.mWeapon)
                    if (const auto candidate = describe(item))
                        candidates.push_back(*candidate);
        if (const FalloutScript::FormId best = FalloutScript::FightAI::bestWeapon(candidates); best != 0)
        {
            if (best != held.mWeapon)
            {
                // The ammunition the record names is used, not one that was chosen for an earlier weapon
                if (const FalloutScript::FormId chosen = mEquipment.ammo(self); chosen != 0)
                    mEquipment.unequip(self, chosen);
                mEquipment.equip(self, best);
            }
        }
        else if (held.mWeapon != 0)
            mEquipment.unequip(self, held.mWeapon);
        mEquipment.setWeaponDrawn(self, true);
        // What a character goes into a fight with, said once for each fight (round 10M: the pistol raider of Fallout 3
        // stood at its target and never shot, and no line said what it held)
        if (say)
            Log(Debug::Info) << FalloutScript::hex(self) << " readies for a fight: " << candidates.size()
                             << " weapon(s) among " << items.size() << " kind(s) of item; " << attackDiagnosis(actor);
    }

    FalloutScripts::HeldWeapon FalloutScripts::heldWeapon(const OFWorld::Ptr& actor)
    {
        HeldWeapon result;
        const FalloutScript::FormId self = scriptReferenceOf(actor);
        if (self == 0)
            return result;
        const WeaponStats stats = weaponStats(self);
        if (stats.mWeapon == 0)
            return result;
        const ESM4::Weapon* record = mStore.get<ESM4::Weapon>().search(refId(stats.mWeapon));
        if (record == nullptr)
            return result;
        result.mWeapon = stats.mWeapon;
        result.mModel = record->mModel.getOriginal();
        result.mAnimationType = record->mHasGameData ? static_cast<int>(record->mGame.mAnimationType) : -1;
        result.mEmbedded = record->mHasGameData && (record->mGame.mFlags1 & 0x20) != 0;
        result.mEmbeddedNode = record->mEmbeddedNode;
        return result;
    }

    bool FalloutScripts::isAggressive(const OFWorld::Ptr& actor)
    {
        return fightTraitsOf(actor).mAggression != FalloutScript::FightAI::Aggression::unaggressive;
    }

    bool FalloutScripts::fighting(const OFWorld::Ptr& actor)
    {
        const FalloutScript::FormId self = scriptReferenceOf(actor);
        return self != 0 && mCombat.target(self) != 0;
    }

    bool FalloutScripts::attacksPlayerOnSight(const OFWorld::Ptr& actor, float& radius)
    {
        namespace AV = FalloutScript::ActorValue;
        const FalloutScript::FormId self = scriptReferenceOf(actor);
        // A player who is a ghost is not noticed
        if (self == 0 || self == mPlayer || mActors.isDead(self) || mActors.isDead(mPlayer) || mCombat.unconscious(self)
            || mCombat.restrained(self) || mCombat.inCombat(self) || mObjectState.ghost(mPlayer))
            return false;
        const FightTraits& traits = fightTraitsOf(actor);
        if (traits.mAggression == FalloutScript::FightAI::Aggression::unaggressive)
            return false;
        // A character that would run from a fight does not start one
        const double health = mActorValues.permanent(self, AV::health);
        const double share = health > 0 ? std::clamp(mActorValues.current(self, AV::health) / health, 0.0, 1.0) : 1.0;
        if (FalloutScript::FightAI::runsAway(traits.mConfidence, share))
            return false;
        using Standing = FalloutScript::FightAI::Standing;
        Standing standing = Standing::Neutral;
        switch (FalloutScript::relationOfActors(mCombat, mActors, *this, self, mPlayer))
        {
            case FalloutScript::CombatState::Relation::Enemy:
                standing = Standing::Enemy;
                break;
            case FalloutScript::CombatState::Relation::Ally:
            case FalloutScript::CombatState::Relation::Friend:
                standing = Standing::Ally;
                break;
            case FalloutScript::CombatState::Relation::Neutral:
                break;
        }
        if (!FalloutScript::FightAI::attacksOnSight(traits.mAggression, standing))
        {
            // Said once for each character and again when what it rests on changes (round 14F: the Powder Gangers were
            // made enemies of the player and the line was not said again, so it could not tell whether that took)
            static std::map<FalloutScript::FormId, std::string> told;
            std::ostringstream reason;
            reason << "aggression " << static_cast<int>(traits.mAggression) << ", standing "
                   << (standing == Standing::Enemy ? "enemy" : standing == Standing::Ally ? "ally" : "neutral");
            const auto factionsOf = [this](FalloutScript::FormId who) {
                std::ostringstream text;
                std::vector<std::pair<FalloutScript::FormId, int>> list;
                if (!mActors.factions(who, list))
                    return std::string("none known");
                for (const auto& [faction, rank] : list)
                    text << FalloutScript::hex(faction) << ' ';
                return text.str();
            };
            reason << "; its factions " << factionsOf(self) << "; the player's " << factionsOf(mPlayer);
            std::string& last = told[self];
            if (last != reason.str())
            {
                last = reason.str();
                Log(Debug::Info) << FalloutScript::hex(self) << " does not attack the player on sight: " << last;
            }
            return false;
        }
        radius = traits.mRadius;
        return true;
    }

    void FalloutScripts::fightPlayer(const OFWorld::Ptr& actor)
    {
        const FalloutScript::FormId self = scriptReferenceOf(actor);
        FalloutScript::startFight(mCombat, mActors, self, mPlayer);
    }

    FalloutScripts::FireResult FalloutScripts::attack(
        const OFWorld::Ptr& attacker, const OFWorld::Ptr& target, bool inSight)
    {
        const FalloutScript::FormId self = scriptReferenceOf(attacker);
        if (self == 0)
            return FireResult();
        const WeaponStats weapon = weaponStats(self);
        const double skill = describeWeapon(weapon.mWeapon, self).mSkill;
        const FireResult result = fire(self, target, -1, inSight ? FalloutScript::FightAI::hitChance(skill) : 0.0);
        if (result.mOutOfAmmo)
        {
            // The weapon is empty: the character takes another, or fights with its hands
            if (weapon.mWeapon != 0)
                mEquipment.unequip(self, weapon.mWeapon);
            prepareFight(attacker);
        }
        else if (result.mFired && weapon.mWeapon != 0 && mEquipment.weapon(self) != weapon.mWeapon)
        {
            // The last grenade or mine was thrown: the character takes another weapon, or fights with its hands
            prepareFight(attacker);
        }
        return result;
    }

    std::string FalloutScripts::referenceName(const OFWorld::Ptr& actor) const
    {
        return FalloutScript::hex(scriptReferenceOf(actor));
    }

    std::string FalloutScripts::attackDiagnosis(const OFWorld::Ptr& attacker)
    {
        const FalloutScript::FormId self = scriptReferenceOf(attacker);
        if (self == 0)
            return "no script reference";
        const WeaponStats weapon = weaponStats(self);
        std::string text;
        if (weapon.mWeapon == 0)
            text = "no weapon in the hands (reach " + std::to_string(static_cast<int>(weapon.mRange)) + ")";
        else
        {
            const ESM4::Weapon* record = mStore.get<ESM4::Weapon>().search(refId(weapon.mWeapon));
            text = "weapon " + (record != nullptr ? record->mEditorId : std::string("?")) + " ("
                + (weapon.mMelee ? "melee" : "ranged") + ", range " + std::to_string(static_cast<int>(weapon.mRange))
                + ", interval " + std::to_string(weapon.mInterval) + " s)";
            if (weapon.mAmmoUse > 0)
                text += ", " + std::to_string(weapon.mRounds) + " rounds of " + std::to_string(weapon.mAmmoUse)
                    + " a shot";
            else
                text += ", no ammunition needed";
        }
        float cooldown = -1.f;
        {
            const std::lock_guard lock(mFireMutex);
            if (const auto found = mFireCooldowns.find(self); found != mFireCooldowns.end())
                cooldown = found->second;
        }
        if (cooldown >= 0.f)
            text += ", ready again in " + std::to_string(cooldown) + " s";
        else
            text += ", ready";
        return text;
    }

    void FalloutScripts::useWeapon(FalloutScript::FormId actor, const FalloutScript::UseWeaponOrder& order)
    {
        // The characters read the orders on the thread of the frame, so they are given there
        runOnMainThread([this, actor, order] {
            const OFWorld::Ptr ptr = findReference(actor);
            // Only a character that is in a loaded cell can shoot, and the player's attacks are its own
            if (ptr.isEmpty() || !ptr.isInCell() || ptr == OFBase::Environment::get().getWorld()->getPlayerPtr())
                return;
            if (order.mWeapon == 0 || mStore.get<ESM4::Weapon>().search(refId(order.mWeapon)) == nullptr)
            {
                Log(Debug::Warning) << "UseWeapon: " << FalloutScript::hex(order.mWeapon) << " is no weapon";
                return;
            }
            mScriptedAttacks[actor] = ScriptedOrder{ order, 0, ++mScriptedSerial };
            Log(Debug::Info) << "UseWeapon: " << FalloutScript::hex(actor) << " shoots " << order.mAttacks
                             << " time(s) at " << FalloutScript::hex(order.mTarget) << " from "
                             << (order.mLocation != 0 ? FalloutScript::hex(order.mLocation)
                                                      : std::string("where it stands"));
            // A character with no packages has no mind until it has something to do
            evaluatePackage(actor);
        });
    }

    bool FalloutScripts::hasScriptedAttack(const OFWorld::Ptr& actor) const
    {
        const FalloutScript::FormId self = referenceOf(actor);
        return self != 0 && mScriptedAttacks.count(self) != 0;
    }

    void FalloutScripts::endScriptedAttack(const OFWorld::Ptr& actor, const char* why)
    {
        const FalloutScript::FormId self = referenceOf(actor);
        const auto found = self != 0 ? mScriptedAttacks.find(self) : mScriptedAttacks.end();
        if (found == mScriptedAttacks.end())
            return;
        Log(Debug::Info) << "UseWeapon: " << FalloutScript::hex(self) << " is done (" << why << ") after "
                         << found->second.mMade << " attack(s)";
        mScriptedAttacks.erase(found);
    }

    FalloutScripts::ScriptedAttack FalloutScripts::scriptedAttack(const OFWorld::Ptr& actor)
    {
        ScriptedAttack result;
        const FalloutScript::FormId self = referenceOf(actor);
        const auto found = self != 0 ? mScriptedAttacks.find(self) : mScriptedAttacks.end();
        if (found == mScriptedAttacks.end())
            return result;
        const FalloutScript::UseWeaponOrder& order = found->second.mOrder;
        const auto finish = [&](const char* why) {
            endScriptedAttack(actor, why);
            return result;
        };
        if (order.mAttacks > 0 && found->second.mMade >= order.mAttacks)
            return finish("all its attacks are made");
        const OFWorld::Ptr target = order.mTarget != 0 ? findReference(order.mTarget) : OFWorld::Ptr();
        if (target.isEmpty() || !target.isInCell() || !target.getRefData().isEnabled() || mActors.isDead(order.mTarget))
            return finish("its target is gone");
        result.mActive = true;
        result.mSerial = found->second.mSerial;
        result.mOrder = order;
        result.mTarget = target;
        if (order.mLocation != 0 && order.mLocation != self)
        {
            const OFWorld::Ptr place = findReference(order.mLocation);
            if (!place.isEmpty() && place.isInCell() && place.getRefData().isEnabled())
                result.mPlace = place;
        }
        if (order.mTargetLocation != 0)
        {
            const OFWorld::Ptr aim = findReference(order.mTargetLocation);
            if (!aim.isEmpty() && aim.isInCell() && aim.getRefData().isEnabled())
                result.mAim = aim;
        }
        return result;
    }

    FalloutScripts::FireResult FalloutScripts::scriptedShot(const OFWorld::Ptr& actor, const OFWorld::Ptr& target)
    {
        const FalloutScript::FormId self = scriptReferenceOf(actor);
        const auto found = self != 0 ? mScriptedAttacks.find(self) : mScriptedAttacks.end();
        if (found == mScriptedAttacks.end())
            return FireResult();
        const FalloutScript::UseWeaponOrder& order = found->second.mOrder;
        const double skill = describeWeapon(order.mWeapon, self).mSkill;
        const double chance = order.mAlwaysHit ? 1.0 : FalloutScript::FightAI::hitChance(skill);
        const FireResult result = fire(self, target, -1, chance, false, order.mNoDamage);
        if (result.mFired)
            ++found->second.mMade;
        return result;
    }

    void FalloutScripts::endFight(const OFWorld::Ptr& actor)
    {
        if (const FalloutScript::FormId self = scriptReferenceOf(actor); self != 0)
            mCombat.stop(self);
    }

    void FalloutScripts::raiseCombatEvents(float frametime)
    {
        namespace BlockType = FalloutScript::BlockType;
        {
            const std::lock_guard lock(mFireMutex);
            for (auto it = mFireCooldowns.begin(); it != mFireCooldowns.end();)
            {
                it->second -= frametime;
                it = it->second <= 0 ? mFireCooldowns.erase(it) : std::next(it);
            }
        }
        {
            // The loop of a weapon ends a moment after the last shot
            std::vector<FalloutScript::FormId> ended;
            for (auto& [attacker, loop] : mWeaponLoops)
                if ((loop.mRemaining -= frametime) <= 0)
                    ended.push_back(attacker);
            for (const FalloutScript::FormId attacker : ended)
                stopWeaponLoop(attacker);
            // What a character holds out is not heard once it is gone from the world or dead (and when it holds one out
            // again the sound starts again)
            if (!mWeaponIdles.empty())
            {
                OFBase::SoundManager* sound = OFBase::Environment::get().getSoundManager();
                OFBase::World* world = OFBase::Environment::get().getWorld();
                for (auto it = mWeaponIdles.begin(); it != mWeaponIdles.end();)
                {
                    const OFWorld::Ptr actor
                        = it->first == mPlayer && world != nullptr ? world->getPlayerPtr() : findReference(it->first);
                    // (a character of a cell that was unloaded is found by its form still, but its sounds were stopped with
                    // the cell: the active cells say)
                    if (!actor.isEmpty() && !mActors.isDead(it->first) && !leftLoadedCells(it->first))
                    {
                        ++it;
                        continue;
                    }
                    if (sound != nullptr && !actor.isEmpty())
                        if (const ESM4::Weapon* record = mStore.get<ESM4::Weapon>().search(refId(it->second)))
                            sound->stopFalloutSound(record->mIdleSound, actor);
                    it = mWeaponIdles.erase(it);
                }
            }
        }
        {
            // A character that wakes has its health back before any blow or fight can see it up: both steps are one
            // transition
            const auto transitions = mActors.holdTransitions();
            mCombat.advance(frametime);

            // Essential characters that were down long enough got up (nobody woke them before). One whose health was
            // gone has a share of it back (fEssentialHealthPercentReGain, 0.3 in the executables, which read it where
            // an essential character is put down again; what the games do for one that gets up is not known), one that
            // was put down with its health left keeps it.
            for (const FalloutScript::FormId actor : mCombat.takeWoken())
            {
                callOut(actor, FalloutScript::TeammateBarks::Kind::Wake); // 0x88912C to 0x88915A
                namespace AV = FalloutScript::ActorValue;
                if (!FalloutScript::outOfHealth(mActorValues.current(actor, AV::health)))
                    continue;
                const double regained = std::clamp(gameSettingValue("fEssentialHealthPercentReGain"), 0.0, 1.0);
                mActorValues.heal(actor, AV::health);
                mActorValues.damage(actor, AV::health, mActorValues.permanent(actor, AV::health) * (1.0 - regained));
            }
        }

        // A block that names a form is for that form, or for a character made from that record
        const auto namesActor = [this](FalloutScript::FormId actor) {
            FalloutScript::FormId base = 0;
            baseFormOf(actor, base);
            return [actor, base](const FalloutScript::Block& block) {
                return block.mNames != FalloutScript::BlockNames::Form || block.mForm == actor
                    || (base != 0 && block.mForm == base);
            };
        };
        // What the scripts of this frame cause waits for the next one: the queues are taken before any block runs
        const std::vector<FalloutScript::CombatState::HitEvent> hits = mCombat.takeHits();
        const std::vector<FalloutScript::ActorState::Death> deaths = mActors.takeDeaths();
        const std::vector<FalloutScript::CombatState::Change> changes = mCombat.takeChanges();
        for (const FalloutScript::CombatState::HitEvent& event : hits)
        {
            noteChallengeHit(event.mVictim, event.mHit);
            mObjects.trigger(event.mVictim, BlockType::OnHit, event.mHit.mAttacker, namesActor(event.mHit.mAttacker));
            if (event.mHit.mWeapon != 0)
            {
                const FalloutScript::FormId weapon = event.mHit.mWeapon;
                mObjects.trigger(event.mVictim, BlockType::OnHitWith, event.mHit.mAttacker,
                    [weapon](const FalloutScript::Block& block) {
                        return block.mNames != FalloutScript::BlockNames::Form || block.mForm == weapon;
                    });
            }
        }
        for (const FalloutScript::ActorState::Death& death : deaths)
        {
            spawnActorDied(death.mActor);
            mObjects.trigger(death.mActor, BlockType::OnDeath, death.mKiller, namesActor(death.mKiller));
            // One that fought nobody and had no package has no mind yet, and its body falls by it
            evaluatePackage(death.mActor);
            awardKillExperience(death.mActor);
            noteChallengeKill(death.mActor, death.mKiller, death.mWeapon);
        }
        for (const FalloutScript::CombatState::Change& change : changes)
        {
            if (change.mTarget == 0)
                mObjects.trigger(change.mActor, BlockType::OnCombatEnd, change.mWas, namesActor(change.mWas));
            else
            {
                // A character that was hit, or told to fight, fights whatever its aggression is: it gets a mind to do
                // it
                evaluatePackage(change.mActor);
                if (change.mWas == 0)
                    mObjects.trigger(
                        change.mActor, BlockType::OnStartCombat, change.mTarget, namesActor(change.mTarget));
            }
        }
    }

    bool FalloutScripts::isBoundObject(FalloutScript::FormId form)
    {
        // NV vfunc 0xE4 is true for the classes under TESBoundObject (vtable 0x102960C) and for IngredientItem and
        // AlchemyItem (0x1013284, 0x1011964); the forms of these records are of those classes
        static const std::set<std::string, std::less<>> bound{ "ACTI", "ADDN", "ALCH", "AMMO", "ARMA", "ARMO", "ASPC",
            "BOOK", "CCRD", "CHIP", "CLOT", "CMNY", "COBJ", "CONT", "CREA", "DOOR", "EXPL", "FURN", "GRAS", "IDLM",
            "IMOD", "INGR", "KEYM", "LIGH", "LVLC", "LVLI", "LVLN", "LVSP", "MISC", "MSTT", "NOTE", "NPC_", "PROJ",
            "PWAT", "SCOL", "SOUN", "STAT", "TACT", "TERM", "TREE", "TXST", "WEAP" };
        const int type = mStore.find(refIdOf(form));
        return type != 0
            && bound.contains(FalloutScript::World::signatureOfRecordType(static_cast<std::uint32_t>(type)));
    }

    bool FalloutScripts::initialFactions(
        FalloutScript::FormId actor, std::vector<std::pair<FalloutScript::FormId, int>>& factions)
    {
        ESM::FormId base;
        if (!baseOf(actor, base))
            return false;
        const auto take = [&factions](const std::vector<ESM4::ActorFaction>& list) {
            for (const ESM4::ActorFaction& faction : list)
                factions.emplace_back(faction.faction, faction.rank);
        };
        if (base.isZeroOrUnset())
            return true;
        // A record that takes its factions from a template has those of the template, and a levelled list of
        // characters in the place of the template gives the character that the cell shows for this reference (round 14G:
        // the placed Powder Gangers are such records and had no factions at all, so no faction said they were enemies)
        const std::uint32_t seed = OFClass::ESM4Impl::actorSeed(ESM::FormId::fromUint32(actor), base);
        if (const ESM4::Npc* npc = mStore.get<ESM4::Npc>().search(base))
            take(templateRecordOf(mStore, *npc, ESM4::Npc::Template_UseFactions, seed, rollOf(actor)).mFactions);
        else if (const ESM4::Creature* creature = mStore.get<ESM4::Creature>().search(base))
            take(templateRecordOf(mStore, *creature, ESM4::Creature::Template_UseFactions, seed, rollOf(actor)).mFactions);
        return true;
    }

    bool FalloutScripts::initiallyDead(FalloutScript::FormId actor, bool& dead)
    {
        dead = false;
        ESM::FormId base;
        if (!baseOf(actor, base))
            return false;
        if (actor == mPlayer || base.isZeroOrUnset())
            return true;
        // The executables look at the base health of the record of the character or creature itself (a template does
        // not change it): a record that gives none, 0 or less, makes a character that is dead when it comes into being
        if (const ESM4::Npc* npc = mStore.get<ESM4::Npc>().search(base))
            dead = npc->mFalloutStats.mKnown && npc->mFalloutStats.mHealth <= 0;
        else if (const ESM4::Creature* creature = mStore.get<ESM4::Creature>().search(base))
            dead = creature->mFalloutStats.mKnown && creature->mFalloutStats.mHealth <= 0;
        return true;
    }

    bool FalloutScripts::initialValues(FalloutScript::FormId actor, std::vector<std::pair<int, double>>& values)
    {
        ESM::FormId base;
        if (!baseOf(actor, base) || base.isZeroOrUnset())
            return false;
        // The attributes, the speed and the karma are the values of the record. Its health, fatigue and skills look
        // like the base of a sum (most characters have 50 or 10 health, 50 fatigue and 5 in barter there), which the
        // games add to by formulas that are not known here, so those keep the starting values.
        // A record that takes its stats from a template has those of the template (a levelled list in the place of
        // one gives a character of it).
        const std::uint32_t seed = OFClass::ESM4Impl::actorSeed(ESM::FormId::fromUint32(actor), base);
        if (const ESM4::Npc* npc = mStore.get<ESM4::Npc>().search(base))
        {
            const ESM4::Npc& stats = statsRecordOf(mStore, *npc, seed, rollOf(actor));
            if (!stats.mIsFONV)
                return true;
            if (stats.mFalloutStats.mKnown)
                addAttributes(values, stats.mFalloutStats);
            addConfig(values, stats.mBaseConfig);
        }
        else if (const ESM4::Creature* creature = mStore.get<ESM4::Creature>().search(base))
        {
            const ESM4::Creature& stats = statsRecordOf(mStore, *creature, seed, rollOf(actor));
            if (!stats.mIsFONV)
                return true;
            if (stats.mFalloutStats.mKnown)
                addAttributes(values, stats.mFalloutStats);
            addConfig(values, stats.mBaseConfig);
        }
        return true;
    }

    const std::map<std::string, double>& FalloutScripts::gameSettingValues()
    {
        if (!mGameSettingValues)
        {
            // The settings of the files by their names (the names of settings are not case sensitive)
            std::map<std::string, double> settings;
            for (const ESM4::GameSetting& setting : mStore.get<ESM4::GameSetting>())
            {
                const auto number = std::visit(
                    [](const auto& value) -> std::optional<double> {
                        using Type = std::decay_t<decltype(value)>;
                        if constexpr (std::is_arithmetic_v<Type>)
                            return static_cast<double>(value);
                        else
                            return std::nullopt;
                    },
                    setting.mData);
                if (number)
                    settings[Misc::StringUtils::lowerCase(setting.mEditorId)] = *number;
            }
            // The settings that the plugins do not carry keep the default of the executable (fallout-rules.md D.S7)
            for (const auto& [name, number] : mExecutableNumbers)
                settings.emplace(name, number);
            mGameSettingValues = std::move(settings);
        }
        return *mGameSettingValues;
    }

    const FalloutScript::DerivedStatSettings& FalloutScripts::derivedSettings()
    {
        const std::lock_guard lock(mDerivedSettingsMutex);
        if (!mDerivedSettings)
        {
            const std::map<std::string, double>& settings = gameSettingValues();
            mDerivedSettings = FalloutScript::DerivedStatSettings::fromGameSettings(
                [&settings](std::string_view name) -> std::optional<double> {
                    const auto found = settings.find(Misc::StringUtils::lowerCase(name));
                    return found != settings.end() ? std::optional<double>(found->second) : std::nullopt;
                });
        }
        return *mDerivedSettings;
    }

    const FalloutScript::DamageSettings& FalloutScripts::damageSettings()
    {
        const std::lock_guard lock(mDerivedSettingsMutex);
        if (!mDamageSettings)
        {
            const std::map<std::string, double>& settings = gameSettingValues();
            mDamageSettings = FalloutScript::DamageSettings::fromGameSettings(
                [&settings](std::string_view name) -> std::optional<double> {
                    const auto found = settings.find(Misc::StringUtils::lowerCase(name));
                    return found != settings.end() ? std::optional<double>(found->second) : std::nullopt;
                });
            mCombat.setFriendHitRules(mDamageSettings->mFriendHitSeconds, mDamageSettings->mFriendHitSpacingSeconds);
            // The armor of Fallout 3 has no floor that keeps a share of the blow
            mDamageSettings->mMinimumDamage = mGame == FalloutScript::Game::NewVegas;
            // The condition curve of the executable is read for New Vegas only
            mDamageSettings->mExeConditionCurve = mGame == FalloutScript::Game::NewVegas;
        }
        return *mDamageSettings;
    }

    const FalloutScript::Wear::Settings& FalloutScripts::wearSettings()
    {
        const std::lock_guard lock(mDerivedSettingsMutex);
        if (!mWearSettings)
        {
            const std::map<std::string, double>& settings = gameSettingValues();
            mWearSettings = FalloutScript::Wear::Settings::fromGameSettings(
                [&settings](std::string_view name) -> std::optional<double> {
                    const auto found = settings.find(Misc::StringUtils::lowerCase(name));
                    return found != settings.end() ? std::optional<double>(found->second) : std::nullopt;
                });
            // Fallout 3 wears weapons by their kind, rates worn armor on a line and has no low-condition message
            mWearSettings->mFallout3 = mGame == FalloutScript::Game::Fallout3;
        }
        return *mWearSettings;
    }

    double FalloutScripts::applyAmmoEffects(FalloutScript::FormId ammo, std::uint32_t kind, double value)
    {
        const ESM4::Ammunition* record = ammo != 0 ? mStore.get<ESM4::Ammunition>().search(refId(ammo)) : nullptr;
        if (record == nullptr)
            return value;
        for (const ESM::FormId& id : record->mAmmoEffects)
            if (const ESM4::AmmoEffect* effect = mStore.get<ESM4::AmmoEffect>().search(id))
                if (effect->mData.mType == kind)
                    value = FalloutScript::Wear::applyAmmoEffect(value, effect->mData.mOperation, effect->mData.mValue);
        return value;
    }

    void FalloutScripts::itemWorn(FalloutScript::FormId holder, FalloutScript::FormId item, int before, int after)
    {
        if (holder != mPlayer)
            return;
        // The player is told when the item goes below a quarter of its health and when it breaks (the sound is the one of
        // the executable's warning, 0x891360)
        FalloutScript::ItemInfo info;
        const bool weapon = itemInfo(item, info) && info.mKind == FalloutScript::ItemKind::Weapon;
        constexpr float warningSeconds = 4.f;
        // The message has the sad face of the Vault Boy and the sound WPNBreak, which the display plays as it comes on
        // (FalloutNV.exe 0x891360: kind 2, four seconds)
        const auto say = [&](const std::string& text) {
            if (text.empty())
                return;
            mHudMessages.push(text, {}, warningSeconds, 2, "WPNBreak");
        };
        // (Fallout 3 only tells that a weapon broke, Mac round 12AY R4)
        if (mGame == FalloutScript::Game::NewVegas && FalloutScript::Wear::crossedLow(before, after))
            say(gameSettingText(weapon ? "sWeaponLowCond" : "sArmorLowCond"));
        // Armor that is gone stays on, with no message
        if (after == 0 && weapon)
            say(gameSettingText("sWeaponBreak"));
        // A weapon that broke is put away (it stays in the pack with no health)
        if (weapon && after == 0)
            mEquipment.unequip(holder, item);
    }

    void FalloutScripts::wearWeaponOfShot(FalloutScript::FormId attacker, const WeaponStats& stats)
    {
        // Only the player's weapon wears. The hands with no weapon do not wear, a weapon that is not playable or is
        // embedded does not, and a thing that is thrown goes instead (FalloutNV.exe 0x524A24 for a gun and 0x9B55CF for a
        // swing; Fallout3.exe 0x4BF1ED and 0x71E714)
        if (attacker != mPlayer || stats.mWeapon == 0)
            return;
        const ESM4::Weapon* record = mStore.get<ESM4::Weapon>().search(refId(stats.mWeapon));
        if (record == nullptr || record->mData.health == 0 || !record->mHasGameData || isUsedUp(record->mGame))
            return;
        if ((record->mGame.mFlags1 & (ESM4::Weapon::GameData::NonPlayable | ESM4::Weapon::GameData::EmbeddedWeapon)) != 0)
            return;
        const FalloutScript::Wear::Settings& settings = wearSettings();
        double points = FalloutScript::Wear::shotPoints(settings,
            { record->mData.damage, record->mGame.mAnimationType,
                (record->mGame.mFlags2 & ESM4::Weapon::GameData::OverrideDamageToWeaponMult) != 0,
                record->mGame.mOverrideDamageToWeaponMult });
        // The effects of the ammunition of the condition kind change a shot of a gun of New Vegas (a swing has no
        // ammunition; Fallout 3 has no such effect)
        if (!settings.mFallout3 && !stats.mMelee && stats.mAmmo != 0)
            points = applyAmmoEffects(stats.mAmmo, 4, points);
        // The perks change what an item takes (the entry point 68 of New Vegas, FalloutNV.exe 0x891360)
        if (!settings.mFallout3)
            points = std::max(perkNumber(FalloutScript::EntryPoint::itemDamage, attacker, points, "item damage"), 0.0);
        mEquipment.wear(attacker, stats.mWeapon, points);
    }

    void FalloutScripts::wearArmorOfHit(FalloutScript::FormId victim, int limb, double damage, double resistance,
        double threshold, double remaining, double scale)
    {
        // Only the armor of the player wears, one piece for a blow: the head for a blow at the head (the parts 1 and 2), the
        // upper body for any other (Mac round 12AW S12)
        if (victim != mPlayer)
            return;
        // New Vegas wears armor by its threshold too, so armor that only has a threshold wears (FalloutNV.exe 0x9B5A30, Mac
        // round 12BA A); Fallout 3's armor has the resistance only
        double points = FalloutScript::Wear::armorPoints(wearSettings(), damage, resistance, threshold, remaining,
                                  damageSettings().mMinimumThroughThreshold)
            * scale;
        if (points <= 0)
            return;
        if (mGame == FalloutScript::Game::NewVegas)
            points = std::max(perkNumber(FalloutScript::EntryPoint::itemDamage, victim, points, "item damage"), 0.0);
        const bool head = limb == 1 || limb == 2;
        FalloutScript::FormId chosen = 0;
        const auto pick = [&](std::uint32_t slot) {
            for (const FalloutScript::Equipment::WornPiece& piece : mEquipment.wornArmor(victim))
            {
                FalloutScript::ItemInfo info;
                if (chosen == 0 && itemInfo(piece.mItem, info) && (info.mSlots & slot) != 0)
                {
                    chosen = piece.mItem;
                }
            }
        };
        if (head)
        {
            pick(FalloutScript::BipedSlot::head);
            if (chosen == 0)
                pick(FalloutScript::BipedSlot::hair);
        }
        else
            pick(FalloutScript::BipedSlot::upperBody);
        if (chosen != 0)
            mEquipment.wear(victim, chosen, points);
    }

    std::optional<double> FalloutScripts::derivedValue(FalloutScript::FormId actor, int value,
        const std::function<double(int)>& permanent, const std::function<double(int)>& current)
    {
        namespace AV = FalloutScript::ActorValue;
        namespace Derived = FalloutScript::DerivedStats;
        const FalloutScript::DerivedStatSettings& settings = derivedSettings();
        switch (value)
        {
            // These go by the current attributes, with what a chem or a crippled limb takes away (fallout-rules.md
            // E.1.2 to E.1.7; the executables read them with the flag 0 at 0x643CE3)
            case AV::actionPoints:
                return Derived::actionPoints(settings, current(AV::agility));
            case AV::carryWeight:
                return Derived::carryWeight(settings, current(AV::strength));
            case AV::criticalChance:
                return Derived::criticalChance(settings, current(AV::luck));
            case AV::meleeDamage:
                return Derived::meleeDamage(settings, current(AV::strength));
            case AV::unarmedDamage:
                return Derived::unarmedDamage(settings, current(AV::unarmed));
            case AV::poisonResist:
                return Derived::poisonResist(settings, current(AV::endurance));
            case AV::radResist:
                return Derived::radResist(settings, current(AV::endurance));
            case AV::healRate:
                // Everyone's, as the executables do: the player's breath lasts by it, and every actor heals by it
                return Derived::healRate(settings, permanent(AV::endurance));
            case AV::health:
                break;
            default:
                if (value >= AV::firstSkill && value <= AV::lastSkill)
                    return playerSkill(actor, value, current);
                return std::nullopt;
        }
        // The health starts from the base health of the record, which a record that has a template takes from it. A
        // levelled list in the place of the template gives one of its characters, the one that the cell shows for this
        // reference (the chain is followed with the seed of the reference, as for the level)
        ESM::FormId base;
        if (!baseOf(actor, base) || base.isZeroOrUnset())
            return std::nullopt;
        const std::uint32_t seed = OFClass::ESM4Impl::actorSeed(ESM::FormId::fromUint32(actor), base);
        const ESM4::FalloutStats* stats = nullptr;
        bool isCreature = false;
        if (const ESM4::Npc* npc = mStore.get<ESM4::Npc>().search(base))
            stats = &statsRecordOf(mStore, *npc, seed, rollOf(actor)).mFalloutStats;
        else if (const ESM4::Creature* creature = mStore.get<ESM4::Creature>().search(base))
        {
            isCreature = true;
            stats = &statsRecordOf(mStore, *creature, seed, rollOf(actor)).mFalloutStats;
        }
        if (stats == nullptr || !stats->mKnown)
            return std::nullopt;
        // A creature has the health of its record (the radroach of the Vault 101 tutorial 5, two blows of a BB gun)
        if (isCreature)
            return std::max<double>(stats->mHealth, 1.0);
        const double endurance = permanent(AV::endurance);
        if (actor == mPlayer)
            return Derived::playerHealth(settings, stats->mHealth, endurance, mProgress.level());
        int level = 1;
        levelOf(actor, mProgress.level(), level);
        return Derived::npcHealth(settings, stats->mHealth, endurance, level);
    }

    void FalloutScripts::forEachTopic(const std::function<void(const ESM4::Dialogue&)>& function) const
    {
        for (const ESM4::Dialogue& topic : mStore.get<ESM4::Dialogue>())
            function(topic);
    }

    void FalloutScripts::forEachInfo(const std::function<void(const ESM4::DialogInfo&)>& function) const
    {
        for (const ESM4::DialogInfo& info : mStore.get<ESM4::DialogInfo>())
            function(info);
    }

    bool FalloutScripts::hasDialogue() const
    {
        return mStore.get<ESM4::Dialogue>().getSize() > 0;
    }

    bool FalloutScripts::hasCombat() const
    {
        return mStore.get<ESM4::Weapon>().getSize() > 0 && mStore.get<ESM4::Npc>().getSize() > 0;
    }

    bool FalloutScripts::sayTopic(FalloutScript::FormId reference, FalloutScript::FormId topic,
        FalloutScript::FormId listener, bool forceSubtitles, bool followUps, FalloutScript::FormId voice)
    {
        ESM::FormId base;
        if (voice != 0)
            base = ESM::FormId::fromUint32(voice);
        if (reference == 0 || topic == 0 || (voice == 0 && !conditionBaseOf(reference, base)))
        {
            const std::lock_guard lock(mDialogueMutex);
            if (mSayLogged.try_emplace({ reference, topic }, true).second)
                Log(Debug::Info) << "Say: " << std::hex << reference << " is to say topic " << topic << std::dec
                                 << ", which cannot be done (the speaker or the topic is not there)";
            return false;
        }
        std::vector<SaidLine> lines;
        bool saidNothing = false;
        {
            const std::lock_guard lock(mDialogueMutex);
            // The player is the listener when none is named (and is the one conditions on the target are about then)
            // A character that is spoken to is a speaker as well, when the two talk to each other
            ESM::FormId listenerBase;
            const bool toCharacter = listener != 0 && listener != mPlayer;
            if (toCharacter && !conditionBaseOf(listener, listenerBase))
                listenerBase = ESM::FormId();
            const FalloutScript::DialogueView view = mDialogue.say({ reference, numberOf(base) }, topic,
                toCharacter ? listener : 0, followUps, !followUps, toCharacter ? numberOf(listenerBase) : 0);
            // The first time that a character is told to say a topic is logged, with what came of it: a script that
            // says something to the player that nobody hears, or nothing, is otherwise silent. So is the first time
            // after that when the answer is not the same, a topic that had a line and has none (or the other way round)
            const bool nothing = view.mLines.empty();
            saidNothing = nothing;
            const auto [logged, first] = mSayLogged.try_emplace({ reference, topic }, nothing);
            if (first || logged->second != nothing)
            {
                logged->second = nothing;
                const ESM4::Dialogue* record = mDialogue.topic(topic);
                Log(Debug::Info) << "Say: " << std::hex << reference << std::dec << " is to say topic "
                                 << (record != nullptr ? record->mEditorId : std::string("(not there)")) << " ("
                                 << std::hex << topic << std::dec << "): "
                                 << (view.mLines.empty() ? std::string("nothing it can say")
                                                         : std::to_string(view.mLines.size()) + " line(s)");
            }
            for (std::size_t i = 0; i < view.mLines.size(); ++i)
            {
                const FalloutScript::DialogueLine& line = view.mLines[i];
                SaidLine& said = lines.emplace_back();
                // The other character of an exchange says its lines with its own voice
                const FalloutScript::FormId lineSpeaker = line.mSpeaker != 0 ? line.mSpeaker : reference;
                said.mSpeaker = lineSpeaker != reference ? lineSpeaker : 0;
                said.mVoice = voiceFile(lineSpeaker, line);
                said.mText = line.mText;
                said.mEmotion = { line.mEmotion, line.mEmotionValue, line.mEmotionAnimation };
                said.mSeconds = lineSeconds(line.mText);
                said.mTopic = topic;
                said.mSpeakerBase = line.mSpeakerBase != 0 ? line.mSpeakerBase : numberOf(base);
                said.mForceSubtitles = forceSubtitles;
                // The response is over with its last line: its end script runs then, not when the speaker is told
                // to say it (with follow-ups the end scripts have run, they decide which response comes next)
                if (!followUps && (i + 1 == view.mLines.size() || view.mLines[i + 1].mInfo != line.mInfo))
                    said.mEndInfo = line.mInfo;
            }
        }
        if (lines.empty())
        {
            // When no response of the topic can be said the game does not leave the script of the speaker waiting for
            // the end of a line: it tells it at once, inside the command, that it is done (the script of the birth
            // scene of Tale of Two Wastelands calls SayTo every frame while its Dad has nothing to say between two
            // stages, and goes on only because of this). The block runs in the next frame, after the one that called
            // the command has ended, as the game sets a flag that its next pass over the blocks takes.
            if (saidNothing)
            {
                const std::lock_guard lock(mDialogueMutex);
                const std::pair<FalloutScript::FormId, FalloutScript::FormId> told{ reference, topic };
                if (std::find(mNothingSaid.begin(), mNothingSaid.end(), told) == mNothingSaid.end())
                    mNothingSaid.push_back(told);
            }
            return false;
        }
        lines.back().mEnd = true;
        queueSaying(reference, std::move(lines));
        return true;
    }

    void FalloutScripts::queueSaying(FalloutScript::FormId reference, std::vector<SaidLine> lines)
    {
        if (std::this_thread::get_id() == mMainThread)
        {
            startSaying(reference, std::move(lines));
            return;
        }
        // The response is said (it is marked as said, its begin script ran): the lines wait for the thread of the frame
        // where a save finds them too. They start in their place among the other actions of the queue
        const std::uint64_t ticket = mQueuedSayings.push(reference, std::move(lines));
        runOnMainThread([this, ticket] {
            if (std::optional<FalloutScript::SayingQueue::Entry> entry = mQueuedSayings.take(ticket))
                startSaying(entry->mReference, std::move(entry->mLines));
        });
    }

    void FalloutScripts::startQueuedSayings()
    {
        for (FalloutScript::SayingQueue::Entry& entry : mQueuedSayings.takeAll())
            startSaying(entry.mReference, std::move(entry.mLines));
    }

    void FalloutScripts::converse(
        FalloutScript::FormId speaker, FalloutScript::FormId target, FalloutScript::FormId topic)
    {
        // With no topic the exchange starts with the greeting, as it does with the player
        if (const FalloutScript::FormId first = packageTopic(topic); first != 0)
            sayTopic(speaker, first, target, false, true);
    }

    FalloutScript::FormId FalloutScripts::packageTopic(FalloutScript::FormId topic)
    {
        if (topic != 0)
            return topic;
        const std::lock_guard lock(mDialogueMutex);
        return mDialogue.findTopic(FalloutScript::DialogueManager::greetingTopic);
    }

    float FalloutScripts::lineSeconds(const std::string& text)
    {
        // How long a line takes to read: the time that a response stays when there is no voice to wait for
        constexpr float secondsPerCharacter = 0.055f;
        constexpr float shortest = 1.5f;
        constexpr float longest = 12.f;
        return std::clamp(static_cast<float>(text.size()) * secondsPerCharacter, shortest, longest);
    }

    const FalloutScript::VoiceIndex& FalloutScripts::voices()
    {
        const std::lock_guard lock(mVoiceMutex);
        if (!mVoiceIndexBuilt)
        {
            mVoiceIndexBuilt = true;
            if (const Resource::ResourceSystem* resources = OFBase::Environment::get().getResourceSystem())
                for (const VFS::Path::Normalized& path :
                    resources->getVFS()->getRecursiveDirectoryIterator("sound/voice/"))
                    mVoiceIndex.add(path.value());
            Log(Debug::Info) << "Voice files: " << mVoiceIndex.size();
        }
        return mVoiceIndex;
    }

    std::vector<std::string> FalloutScripts::soundFilesOf(FalloutScript::FormId id)
    {
        {
            const std::lock_guard lock(mSoundFilesMutex);
            const auto found = mSoundFiles.find(id);
            if (found != mSoundFiles.end())
                return found->second;
        }
        std::vector<std::string> files;
        if (const ESM4::Sound* sound = mStore.get<ESM4::Sound>().search(refId(id)))
            if (const Resource::ResourceSystem* resources = OFBase::Environment::get().getResourceSystem())
                // A sound record can name a folder (half of the sound records of New Vegas do), of which the game plays
                // one file
                for (const VFS::Path::Normalized& file :
                    OFSound::falloutSoundFiles(sound->mSoundFile, *resources->getVFS()))
                    files.push_back(file.value());
        const std::lock_guard lock(mSoundFilesMutex);
        mSoundFiles.emplace(id, files);
        return files;
    }

    FalloutScript::FormId FalloutScripts::soundByEditorId(std::string_view name)
    {
        const std::lock_guard lock(mSoundNamesMutex);
        if (!mSoundNamesBuilt)
        {
            mSoundNamesBuilt = true;
            for (const ESM4::Sound& sound : mStore.get<ESM4::Sound>())
                if (!sound.mEditorId.empty())
                    // The executable's table of editor ids keeps the last form put in under a name (Mac round 12AI A4)
                    mSoundNames[Misc::StringUtils::lowerCase(sound.mEditorId)] = sound.mId.toUint32();
        }
        const auto found = mSoundNames.find(Misc::StringUtils::lowerCase(name));
        return found != mSoundNames.end() ? found->second : 0;
    }

    bool FalloutScripts::playInterfaceSound(std::string_view name)
    {
        OFBase::SoundManager* sound = OFBase::Environment::get().getSoundManager();
        if (sound == nullptr)
            return false;
        const FalloutScript::FormId id = soundByEditorId(name);
        const std::vector<std::string> files = id != 0 ? soundFilesOf(id) : std::vector<std::string>();
        {
            // Said once for each name: what the data gives, as the file that the interface plays
            const std::lock_guard lock(mSoundNamesMutex);
            if (mInterfaceSoundsLogged.emplace(Misc::StringUtils::lowerCase(name)).second)
            {
                if (id == 0)
                    Log(Debug::Warning) << "Interface sound " << name << ": no sound record has this editor id";
                else if (files.empty())
                    Log(Debug::Warning) << "Interface sound " << name << ": the sound record has no file";
                else
                    Log(Debug::Info) << "Interface sound " << name << ": " << files.size() << " file(s), the first is "
                                     << files[0];
            }
        }
        if (files.empty())
            return false;
        // The interface's sounds are one file each; a sound that names a folder plays its first file
        sound->playSound(
            VFS::Path::Normalized(files[0]), 1.f, 1.f, OFSound::Type::Sfx, OFSound::PlayMode::OverlapNoEnv);
        return true;
    }

    std::string FalloutScripts::voiceFile(FalloutScript::FormId speaker, const FalloutScript::DialogueLine& line)
    {
        // A response can name a sound record (TRDT) to be said in place of a voice file; when its file is there that is
        // what is said (the first one of a folder), and when it is not the voice files are looked for as for any other
        // response
        if (line.mSound != 0)
        {
            const std::vector<std::string> files = soundFilesOf(line.mSound);
            if (!files.empty())
                return files.front();
        }
        const FalloutScript::VoiceIndex& index = voices();
        if (index.size() == 0 || line.mInfo == 0)
            return {};
        // The folder of a response is that of the plugin that has it: the one that its id names, or one that is loaded
        // after it and overrides it. The plugin has the files of the lines it records, the id counting from its 24
        // bits. The one loaded last is looked in first: a plugin that overrides a response and records it again is
        // heard, and one that overrides it without a recording leaves the voice of the plugin before it.
        std::vector<std::string> plugins;
        const std::size_t own = line.mInfo >> 24;
        for (std::size_t i = mContentFiles.size(); i-- > own;)
        {
            // A plugin that has a response of its own with the same lower digits has the file of that one (the ids of
            // different plugins count from the same numbers)
            if (i != own
                && mStore.get<ESM4::DialogInfo>().search(
                    refId((static_cast<FalloutScript::FormId>(i) << 24) | (line.mInfo & 0xFFFFFF))))
                continue;
            plugins.push_back(Misc::StringUtils::lowerCase(mContentFiles[i]));
        }
        // The response's speaker (ANAM) gives the voice type when it has one, and the one who says it otherwise
        // (0x616FA0 at 0x617049-0x617073, FO3 0x56348B-0x56349F). A character's is its own (VTCK) or that of its race
        // for its sex (0x6046A0), a creature's its own.
        FalloutScript::FormId voice = 0;
        if (const ESM4::Npc* npc = mStore.get<ESM4::Npc>().search(refId(line.mVoiceBase)))
        {
            voice = numberOf(npc->mVoice);
            const bool female = npc->mIsFONV ? (npc->mBaseConfig.fo3.flags & ESM4::Npc::FO3_Female) != 0
                                             : (npc->mBaseConfig.tes5.flags & ESM4::Npc::TES5_Female) != 0;
            if (const ESM4::Race* race = mStore.get<ESM4::Race>().search(refId(numberOf(npc->mRace)));
                voice == 0 && race != nullptr)
                voice = numberOf(race->mDefaultVoice[female ? 1 : 0]);
        }
        else if (const ESM4::Creature* creature = mStore.get<ESM4::Creature>().search(refId(line.mVoiceBase)))
            voice = numberOf(creature->mVoice);
        FalloutScript::ActorTraits traits;
        if (voice == 0 && traitsOf(speaker, traits))
            voice = traits.mVoice;
        std::string voiceType;
        if (voice != 0)
            if (const ESM4::VoiceType* type = mStore.get<ESM4::VoiceType>().search(refId(voice)))
                voiceType = type->mEditorId;
        return index.find(plugins, voiceType, line.mInfo, line.mNumber);
    }

    void FalloutScripts::startSaying(FalloutScript::FormId reference, std::vector<SaidLine> lines)
    {
        // A character that says a line is not interrupted by the next: they come one after the other
        Saying saying;
        saying.mReference = reference;
        saying.mLines = std::move(lines);
        for (Saying& other : mSayings)
            if (other.mReference == reference)
            {
                for (SaidLine& line : saying.mLines)
                    other.mLines.push_back(std::move(line));
                return;
            }
        mSayings.push_back(std::move(saying));
    }

    void FalloutScripts::cutOffSaying(FalloutScript::FormId reference)
    {
        const auto saying = std::find_if(
            mSayings.begin(), mSayings.end(), [reference](const Saying& other) { return other.mReference == reference; });
        if (saying == mSayings.end())
            return;
        // The line that is said now may be another character's (in an exchange they take turns)
        FalloutScript::FormId speaker = reference;
        if (saying->mNext < saying->mLines.size() && saying->mLines[saying->mNext].mSpeaker != 0)
            speaker = saying->mLines[saying->mNext].mSpeaker;
        mSayings.erase(saying);
        if (!OFBase::Environment::exists())
            return;
        OFBase::SoundManager* sound = OFBase::Environment::get().getSoundManager();
        const OFWorld::Ptr ptr = findReference(speaker);
        if (sound != nullptr && !ptr.isEmpty())
            sound->stopSay(ptr);
    }

    void FalloutScripts::cutOffRadioSaying(FalloutScript::FormId reference)
    {
        const auto saying = std::find_if(
            mSayings.begin(), mSayings.end(), [reference](const Saying& other) { return other.mReference == reference; });
        if (saying != mSayings.end() && saying->mNext < saying->mLines.size() && saying->mLines[saying->mNext].mRadio)
            cutOffSaying(reference);
    }

    void FalloutScripts::dropWorldRadioSongs()
    {
        // (an if, not a conditional expression: the pointer of the environment cannot be made from a null pointer)
        OFBase::SoundManager* sound = nullptr;
        if (OFBase::Environment::exists())
            sound = OFBase::Environment::get().getSoundManager();
        for (Saying& saying : mSayings)
        {
            if (saying.mNext >= saying.mLines.size())
                continue;
            // The song that plays now stops
            if (const SaidLine& line = saying.mLines[saying.mNext]; line.mRadio && line.mSong && saying.mStarted)
            {
                if (const OFWorld::Ptr speaker = findReference(line.mSpeaker != 0 ? line.mSpeaker : saying.mReference);
                    sound != nullptr && !speaker.isEmpty())
                    sound->stopSay(speaker);
                saying.mStarted = false;
            }
            // and the songs that were queued are not said (the end of what was said is kept for the line that is left)
            bool ended = false;
            const auto from = saying.mLines.begin() + static_cast<std::ptrdiff_t>(saying.mNext);
            const auto removed = std::remove_if(from, saying.mLines.end(), [&ended](const SaidLine& line) {
                if (!line.mRadio || !line.mSong)
                    return false;
                ended = ended || line.mEnd;
                return true;
            });
            saying.mLines.erase(removed, saying.mLines.end());
            if (ended && saying.mNext < saying.mLines.size())
                saying.mLines.back().mEnd = true;
        }
    }

    bool FalloutScripts::inConversationWith(FalloutScript::FormId reference)
    {
        const std::lock_guard lock(mDialogueMutex);
        return mDialogue.active() && mDialogue.speaker().mReference == reference;
    }

    bool FalloutScripts::isTalking(FalloutScript::FormId reference)
    {
        if (reference == 0 || std::this_thread::get_id() != mMainThread)
            return false;
        if (inConversationWith(reference))
            return true;
        for (const Saying& saying : mSayings)
            if (saying.mStarted && saying.mNext < saying.mLines.size())
            {
                const FalloutScript::FormId speaker = saying.mLines[saying.mNext].mSpeaker;
                if ((speaker != 0 ? speaker : saying.mReference) == reference)
                    return true;
            }
        return false;
    }

    void FalloutScripts::keepEmotion(FalloutScript::FormId speaker, const FalloutScript::LineEmotion& emotion)
    {
        const std::lock_guard lock(mLineEmotionMutex);
        mLineEmotions[speaker] = emotion;
    }

    FalloutScript::LineEmotion FalloutScripts::emotionOf(FalloutScript::FormId speaker)
    {
        const std::lock_guard lock(mLineEmotionMutex);
        const auto found = mLineEmotions.find(speaker);
        return found != mLineEmotions.end() ? found->second : FalloutScript::LineEmotion();
    }

    void FalloutScripts::raiseNothingSaid()
    {
        std::vector<std::pair<FalloutScript::FormId, FalloutScript::FormId>> told;
        {
            const std::lock_guard lock(mDialogueMutex);
            told.swap(mNothingSaid);
        }
        for (const auto& [speaker, topic] : told)
            mObjects.trigger(
                speaker, FalloutScript::BlockType::SayToDone, 0, [topic = topic](const FalloutScript::Block& block) {
                    return FalloutScript::blockIsForForm(block, topic);
                });
    }

    void FalloutScripts::updateVoices(float frametime)
    {
        // Nothing to look after in most frames, and the sound is not there before the game is
        const auto conversationState = static_cast<VoiceState>(mConversationVoice.load());
        if (mSayings.empty() && conversationState != VoiceState::Pending && conversationState != VoiceState::Playing)
            return;
        OFBase::SoundManager* sound = OFBase::Environment::get().getSoundManager();
        OFBase::World* world = OFBase::Environment::get().getWorld();
        if (sound == nullptr || world == nullptr)
            return;

        // The voice of the conversation
        {
            const std::lock_guard lock(mDialogueMutex);
            const auto state = static_cast<VoiceState>(mConversationVoice.load());
            if (state == VoiceState::Pending || state == VoiceState::Playing)
            {
                const OFWorld::Ptr speaker = findReference(mConversationVoiceSpeaker);
                if (speaker.isEmpty())
                    mConversationVoice = static_cast<int>(VoiceState::Done);
                else if (state == VoiceState::Pending)
                {
                    sound->say(speaker, VFS::Path::Normalized(mConversationVoiceFile));
                    // Without an output to play on (or a file that does not decode) nothing is said and the lines wait
                    // as long as they take to read
                    mConversationVoice
                        = static_cast<int>(sound->sayActive(speaker) ? VoiceState::Playing : VoiceState::None);
                }
                else if (!sound->sayActive(speaker))
                    mConversationVoice = static_cast<int>(VoiceState::Done);
            }
        }

        // The lines that characters say outside of a conversation
        const OFWorld::Ptr player = world->getPlayerPtr();
        // What the lines that are over bring about, in order: the end script of a response that ended with the line,
        // then the script of the speaker, which is told when it has said all that it was told to
        struct Over
        {
            FalloutScript::FormId mSpeaker = 0; // who said the line
            FalloutScript::FormId mTopic = 0;
            FalloutScript::FormId mEndInfo = 0;
            FalloutScript::FormId mBase = 0;
            bool mDone = false;
            FalloutScript::FormId mTold = 0; // the character that was told to say it, whose script is told it is over
        };
        std::vector<Over> finished;
        for (auto saying = mSayings.begin(); saying != mSayings.end();)
        {
            // The line is said by the character that was told to say them, or by the other of an exchange
            const auto sayerOf
                = [&](const SaidLine& line) { return line.mSpeaker != 0 ? line.mSpeaker : saying->mReference; };
            const OFWorld::Ptr speaker = saying->mNext < saying->mLines.size()
                ? findReference(sayerOf(saying->mLines[saying->mNext]))
                : OFWorld::Ptr();
            if (speaker.isEmpty() || saying->mNext >= saying->mLines.size())
            {
                // A speaker who is not there any more does not say what is left, but what the responses do is done
                if (saying->mNext < saying->mLines.size())
                    for (std::size_t i = saying->mNext; i < saying->mLines.size(); ++i)
                        if (saying->mLines[i].mEndInfo != 0)
                            finished.push_back(
                                { sayerOf(saying->mLines[i]), saying->mLines[i].mTopic, saying->mLines[i].mEndInfo,
                                    saying->mLines[i].mSpeakerBase, false, saying->mReference });
                saying = mSayings.erase(saying);
                continue;
            }
            const SaidLine& line = saying->mLines[saying->mNext];
            if (!saying->mStarted)
            {
                saying->mStarted = true;
                saying->mWait = line.mSeconds;
                keepEmotion(sayerOf(line), line.mEmotion);
                bool voiced = false;
                if (!line.mVoice.empty())
                {
                    sound->say(speaker, VFS::Path::Normalized(line.mVoice),
                        line.mRadio ? OFSound::Type::Radio : OFSound::Type::Voice);
                    voiced = sound->sayActive(speaker);
                }
                saying->mWait = voiced ? 0.f : line.mSeconds;
                // What is said is taken when subtitles are on, when there is no voice to hear or when the script that said
                // it forced them. The executable tests no distance here: the display tests the speaker's place when it
                // chooses what to show (Mac round 12BB G4)
                // The cells of an exterior worldspace are one place, an interior is the cell
                const auto sameplace = [&] {
                    const auto* at = speaker.getCell();
                    const auto* with = player.getCell();
                    if (at == with)
                        return true;
                    return at != nullptr && with != nullptr && at->isExterior() && with->isExterior()
                        && at->getCell()->getWorldSpace() == with->getCell()->getWorldSpace();
                };
                const float distance = player.isEmpty() || !sameplace()
                    ? std::numeric_limits<float>::max()
                    : (speaker.getRefData().getPosition().asVec3() - player.getRefData().getPosition().asVec3())
                          .length();
                // (a line with no words, the end of what a character that is gone said, shows nothing)
                if (!line.mText.empty()
                    && (!voiced || line.mForceSubtitles || mWorldState.alwaysSubtitles(sayerOf(line))
                        || Settings::gui().mSubtitles))
                {
                    // The subtitles of the display (the executable's HUD tile `Subtitles`): the line stays as long as
                    // its text takes at fNoticeTextTimePerCharacter (0.06 in the executable, 0.08 in the files), from
                    // the moment it is said, and of several said at once the nearest speaker's is shown. The text is
                    // the response as it stands: the executable puts no name before it (Mac round 12AQ B3)
                    FalloutScript::Hud::Subtitle subtitle;
                    subtitle.mText = line.mText;
                    subtitle.mSeconds
                        = static_cast<float>(line.mText.size() * gameSettingValue("fNoticeTextTimePerCharacter"));
                    subtitle.mDistance = distance;
                    subtitle.mForced = line.mForceSubtitles;
                    subtitle.mKind = speaker == player ? 0 : 2;
                    mHudSubtitles.push(std::move(subtitle));
                }
            }
            else
            {
                saying->mWait -= frametime;
                // A voice that plays is waited for; a line without one stays as long as it takes to read
                if (!sound->sayActive(speaker) && saying->mWait <= 0)
                {
                    if (line.mEndInfo != 0 || line.mEnd)
                        finished.push_back({ sayerOf(line), line.mTopic, line.mEndInfo, line.mSpeakerBase, line.mEnd,
                            saying->mReference });
                    ++saying->mNext;
                    saying->mStarted = false;
                }
            }
            ++saying;
        }
        // The script of a character that has said what it was told to goes on (Begin SayToDone Topic): the blocks that
        // name the topic that was said, and those that name none. It can say more, so this waits until the lines are
        // no longer being walked.
        for (const Over& over : finished)
        {
            if (over.mEndInfo != 0)
            {
                const std::lock_guard lock(mDialogueMutex);
                mDialogue.finishSaid({ over.mSpeaker, over.mBase }, over.mEndInfo, over.mTopic);
            }
            if (over.mDone)
                mObjects.trigger(over.mTold, FalloutScript::BlockType::SayToDone, 0,
                    [topic = over.mTopic](
                        const FalloutScript::Block& block) { return FalloutScript::blockIsForForm(block, topic); });
        }
    }

    bool FalloutScripts::sayConversationLine(std::size_t index)
    {
        const std::lock_guard lock(mDialogueMutex);
        const FalloutScript::DialogueView& view = mDialogue.view();
        if (!mDialogue.active() || index >= view.mLines.size())
            return false;
        mConversationVoiceFile = voiceFile(mDialogue.speaker().mReference, view.mLines[index]);
        mConversationVoiceSpeaker = mDialogue.speaker().mReference;
        const FalloutScript::DialogueLine& line = view.mLines[index];
        keepEmotion(line.mSpeaker != 0 ? line.mSpeaker : mConversationVoiceSpeaker,
            { line.mEmotion, line.mEmotionValue, line.mEmotionAnimation });
        if (mConversationVoiceFile.empty())
        {
            mConversationVoice = static_cast<int>(VoiceState::None);
            return false;
        }
        Log(Debug::Info) << "Voice: " << mConversationVoiceFile;
        mConversationVoice = static_cast<int>(VoiceState::Pending);
        return true;
    }

    void FalloutScripts::stopConversationVoice()
    {
        const std::lock_guard lock(mDialogueMutex);
        if (mConversationVoice.load() == static_cast<int>(VoiceState::None))
            return;
        const FalloutScript::FormId speaker = mConversationVoiceSpeaker;
        mConversationVoice = static_cast<int>(VoiceState::None);
        // The sound is the business of the thread of the frame
        runOnMainThread([this, speaker] {
            const OFWorld::Ptr ptr = findReference(speaker);
            if (!ptr.isEmpty())
                OFBase::Environment::get().getSoundManager()->stopSay(ptr);
        });
    }

    bool FalloutScripts::startConversation(const OFWorld::Ptr& speaker, FalloutScript::FormId topic)
    {
        const FalloutScript::FormId reference = referenceOf(speaker);
        ESM::FormId base;
        // A talking activator speaks for a character (the intercom of Vault 101): the responses are those of the
        // character
        if (reference == 0 || !conditionBaseOf(reference, base) || base.isZeroOrUnset())
            return false;
        const std::lock_guard lock(mDialogueMutex);
        if (mDialogue.active())
            return mDialogue.speaker().mReference == reference;
        const FalloutScript::DialogueView& view = mDialogue.start({ reference, numberOf(base) }, topic);
        // A character with nothing to say and nothing to pick from does not talk
        if (view.mLines.empty() && view.mOptions.empty())
        {
            mDialogue.end();
            return false;
        }
        mSpeakerName = std::string(speaker.getClass().getName(speaker));
        // What the character was saying for its radio stops: the conversation has the voice of the character now
        runOnMainThread([this, reference] { cutOffRadioSaying(reference); });
        return true;
    }

    bool FalloutScripts::talkTo(const OFWorld::Ptr& speaker, FalloutScript::FormId topic)
    {
        if (!startConversation(speaker, topic))
            return false;
        OFBase::Environment::get().getWindowManager()->pushGuiMode(OFGui::GM_DialogMenu, speaker);
        return true;
    }

    OFWorld::Ptr FalloutScripts::conversationSpeaker()
    {
        FalloutScript::FormId reference = 0;
        {
            const std::lock_guard lock(mDialogueMutex);
            if (mDialogue.active())
                reference = mDialogue.speaker().mReference;
        }
        return reference != 0 ? findReference(reference) : OFWorld::Ptr();
    }

    bool FalloutScripts::speakPackage(
        const OFWorld::Ptr& speaker, const ESM4::AIPackage& package, const OFWorld::Ptr& listener, std::string* busy)
    {
        const FalloutScript::FormId reference = referenceOf(speaker);
        if (reference == 0 || speaker.isEmpty())
            return true;
        const FalloutScript::FormId topic = package.mDialogue.mTopic;
        const bool toPlayer = listener.isEmpty();
        const FalloutScript::FormId target = toPlayer ? mPlayer : referenceOf(listener);
        // With another character the games make it a conversation of the two, a Say To package as well
        if (!toPlayer)
        {
            converse(reference, target, topic);
            return true;
        }
        if (package.mDialogue.mType == ESM4::AIPackage::DialogueData::SayTo)
        {
            // One response of the topic, said to the player, and that is all
            if (!sayTopic(reference, packageTopic(topic), 0, false, false))
                Log(Debug::Info) << "Package " << package.mEditorId << " of " << speaker.getCellRef().getRefId()
                                 << ": there is nothing it can say";
            return true;
        }
        // A conversation with the player is the interface: it waits for the player to be done with the one that is
        // open, a message or a menu
        OFBase::WindowManager* windows = OFBase::Environment::get().getWindowManager();
        if (windows != nullptr && windows->isGuiMode())
        {
            if (busy != nullptr)
            {
                *busy = "mode " + std::to_string(static_cast<int>(windows->getMode()));
                if (windows->isConsoleMode())
                    *busy += ", the console";
                if (windows->isPostProcessorHudVisible())
                    *busy += ", the post-processor HUD";
                if (windows->isInteractiveMessageBoxActive())
                    *busy += ", a message box";
            }
            return false;
        }
        if (!talkTo(speaker, topic))
            Log(Debug::Info) << "Package " << package.mEditorId << " of " << speaker.getCellRef().getRefId()
                             << ": it has nothing to say to the player";
        return true;
    }

    bool FalloutScripts::isSaying(const OFWorld::Ptr& speaker) const
    {
        const FalloutScript::FormId reference = referenceOf(speaker);
        return reference != 0 && std::any_of(mSayings.begin(), mSayings.end(), [reference](const Saying& saying) {
            // The one who was told to say, or the one whose line is being said in an exchange of two characters
            return saying.mReference == reference
                || (saying.mNext < saying.mLines.size() && saying.mLines[saying.mNext].mSpeaker == reference);
        });
    }

    FalloutScripts::Conversation FalloutScripts::conversation() const
    {
        const std::lock_guard lock(mDialogueMutex);
        Conversation result;
        result.mActive = mDialogue.active();
        result.mView = mDialogue.view();
        result.mSpeakerName = mSpeakerName;
        for (const FalloutScript::DialogueLine& line : result.mView.mLines)
        {
            result.mLineDurations.push_back(lineSeconds(line.mText));
            result.mDuration += result.mLineDurations.back();
        }
        return result;
    }

    void FalloutScripts::chooseOption(FalloutScript::FormId topic)
    {
        const std::lock_guard lock(mDialogueMutex);
        mDialogue.choose(topic);
    }

    void FalloutScripts::finishResponse()
    {
        const std::lock_guard lock(mDialogueMutex);
        mDialogue.finish();
    }

    void FalloutScripts::endConversation()
    {
        const std::lock_guard lock(mDialogueMutex);
        mDialogue.end();
    }

    void FalloutScripts::endPlayerConversation()
    {
        {
            const std::lock_guard lock(mDialogueMutex);
            if (!mDialogue.active())
                return;
        }
        runOnMainThread([this] {
            stopConversationVoice();
            endConversation();
            OFBase::WindowManager* windows = OFBase::Environment::get().getWindowManager();
            if (windows->containsMode(OFGui::GM_DialogMenu))
                windows->removeGuiMode(OFGui::GM_DialogMenu);
        });
    }

    FalloutScript::FormId FalloutScripts::cellForm(const OFWorld::CellStore& cell) const
    {
        const ESM::FormId* form = cell.getCell()->getId().getIf<ESM::FormId>();
        return form != nullptr ? numberOf(*form) : 0;
    }

    FalloutScript::FormId FalloutScripts::queueCellOf(FalloutScript::FormId reference)
    {
        const OFWorld::Ptr ptr = findReference(reference);
        return ptr.isEmpty() || !ptr.isInCell() || leftLoadedCells(reference) ? 0 : cellForm(*ptr.getCell());
    }

    void FalloutScripts::leavesCell(const OFWorld::Ptr& ptr)
    {
        if (const FalloutScript::FormId reference = referenceOf(ptr); reference != 0)
            mOpenStates.leaveCell(reference, cellForm(*ptr.getCell()));
    }

    bool FalloutScripts::highProcessActors(std::vector<FalloutScript::FormId>& actors)
    {
        for (const OFWorld::Ptr& ptr : OFBase::Environment::get().getMechanicsManager()->highActors())
            if (const FalloutScript::FormId reference = referenceOf(ptr); reference != 0)
                actors.push_back(reference);
        return true;
    }

    void FalloutScripts::resurrectBody(FalloutScript::FormId actor)
    {
        if (mDismemberment.resurrect(actor))
            criticalStageSet(actor, 0);
        mBodyPoses.erase(actor);
        if (mLaw)
            mLaw->law().dropCrimeList(actor); // 0x89F82E -> 0x41CF30
    }

    void FalloutScripts::resurrectProcess(FalloutScript::FormId actor, bool /*has3D*/)
    {
        // The death hour is the old process's (+0xA8, 0 in the new one, 0x906EE5), and so is the knock state (+0x13C,
        // 0x914297)
        mRespawn.revived(actor);
        mDismemberment.setDeathHour(actor, 0);
        mKnocks.start(actor, 0);
        // 0x89FA45 -> 0x89FB80 -> 0x574920(0), the slot that ResetInventory calls: what it holds and wears is made new
        // from its record, the weapon in hand (+0x114, +0x118, +0x135) with it. At once, as the script may go on to
        // give it things
        if (mActors.holdsItems(actor))
        {
            mRespawn.resetInventory(actor);
            mActors.resetItems(actor);
            mEquipment.reset(actor);
        }
        runOnMainThread([this, actor] {
            // The packages and the fight (+0x4 to +0x10, 0x8C5E2A; +0xE4, 0x91404D), the furniture (+0x140, +0x144,
            // 0x9142B5) and the idles (+0x1C0, 0x914211; +0x350, 0x8D7C08) went with the old process
            mCombat.stop(actor);
            mScriptPackages.erase(actor);
            mScriptedAttacks.erase(actor);
            mAi.set(actor, FalloutScript::AiState());
            {
                const std::lock_guard lock(mFurnitureMutex);
                mFurniture.erase(actor);
            }
            mActorStatus.update(actor, [](FalloutScript::ActorActivity& activity) {
                activity.mIdlePlaying = false;
                activity.mIdleDoneOnce = false;
                activity.mLastIdle = 0;
            });
            const OFWorld::Ptr ptr = findReference(actor);
            const FalloutScript::ProcessLevel level = OFBase::Environment::get().getMechanicsManager()->renewProcess(
                ptr.isEmpty() ? ESM::FormId::fromUint32(actor) : ptr.getCellRef().getRefNum(), ptr);
            // The modifiers are gone and the effects stay as they are (0x89F944 to 0x89FA4C): one that ends later takes
            // its change back all the same (0x82C810). The new process starts from level 3 (0x906DC0). What leaving and
            // entering the lists asked for is replaced by what that level does
            mMagicOn.erase(actor);
            mMagicWanted.erase(actor);
            switch (level)
            {
                case FalloutScript::ProcessLevel::High:
                case FalloutScript::ProcessLevel::MiddleHigh:
                    mMagicWanted[actor] = true; // 0x882943, 0x884084
                    break;
                case FalloutScript::ProcessLevel::MiddleLow:
                    mMagic.endAllEffects(actor); // 0x883240 -> 0x824970
                    break;
                default:
                    break;
            }
        });
    }

    void FalloutScripts::noteMagic(const OFWorld::Ptr& actor, bool on)
    {
        if (const FalloutScript::FormId reference = scriptReferenceOf(actor); reference != 0)
            mMagicWanted[reference] = on;
    }

    void FalloutScripts::settleMagic()
    {
        // The player of a new or a loaded game (0x86D3AF)
        if (mPlayer != 0 && !mMagicOn.contains(mPlayer))
            mMagicWanted[mPlayer] = true;
        for (const auto& [reference, on] : std::exchange(mMagicWanted, {}))
        {
            if (!on)
            {
                // A process of level 2 or 3 (0x8860D0 -> 0x8C2B60, 0x824970): every effect ends
                if (mMagicOn.erase(reference) != 0)
                    mMagic.endAllEffects(reference);
            }
            else if (!mActors.isDead(reference) && mMagicOn.insert(reference).second)
                mMagic.startListed(reference); // 0x882943, 0x884084: not for the dead (vfunc 0x22C)
        }
    }

    bool FalloutScripts::hasOwnBase(ESM::FormId base) const
    {
        // NV 0x47CDB0: a character or creature whose templates lead to a levelled list. The depth ends a loop of them
        for (int depth = 0; depth < 32 && !base.isZeroOrUnset(); ++depth)
        {
            if (const ESM4::Npc* npc = mStore.get<ESM4::Npc>().search(base))
                base = npc->mBaseTemplate;
            else if (const ESM4::Creature* creature = mStore.get<ESM4::Creature>().search(base))
                base = creature->mBaseTemplate;
            else
                return mStore.get<ESM4::LevelledNpc>().search(base) != nullptr
                    || mStore.get<ESM4::LevelledCreature>().search(base) != nullptr;
        }
        return false;
    }

    FalloutScript::FormId FalloutScripts::spellListOf(FalloutScript::FormId reference)
    {
        ESM::FormId base;
        if (!baseOf(reference, base) || base.isZeroOrUnset())
            return reference;
        // 0x47CE10: one of a levelled template gets a base of its own (0x47D130, 0x56B020, 0x575690), and so a list
        return hasOwnBase(base) ? reference : numberOf(base);
    }

    std::vector<FalloutScript::FormId> FalloutScripts::recordSpells(FalloutScript::FormId holder)
    {
        ESM::FormId base;
        if (!baseOf(holder, base) || base.isZeroOrUnset())
            base = ESM::FormId::fromUint32(holder); // the holder is a base
        const std::uint32_t seed = OFClass::ESM4Impl::actorSeed(ESM::FormId::fromUint32(holder), base);
        const std::vector<ESM::FormId>* spells = nullptr;
        if (const ESM4::Npc* npc = mStore.get<ESM4::Npc>().search(base))
            spells = &templateRecordOf(mStore, *npc, ESM4::Npc::Template_UseSpellList, seed, rollOf(holder)).mSpell;
        else if (const ESM4::Creature* creature = mStore.get<ESM4::Creature>().search(base))
            spells = &templateRecordOf(mStore, *creature, ESM4::Creature::Template_UseSpellList, seed, rollOf(holder))
                          .mSpell;
        std::vector<FalloutScript::FormId> result;
        if (spells != nullptr)
            for (const ESM::FormId& spell : *spells)
                result.push_back(numberOf(spell));
        return result;
    }

    std::vector<FalloutScript::FormId> FalloutScripts::raceSpells(FalloutScript::FormId actor)
    {
        std::vector<FalloutScript::FormId> result;
        ESM::FormId base;
        if (!baseOf(actor, base))
            return result;
        const ESM4::Npc* npc = mStore.get<ESM4::Npc>().search(base);
        if (npc == nullptr)
            return result;
        const std::uint32_t seed = OFClass::ESM4Impl::actorSeed(ESM::FormId::fromUint32(actor), base);
        const ESM4::Npc& traits = templateRecordOf(mStore, *npc, ESM4::Npc::Template_UseTraits, seed, rollOf(actor));
        if (const ESM4::Race* race = mStore.get<ESM4::Race>().search(traits.mRace))
            for (const ESM::FormId& spell : race->mBonusSpells)
                result.push_back(numberOf(spell));
        return result;
    }

    FalloutScript::FormId FalloutScripts::everyActorAbility()
    {
        for (const ESM4::DefaultObj& objects : mStore.get<ESM4::DefaultObj>())
            if (!objects.mData.everyActorAbility.isZeroOrUnset())
                return numberOf(objects.mData.everyActorAbility);
        return 0;
    }

    bool FalloutScripts::has3D(FalloutScript::FormId actor)
    {
        const OFWorld::Ptr ptr = findReference(actor);
        return !ptr.isEmpty() && ptr.getRefData().getBaseNode() != nullptr;
    }

    bool FalloutScripts::takesFatigueLoss(FalloutScript::FormId actor)
    {
        const OFWorld::Ptr ptr = findReference(actor);
        if (ptr.isEmpty() || ptr.getType() != ESM4::Creature::sRecordId)
            return true;
        {
            const std::lock_guard lock(mFatigueLossMutex);
            if (const auto found = mFatigueLoss.find(actor); found != mFatigueLoss.end())
                return found->second;
        }
        // The constructors 0x8D43A0 and 0x8D4500 store 0; only the 3D load sets it (0x56B7FE)
        if (ptr.getRefData().getBaseNode() == nullptr)
            return false;
        bool havok = false;
        const ESM4::Creature& record = *ptr.get<ESM4::Creature>()->mBase;
        Resource::ResourceSystem* resources = OFBase::Environment::get().getResourceSystem();
        if (resources != nullptr && !record.mModel.empty())
        {
            try
            {
                const Nif::NIFFilePtr file = resources->getNifFileManager()->get(
                    Misc::ResourceHelpers::correctMeshPath(record.mModel.getNormalized()));
                // 0x8D4AB0: the node, then its first child (0x45BC00 index 0) while the depth counter is below 4
                const Nif::Record* node = file->mRoots.empty() ? nullptr : file->mRoots[0];
                for (int depth = 1; node != nullptr && !havok; ++depth)
                {
                    const auto* object = dynamic_cast<const Nif::NiAVObject*>(node);
                    if (object == nullptr)
                        break;
                    // vfunc 0x38 is 0x6815C0 only for bhkCollisionObject, bhkSPCollisionObject, bhkPCollisionObject and
                    // bhkBlendCollisionObject, which the reader makes as bhkCollisionObject
                    havok = dynamic_cast<const Nif::bhkCollisionObject*>(object->mCollision.getPtr()) != nullptr;
                    const auto* parent = dynamic_cast<const Nif::NiNode*>(node);
                    if (havok || depth >= 4 || parent == nullptr || parent->mChildren.empty()
                        || parent->mChildren[0].empty())
                        break;
                    node = parent->mChildren[0].getPtr();
                }
            }
            catch (const std::exception& e)
            {
                Log(Debug::Warning) << "Creature " << record.mEditorId << ": its model cannot be read: " << e.what();
            }
        }
        const std::lock_guard lock(mFatigueLossMutex);
        mFatigueLoss[actor] = havok;
        return havok;
    }

    bool FalloutScripts::traitsOf(FalloutScript::FormId reference, FalloutScript::ActorTraits& traits)
    {
        FalloutScript::ActorTraits found;
        const bool known = traitsOfRecord(reference, found);
        // NV 0x8D40E0 with 0 (IsChild 0x59F940, the object scan 0x46F280): a character that is no child by its race
        // and has 3D is one when the BSBound of its 3D root is below 110 high (0x8853A0 over the scale 0x567400). With
        // no BSBound both corners are the same vector (0x56FB75, 0x56FC08), so the height is 0.
        const auto byHeight = [&](FalloutScript::ActorTraits& result) {
            if (result.mChild || result.mCreature)
                return;
            const OFWorld::Ptr ptr = findReference(reference);
            if (ptr.isEmpty() || !ptr.isInCell() || ptr.getRefData().getBaseNode() == nullptr)
                return;
            // The size factor 0x567400 (the scale of the reference times the height of the race for the sex), from the
            // traits found here: sizeOf would ask traitsOf again
            double raceHeight = 1.0;
            if (const ESM4::Race* race = mStore.get<ESM4::Race>().search(refId(result.mRace)))
                raceHeight = result.mFemale ? race->mHeightFemale : race->mHeightMale;
            if (!std::isfinite(raceHeight) || raceHeight <= 0.0)
                raceHeight = 1.0;
            const double size = ptr.getCellRef().getScale() * raceHeight;
            // 0x8853A0: the High process keeps the height by the size it had when it was first asked for
            // ([process+0x42C], 0x885490 / 0x8854B0), so a later change of the scale is divided out wrongly
            // (0x8D41C7); a new High process (0x8D7510, 0x881D30) and SexChange and the like (0x8D3FA0, 0x8D40CD)
            // start it again
            double height = 0.0;
            {
                const std::lock_guard lock(mHeightCacheMutex);
                if (reference == mPlayer && mHeightCacheLook != mChargen.revision())
                {
                    mHeightCache.erase(reference);
                    mHeightCacheLook = mChargen.revision();
                }
                double& cached = mHeightCache[reference];
                if (cached == 0.0)
                {
                    const std::optional<FalloutScript::CharacterBody::Bound> bound
                        = OFClass::ESM4Impl::skeletonBound(ptr);
                    cached = (bound ? 2.0 * bound->mHalfExtents.mZ : 0.0) * size;
                }
                height = cached;
            }
            result.mChild = size > 0.0 ? height / size < 110.0 : true;
        };
        if (reference != mPlayer)
        {
            if (known)
                byHeight(found);
            traits = found;
            return known;
        }
        // The player's voice (0x6046A0): its own slot is put over each time from the default objects, entry 0xE for a
        // man and 0x10 for a woman (0x6046C5 to 0x604735; 0xF and 0x11 when the byte [player+0x7C5] is set, whose only
        // writers read put 0 there or copy it, 0x938FAE, 0x95CB4F, 0x969841), else the race's default for the sex
        const auto playerVoice = [this](FalloutScript::ActorTraits& found) {
            found.mVoice = 0;
            for (const ESM4::DefaultObj& objects : mStore.get<ESM4::DefaultObj>())
                found.mVoice
                    = numberOf(found.mFemale ? objects.mData.playerVoiceFemale : objects.mData.playerVoiceMale);
            if (found.mVoice == 0)
                if (const ESM4::Race* record = mStore.get<ESM4::Race>().search(refId(found.mRace)))
                    found.mVoice = numberOf(record->mDefaultVoice[found.mFemale ? 1 : 0]);
        };
        // The player is who the making of the character made it, and the record only says where it began
        const std::optional<bool> female = mChargen.female();
        const FalloutScript::FormId race = mChargen.race();
        if (!female && race == 0)
        {
            if (known)
            {
                byHeight(found);
                playerVoice(found);
            }
            traits = found;
            return known;
        }
        if (female)
            found.mFemale = *female;
        if (race != 0)
            found.mRace = race;
        if (const ESM4::Race* record = mStore.get<ESM4::Race>().search(refId(found.mRace)))
            found.mChild = raceIsChild(*record, found.mFemale);
        playerVoice(found);
        byHeight(found);
        traits = found;
        return true;
    }

    std::optional<bool> FalloutScripts::femaleGivenToBase(const ESM::FormId& base) const
    {
        return mChargen.baseFemale(numberOf(base));
    }

    bool FalloutScripts::traitsOfRecord(FalloutScript::FormId reference, FalloutScript::ActorTraits& traits)
    {
        ESM::FormId base;
        if (!baseOf(reference, base) || base.isZeroOrUnset())
            return false;
        // Race, sex and voice are the Traits tab and the class is the Stats tab, which a record that has a template
        // takes from it. A levelled list in the place of the template gives one of its characters, the one that the
        // cell shows for this reference.
        const std::uint32_t seed = OFClass::ESM4Impl::actorSeed(ESM::FormId::fromUint32(reference), base);
        FalloutScript::ActorTraits found;
        bool female = false;
        if (const ESM4::Npc* npc = mStore.get<ESM4::Npc>().search(base))
        {
            const OFClass::StoreWornArmorSource source(mStore);
            const ESM4::SpawnRoll roll = rollOf(reference);
            const auto chain = ESM4::templateChain(source, *npc, roll.mLevel, seed, nullptr, roll.mLevelMod);
            const ESM4::Npc* traitsOwner = ESM4::templateOwner(chain, ESM4::Npc::Template_UseTraits);
            const ESM4::Npc* statsOwner = ESM4::templateOwner(chain, ESM4::Npc::Template_UseStats);
            if (traitsOwner == nullptr)
                traitsOwner = npc;
            if (statsOwner == nullptr)
                statsOwner = npc;
            found.mRace = numberOf(traitsOwner->mRace);
            found.mClass = numberOf(statsOwner->mClass);
            found.mVoice = numberOf(traitsOwner->mVoice);
            female = traitsOwner->mIsFONV ? (traitsOwner->mBaseConfig.fo3.flags & ESM4::Npc::FO3_Female) != 0
                                          : (traitsOwner->mBaseConfig.tes5.flags & ESM4::Npc::TES5_Female) != 0;
            // SexChange sets the flag of the base itself (0x5C66D6)
            if (const std::optional<bool> given = femaleGivenToBase(base))
                female = *given;
        }
        else if (const ESM4::Creature* creature = mStore.get<ESM4::Creature>().search(base))
        {
            const OFClass::StoreCreatureSource source(mStore);
            const ESM4::SpawnRoll roll = rollOf(reference);
            const ESM4::Creature* traitsOwner = ESM4::creatureTemplateOwner(
                ESM4::creatureTemplateChain(source, *creature, roll.mLevel, seed, roll.mLevelMod),
                ESM4::Creature::Template_UseTraits);
            if (traitsOwner == nullptr)
                traitsOwner = creature;
            found.mCreature = true;
            found.mCreatureType = traitsOwner->mCreatureType;
            found.mVoice = numberOf(traitsOwner->mVoice);
        }
        else if (const ESM4::TalkingActivator* activator = mStore.get<ESM4::TalkingActivator>().search(base))
        {
            // An intercom or a radio has the voice type its record names, and no race, class or sex
            traits = FalloutScript::ActorTraits();
            traits.mVoice = numberOf(activator->mVoiceType);
            return true;
        }
        else
            return false;
        // A character with no voice of its own speaks with the voice that its race has for its sex
        if (const ESM4::Race* race = mStore.get<ESM4::Race>().search(refId(found.mRace)))
        {
            if (found.mVoice == 0)
                found.mVoice = numberOf(race->mDefaultVoice[female ? 1 : 0]);
            found.mChild = !found.mCreature && raceIsChild(*race, female);
        }
        found.mFemale = female;
        traits = found;
        return true;
    }

    bool FalloutScripts::levelOf(FalloutScript::FormId actor, int playerLevel, int& level)
    {
        ESM::FormId base;
        if (!baseOf(actor, base) || base.isZeroOrUnset())
            return false;
        // The level is a thing of the stats, which a record that has a template takes from it. A levelled list in the
        // place of the template gives one of its characters, the one that the cell shows for this reference: the chain
        // is followed with the level and the seed that the cell uses (the record's own stats count when the chain ends
        // without a record that has them)
        const std::uint32_t seed = OFClass::ESM4Impl::actorSeed(ESM::FormId::fromUint32(actor), base);
        if (const ESM4::Npc* npc = mStore.get<ESM4::Npc>().search(base))
        {
            const OFClass::StoreWornArmorSource source(mStore);
            const ESM4::SpawnRoll roll = rollOf(actor);
            const ESM4::Npc* stats = ESM4::templateOwner(
                ESM4::templateChain(source, *npc, roll.mLevel, seed, nullptr, roll.mLevelMod),
                ESM4::Npc::Template_UseStats);
            level = ESM4::actorLevel(stats != nullptr ? *stats : *npc, playerLevel);
            return true;
        }
        if (const ESM4::Creature* creature = mStore.get<ESM4::Creature>().search(base))
        {
            const OFClass::StoreCreatureSource source(mStore);
            const ESM4::SpawnRoll roll = rollOf(actor);
            const ESM4::Creature* stats = ESM4::creatureTemplateOwner(
                ESM4::creatureTemplateChain(source, *creature, roll.mLevel, seed, roll.mLevelMod),
                ESM4::Creature::Template_UseStats);
            level = ESM4::creatureLevel(stats != nullptr ? *stats : *creature, playerLevel);
            return true;
        }
        return false;
    }

    bool FalloutScripts::initialLock(FalloutScript::FormId reference, bool& locked, int& level)
    {
        // A lock is a thing of the placed reference, which the records of the content files have
        const ESM4::Reference* record = mStore.get<ESM4::Reference>().search(ESM::FormId::fromUint32(reference));
        if (record == nullptr)
            return false;
        locked = record->mIsLocked;
        // The level is a byte that the games use up to 255 (a key is needed)
        level = static_cast<std::uint8_t>(record->mLockLevel);
        // A terminal is closed until it is hacked, unless its record says it is not
        if (!locked)
        {
            if (const ESM4::Terminal* terminal = mStore.get<ESM4::Terminal>().search(record->mBaseObj))
            {
                locked = (terminal->mTerminalFlags & 0x02) == 0;
                level = terminal->mDifficulty;
            }
        }
        return true;
    }

    bool FalloutScripts::isBedFor(const OFWorld::Ptr& actor, const OFWorld::Ptr& furniture)
    {
        if (furniture.isEmpty() || furniture.getType() != ESM4::Furniture::sRecordId)
            return false;
        const std::optional<FalloutScript::FurnitureSeat> seat
            = chooseSeat(scriptReferenceOf(actor), furniture, actor.getRefData().getPosition().asVec3());
        // The entries of a bed say 1 to 9
        return seat && seat->mRef >= 1 && seat->mRef <= 9;
    }

    bool FalloutScripts::formListEntries(FalloutScript::FormId list, std::vector<FalloutScript::FormId>& entries)
    {
        const ESM4::FormIdList* record = mStore.get<ESM4::FormIdList>().search(refId(list));
        if (record == nullptr)
            return false;
        for (const ESM::FormId& form : record->mObjects)
            entries.push_back(numberOf(form));
        return true;
    }

    bool FalloutScripts::baseFormOf(FalloutScript::FormId reference, FalloutScript::FormId& base)
    {
        ESM::FormId form;
        if (!conditionBaseOf(reference, form) || form.isZeroOrUnset())
            return false;
        base = numberOf(form);
        return base != 0;
    }

    FalloutScript::FormId FalloutScripts::talkingActivatorBaseOf(FalloutScript::FormId reference)
    {
        ESM::FormId base;
        if (reference == 0 || !baseOf(reference, base) || base.isZeroOrUnset()
            || mStore.get<ESM4::TalkingActivator>().search(base) == nullptr)
            return 0;
        return base.toUint32();
    }

    FalloutScript::FormId FalloutScripts::talkingActorOf(FalloutScript::FormId activator)
    {
        // The getter 0x516BF0 reads the base form's +0x90
        const FalloutScript::FormId base = talkingActivatorBaseOf(activator);
        const std::lock_guard lock(mTalkingActorMutex);
        const auto found = mTalkingActors.find(base);
        return base != 0 && found != mTalkingActors.end() ? found->second : 0;
    }

    FalloutScript::FormId FalloutScripts::speakingActorOf(FalloutScript::FormId reference)
    {
        return reference != 0 && isActor(reference) ? reference : talkingActorOf(reference);
    }

    bool FalloutScripts::holdsItems(FalloutScript::FormId holder)
    {
        if (holder == mPlayer)
            return true;
        ESM::FormId base;
        // (one the host can not tell yet is asked again later, as before)
        if (!baseOf(holder, base) || base.isZeroOrUnset())
            return true;
        // A leveled list of characters or creatures places one of them
        return mStore.get<ESM4::Container>().search(base) != nullptr || mStore.get<ESM4::Npc>().search(base) != nullptr
            || mStore.get<ESM4::Creature>().search(base) != nullptr
            || mStore.get<ESM4::LevelledNpc>().search(base) != nullptr
            || mStore.get<ESM4::LevelledCreature>().search(base) != nullptr;
    }

    bool FalloutScripts::conditionBaseOf(FalloutScript::FormId reference, ESM::FormId& base)
    {
        if (const FalloutScript::FormId actor = talkingActorOf(reference);
            actor != 0 && baseOf(actor, base) && !base.isZeroOrUnset())
            return true;
        return baseOf(reference, base);
    }

    FalloutScript::FormId FalloutScripts::worldspaceOf(FalloutScript::FormId reference)
    {
        Place place;
        if (!whereIs(reference, place))
            return 0;
        const OFWorld::CellStore* cell = cellAt(place);
        if (cell == nullptr || !cell->isExterior())
            return 0;
        // The cell of a building has the default worldspace, which no record is. The cell gives a copy of it: the
        // pointer into it needs the copy to stay alive (a pointer into the temporary read whatever the stack held next,
        // a different number in each run, and no record was found for it)
        const ESM::RefId space = cell->getCell()->getWorldSpace();
        const ESM::FormId* worldspace = space.getIf<ESM::FormId>();
        return worldspace != nullptr ? numberOf(*worldspace) : 0;
    }

    FalloutScript::FormId FalloutScripts::linkedRef(FalloutScript::FormId reference, FalloutScript::FormId keyword)
    {
        const ESM::FormId form = ESM::FormId::fromUint32(reference);
        if (form.isZeroOrUnset())
            return 0;
        // The link is in the record of the placed object, whether or not its cell is loaded
        const auto find = [keyword](const std::vector<ESM4::LinkedReference>& links) -> FalloutScript::FormId {
            for (const ESM4::LinkedReference& link : links)
            {
                const FalloutScript::FormId linkKeyword = numberOf(link.keyword);
                if (linkKeyword == keyword && !link.reference.isZeroOrUnset())
                    return numberOf(link.reference);
            }
            return 0;
        };
        if (const ESM4::Reference* object = mStore.get<ESM4::Reference>().search(form))
            return find(object->mLinkedRefs);
        if (const ESM4::ActorCharacter* character = mStore.get<ESM4::ActorCharacter>().search(form))
            return find(character->mLinkedRefs);
        if (const ESM4::ActorCreature* creature = mStore.get<ESM4::ActorCreature>().search(form))
            return find(creature->mLinkedRefs);
        return 0;
    }

    bool FalloutScripts::isDead(const OFWorld::Ptr& actor) const
    {
        // (the player by the identity of the scripts: a converted save keeps an old number for its reference)
        const FalloutScript::FormId reference = scriptReferenceOf(actor);
        return reference != 0 && mActors.isDead(reference);
    }

    bool FalloutScripts::takePlaced(const OFWorld::Ptr& actor)
    {
        return mPlaced.erase(scriptReferenceOf(actor)) > 0;
    }

    void FalloutScripts::notePlaced(const OFWorld::Ptr& actor)
    {
        if (const FalloutScript::FormId reference = scriptReferenceOf(actor); reference != 0)
        {
            mPlaced.insert(reference);
            mBodyPoses.erase(reference);
        }
    }

    void FalloutScripts::keepBodyPose(const OFWorld::Ptr& actor, std::vector<FalloutScript::Ragdoll::BodyPose> pose)
    {
        const FalloutScript::FormId reference = scriptReferenceOf(actor);
        // One made alive again (ResurrectActor 0) loses its 3D while its old body still lies there
        if (reference != 0 && reference != mPlayer && mActors.isDead(reference))
            mBodyPoses[reference] = std::move(pose);
    }

    std::vector<FalloutScript::Ragdoll::BodyPose> FalloutScripts::takeBodyPose(const OFWorld::Ptr& actor)
    {
        auto node = mBodyPoses.extract(scriptReferenceOf(actor));
        return node.empty() ? std::vector<FalloutScript::Ragdoll::BodyPose>() : std::move(node.mapped());
    }

    bool FalloutScripts::isUnconscious(const OFWorld::Ptr& actor) const
    {
        const FalloutScript::FormId reference = scriptReferenceOf(actor);
        return reference != 0 && mCombat.unconscious(reference);
    }

    void FalloutScripts::regenerate(const OFWorld::Ptr& actor, double seconds)
    {
        // A character or creature near the player heals as the player does: heal rate / 3600 each simulated second
        // (fallout-rules.md D.R1). FalloutNV.exe 0x8C3C40, the update of an actor with a process, calls 0x88B510 for
        // any actor whose cached health is below its most (flag 0x20000000); the perk term of 0x88B510 is the player's
        // only. The player's own share is in update().
        namespace AV = FalloutScript::ActorValue;
        const FalloutScript::FormId reference = scriptReferenceOf(actor);
        if (reference == 0 || reference == mPlayer || mActors.isDead(reference))
            return;
        const double gain
            = FalloutScript::DerivedStats::regeneration(mActorValues.current(reference, AV::healRate), seconds);
        if (gain > 0)
            mActorValues.restore(reference, AV::health, gain);
    }

    FalloutScript::FormId FalloutScripts::scriptReferenceOf(const OFWorld::Ptr& actor) const
    {
        return actor == OFBase::Environment::get().getWorld()->getPlayerPtr() ? mPlayer : referenceOf(actor);
    }

    namespace
    {
        FalloutScript::FurniturePlacement furniturePlacementOf(const OFWorld::Ptr& furniture)
        {
            const ESM::Position& position = furniture.getRefData().getPosition();
            FalloutScript::FurniturePlacement placement;
            placement.mPosition = { position.pos[0], position.pos[1], position.pos[2] };
            for (int axis = 0; axis < 3; ++axis)
                placement.mRotation[axis] = position.rot[axis];
            placement.mScale = furniture.getCellRef().getScale();
            return placement;
        }
    }

    std::vector<FalloutScript::FurnitureEntry> FalloutScripts::furnitureEntries(const OFWorld::Ptr& furniture)
    {
        const ESM4::Furniture& record = *furniture.get<ESM4::Furniture>()->mBase;
        const FalloutScript::FormId key = record.mId.toUint32();
        {
            const std::lock_guard lock(mFurnitureMutex);
            const auto found = mFurnitureEntries.find(key);
            if (found != mFurnitureEntries.end())
                return found->second;
        }
        std::vector<FalloutScript::FurnitureEntry> entries;
        Resource::ResourceSystem* resources = OFBase::Environment::get().getResourceSystem();
        if (resources != nullptr && !record.mModel.empty())
        {
            try
            {
                // One block of the model has the markers
                const Nif::NIFFilePtr file = resources->getNifFileManager()->get(
                    Misc::ResourceHelpers::correctMeshPath(record.mModel.getNormalized()));
                for (const auto& block : file->mRecords)
                {
                    const auto* marker = dynamic_cast<const Nif::BSFurnitureMarker*>(block.get());
                    if (marker == nullptr)
                        continue;
                    for (const auto& legacy : marker->mLegacyMarkers)
                        entries.push_back({ { legacy.mOffset.x(), legacy.mOffset.y(), legacy.mOffset.z() },
                            legacy.mOrientation / 1000.f, legacy.mPositionRef });
                    for (const auto& position : marker->mMarkers)
                        entries.push_back({ { position.mOffset.x(), position.mOffset.y(), position.mOffset.z() },
                            position.mHeading, 0 });
                    break;
                }
            }
            catch (const std::exception& e)
            {
                Log(Debug::Warning) << "Furniture " << record.mEditorId
                                    << ": the markers of the model cannot be read: " << e.what();
            }
        }
        const std::lock_guard lock(mFurnitureMutex);
        mFurnitureEntries[key] = entries;
        return entries;
    }

    std::optional<FalloutScript::FurnitureSeat> FalloutScripts::chooseSeat(
        FalloutScript::FormId user, const OFWorld::Ptr& furniture, const std::optional<osg::Vec3f>& from)
    {
        const std::vector<FalloutScript::FurnitureEntry> entries = furnitureEntries(furniture);
        if (entries.empty())
            return std::nullopt;
        // The entries that others use are left to them
        const FalloutScript::FormId seat = referenceOf(furniture);
        std::uint32_t used = 0;
        {
            const std::lock_guard lock(mFurnitureMutex);
            for (const auto& [other, use] : mFurniture)
                if (other != user && use.mFurniture == seat && use.mEntry >= 0
                    && static_cast<std::size_t>(use.mEntry) < FalloutScript::maxFurnitureEntries)
                    used |= 1u << use.mEntry;
        }
        return FalloutScript::chooseFurnitureSeat(entries, furniture.get<ESM4::Furniture>()->mBase->mActiveMarkerFlags,
            used, furniturePlacementOf(furniture),
            from ? std::optional(FalloutScript::Point{ from->x(), from->y(), from->z() }) : std::nullopt);
    }

    const FalloutScript::FurnitureDeltas& FalloutScripts::furnitureDeltas()
    {
        const std::lock_guard lock(mDerivedSettingsMutex);
        if (!mFurnitureDeltas)
        {
            mFurnitureDeltas = FalloutScript::FurnitureDeltas::fromGameSettings(gameSettingValues());
            Log(Debug::Info) << "Furniture: the files say how a character moves onto the seat for "
                             << mFurnitureDeltas->size() << " kinds of entry";
        }
        return *mFurnitureDeltas;
    }

    FalloutScript::FurnitureSeat FalloutScripts::settledOn(
        const FalloutScript::FurnitureSeat& entry, const OFWorld::Ptr& furniture)
    {
        return FalloutScript::settledSeat(entry, furnitureDeltas().of(entry.mRef), furniture.getCellRef().getScale());
    }

    void FalloutScripts::standUpFrom(FalloutScript::FormId user, const OFWorld::Ptr& actor, int entry,
        FalloutScript::FormId furnitureRef, const osg::Vec3f& sat)
    {
        // The games play the animation of getting up, which ends where the one of sitting down began. Only a character
        // that is still where it sat is put there: one that was moved or has walked off is where it is.
        constexpr float stillThere = 32.f;
        const OFWorld::Ptr furniture = findReference(furnitureRef);
        if (entry < 0 || actor.isEmpty() || furniture.isEmpty() || furniture.getType() != ESM4::Furniture::sRecordId
            || (actor.getRefData().getPosition().asVec3() - sat).length() > stillThere)
            return;
        const std::vector<FalloutScript::FurnitureEntry> entries = furnitureEntries(furniture);
        if (static_cast<std::size_t>(entry) >= entries.size())
            return;
        const FalloutScript::FurnitureSeat at = FalloutScript::furnitureSeat(
            entries[entry], static_cast<std::size_t>(entry), furniturePlacementOf(furniture));
        Place userPlace;
        Place furniturePlace;
        if (!whereIs(user, userPlace) || !whereIs(furnitureRef, furniturePlace)
            || !inOneSpace(furniturePlace, userPlace))
            return;
        // The animation of getting up ends on the entry, turned half a way round from the way the character came to
        // it (it faces away from the furniture). The player keeps the way it looks.
        Move move;
        move.mWhere = userPlace;
        move.mWhere.mPosition = osg::Vec3f(at.mPosition.x, at.mPosition.y, at.mPosition.z);
        move.mParts = Move::PositionX | Move::PositionY | Move::PositionZ;
        if (user != mPlayer)
        {
            move.mWhere.mAngle.z() = at.mHeading + osg::PIf;
            move.mParts |= Move::AngleZ;
        }
        askForMove(user, move);
    }

    bool FalloutScripts::furnitureSeat(
        const OFWorld::Ptr& actor, const OFWorld::Ptr& furniture, osg::Vec3f& position, float& heading)
    {
        if (furniture.isEmpty() || furniture.getType() != ESM4::Furniture::sRecordId)
            return false;
        const std::optional<FalloutScript::FurnitureSeat> seat
            = chooseSeat(scriptReferenceOf(actor), furniture, actor.getRefData().getPosition().asVec3());
        if (!seat)
            return false;
        position = osg::Vec3f(seat->mPosition.x, seat->mPosition.y, seat->mPosition.z);
        heading = seat->mHeading;
        return true;
    }

    bool FalloutScripts::spaceOfReference(
        FalloutScript::FormId reference, osg::Vec3f& position, std::uint32_t& interior, std::uint32_t& world)
    {
        Place wanted;
        if (!whereIs(reference, wanted))
            return false;
        // only the ids of the cell are read: its objects are not loaded (the door index asks for every door)
        const OFWorld::CellStore* cell = cellAt(wanted, false);
        if (cell == nullptr)
            return false;
        position = wanted.mPosition;
        interior = 0;
        world = 0;
        if (cell->isExterior())
        {
            const ESM::FormId* id = cell->getCell()->getWorldSpace().getIf<ESM::FormId>();
            if (id == nullptr)
                return false;
            world = id->toUint32();
            return true;
        }
        const ESM::FormId* id = cell->getCell()->getId().getIf<ESM::FormId>();
        if (id == nullptr)
            return false;
        interior = id->toUint32();
        return true;
    }

    bool FalloutScripts::useFurniture(
        const OFWorld::Ptr& actor, const OFWorld::Ptr& furniture, bool place, bool atLoadEnd)
    {
        const FalloutScript::FormId user = scriptReferenceOf(actor);
        const FalloutScript::FormId seat = referenceOf(furniture);
        if (user == 0 || seat == 0)
            return true;
        osg::Vec3f where = actor.getRefData().getPosition().asVec3();
        const std::optional<FalloutScript::FurnitureSeat> entry
            = chooseSeat(user, furniture, atLoadEnd ? std::nullopt : std::optional(where));
        if (!entry && atLoadEnd)
            return false;
        if (!entry && !furnitureEntries(furniture).empty())
        {
            // The model has places to use and none is free (or the record enables none): the games do nothing then
            Log(Debug::Info) << "Furniture: " << FalloutScript::hex(user) << " cannot use " << FalloutScript::hex(seat)
                             << ": no entry of its marker is free";
            return false;
        }
        Place seatPlace;
        Place userPlace;
        if (place && whereIs(seat, seatPlace) && whereIs(user, userPlace) && inOneSpace(seatPlace, userPlace))
        {
            // The world is not changed in the middle of what activates: the actor is put there in the next frame
            Move move;
            move.mWhere = seatPlace;
            move.mParts = Move::PositionX | Move::PositionY | Move::PositionZ;
            if (entry)
            {
                // The entry is where the character stands to begin: the games carry it from there onto the seat, and
                // it is put on the seat, since nothing here walks it the last steps
                const FalloutScript::FurnitureSeat settled = settledOn(*entry, furniture);
                move.mWhere.mPosition = osg::Vec3f(settled.mPosition.x, settled.mPosition.y, settled.mPosition.z);
                move.mWhere.mAngle.z() = settled.mHeading;
                move.mParts |= Move::AngleZ;
            }
            where = move.mWhere.mPosition;
            askForMove(user, move);
        }
        else
            place = false;
        {
            const std::lock_guard lock(mFurnitureMutex);
            FurnitureUse& use = mFurniture[user];
            use.mFurniture = seat;
            use.mPlace = where;
            use.mFurniturePlace = furniture.getRefData().getPosition().asVec3();
            // An entry is taken only by an actor that is put on it
            use.mEntry = place && entry ? static_cast<int>(entry->mIndex) : -1;
            use.mKind = entry ? entry->mRef : 10;
        }
        // Where the furniture is and whether it is in the scene: a character on a seat that is not drawn is seen
        // sitting on nothing
        const osg::Vec3f at = furniture.getRefData().getPosition().asVec3();
        Log(Debug::Info) << "Furniture: " << FalloutScript::hex(user) << " uses " << FalloutScript::hex(seat)
                         << (entry ? " at entry " + std::to_string(entry->mIndex) : std::string())
                         << (place ? " (put there)" : "") << "; the furniture is at " << static_cast<int>(at.x()) << ","
                         << static_cast<int>(at.y()) << "," << static_cast<int>(at.z()) << ", "
                         << (furniture.getRefData().isEnabled() ? "enabled" : "disabled") << ", "
                         << (furniture.getRefData().getBaseNode() != nullptr ? "in the scene" : "not in the scene")
                         << ", the character goes to " << static_cast<int>(where.x()) << ","
                         << static_cast<int>(where.y()) << "," << static_cast<int>(where.z());
        return true;
    }

    OFRender::ObjectAnimation* FalloutScripts::objectAnimationOf(FalloutScript::FormId reference)
    {
        // The scene is the business of the thread of the frame
        if (reference == 0 || std::this_thread::get_id() != mMainThread)
            return nullptr;
        const OFWorld::Ptr ptr = findReference(reference);
        if (ptr.isEmpty() || !ptr.isInCell() || ptr.getRefData().getBaseNode() == nullptr)
            return nullptr;
        return dynamic_cast<OFRender::ObjectAnimation*>(OFBase::Environment::get().getWorld()->getAnimation(ptr));
    }

    bool FalloutScripts::hasGroup(FalloutScript::FormId reference, std::string_view group)
    {
        const OFRender::ObjectAnimation* animation = objectAnimationOf(reference);
        return animation != nullptr && !animation->findGroup(group).empty();
    }

    bool FalloutScripts::playGroup(FalloutScript::FormId reference, std::string_view group, std::optional<int> flag)
    {
        if (std::this_thread::get_id() != mMainThread)
        {
            runOnMainThread([this, reference, name = std::string(group), flag] { playGroup(reference, name, flag); });
            return true;
        }
        // Change flag 0x10000000 first (vf 0x48 = 0x484B60 at 0x5C0E60), also for a group that is not found; only
        // PlayGroup does it, not a door that opens
        if (flag)
            OFBase::Environment::get().getWorldModel()->markChanged(worldIdOf(reference));
        // An actor has no object animation: its PlayGroup (per-slot groups, process action 0xE) comes with the
        // combat AI port (#293)
        OFRender::ObjectAnimation* animation = objectAnimationOf(reference);
        if (animation == nullptr)
            return false;
        // 0x5C10AA: the ease-in is the flag times 0.1 seconds
        if (!(flag ? animation->playScriptGroup(group, static_cast<float>(*flag * 0.1))
                   : animation->playScripted(group, false, true)))
            return false;
        // A door shows what it is told to, so its state follows the group, whoever plays it (the state being set, an
        // activation or a script). A door that opens lets what is at it through: it has no collision until it is
        // closed again.
        const OFWorld::Ptr ptr = findReference(reference);
        if (ptr.getType() == ESM4::Door::sRecordId)
        {
            const bool opens = Misc::StringUtils::ciEqual(group, "Open");
            if (opens || Misc::StringUtils::ciEqual(group, "Close"))
            {
                mOpenStates.rest(reference, opens);
                if (opens)
                {
                    OFBase::Environment::get().getWorld()->setObjectCollision(ptr, false);
                    mDoorsWithoutCollision.insert(reference);
                }
            }
        }
        return true;
    }

    bool FalloutScripts::hasOpenState(FalloutScript::FormId reference)
    {
        // 0x47A490 (table 0x47A4EC): an activator, a terminal, a container or a door; a talking activator is not one
        const OFWorld::Ptr ptr = findReference(reference);
        if (ptr.isEmpty())
            return false;
        const unsigned int type = ptr.getType();
        return type == ESM4::Activator::sRecordId || type == ESM4::Terminal::sRecordId
            || type == ESM4::Container::sRecordId || type == ESM4::Door::sRecordId;
    }

    bool FalloutScripts::swapTexture(FalloutScript::FormId reference, std::string_view shape, std::string_view texture)
    {
        if (reference == 0 || shape.empty() || texture.empty())
            return false;
        // NV 0x5CF860: the picture goes to the 3D the reference has when the command runs (vf 0x1D0, none: nothing,
        // 0x5CF9C7) and nothing is kept (no extra data or record is written): a model made again shows its own picture
        const OFWorld::Ptr ptr = findReference(reference);
        if (ptr.isEmpty() || !ptr.isInCell() || ptr.getRefData().getBaseNode() == nullptr)
            return true;
        // The shape is found by its name, which the optimizer takes from a shape it merges into another: the model
        // of this object is loaded with its shapes apart from now on
        Resource::ResourceSystem* resources = OFBase::Environment::get().getResourceSystem();
        if (resources == nullptr)
            return true;
        const VFS::Path::Normalized model = ptr.getClass().getCorrectedModel(ptr);
        if (!model.value().empty())
            resources->getSceneManager()->keepShapesOf(model);
        osg::observer_ptr<osg::Node> root = ptr.getRefData().getBaseNode();
        runOnMainThread([root, reference, shape = std::string(shape), texture = std::string(texture)] {
            osg::ref_ptr<osg::Node> node;
            Resource::ResourceSystem* resources = OFBase::Environment::get().getResourceSystem();
            if (!root.lock(node) || resources == nullptr)
                return;
            // "Textures\%s.dds" (0x103BB0C, 0x5CFA69)
            const std::string name = FalloutScript::textureFileName(texture);
            const VFS::Path::Normalized path
                = Misc::ResourceHelpers::correctTexturePath(VFS::Path::toNormalized(name), *resources->getVFS());
            osg::ref_ptr<osg::Image> image;
            if (resources->getVFS()->exists(path))
                image = resources->getImageManager()->getImage(path);
            if (image == nullptr)
            {
                Log(Debug::Warning) << "SwapTexture: the picture " << path << " for " << shape << " of "
                                    << FalloutScript::hex(reference) << " cannot be read";
                return;
            }
            // No node of that name (0x5CFA2E): nothing
            const std::size_t changed = OFRender::replaceDiffuseMapOfShape(*node, shape, image);
            Log(Debug::Info) << "SwapTexture: " << FalloutScript::hex(reference) << " shows " << path << " on " << shape
                             << " (" << changed << " shapes)";
        });
        return true;
    }

    bool FalloutScripts::isGroupPlaying(FalloutScript::FormId reference, std::string_view group)
    {
        const OFRender::ObjectAnimation* animation = objectAnimationOf(reference);
        return animation != nullptr && animation->isScriptedPlaying(group);
    }

    const ESM4::IdleAnimation* FalloutScripts::findIdle(std::string_view name, FalloutScript::FormId form)
    {
        const auto& idles = mStore.get<ESM4::IdleAnimation>();
        if (name.empty())
            return form != 0 ? idles.search(refId(form)) : nullptr;
        const std::lock_guard lock(mIdleMutex);
        if (!mIdlesIndexed)
        {
            for (const ESM4::IdleAnimation& idle : idles)
                if (!idle.mEditorId.empty())
                    mIdlesByName.emplace(Misc::StringUtils::lowerCase(idle.mEditorId), idle.mId);
            mIdlesIndexed = true;
        }
        const auto found = mIdlesByName.find(Misc::StringUtils::lowerCase(name));
        return found == mIdlesByName.end() ? nullptr : idles.search(found->second);
    }

    bool FalloutScripts::playIdle(FalloutScript::FormId reference, std::string_view name, FalloutScript::FormId idle)
    {
        const ESM4::IdleAnimation* record = findIdle(name, idle);
        const std::string called = name.empty() ? FalloutScript::hex(idle) : std::string(name);
        const auto cannot = [&](const std::string& why) {
            const std::lock_guard lock(mIdleMutex);
            if (mIdleProblems.insert(called).second)
                Log(Debug::Info) << "PlayIdle " << called << ": " << why;
            return false;
        };
        if (record == nullptr)
            return cannot("no such idle record");
        // The idles that hold others (a folder of the tree, which the games pick from by the conditions of its
        // children) name no animation
        if (record->mModel.empty())
            return cannot("the idle holds other idles and has no animation file; none is chosen");
        std::string file = record->mModel.getNormalized().value();
        if (file.compare(0, 7, "meshes/") != 0)
            file.insert(0, "meshes/");
        const FalloutScript::FormId played = numberOf(record->mId);
        // 0x5FF770: one less than the number of times, which is from the lowest up to but not the highest (0x944480)
        std::uint32_t loops = 0;
        if (record->mLoopMin == 255 && record->mLoopMax != 0)
            loops = ~0u;
        else if (record->mLoopMin != 0 && record->mLoopMax != 0)
            loops = record->mLoopMin < record->mLoopMax
                ? record->mLoopMin + Misc::Rng::rollDice(record->mLoopMax - record->mLoopMin) - 1
                : record->mLoopMax - 1;
        runOnMainThread([this, reference, file, called, played, loops] {
            const OFWorld::Ptr ptr = findReference(reference);
            if (ptr.isEmpty() || !ptr.isInCell())
                return;
            auto* animation = dynamic_cast<OFRender::FalloutActorAnimation*>(
                OFBase::Environment::get().getWorld()->getAnimation(ptr));
            if (animation != nullptr && animation->playIdle(file, loops))
                noteActivity(ptr, [played](FalloutScript::ActorActivity& activity) {
                    // IsLastIdlePlayed tells the idle that played last; GetIdleDoneOnce starts over with it
                    activity.mLastIdle = played;
                    activity.mIdleDoneOnce = false;
                });
            else if (animation != nullptr)
            {
                const std::lock_guard lock(mIdleMutex);
                if (mIdleProblems.insert(called).second)
                    Log(Debug::Info) << "PlayIdle " << called << ": " << file
                                     << " does not play on the character (nothing for it, or it plays another idle)";
            }
        });
        return true;
    }

    void FalloutScripts::settleDoor(const OFWorld::Ptr& door, FalloutScript::FormId reference)
    {
        // (NV 0x47B250 -> 0x572D30(4): the bit of the reference, for any base that opens)
        if ((door.getType() != ESM4::Door::sRecordId && door.getType() != ESM4::Activator::sRecordId)
            || mOpenStates.knows(reference))
            return;
        const ESM4::Reference* record = mStore.get<ESM4::Reference>().search(ESM::FormId::fromUint32(reference));
        if (record != nullptr && record->mOpenByDefault)
            mOpenStates.rest(reference, true);
    }

    void FalloutScripts::objectRemoved(const OFWorld::Ptr& object)
    {
        // 0x579AC0: a radio stops when its 3D goes
        if (const FalloutScript::FormId reference = referenceOf(object); reference != 0)
            switchRadioStation(reference, false);
    }

    void FalloutScripts::objectInserted(const OFWorld::Ptr& object)
    {
        const FalloutScript::FormId reference = referenceOf(object);
        if (reference == 0)
            return;
        settleDoor(object, reference);
        if (!mOpenStates.restsOpen(reference))
            return;
        switchRadioStation(reference, true); // 0x579AC0 at 0x579C64: a radio that is on when its 3D comes
        // A door that rests open is loaded without its collision, which it gets back when it is closed
        if (object.getType() == ESM4::Door::sRecordId && !hasCollision(object))
            mDoorsWithoutCollision.insert(reference);
        if (auto* animation
            = dynamic_cast<OFRender::ObjectAnimation*>(OFBase::Environment::get().getWorld()->getAnimation(object)))
            animation->playScripted("Open", true);
    }

    bool FalloutScripts::hasCollision(const OFWorld::Ptr& object)
    {
        if (object.getType() != ESM4::Door::sRecordId)
            return true;
        const FalloutScript::FormId reference = referenceOf(object);
        if (reference == 0)
            return true;
        settleDoor(object, reference);
        if (!mOpenStates.restsOpen(reference))
            return true;
        // A door that cannot show itself open keeps its collision
        const auto* animation
            = dynamic_cast<OFRender::ObjectAnimation*>(OFBase::Environment::get().getWorld()->getAnimation(object));
        return animation == nullptr || animation->findGroup("Open").empty();
    }

    int FalloutScripts::doorOpenState(const OFWorld::Ptr& door)
    {
        const FalloutScript::FormId reference = referenceOf(door);
        if (reference == 0 || door.getType() != ESM4::Door::sRecordId)
            return 0;
        settleDoor(door, reference);
        return mOpenStates.stateOf(reference, *this);
    }

    void FalloutScripts::activateDoor(const OFWorld::Ptr& door)
    {
        const FalloutScript::FormId reference = referenceOf(door);
        if (reference != 0)
            mOpenStates.toggle(reference, *this);
    }

    void FalloutScripts::updateDoors()
    {
        for (auto door = mDoorsWithoutCollision.begin(); door != mDoorsWithoutCollision.end();)
        {
            const OFWorld::Ptr ptr = findReference(*door);
            // A door that is not in the scene any more has its collision given by whether it is open when it comes back
            if (ptr.isEmpty() || !ptr.isInCell() || ptr.getRefData().getBaseNode() == nullptr)
            {
                door = mDoorsWithoutCollision.erase(door);
                continue;
            }
            const OFRender::ObjectAnimation* animation = objectAnimationOf(*door);
            if (mOpenStates.restsOpen(*door) || (animation != nullptr && animation->isScriptedPlaying("Close")))
            {
                ++door;
                continue;
            }
            OFBase::Environment::get().getWorld()->setObjectCollision(ptr, true);
            door = mDoorsWithoutCollision.erase(door);
        }
    }

    void FalloutScripts::activateFurniture(const OFWorld::Ptr& actor, const OFWorld::Ptr& furniture)
    {
        // The characters and creatures of Fallout are not actors of the engine, so isActor does not tell them
        if (actor.isEmpty() || !(actor.getClass().isActor() || isCharacterOrCreature(actor)))
            return;
        if (usesFurniture(actor))
            leaveFurniture(actor);
        else if (scriptReferenceOf(actor) == mPlayer && isBedFor(actor, furniture))
            // The player lies down on a bed by choosing how long to sleep
            requestRest(true, referenceOf(furniture));
        else
            useFurniture(actor, furniture, true);
    }

    void FalloutScripts::activateActivator(const OFWorld::Ptr& activator, const OFWorld::Ptr& actor)
    {
        const ESM4::Activator* record = activator.get<ESM4::Activator>()->mBase;
        const FalloutScript::FormId reference = referenceOf(activator);
        // The sound of using it plays from the activator (the sound of a record that has none is not looked for)
        if (!record->mActivationSound.isZeroOrUnset())
            playSound(numberOf(record->mActivationSound), reference);
        // The water of a sink, a toilet or a fountain is drunk by the player: the water type names the spell the games
        // cast on whoever drinks it (WATR XNAM)
        if (record->mWaterType.isZeroOrUnset() || scriptReferenceOf(actor) != mPlayer)
            return;
        const ESM4::Water* water = mStore.get<ESM4::Water>().search(record->mWaterType);
        if (water == nullptr || water->mActorEffect.isZeroOrUnset())
            return;
        // The magnitude of the water's spell is scaled by an entry point of the player's perks (26), as the
        // executables do where the player drinks (FalloutNV.exe 0x5805C0, Fallout3.exe 0x4FE566)
        const double scale = perkNumber(FalloutScript::EntryPoint::drinkingRadiation, mPlayer, 1.0, "drinking radiation");
        Log(Debug::Info) << "Drink: the player drinks from " << record->mEditorId << ", " << water->mEditorId
                         << " casts " << FalloutScript::hex(numberOf(water->mActorEffect)) << " at scale " << scale;
        mMagic.castOnSelf(mPlayer, numberOf(water->mActorEffect), scale);
    }

    void FalloutScripts::leaveFurniture(const OFWorld::Ptr& actor)
    {
        const FalloutScript::FormId user = scriptReferenceOf(actor);
        FurnitureUse use;
        {
            const std::lock_guard lock(mFurnitureMutex);
            const auto found = mFurniture.find(user);
            if (found == mFurniture.end())
                return;
            use = found->second;
            mFurniture.erase(found);
        }
        Log(Debug::Info) << "Furniture: " << FalloutScript::hex(user) << " gets up from "
                         << FalloutScript::hex(use.mFurniture);
        standUpFrom(user, actor, use.mEntry, use.mFurniture, use.mPlace);
    }

    bool FalloutScripts::usesFurniture(const OFWorld::Ptr& actor) const
    {
        const FalloutScript::FormId user = scriptReferenceOf(actor);
        const std::lock_guard lock(mFurnitureMutex);
        return user != 0 && mFurniture.count(user) != 0;
    }

    bool FalloutScripts::usesFurniture(const OFWorld::Ptr& actor, const OFWorld::Ptr& furniture) const
    {
        const FalloutScript::FormId user = scriptReferenceOf(actor);
        const FalloutScript::FormId seat = referenceOf(furniture);
        const std::lock_guard lock(mFurnitureMutex);
        const auto found = mFurniture.find(user);
        return user != 0 && seat != 0 && found != mFurniture.end() && found->second.mFurniture == seat;
    }

    int FalloutScripts::furnitureKindOf(const OFWorld::Ptr& actor) const
    {
        const FalloutScript::FormId user = scriptReferenceOf(actor);
        const std::lock_guard lock(mFurnitureMutex);
        const auto found = mFurniture.find(user);
        return user != 0 && found != mFurniture.end() ? found->second.mKind : 0;
    }

    int FalloutScripts::freeFurniturePlaces(const OFWorld::Ptr& furniture)
    {
        if (furniture.isEmpty() || furniture.getType() != ESM4::Furniture::sRecordId)
            return 0;
        const std::vector<FalloutScript::FurnitureEntry> entries = furnitureEntries(furniture);
        const FalloutScript::FormId seat = referenceOf(furniture);
        std::uint32_t used = 0;
        {
            const std::lock_guard lock(mFurnitureMutex);
            for (const auto& [user, use] : mFurniture)
                if (use.mFurniture == seat && use.mEntry >= 0
                    && static_cast<std::size_t>(use.mEntry) < FalloutScript::maxFurnitureEntries)
                    used |= 1u << use.mEntry;
        }
        const std::uint32_t flags = furniture.get<ESM4::Furniture>()->mBase->mActiveMarkerFlags;
        int free = 0;
        for (std::size_t i = 0; i < entries.size() && i < FalloutScript::maxFurnitureEntries; ++i)
            if (FalloutScript::furnitureEntryEnabled(flags, i) && (used & (1u << i)) == 0)
                ++free;
        return free;
    }

    FalloutScript::FormId FalloutScripts::currentFurniture(FalloutScript::FormId actor)
    {
        const std::lock_guard lock(mFurnitureMutex);
        const auto found = mFurniture.find(actor);
        return found != mFurniture.end() ? found->second.mFurniture : 0;
    }

    int FalloutScripts::currentFurnitureKind(FalloutScript::FormId actor)
    {
        const std::lock_guard lock(mFurnitureMutex);
        const auto found = mFurniture.find(actor);
        return found != mFurniture.end() ? found->second.mKind : 0;
    }

    void FalloutScripts::updateFurniture()
    {
        // An actor that is more than a few steps from where it sat down, or is gone, disabled, deleted or dead, or
        // whose furniture is gone, has got up
        constexpr float reach = 128.f;
        std::vector<std::pair<FalloutScript::FormId, FurnitureUse>> uses;
        {
            const std::lock_guard lock(mFurnitureMutex);
            uses.assign(mFurniture.begin(), mFurniture.end());
        }
        for (const auto& [user, use] : uses)
        {
            const OFWorld::Ptr actor = findReference(user);
            const bool present = !actor.isEmpty() && actor.getRefData().isEnabled() && !actor.mRef->isDeleted();
            const bool dead = present && mActors.isDead(user);
            // The furniture is gone when it is not there, is disabled or deleted
            const OFWorld::Ptr furniture = present ? findReference(use.mFurniture) : OFWorld::Ptr();
            // or has been moved to another place, since the actor was put where the furniture was
            constexpr float furnitureMoved = 16.f;
            const bool furnitureThere = !furniture.isEmpty() && furniture.getRefData().isEnabled()
                && !furniture.mRef->isDeleted()
                && (furniture.getRefData().getPosition().asVec3() - use.mFurniturePlace).length() <= furnitureMoved;
            if (present && !dead && furnitureThere
                && (actor.getRefData().getPosition().asVec3() - use.mPlace).length() <= reach)
                continue;
            {
                const std::lock_guard lock(mFurnitureMutex);
                mFurniture.erase(user);
            }
            Log(Debug::Info) << "Furniture: " << FalloutScript::hex(user) << " gets up from "
                             << FalloutScript::hex(use.mFurniture);
        }
    }

    void FalloutScripts::addScriptPackage(FalloutScript::FormId actor, FalloutScript::FormId package)
    {
        if (mStore.get<ESM4::AIPackage>().search(refId(package)) == nullptr)
            return;
        // The packages are read by the characters on the thread of the frame, so they are changed there
        runOnMainThread([this, actor, package] {
            mScriptPackages[actor] = package;
            const OFWorld::Ptr ptr = findReference(actor);
            if (!ptr.isEmpty() && actor != mPlayer)
                OFBase::Environment::get().getMechanicsManager()->restartFalloutPackages(ptr, true);
        });
    }

    void FalloutScripts::removeScriptPackage(FalloutScript::FormId actor)
    {
        runOnMainThread([this, actor] {
            mCombat.stop(actor); // vf 0x434 (0x5CC7F7)
            // The package of UseWeapon keeps its place (a runtime package, 0x5CC817)
            if (mScriptedAttacks.contains(actor))
                return;
            mScriptPackages.erase(actor);
            const OFWorld::Ptr ptr = findReference(actor);
            if (!ptr.isEmpty() && actor != mPlayer)
                OFBase::Environment::get().getMechanicsManager()->restartFalloutPackages(ptr, false);
        });
    }

    void FalloutScripts::evaluatePackage(FalloutScript::FormId actor)
    {
        // A character that is not in a loaded cell looks at its packages when it is
        runOnMainThread([this, actor] {
            const OFWorld::Ptr ptr = findReference(actor);
            if (!ptr.isEmpty() && ptr != OFBase::Environment::get().getWorld()->getPlayerPtr())
                OFBase::Environment::get().getMechanicsManager()->evaluateFalloutPackages(ptr);
        });
    }

    void FalloutScripts::resetAI(FalloutScript::FormId actor)
    {
        // (Cass's hire, INFO 0x15d054, runs it after EvaluatePackage "so Cass gets off the stool" that a script package
        // put her on)
        runOnMainThread([this, actor] {
            // The player is passed over (vf 0x360, 0x8D0360), and so is one that is deleted or disabled (0x5C955A)
            if (actor == mPlayer || isDisabled(actor))
                return;
            mCombat.stop(actor);
            mScriptPackages.erase(actor);
            const OFWorld::Ptr ptr = findReference(actor);
            if (ptr.isEmpty())
                return;
            leaveFurniture(ptr);
            OFBase::Environment::get().getMechanicsManager()->restartFalloutPackages(ptr, true);
        });
    }

    FalloutScript::FormId FalloutScripts::currentPackage(FalloutScript::FormId actor)
    {
        // The characters make up their minds on the thread of the frame, which is the only one that may look
        if (std::this_thread::get_id() != mMainThread)
            return 0;
        const OFWorld::Ptr ptr = findReference(actor);
        if (ptr.isEmpty())
            return 0;
        return numberOf(OFBase::Environment::get().getMechanicsManager()->falloutPackageOf(ptr));
    }

    int FalloutScripts::currentPackageType(FalloutScript::FormId actor)
    {
        // The package of UseWeapon that a script gave the character is of the type Use Weapon (16)
        if (std::this_thread::get_id() == mMainThread && mScriptedAttacks.count(actor) != 0)
            return 16;
        const FalloutScript::FormId package = currentPackage(actor);
        const ESM4::AIPackage* record = package != 0 ? mStore.get<ESM4::AIPackage>().search(refId(package)) : nullptr;
        return record != nullptr ? record->mData.type : -1;
    }

    bool FalloutScripts::currentPackageOffersServices(FalloutScript::FormId actor)
    {
        const FalloutScript::FormId package = currentPackage(actor);
        const ESM4::AIPackage* record = package != 0 ? mStore.get<ESM4::AIPackage>().search(refId(package)) : nullptr;
        // The first flag of a package
        return record != nullptr && (record->mData.flags & 0x1) != 0;
    }

    const ESM4::AIPackage* FalloutScripts::scriptPackage(const OFWorld::Ptr& actor) const
    {
        const auto found = mScriptPackages.find(referenceOf(actor));
        return found != mScriptPackages.end() ? mStore.get<ESM4::AIPackage>().search(refId(found->second)) : nullptr;
    }

    bool FalloutScripts::setEnabled(const OFWorld::Ptr& ptr, bool enabled)
    {
        if (ptr.isEmpty() || !ptr.isInCell() || ptr == OFBase::Environment::get().getWorld()->getPlayerPtr())
            return false;
        const FalloutScript::FormId reference = referenceOf(ptr);
        if (reference == 0)
            return false;
        applyDisabled(reference, !enabled);
        return true;
    }

    void FalloutScripts::rememberAi(const OFWorld::Ptr& actor, FalloutScript::AiState state)
    {
        mAi.set(referenceOf(actor), std::move(state));
    }

    std::optional<FalloutScript::AiState> FalloutScripts::savedAi(const OFWorld::Ptr& actor) const
    {
        const FalloutScript::FormId reference = referenceOf(actor);
        return reference != 0 ? mAi.find(reference) : std::nullopt;
    }

    bool FalloutScripts::packageConditionsHold(const ESM4::AIPackage& package, const OFWorld::Ptr& actor)
    {
        // The conditions of the old layout (those of Oblivion) can not be told
        if (!package.mConditions.empty())
            return false;
        FalloutScript::ConditionContext context;
        context.mSubject = referenceOf(actor);
        return mConditions.holds(package.mTargetConditions, context);
    }

    void FalloutScripts::packageEvent(const OFWorld::Ptr& actor, const ESM4::AIPackage& package, PackageEvent event)
    {
        namespace BlockType = FalloutScript::BlockType;
        const FalloutScript::FormId reference = referenceOf(actor);
        if (reference == 0)
            return;
        const ESM4::AIPackage::Event* scripted = &package.mBegin;
        std::uint16_t blockType = BlockType::OnPackageStart;
        const char* what = "begins";
        switch (event)
        {
            case PackageEvent::Start:
                break;
            case PackageEvent::Done:
                scripted = &package.mEnd;
                blockType = BlockType::OnPackageDone;
                what = "is done";
                break;
            case PackageEvent::Change:
                scripted = &package.mChange;
                blockType = BlockType::OnPackageChange;
                what = "is changed";
                break;
        }
        // The script of the package comes first, then the blocks of the character that name the package or none
        const FalloutScript::FormId form = numberOf(package.mId);
        bool ran = mObjects.runResult(scripted->mScript, reference);
        ran = mObjects.trigger(reference, blockType, 0, [form](const FalloutScript::Block& block) {
            return FalloutScript::blockIsForForm(block, form);
        }) || ran;
        if (ran)
            Log(Debug::Info) << "Package " << package.mEditorId << " of " << std::hex << reference << std::dec << " "
                             << what;
    }

    FalloutScript::FormId FalloutScripts::cellOf(FalloutScript::FormId reference)
    {
        // Where the script has put the reference counts, though the world has not done it yet
        Place place;
        if (!whereIs(reference, place))
            return 0;
        const ESM::FormId* id = place.mCell.getIf<ESM::FormId>();
        return id != nullptr ? numberOf(*id) : 0;
    }

    bool FalloutScripts::playerInRegion(FalloutScript::FormId region)
    {
        const ESM::FormId wanted = ESM::FormId::fromUint32(region);
        Place place;
        if (wanted.isZeroOrUnset() || !whereIs(mPlayer, place))
            return false;
        const OFWorld::CellStore* cell = cellAt(place);
        // In a building the list of regions of the player is empty
        if (cell == nullptr || !cell->isExterior())
            return false;
        const ESM::FormId* cellForm = cell->getCell()->getId().getIf<ESM::FormId>();
        const ESM4::Cell* record = cellForm != nullptr ? mStore.get<ESM4::Cell>().search(*cellForm) : nullptr;
        if (record == nullptr
            || std::find(record->mRegions.begin(), record->mRegions.end(), wanted) == record->mRegions.end())
            return false;
        const ESM4::Region* area = mStore.get<ESM4::Region>().search(wanted);
        const ESM::RefId space = cell->getCell()->getWorldSpace(); // a copy: the pointer into it needs it alive
        const ESM::FormId* worldspace = space.getIf<ESM::FormId>();
        return area != nullptr && worldspace != nullptr
            && area->covers(*worldspace, place.mPosition.x(), place.mPosition.y());
    }

    bool FalloutScripts::inCell(FalloutScript::FormId reference, FalloutScript::FormId cell)
    {
        // NV 0x59EFD5: the answer for the last reference and cell asked is kept and given again for the same pair, even
        // when the reference moved meanwhile, until another pair is asked or the frame ends (0x5A38E0 from 0x86F68C)
        const std::lock_guard lock(mInCellMutex);
        if (mInCellAsked == std::make_pair(reference, cell))
            return mInCellAnswer;
        mInCellAsked = { reference, cell };
        mInCellAnswer = cellNameMatches(reference, cell);
        return mInCellAnswer;
    }

    bool FalloutScripts::cellNameMatches(FalloutScript::FormId reference, FalloutScript::FormId cell)
    {
        const FalloutScript::FormId here = cellOf(reference);
        if (here == 0 || cell == 0)
            return false;
        // NV 0x59F027: the name of the reference's cell begins with the name of the asked one, letters of any case
        // alike (_strnicmp over the length of the asked name, so an empty one matches every cell)
        const auto& cells = mStore.get<ESM4::Cell>();
        const ESM4::Cell* wanted = cells.search(refId(cell));
        const ESM4::Cell* actual = cells.search(refId(here));
        if (wanted == nullptr || actual == nullptr)
            return false;
        // 0x551740 (vfunc 0x130 of TESObjectCELL, vtable 0x102E9B4): the FULL name, else "" inside (flag 1, 0x425FD0)
        // and sDefaultCellName outside (0x11CA130)
        const auto nameOf = [this](const ESM4::Cell& place) {
            if (!place.mFullName.empty())
                return place.mFullName;
            return place.isExterior() ? gameSettingText("sDefaultCellName") : std::string();
        };
        return FalloutScript::cellNameBegins(nameOf(*actual), nameOf(*wanted));
    }

    bool FalloutScripts::currentPlace(FalloutScript::FormId reference, Place& result)
    {
        // An object that PlaceAtMe asked for is next to the object it was asked for, until the world makes it
        {
            const std::lock_guard lock(mMadeMutex);
            if (const auto asked = mPendingMade.find(reference); asked != mPendingMade.end())
            {
                result = asked->second.mWhere;
                return true;
            }
        }
        const OFWorld::Ptr ptr = findReference(reference);
        if (!ptr.isEmpty() && ptr.getCell() != nullptr)
        {
            const ESM::Position& position = ptr.getRefData().getPosition();
            result = { ptr.getCell()->getCell()->getId(), position.asVec3(), position.asRotationVec3() };
            return true;
        }
        if (const auto moved = mRelocations.find(reference); moved != mRelocations.end())
        {
            result = moved->second.mWhere;
            return true;
        }
        // Not in a loaded cell: where the record of the reference puts it
        const ESM::FormId id = ESM::FormId::fromUint32(reference);
        if (id.isZeroOrUnset())
            return false;
        const auto fromRecord = [&](const auto& record) {
            result = { record.mParent, record.mPos.asVec3(), record.mPos.asRotationVec3() };
            return true;
        };
        if (const ESM4::Reference* record = mStore.get<ESM4::Reference>().search(id))
            return fromRecord(*record);
        if (const ESM4::ActorCharacter* record = mStore.get<ESM4::ActorCharacter>().search(id))
            return fromRecord(*record);
        if (const ESM4::ActorCreature* record = mStore.get<ESM4::ActorCreature>().search(id))
            return fromRecord(*record);
        return false;
    }

    OFWorld::CellStore* FalloutScripts::cellAt(const Place& place, bool load)
    {
        OFWorld::WorldModel* model = OFBase::Environment::get().getWorldModel();
        OFWorld::CellStore* cell = model->findCell(place.mCell, load);
        // A position outside the square of an exterior cell belongs to the one next to it
        if (cell != nullptr && cell->isExterior())
            cell = &model->getExterior(ESM::positionToExteriorCellLocation(
                                           place.mPosition.x(), place.mPosition.y(), cell->getCell()->getWorldSpace()),
                load);
        return cell;
    }

    bool FalloutScripts::whereIs(FalloutScript::FormId reference, Place& result)
    {
        if (!currentPlace(reference, result))
            return false;
        // What scripts asked for and the world has not done yet is where the object is for them
        unsigned moved = 0;
        if (const auto planned = mPendingMoves.find(reference); planned != mPendingMoves.end())
        {
            result = planned->second.applyTo(result);
            moved |= planned->second.mParts;
        }
        {
            // What another thread asked for is newer still
            const std::lock_guard lock(mDeferredMutex);
            if (const auto asked = mDeferredPlaces.find(reference); asked != mDeferredPlaces.end())
            {
                result = asked->second.applyTo(result);
                moved |= asked->second.mParts;
            }
        }
        // A position outside the square of an exterior cell is in the cell next to it, as the world will have it
        if ((moved & (Move::Cell | Move::PositionX | Move::PositionY)) != 0)
            if (const OFWorld::CellStore* cell = cellAt(result))
                result.mCell = cell->getCell()->getId();
        return true;
    }

    bool FalloutScripts::placement(FalloutScript::FormId reference, FalloutScript::Placement& result)
    {
        Place place;
        if (!whereIs(reference, place))
            return false;
        for (int axis = 0; axis < 3; ++axis)
        {
            result.mPosition[axis] = place.mPosition[axis];
            result.mAngle[axis] = place.mAngle[axis];
        }
        result.mScale = scaleOf(reference);
        return true;
    }

    double FalloutScripts::scaleOf(FalloutScript::FormId reference)
    {
        // What a script asked for and the object has not been given yet is its scale for the scripts
        {
            const std::lock_guard lock(mScalesMutex);
            if (const auto asked = mScales.find(reference); asked != mScales.end())
                return asked->second;
        }
        const OFWorld::Ptr ptr = findReference(reference);
        if (!ptr.isEmpty())
            return ptr.getCellRef().getScale();
        const ESM::FormId id = ESM::FormId::fromUint32(reference);
        if (id.isZeroOrUnset())
            return 1.0;
        if (const ESM4::Reference* record = mStore.get<ESM4::Reference>().search(id))
            return record->mScale;
        if (const ESM4::ActorCharacter* record = mStore.get<ESM4::ActorCharacter>().search(id))
            return record->mScale;
        if (const ESM4::ActorCreature* record = mStore.get<ESM4::ActorCreature>().search(id))
            return record->mScale;
        return 1.0;
    }

    void FalloutScripts::setScale(FalloutScript::FormId reference, double scale)
    {
        // The scripts see the scale from the call on, whichever thread this runs on
        {
            const std::lock_guard lock(mScalesMutex);
            mScales[reference] = scale;
        }
        // The world is not changed while scripts run on another thread
        runOnMainThread([this, reference, scale] {
            const OFWorld::Ptr ptr = findReference(reference);
            // An object whose cell is not loaded gets the scale when it is
            if (ptr.isEmpty())
                return;
            {
                // A later call has its own entry (and its own turn), which stays
                const std::lock_guard lock(mScalesMutex);
                if (const auto asked = mScales.find(reference); asked != mScales.end() && asked->second == scale)
                    mScales.erase(asked);
            }
            OFBase::Environment::get().getWorld()->scaleObject(ptr, static_cast<float>(scale));
        });
    }

    bool FalloutScripts::mayMove(FalloutScript::FormId reference, std::string_view command)
    {
        const bool movable = movableBase(reference);
        // A refusal only logs (0x103A538)
        if (!movable)
            log(std::string(command) + ": " + FalloutScript::hex(reference) + " cannot be moved");
        return movable;
    }

    bool FalloutScripts::movableBase(FalloutScript::FormId reference)
    {
        // NV 0x572C80: what the game made in play moves; of the bases, a static only when it is one of the game's
        // markers (0x50F9E0), and a static collection, tree, flora or furniture never (the table at 0x572D04)
        if ((reference & 0xFF000000u) == 0xFF000000u)
            return true;
        ESM::FormId base;
        if (!baseOf(reference, base) || base.isZeroOrUnset())
            return true;
        bool movable = true;
        if (mStore.get<ESM4::Static>().search(base) != nullptr)
        {
            // Fallout3.exe 0x4B2510 compares 12 of them: not 0x23 and 0x24 (its globals 0x1071644 to 0x1071688, filled
            // by 0x43EDE0)
            static constexpr std::array<FalloutScript::FormId, 14> markers{ 0x01, 0x02, 0x03, 0x05, 0x06, 0x10, 0x12,
                0x15, 0x23, 0x24, 0x32, 0x33, 0x34, 0x3B };
            movable = std::any_of(markers.begin(), markers.end(), [&](FalloutScript::FormId id) {
                return (isNewVegas() || (id != 0x23 && id != 0x24)) && base == ESM::FormId::fromUint32(masterForm(id));
            }) || (base.toUint32() >= masterForm(0x64) && base.toUint32() <= masterForm(0x77));
        }
        else
            movable = mStore.get<ESM4::StaticCollection>().search(base) == nullptr
                && mStore.get<ESM4::Tree>().search(base) == nullptr && mStore.get<ESM4::Flora>().search(base) == nullptr
                && mStore.get<ESM4::Furniture>().search(base) == nullptr;
        return movable;
    }

    bool FalloutScripts::markerMove(
        FalloutScript::FormId reference, FalloutScript::FormId target, const std::array<double, 3>& offset, Move& move)
    {
        if (!mayMove(reference, "MoveToMarker"))
            return false;
        // 0x5CCB48: a dying or dead player is not moved (the engine has no down state of an essential player)
        if (reference == mPlayer && mActors.isDead(mPlayer))
            return false;
        Place from;
        Place to;
        if (!whereIs(reference, from) || !whereIs(target, to))
        {
            log("MoveToMarker: " + FalloutScript::hex(reference) + " or " + FalloutScript::hex(target)
                + " has no place the game knows");
            return false;
        }
        // The offsets are plain world offsets, not turned by the marker (0x5CCC39)
        move.mWhere = to;
        move.mWhere.mPosition
            += osg::Vec3f(static_cast<float>(offset[0]), static_cast<float>(offset[1]), static_cast<float>(offset[2]));
        move.mParts = Move::Cell | Move::PositionX | Move::PositionY | Move::PositionZ | Move::AngleX | Move::AngleZ;
        if (reference != mPlayer)
        {
            // 0x5CCD8F: angle X 0 and the marker's Z, only when the marker's cell is loaded; the player takes the
            // marker's X and Z (0x5CCC5D). With the cell not loaded an actor (vfunc 0xFC) gets X FLT_MAX (0x5CCE1B),
            // which becomes 0 when its process is made (0x8820BB, 0x575770); anything else keeps its angles. The
            // placing that follows there (0x881860) is ProcessLists::setLevel's (applyMove marks it).
            move.mWhere.mAngle[0] = 0.f;
            move.mLoadedOnly = isActor(reference) ? Move::AngleZ : Move::AngleX | Move::AngleZ;
            move.mLoadedPlace = to;
            move.mFadeIn = true;
        }
        return true;
    }

    void FalloutScripts::moveTo(
        FalloutScript::FormId reference, FalloutScript::FormId target, const std::array<double, 3>& offset)
    {
        Move move;
        // The world is not changed while scripts run
        if (markerMove(reference, target, offset, move))
            askForMove(reference, move);
    }

    void FalloutScripts::moveToWithFade(
        FalloutScript::FormId reference, FalloutScript::FormId target, const std::array<double, 3>& offset)
    {
        Move move;
        if (!markerMove(reference, target, offset, move))
            return;
        if (reference == mPlayer)
        {
            askForMove(reference, move);
            return;
        }
        // NV 0x5CD24B: an actor with a High process is moved about a second later (0x8FE9E0); the world decides that
        // on the thread of the frame
        runOnMainThread([this, reference, move] {
            const OFWorld::Ptr ptr = findReference(reference);
            const auto later = [this, reference, move] { queueMove(mPendingMoves, reference, move); };
            if (ptr.isEmpty() || !OFBase::Environment::get().getMechanicsManager()->fadeOutFallout(ptr, later))
                later();
        });
    }

    void FalloutScripts::setPosition(FalloutScript::FormId reference, int axis, double value)
    {
        Place place;
        if (axis < 0 || axis > 2 || !mayMove(reference, "SetPos") || !whereIs(reference, place))
            return;
        Move move;
        move.mWhere = place;
        move.mWhere.mPosition[axis] = static_cast<float>(value);
        move.mParts = Move::PositionX << axis;
        // NV 0x575830 in play (0x575998 to 0x575A2D): an x or y beyond 4096000 either way puts the whole position at
        // the start (vf 0x138: 0x561DF0, or an actor's 0x87F920; neither makes one) 10 higher (0x1020758), or at
        // (0, 0, 10) with no start (the player never has one). Fallout3.exe's store 0x4EEAE0 has no such test.
        if (isNewVegas() && axis < 2 && std::abs(value) > 4096000.0)
        {
            const std::optional<FalloutScript::World::Pose> start = mWorldState.starts().find(reference);
            for (std::size_t i = 0; i < 3; ++i)
                move.mWhere.mPosition[i] = start ? static_cast<float>(start->mPosition[i]) : 0.f;
            move.mWhere.mPosition[2] += 10.f;
            move.mParts = Move::PositionX | Move::PositionY | Move::PositionZ;
        }
        askForMove(reference, move);
    }

    void FalloutScripts::setAngle(FalloutScript::FormId reference, int axis, double radians)
    {
        Place place;
        if (axis < 0 || axis > 2 || !mayMove(reference, "SetAngle") || !whereIs(reference, place))
            return;
        Move move;
        move.mWhere = place;
        move.mWhere.mAngle[axis] = static_cast<float>(radians);
        move.mParts = Move::AngleX << axis;
        askForMove(reference, move);
    }

    bool FalloutScripts::inInterior(FalloutScript::FormId reference)
    {
        Place place;
        if (reference == 0 || !whereIs(reference, place))
            return false;
        // The record says it for a cell that is not loaded as well
        const ESM::FormId* id = place.mCell.getIf<ESM::FormId>();
        if (const ESM4::Cell* record = id != nullptr ? mStore.get<ESM4::Cell>().search(*id) : nullptr)
            return !record->isExterior();
        const OFWorld::CellStore* cell = cellAt(place);
        return cell != nullptr && !cell->isExterior();
    }

    bool FalloutScripts::hasLoaded3D(FalloutScript::FormId reference)
    {
        // The model of an object is in the scene while its cell is and while it is enabled
        const OFWorld::Ptr ptr = findReference(reference);
        return !ptr.isEmpty() && ptr.getRefData().isEnabled() && ptr.getRefData().getBaseNode() != nullptr;
    }

    FalloutScript::SkyWeather FalloutScripts::sky()
    {
        const auto weatherOf = [](const OFWorld::Weather& weather) {
            FalloutScript::SkyWeather::Weather result;
            result.mPresent = true;
            result.mClassification = weather.mClassification;
            result.mPrecipitationBeginFadeIn = weather.mPrecipitationBeginFadeIn;
            result.mPrecipitationEndFadeOut = weather.mPrecipitationEndFadeOut;
            return result;
        };
        FalloutScript::SkyWeather result;
        OFBase::World* world = OFBase::Environment::get().getWorld();
        if (world == nullptr)
            return result;
        try
        {
            // The weather of the manager is the one that is left while it changes to the next, and the factor is the
            // share of it that is left (1 at the start of a change); the games say it the other way round
            const OFWorld::Weather& current = world->getCurrentWeather();
            if (const OFWorld::Weather* next = world->getNextWeather())
            {
                result.mOutgoing = weatherOf(current);
                result.mCurrent = weatherOf(*next);
                result.mFraction = 1.0 - std::clamp(static_cast<double>(world->getWeatherTransition()), 0.0, 1.0);
            }
            else
                result.mCurrent = weatherOf(current);
        }
        catch (const std::exception&)
        {
            // No weather has been chosen yet: the sky holds none
            return FalloutScript::SkyWeather();
        }
        return result;
    }

    bool FalloutScripts::inZone(FalloutScript::FormId reference, FalloutScript::FormId zone)
    {
        Place place;
        const ESM::FormId wanted = ESM::FormId::fromUint32(zone);
        if (wanted.isZeroOrUnset() || !whereIs(reference, place))
            return false;
        // The zone of the cell, else that of the worldspace; the reference's own zone is not what the games ask
        const ESM::FormId* id = place.mCell.getIf<ESM::FormId>();
        const ESM4::Cell* cell = id != nullptr ? mStore.get<ESM4::Cell>().search(*id) : nullptr;
        if (cell == nullptr)
            return false;
        if (!cell->mEncounterZone.isZeroOrUnset())
            return cell->mEncounterZone == wanted;
        const ESM::FormId* worldId = cell->mParent.getIf<ESM::FormId>();
        const ESM4::World* world = worldId != nullptr ? mStore.get<ESM4::World>().search(*worldId) : nullptr;
        return world != nullptr && world->mEncounterZone == wanted;
    }

    bool FalloutScripts::talksThroughActivator(FalloutScript::FormId actor)
    {
        const std::lock_guard lock(mTalkingActorMutex);
        for (const auto& [activator, speaker] : mTalkingActors)
            if (speaker == actor)
                return true;
        return false;
    }

    void FalloutScripts::queueMove(
        std::map<FalloutScript::FormId, Move>& moves, FalloutScript::FormId reference, const Move& move)
    {
        const auto [found, added] = moves.try_emplace(reference, move);
        if (!added)
            found->second.add(move);
    }

    bool FalloutScripts::takePlaceMark(const OFWorld::Ptr& ptr)
    {
        const std::lock_guard lock(mPlaceMarkMutex);
        return mPlaceMarks.erase(scriptReferenceOf(ptr)) != 0;
    }

    void FalloutScripts::askForMove(FalloutScript::FormId reference, const Move& move)
    {
        if (std::this_thread::get_id() != mMainThread)
        {
            const std::lock_guard lock(mDeferredMutex);
            queueMove(mDeferredPlaces, reference, move);
        }
        runOnMainThread([this, reference, move] { queueMove(mPendingMoves, reference, move); });
    }

    void FalloutScripts::applyMove(FalloutScript::FormId reference, const Move& asked)
    {
        OFBase::World* world = OFBase::Environment::get().getWorld();
        Move move = asked;
        if (move.mLoadedOnly != 0)
        {
            // NV 0x4511E0: the cell is loaded (its load state 2 to 6); this is asked before the move loads it
            const OFWorld::CellStore* target = cellAt(move.mLoadedPlace, false);
            if (target == nullptr || target->getState() != OFWorld::CellStore::State_Loaded)
            {
                move.mParts &= ~move.mLoadedOnly;
                // 0x5CCE1B: an actor's angle X becomes FLT_MAX, and it is placed when it gets its process (0x8820C2)
                if (isActor(reference))
                {
                    const std::lock_guard lock(mPlaceMarkMutex);
                    mPlaceMarks.insert(reference);
                }
            }
        }
        // The parts that the script named are put on the place the object has now, not on the one it had when the
        // script asked
        Place where;
        if (!currentPlace(reference, where))
        {
            log("MoveToMarker: " + FalloutScript::hex(reference) + " has no place the game knows");
            return;
        }
        where = move.applyTo(where);
        const OFWorld::Ptr ptr = findReference(reference);
        if (ptr.isEmpty())
        {
            // It is put there when its cell is loaded
            Move& relocation = mRelocations[reference];
            relocation.mWhere = where;
            if ((move.mParts & Move::Cell) != 0)
                relocation.mParts &= ~Move::Restored;
            relocation.mParts |= move.mParts;
            return;
        }
        if ((move.mParts & (Move::Cell | Move::PositionX | Move::PositionY | Move::PositionZ)) == 0)
        {
            // Only turned: that is not a teleport, so what a teleport resets (the fall, the movement of the character,
            // the Lua event) is left alone. The player is turned in the order the engine turns it in everywhere else.
            world->rotateObject(ptr, where.mAngle,
                ptr == world->getPlayerPtr() ? OFBase::RotationFlag_inverseOrder : OFBase::RotationFlag_none);
            return;
        }
        OFWorld::CellStore* destination = cellAt(where);
        if (destination == nullptr)
        {
            log("MoveToMarker: the cell " + where.mCell.toDebugString() + " of " + FalloutScript::hex(reference)
                + " is not known");
            return;
        }
        const OFWorld::Class& cls = ptr.getClass();
        if (ptr == world->getPlayerPtr())
        {
            // A fall in progress ends where the player arrives (PlayerCharacter::teleported)
            world->getPlayer().setTeleported(true);
            // MoveTo and fast travel end in the pass of the followers as a door does (NV 0x5CCB20 to 0x93BE30,
            // 0x93D418); SetPos does not
            const bool brings = (move.mParts & Move::Cell) != 0;
            if (brings)
                OFBase::Environment::get().getMechanicsManager()->playerMoves(
                    move.mFastTravel ? OFMechanics::PlayerMoveKind::FastTravel : OFMechanics::PlayerMoveKind::Script);
            // Inside the cell the player is in, and between the exterior cells of one worldspace, the player is only
            // moved (the world takes it from cell to cell): changing to a cell fades the screen out and in again, which
            // a script that sets the position of the player every frame must not do
            const OFWorld::CellStore* current = ptr.getCell();
            const bool sameSpace = current == destination
                || (current->isExterior() && destination->isExterior()
                    && current->getCell()->getWorldSpace() == destination->getCell()->getWorldSpace());
            if (!sameSpace)
            {
                ESM::Position position;
                for (int axis = 0; axis < 3; ++axis)
                {
                    position.pos[axis] = where.mPosition[axis];
                    position.rot[axis] = where.mAngle[axis];
                }
                world->changeToCell(destination->getCell()->getId(), position, false, true);
            }
            const OFWorld::Ptr player = world->getPlayerPtr();
            world->moveObject(player, where.mPosition);
            // The player is turned in the order that the engine turns it in everywhere else (changeToCell does the
            // same), while the references of the cells are turned in the order that the cell loader uses for them
            world->rotateObject(player, where.mAngle);
            if (brings)
                OFBase::Environment::get().getMechanicsManager()->playerMoved();
            OFBase::Environment::get().getLuaManager()->objectTeleported(player);
            return;
        }
        const OFWorld::Ptr moved = world->moveObject(ptr, destination, where.mPosition);
        world->rotateObject(moved, where.mAngle, OFBase::RotationFlag_none);
        if ((move.mParts & Move::Cell) != 0 && isActor(reference))
        {
            mPlaced.insert(reference);
            if ((move.mParts & Move::Restored) == 0)
                mBodyPoses.erase(reference); // 0x573931: a body that went to another cell lies there anew
        }
        // NV 0x5CCECA: an actor that MoveToMarker moved fades in where it arrives
        if (move.mFadeIn && isActor(reference))
            OFBase::Environment::get().getMechanicsManager()->fadeInFallout(moved);
        // As the teleport of Lua does: the place a door is moved to is the one it opens and closes from
        if (cls.isDoor())
            moved.getCellRef().setPosition(moved.getRefData().getPosition());
        OFBase::Environment::get().getLuaManager()->objectTeleported(moved);
    }

    FalloutScript::FormId FalloutScripts::placeAtMe(
        FalloutScript::FormId reference, FalloutScript::FormId base, int count, double distance, int direction)
    {
        return placeObjects(reference, base, count, distance, direction, nullptr);
    }

    FalloutScript::FormId FalloutScripts::placeObjects(FalloutScript::FormId reference, FalloutScript::FormId base,
        int count, double distance, int direction, const DroppedStack* stack)
    {
        Place near;
        if (!whereIs(reference, near))
        {
            log("PlaceAtMe: " + FalloutScript::hex(reference) + " has no place the game knows");
            return 0;
        }
        // NV 0x5C4E0F: a leveled list of characters or creatures gives what it rolls, all at the centre of the ring;
        // anything else is `count` objects of the base, none for a count below 1 (0x5C5087)
        std::vector<std::pair<FalloutScript::FormId, int>> objects;
        const bool rolled = stack == nullptr && rollPlacedList(reference, base, count, objects);
        if (!rolled)
        {
            if (count < 1)
                return 0;
            objects.emplace_back(base, count);
        }
        // NV 0x5C4D30: the ring of the call starts at a random angle below an eighth of a turn
        thread_local std::mt19937 random{ std::random_device{}() };
        const float ringStart = std::uniform_real_distribution<float>(0.f, osg::PI_4f)(random);
        FalloutScript::FormId last = 0;
        int i = 0;
        const std::lock_guard lock(mMadeMutex);
        for (const auto& [object, copies] : objects)
            for (int copy = 0; copy < copies && mMadeCount < 0x00ffffff; ++copy, ++i)
            {
                // The numbers of objects made while the game runs begin with 0xFF, as in the games
                const FalloutScript::FormId id = 0xff000000u | ++mMadeCount;
                // Asked for at once, so that the rest of the script finds the object it was told the number of (also
                // when a script that Lua started runs on the thread of Lua); the world makes it at the next frame
                // (the stack of a drop is part of the request from the start: the frame can make the object as soon as the
                // lock is let go)
                MadeObject& made = mPendingMade[id];
                made = MadeObject{ object, reference, direction >= 0 && direction <= 3 ? direction : 0,
                    static_cast<float>(distance), near, stack != nullptr ? stack->mCount : 1, stack != nullptr,
                    stack != nullptr ? stack->mCondition : 1000, stack != nullptr ? stack->mMods : 0 };
                // 0x5C5395: the point goes round the nine of the ring, the place of the reference first; what a list
                // gave stands at the centre (0x5C4F52)
                made.mRing = rolled ? ringCentre : i % 9;
                made.mRingStart = ringStart;
                mMadeBases[id] = object;
                if (stack != nullptr)
                    mObjects.copyToReference(mActors.takeMoved(object), id);
                last = id;
            }
        if (last == 0)
        {
            log("PlaceAtMe: no more objects can be made");
            return 0;
        }
        // 0x5C53AD: the script is told the last object made
        return last;
    }

    namespace
    {
        template <class... T>
        const ESM4::ObjectBounds* boundsAmong(const OFWorld::ConstPtr& ptr)
        {
            const ESM4::ObjectBounds* found = nullptr;
            ((ptr.getType() == T::sRecordId ? (found = &ptr.get<T>()->mBase->mBounds, true) : false) || ...);
            return found;
        }

        /// NV 0x50EBF0: half the length of the diagonal of the bounds of the base (OBND), each side kept in 16 bits
        float halfDiagonal(const OFWorld::ConstPtr& object)
        {
            const ESM4::ObjectBounds* b = boundsAmong<ESM4::Static, ESM4::Light, ESM4::Activator, ESM4::Potion,
                ESM4::Ammunition, ESM4::Armor, ESM4::Book, ESM4::Container, ESM4::Door, ESM4::Flora, ESM4::Ingredient,
                ESM4::ItemMod, ESM4::TalkingActivator, ESM4::Terminal, ESM4::Tree, ESM4::MiscItem, ESM4::MovableStatic,
                ESM4::Weapon, ESM4::Furniture, ESM4::Creature, ESM4::Npc, ESM4::StaticCollection>(object);
            if (b == nullptr)
                return 0.f;
            const int x = static_cast<std::int16_t>(b->mX1 - b->mX2);
            const int y = static_cast<std::int16_t>(b->mY1 - b->mY2);
            const int z = static_cast<std::int16_t>(b->mZ1 - b->mZ2);
            return 0.5f * std::sqrt(static_cast<float>(x * x + y * y + z * z));
        }

        /// NV 0x451110: anywhere while the game is in an interior, else a point of the exterior grid that is loaded
        bool inLoadedGrid(OFBase::World& world, const OFWorld::CellStore& cell, const osg::Vec3f& at)
        {
            const OFWorld::Ptr player = world.getPlayerPtr();
            if (player.isInCell() && !player.getCell()->isExterior())
                return true;
            if (!cell.isExterior())
                return false;
            const ESM::ExteriorCellLocation index
                = ESM::positionToExteriorCellLocation(at.x(), at.y(), cell.getCell()->getWorldSpace());
            for (const OFWorld::CellStore* active : world.getActiveCells())
                if (active->isExterior() && active->getCell()->getExteriorCellLocation() == index)
                    return true;
            return false;
        }

        /// Where the placer of NV 0x5C4B30 puts an object of a call: the place of the reference for the point 0 of the
        /// ring, else a point 100 units round the centre of the ring, pulled back to the reference when something
        /// stands between, at the height of the reference. The rotation is that of the reference.
        ESM::Position placeOnRing(OFBase::World& world, const OFWorld::Ptr& near, const OFWorld::ConstPtr& object,
            int direction, int distance, int ring, float ringStart)
        {
            ESM::Position where = near.getRefData().getPosition();
            const osg::Vec3f placer = where.asVec3();
            // 0x5C4BC6: without a distance or a 3D the centre is the place of the reference
            const SceneUtil::PositionAttitudeTransform* node = near.getRefData().getBaseNode();
            const osg::Vec3f centre = distance != 0 && node != nullptr
                ? placeAtMeRingCentre(node->getPosition(), node->getAttitude(), distance, direction)
                : placer;
            // 0x5C4F52: what a leveled list gave stands at the centre, with no test
            if (ring == FalloutScripts::ringCentre)
            {
                where.pos[0] = centre.x();
                where.pos[1] = centre.y();
                where.pos[2] = centre.z();
                return where;
            }
            // 0x5C5043, 0x5C5090: the place of the reference for the point 0 and while the reference is outside the
            // grid
            if (ring == 0 || !inLoadedGrid(world, *near.getCell(), placer))
                return where;
            const osg::Vec3f point = placeAtMeRingPoint(centre, ring, ringStart);
            // 0x5C50BD: a point outside the grid is the place of the reference
            if (!inLoadedGrid(world, *near.getCell(), point))
                return where;
            // 0x5C50D3..0x5C524B: a ray 64 units up from the reference to the point, in the layer 38 (PATHPICK: the
            // static world, the land, doors and water); when it hits, the point comes back to the reference by half the
            // size of the object
            // shortcut: the engine keeps clutter in its World group, so these rays hit it; split clutter off into its
            // own group when the physics has one
            constexpr int mask = OFPhysics::CollisionType_World | OFPhysics::CollisionType_HeightMap
                | OFPhysics::CollisionType_Door | OFPhysics::CollisionType_Water;
            const osg::Vec3f up(0.f, 0.f, 64.f);
            const osg::Vec3f at = world.getRayCasting()->castRay(placer + up, point + up, mask).mHit
                ? placeAtMePullBack(point, placer, halfDiagonal(object))
                : point;
            // 0x5C527B: at the height of the reference
            where.pos[0] = at.x();
            where.pos[1] = at.y();
            return where;
        }
    }

    osg::Vec3f placeAtMeRingCentre(const osg::Vec3f& position, const osg::Quat& attitude, int distance, int direction)
    {
        const bool sideways = direction == 2 || direction == 3;
        const osg::Vec3f axis
            = attitude * osg::Vec3f(sideways ? 1.f : 0.f, sideways ? 0.f : 1.f, 0.f) * static_cast<float>(distance);
        return direction == 1 || direction == 2 ? position - axis : position + axis;
    }

    osg::Vec3f placeAtMeRingPoint(const osg::Vec3f& centre, int ring, float ringStart)
    {
        const float angle = ringStart + static_cast<float>(ring - 1) * osg::PI_4f;
        return centre + osg::Vec3f(std::cos(angle), std::sin(angle), 0.f) * 100.f;
    }

    osg::Vec3f placeAtMePullBack(const osg::Vec3f& point, const osg::Vec3f& placer, float halfSize)
    {
        osg::Vec3f back = point - placer;
        back.normalize();
        return point - back * halfSize;
    }

    void FalloutScripts::makeObject(FalloutScript::FormId id, const MadeObject& request)
    {
        const OFWorld::Ptr near = findReference(request.mNear);
        if (near.isEmpty() || !near.isInCell())
        {
            log("PlaceAtMe: " + FalloutScript::hex(request.mNear) + " is not in a loaded cell, so nothing is made next "
                "to it");
            giveBackDropped(id, request);
            return;
        }
        try
        {
            // The same way the Morrowind script command places something next to an actor
            OFWorld::ManualRef ref(mStore, refId(request.mBase), std::max(request.mCount, 1));
            // A character or creature of Fallout is an actor too: its body is made at once, as in a cell
            ref.getPtr().mRef->mData.mPhysicsPostponed
                = !ref.getPtr().getClass().isActor() && !isCharacterOrCreature(ref.getPtr());
            // The equipment of a character is chosen when it is put in the cell: the level it was placed at is known by
            // the number the world will give it
            const ESM::FormId guessed = nextGeneratedNumber();
            spawnRollFor(id, guessed);
            OFBase::World& world = *OFBase::Environment::get().getWorld();
            OFWorld::CellStore* cell = near.getCell();
            ESM::Position at;
            if (request.mAtPlace)
            {
                cell = cellAt(request.mWhere);
                if (cell == nullptr)
                    throw std::runtime_error("the cell " + request.mWhere.mCell.toDebugString() + " is not known");
                for (int axis = 0; axis < 3; ++axis)
                {
                    at.pos[axis] = request.mWhere.mPosition[axis];
                    at.rot[axis] = request.mWhere.mAngle[axis];
                }
            }
            else
                at = placeOnRing(world, near, ref.getPtr(), request.mDirection, static_cast<int>(request.mDistance),
                    request.mRing, request.mRingStart);
            const OFWorld::Ptr placed = world.placeObject(ref.getPtr(), cell, at);
            spawnPlaced(id, placed, guessed);
            adoptObject(id, placed, true);
            // 0x5C4F6E to 0x5C4FA8: a made actor is unseen and fades in
            if (isCharacterOrCreature(placed))
                OFBase::Environment::get().getMechanicsManager()->fadeInFallout(placed);
            // The stack is in the world now, which is when the item hears that it was dropped
            if (request.mDropped)
                mPendingDropped.emplace_back(id, request.mNear);
        }
        catch (const std::exception& error)
        {
            log("PlaceAtMe: an object of " + FalloutScript::hex(request.mBase) + " can not be made: " + error.what());
            giveBackDropped(id, request);
        }
    }

    bool FalloutScripts::placeAtReticle(FalloutScript::FormId base, const osg::Vec3f& at)
    {
        OFBase::World& world = *OFBase::Environment::get().getWorld();
        const OFWorld::Ptr player = world.getPlayerPtr();
        if (player.isEmpty() || !player.isInCell())
            return false;
        // The player's cell and world space and its rotation (0x430830, 0x8D6F30, 0x575D70); outside, the cell of the
        // point
        const Place where{ player.getCell()->getCell()->getId(), at,
            player.getRefData().getPosition().asRotationVec3() };
        const OFWorld::CellStore* cell = cellAt(where, false);
        if (cell == nullptr || !inLoadedGrid(world, *cell, at))
            return false;
        const std::lock_guard lock(mMadeMutex);
        // (with no number left the answer is 1.0 all the same, as when 0x4698A0 makes nothing, 0x5DF445)
        if (mMadeCount >= 0x00ffffff)
            return true;
        const FalloutScript::FormId id = 0xff000000u | ++mMadeCount;
        MadeObject& made = mPendingMade[id];
        made.mBase = base;
        made.mNear = mPlayer;
        made.mWhere = where;
        made.mAtPlace = true;
        mMadeBases[id] = base;
        return true;
    }

    void FalloutScripts::giveBackDropped(FalloutScript::FormId id, const MadeObject& request)
    {
        if (!request.mDropped)
            return;
        // The stack left the holder when the script dropped it; with no object to hold it, it is not lost
        if (itemScript(request.mBase) != 0)
            mObjects.referenceToCopy(id, mActors.giveMoved(request.mBase), request.mBase);
        mActors.addItem(request.mNear, request.mBase, request.mCount, request.mCondition, request.mMods);
        mReferenceState.setCondition(id, 1000, 0);
        log("Drop: the stack of " + FalloutScript::hex(request.mBase) + " went back to " + FalloutScript::hex(request.mNear));
    }

    namespace
    {
        /// Whether a number that the world made up comes after another (the counter goes up in the index, and down in
        /// the content file when the index runs out)
        bool generatedLater(const ESM::RefNum& a, const ESM::RefNum& b)
        {
            return a.mContentFile < b.mContentFile || (a.mContentFile == b.mContentFile && a.mIndex > b.mIndex);
        }

        /// Makes the next number that the world makes up for an object the given one, and puts the counter back (never
        /// behind the number) when it goes out of scope
        class NumberGuard
        {
        public:
            NumberGuard(OFWorld::WorldModel& model, const ESM::RefNum& number)
                : mModel(model)
                , mCounter(model.getLastGeneratedRefNum())
            {
                if (!isGenerated(number))
                    return;
                mActive = true;
                ESM::RefNum before = number;
                --before.mIndex;
                mModel.setLastGeneratedRefNum(before);
                if (generatedLater(number, mCounter))
                    mCounter = number;
            }
            ~NumberGuard()
            {
                if (mActive)
                    mModel.setLastGeneratedRefNum(mCounter);
            }
            NumberGuard(const NumberGuard&) = delete;
            NumberGuard& operator=(const NumberGuard&) = delete;

            /// Generated numbers have a content file below zero
            static bool isGenerated(const ESM::RefNum& number) { return number.mContentFile < 0 && number.mIndex != 0; }

        private:
            OFWorld::WorldModel& mModel;
            ESM::RefNum mCounter;
            bool mActive = false;
        };
    }

    void FalloutScripts::applySaved()
    {
        PendingSave& pending = *mPendingSave;
        if (pending.mObjects.empty() && pending.mRequests.empty() && pending.mToDelete.empty()
            && pending.mToScale.empty() && pending.mToCount.empty())
            return;
        OFBase::World* world = OFBase::Environment::get().getWorld();

        // What PlaceAtMe had asked for is asked again, and made at the start of the next frame as it would have been
        if (!pending.mRequests.empty())
        {
            const std::lock_guard lock(mMadeMutex);
            for (const PendingSave::Request& request : pending.mRequests)
            {
                // (a stack that a drop took out of its holder is given back to it if the object cannot be made now)
                MadeObject& made = mPendingMade[request.mId];
                made = MadeObject{ request.mBase, request.mNear, request.mDirection, request.mDistance,
                    Place{ request.mCell, request.mPosition, request.mAngle }, request.mCount, request.mDropped,
                    request.mCondition, request.mMods };
                made.mRing = request.mRing;
                made.mRingStart = request.mRingStart;
                mMadeBases[request.mId] = request.mBase;
            }
            pending.mRequests.clear();
        }

        std::vector<PendingSave::Object> objects;
        objects.swap(pending.mObjects);
        for (const PendingSave::Object& object : objects)
        {
            try
            {
                const Place where{ object.mCell, object.mPosition, object.mAngle };
                OFWorld::CellStore* cell = cellAt(where);
                if (cell == nullptr)
                {
                    log("Load: the cell " + object.mCell.toDebugString() + " of the object made from "
                        + FalloutScript::hex(object.mBase) + " is not known, so it is not made again");
                    continue;
                }
                // The objects of a cell that is not loaded wait in it
                if (cell->getState() != OFWorld::CellStore::State_Loaded)
                    cell->load();
                OFWorld::ManualRef ref(mStore, refId(object.mBase), object.mCount);
                ref.getPtr().mRef->mData.mPhysicsPostponed
                    = !ref.getPtr().getClass().isActor() && !isCharacterOrCreature(ref.getPtr());
                ESM::Position position;
                for (int axis = 0; axis < 3; ++axis)
                {
                    position.pos[axis] = object.mPosition[axis];
                    position.rot[axis] = object.mAngle[axis];
                }
                if (object.mId != 0)
                    spawnRollFor(object.mId, object.mNumber);
                const OFWorld::Ptr placed = [&] {
                    // Lua knows the object by the number the world made up for it, which it keeps in its saved data:
                    // the world gives the object the next number it has when the object is put in the cell, so the next
                    // number is the one of the save for as long as it takes
                    const NumberGuard numbers(*OFBase::Environment::get().getWorldModel(), object.mNumber);
                    return world->placeObject(ref.getPtr(), cell, position);
                }();
                if (NumberGuard::isGenerated(object.mNumber) && placed.getCellRef().getRefNum() != object.mNumber)
                    log("Load: the object made from " + FalloutScript::hex(object.mBase)
                        + " has not the number Lua knew it by");
                if (object.mLua)
                    OFBase::Environment::get().getLuaManager()->restoreLocalScripts(placed, *object.mLua);
                if (!object.mEnabled)
                    world->disable(placed);
                if (object.mScale != 1)
                    world->scaleObject(placed, object.mScale);
                if (object.mId != 0)
                {
                    const bool loaded = world->getActiveCells().contains(placed.getCell());
                    adoptObject(object.mId, placed, loaded);
                    // What scripts had asked of it when the game was saved and the world had not done yet; in a cell
                    // that is not loaded the cell hands it over when it is
                    if (loaded)
                        takeSavedChanges(object.mId);
                }
            }
            catch (const std::exception& error)
            {
                log("Load: an object made from " + FalloutScript::hex(object.mBase)
                    + " can not be made again: " + error.what());
            }
        }

        std::vector<FalloutScript::FormId> toDelete;
        toDelete.swap(pending.mToDelete);
        for (const FalloutScript::FormId reference : toDelete)
        {
            const OFWorld::Ptr ptr = findReference(reference);
            if (!ptr.isEmpty() && ptr != world->getPlayerPtr())
                world->deleteObject(ptr);
        }
        std::vector<std::pair<FalloutScript::FormId, float>> toScale;
        toScale.swap(pending.mToScale);
        for (const auto& [reference, scale] : toScale)
        {
            const OFWorld::Ptr ptr = findReference(reference);
            if (!ptr.isEmpty())
                world->scaleObject(ptr, scale);
        }
        std::vector<std::pair<FalloutScript::FormId, int>> toCount;
        toCount.swap(pending.mToCount);
        for (const auto& [reference, count] : toCount)
        {
            const OFWorld::Ptr ptr = findReference(reference);
            if (!ptr.isEmpty())
                ptr.getCellRef().setCount(count);
        }
    }

    void FalloutScripts::takeStart(FalloutScript::FormId reference, const OFWorld::Ptr& ptr)
    {
        if (reference == mPlayer || !mStartTaken.insert(reference).second)
            return;
        const bool actor = isCharacterOrCreature(ptr);
        if (actor ? mWorldState.starts().find(reference).has_value() : !movableBase(reference))
            return;
        // vf 0x88 runs at the record's pose: a cell's objects before its saved changes (0x54302E, then 0x543049), a
        // load's before its saved poses (0x843B5A, then 0x848B15). A made object has no record and is where it was
        // made (0x469FA1).
        const ESM::Position* position = &ptr.getRefData().getPosition();
        if (ptr.getCellRef().hasContentFile())
        {
            const ESM::FormId id = worldIdOf(reference);
            if (const ESM4::Reference* record = mStore.get<ESM4::Reference>().search(id))
                position = &record->mPos;
            else if (const ESM4::ActorCharacter* record = mStore.get<ESM4::ActorCharacter>().search(id))
                position = &record->mPos;
            else if (const ESM4::ActorCreature* record = mStore.get<ESM4::ActorCreature>().search(id))
                position = &record->mPos;
        }
        FalloutScript::World::Pose pose;
        for (std::size_t i = 0; i < 3; ++i)
        {
            pose.mPosition[i] = position->pos[i];
            pose.mAngle[i] = actor && i < 2 ? 0.0 : position->rot[i];
        }
        mWorldState.starts().setToNow(reference, pose);
    }

    void FalloutScripts::registerActivationChild(FalloutScript::FormId reference)
    {
        const ESM4::Reference* record = mStore.get<ESM4::Reference>().search(worldIdOf(reference));
        if (record == nullptr || record->mActivateParents.empty())
            return;
        const std::lock_guard lock(mActivationChildrenMutex);
        for (const ESM4::Reference::ActivateParent& parent : record->mActivateParents)
        {
            const FalloutScript::FormId number = numberOf(parent.mRef);
            if (number == 0)
                continue;
            // 0x41EE98: a child is in the list once; 0x41EF09: a new one goes at the head
            std::vector<ActivationChild>& children = mActivationChildren[number];
            if (std::none_of(children.begin(), children.end(),
                    [reference](const ActivationChild& child) { return child.mChild == reference; }))
                children.insert(children.begin(), ActivationChild{ reference, parent.mDelay });
        }
    }

    void FalloutScripts::adoptObject(FalloutScript::FormId id, const OFWorld::Ptr& placed, bool run)
    {
        const ESM::FormId number = placed.getCellRef().getRefNum();
        mMade[id] = number;
        mMadeIds[number] = id;
        mReferences[id] = placed;
        // What the world made of the base (a levelled list gives a character), which any thread can ask for
        if (const ESM::FormId actual = baseOfObject(placed); actual.hasContentFile())
        {
            const std::lock_guard lock(mMadeMutex);
            mMadeBases[id] = actual.toUint32();
        }
        // A thing that was damaged before the game was saved shows the model of its stage (the load gave the models before
        // this object was made, and the world knew it by no number then)
        showSavedDamage(id, placed);
        // An actor that is made sets triggers off like those of the cells (when its cell is loaded again, the cell
        // tells of it)
        if (isCharacterOrCreature(placed))
        {
            mTriggerActors.insert(id);
            // 0x4698A0 at 0x469FA1: a made actor takes its start at once (vf 0x46C); a save's is made again from where
            // it was, as the load's vf 0x88 does
            takeStart(id, placed);
        }
        // It runs its script like any object that is loaded
        const FalloutScript::FormId script = run ? scriptOf(placed, id) : 0;
        if (script != 0 && mObjects.add(id, script) != nullptr)
            mPendingLoad.push_back(id);
    }

    FalloutScript::Grab::Settings FalloutScripts::grabSettings()
    {
        FalloutScript::Grab::Settings settings;
        const auto read
            = [this](float& value, std::string_view name) { value = static_cast<float>(gameSettingValue(name)); };
        read(settings.mMaxWeightWalking, "fGrabMaxWeightWalking");
        read(settings.mMaxWeightRunning, "fGrabMaxWeightRunning");
        read(settings.mSpringDamping, "fZKeySpringDamping");
        read(settings.mSpringElasticity, "fZKeySpringElasticity");
        read(settings.mObjectDamping, "fZKeyObjectDamping");
        read(settings.mMaxForce, "fZKeyMaxForce");
        read(settings.mMaxForceScaleHigh, "fZKeyMaxForceScaleHigh");
        read(settings.mMaxForceScaleLow, "fZKeyMaxForceScaleLow");
        read(settings.mMaxForceWeightHigh, "fZKeyMaxForceWeightHigh");
        read(settings.mMaxForceWeightLow, "fZKeyMaxForceWeightLow");
        read(settings.mMaxContactMassRatio, "fZKeyMaxContactMassRatio");
        read(settings.mMaxContactDistance, "fZKeyMaxContactDistance");
        read(settings.mHelperMinDistance, "fZKeyComplexHelperMinDistance");
        read(settings.mHelperScale, "fZKeyComplexHelperScale");
        read(settings.mHelperWeightMax, "fZKeyComplexHelperWeightMax");
        read(settings.mHelperWeightMin, "fZKeyComplexHelperWeightMin");
        return settings;
    }

    bool FalloutScripts::isAshPile(const OFWorld::Ptr& ptr) const
    {
        // The forms of the game's master, with the index the load order gave it
        const ESM::RefId& base = ptr.getCellRef().getRefId();
        return base == ESM::RefId(ESM::FormId::fromUint32(masterForm(0x1B)))
            || base == ESM::RefId(ESM::FormId::fromUint32(masterForm(0x22)));
    }

    void FalloutScripts::playerGrabbed(const OFWorld::Ptr& ref, float distance)
    {
        mGrabbedRef = formOfReference(ref);
        mGrabDistance = distance;
        mGrabLoaded = false;
        mWorldState.actions().raise(
            FalloutScript::Grab::playerAction, FalloutScript::Grab::playerActionSeconds, mGrabbedRef);
        if (mGrabbedRef != 0)
            mObjects.trigger(mGrabbedRef, FalloutScript::BlockType::OnGrab);
    }

    void FalloutScripts::playerReleased(bool runOnRelease)
    {
        mWorldState.actions().remove(FalloutScript::Grab::playerAction);
        const FalloutScript::FormId released = std::exchange(mGrabbedRef, 0);
        mGrabDistance = 0.f;
        mGrabLoaded = false;
        if (released != 0 && runOnRelease)
            mObjects.trigger(released, FalloutScript::BlockType::OnRelease);
    }

    std::optional<std::pair<OFWorld::Ptr, float>> FalloutScripts::takeLoadedGrab()
    {
        if (!std::exchange(mGrabLoaded, false) || mGrabbedRef == 0)
            return std::nullopt;
        const OFWorld::Ptr ref = findReference(mGrabbedRef);
        if (ref.isEmpty())
        {
            mGrabbedRef = 0;
            mGrabDistance = 0.f;
            return std::nullopt;
        }
        return std::make_pair(ref, mGrabDistance);
    }

    void FalloutScripts::activate(FalloutScript::FormId target, FalloutScript::FormId activator, bool runOnActivate)
    {
        runOnMainThread([this, target, activator, runOnActivate] {
            if (runOnActivate && mObjects.trigger(target, FalloutScript::BlockType::OnActivate, activator))
                return;
            const OFWorld::Ptr object = findReference(target);
            const OFWorld::Ptr actor = findReference(activator);
            if (!object.isEmpty() && !actor.isEmpty())
                OFBase::Environment::get().getLuaManager()->defaultActivation(object, actor);
        });
    }

    namespace
    {
        /// The id written as 0x and hexadecimal digits, with or without the "FormId:" that core.getFormId puts before
        /// them, or 0
        FalloutScript::FormId parseFormId(std::string_view name)
        {
            constexpr std::string_view prefix = "FormId:";
            if (name.starts_with(prefix))
                name.remove_prefix(prefix.size());
            if (name.size() <= 2 || name[0] != '0' || (name[1] != 'x' && name[1] != 'X'))
                return 0;
            char* end = nullptr;
            const std::string text(name.substr(2));
            const unsigned long long value = std::strtoull(text.c_str(), &end, 16);
            if (end == text.c_str() || *end != '\0' || value > 0xFFFFFFFFull)
                return 0;
            return static_cast<FalloutScript::FormId>(value);
        }
    }

    void FalloutScripts::buildNames() const
    {
        if (mNamesBuilt)
            return;
        mNamesBuilt = true;
        for (const ESM4::Quest& quest : mStore.get<ESM4::Quest>())
            mQuestNames.emplace(Misc::StringUtils::lowerCase(quest.mEditorId), quest.mId.toUint32());
        for (const ESM4::GlobalVariable& global : mStore.get<ESM4::GlobalVariable>())
            mGlobalNames.emplace(Misc::StringUtils::lowerCase(global.mEditorId), global.mId.toUint32());
    }

    FalloutScript::FormId FalloutScripts::findQuest(std::string_view name) const
    {
        if (const FalloutScript::FormId id = parseFormId(name))
            return mQuests.known(id) ? id : 0;
        buildNames();
        const auto found = mQuestNames.find(Misc::StringUtils::lowerCase(name));
        return found != mQuestNames.end() ? found->second : 0;
    }

    FalloutScript::FormId FalloutScripts::findGlobal(std::string_view name) const
    {
        if (const FalloutScript::FormId id = parseFormId(name))
            return mStore.get<ESM4::GlobalVariable>().search(refId(id)) != nullptr ? id : 0;
        buildNames();
        const auto found = mGlobalNames.find(Misc::StringUtils::lowerCase(name));
        return found != mGlobalNames.end() ? found->second : 0;
    }

    std::string FalloutScripts::editorId(FalloutScript::FormId id) const
    {
        if (const FalloutScript::QuestState* quest = mQuests.state(id))
            return quest->mRecord->mEditorId;
        if (const ESM4::GlobalVariable* global = mStore.get<ESM4::GlobalVariable>().search(refId(id)))
            return global->mEditorId;
        return {};
    }

    FalloutScripts::ActorValueText FalloutScripts::actorValueText(
        std::string_view editorId, std::string_view fallback) const
    {
        if (!mActorValueTextBuilt)
        {
            mActorValueTextBuilt = true;
            // The executables leave out of the level-up list the actor value whose record has this flag
            constexpr std::uint32_t levelUpSkipFlag = 0x2000;
            std::size_t withDescription = 0;
            for (const ESM4::ActorValueInfo& info : mStore.get<ESM4::ActorValueInfo>())
            {
                if (!info.mDescription.empty())
                    ++withDescription;
                mActorValueText.emplace(Misc::StringUtils::lowerCase(info.mEditorId),
                    ActorValueText{
                        info.mFullName, info.mDescription, info.mIcon, (info.mFlags & levelUpSkipFlag) != 0 });
            }
            Log(Debug::Info) << "Actor values: " << mStore.get<ESM4::ActorValueInfo>().getSize() << " records, "
                             << withDescription << " with a description";
        }
        ActorValueText text;
        const auto found = mActorValueText.find(Misc::StringUtils::lowerCase(editorId));
        if (found != mActorValueText.end())
            text = found->second;
        if (text.mName.empty())
            text.mName = fallback;
        return text;
    }

    std::vector<FalloutScripts::ChargenRace> FalloutScripts::playableRaces() const
    {
        constexpr std::uint32_t playableFlag = 0x1;
        constexpr std::uint32_t childFlag = 0x4;
        std::vector<ChargenRace> races;
        for (const ESM4::Race& race : mStore.get<ESM4::Race>())
        {
            if ((race.mRaceFlags & playableFlag) == 0 || (race.mRaceFlags & childFlag) != 0)
                continue;
            races.push_back({ numberOf(race.mId), race.mFullName.empty() ? race.mEditorId : race.mFullName });
        }
        return races;
    }

    std::vector<FalloutScripts::ChargenTrait> FalloutScripts::chargenTraits() const
    {
        std::vector<ChargenTrait> traits;
        if (!mChargen.hasTraits())
            return traits;
        for (const ESM4::Perk& perk : mStore.get<ESM4::Perk>())
            if (perk.mData.mTrait != 0 && !perk.mFullName.empty())
                traits.push_back({ numberOf(perk.mId), perk.mFullName, perk.mDescription, perk.mIcon });
        std::sort(traits.begin(), traits.end(), [](const ChargenTrait& left, const ChargenTrait& right) {
            return left.mName != right.mName ? left.mName < right.mName : left.mId < right.mId;
        });
        return traits;
    }

    bool FalloutScripts::playerTraits(FalloutScript::ActorTraits& traits)
    {
        return traitsOf(mPlayer, traits);
    }

    void FalloutScripts::beginChargenPage()
    {
        // A new character starts at 5 in each attribute, whatever its record says; one that has been through the screen
        // starts from what it has now (which scripts may have changed since)
        if (mChargen.page() != FalloutScript::ChargenPage::Special || mChargen.serial() == mChargenSeeded)
            return;
        mChargenSeeded = mChargen.serial();
        std::array<int, FalloutScript::Chargen::attributeCount> attributes;
        const bool made = mChargen.specialMade();
        for (int i = 0; i < FalloutScript::Chargen::attributeCount; ++i)
            attributes[static_cast<std::size_t>(i)] = made
                ? static_cast<int>(std::lround(mActorValues.base(mPlayer, FalloutScript::Chargen::firstAttribute + i)))
                : 5;
        mChargen.setAttributes(attributes);
    }

    std::optional<double> FalloutScripts::playerSkill(
        FalloutScript::FormId actor, int skill, const std::function<double(int)>& current)
    {
        // Only the player's: a character's skills are the starting ones (its record's are the base of a sum that is not
        // known here)
        if (actor != mPlayer)
            return std::nullopt;
        const std::vector<FalloutScript::ChargenSkill>& skills = mChargen.skills();
        const auto found = std::find_if(skills.begin(), skills.end(),
            [skill](const FalloutScript::ChargenSkill& candidate) { return candidate.mNumber == skill; });
        // A skill the game does not work out (Big Guns in New Vegas, Survival in Fallout 3)
        if (found == skills.end())
            return std::nullopt;
        // fallout-rules.md E.1.9: 2 + floor(2 x the attribute) + ceil(Luck / 2) + 15 if tagged, with the attributes of
        // now (FalloutNV.exe 0x643C20, floor at 0x643C45, ceil at 0x643C6C; the reads with the flag 0 at 0x643CE3)
        const double governing = current(found->mAttribute);
        const double luck = current(FalloutScript::ActorValue::luck);
        return FalloutScript::Chargen::skillBase + std::floor(2.0 * governing) + std::ceil(0.5 * luck)
            + (mChargen.tagged(skill) ? FalloutScript::Chargen::tagBonus : 0);
    }

    void FalloutScripts::applyChargenSkills()
    {
        // The skills follow the SPECIAL and the tags from now on (playerSkill): a base that was set before goes
        for (const FalloutScript::ChargenSkill& skill : mChargen.skills())
            mActorValues.resetBase(mPlayer, skill.mNumber);
    }

    void FalloutScripts::convertOldPlayerSkills()
    {
        // A save of an engine before the skills followed the SPECIAL (actor values section 1) has each skill as a base
        // that chargen wrote (half the Luck rounded down then) plus the points of the level-ups. The points become the
        // permanent modifier, as the games keep them, and the base follows the SPECIAL again. The attributes are the
        // base ones of now: a permanent change of SPECIAL since chargen (a book, an implant) counts as points.
        for (const FalloutScript::ChargenSkill& skill : mChargen.skills())
        {
            if (!mActorValues.hasBase(mPlayer, skill.mNumber))
                continue;
            const double governing = mActorValues.base(mPlayer, skill.mAttribute);
            const double luck = mActorValues.base(mPlayer, FalloutScript::ActorValue::luck);
            const double chargen = FalloutScript::Chargen::skillBase + 2.0 * governing + std::floor(luck / 2.0)
                + (mChargen.tagged(skill.mNumber) ? FalloutScript::Chargen::tagBonus : 0);
            const double points = mActorValues.base(mPlayer, skill.mNumber) - chargen;
            mActorValues.resetBase(mPlayer, skill.mNumber);
            if (points != 0)
                mActorValues.modify(mPlayer, skill.mNumber, points);
        }
    }

    void FalloutScripts::finishChargenPage()
    {
        const std::optional<FalloutScript::ChargenPage> done = mChargen.finishPage();
        if (!done)
            return;
        switch (*done)
        {
            case FalloutScript::ChargenPage::Special:
                for (int i = 0; i < FalloutScript::Chargen::attributeCount; ++i)
                    mActorValues.setBase(mPlayer, FalloutScript::Chargen::firstAttribute + i,
                        mChargen.attribute(FalloutScript::Chargen::firstAttribute + i));
                // The skills of a character that is made come from the attributes. A screen that gives more points to
                // a character that has been made (a perk) leaves the skills as they are.
                if (!mChargen.lastFinishAdded())
                    applyChargenSkills();
                break;
            case FalloutScript::ChargenPage::Skills:
                // The tags count in the skills by themselves (playerSkill), also those of a screen that a perk opens
                if (!mChargen.lastFinishAdded())
                    applyChargenSkills();
                break;
            case FalloutScript::ChargenPage::Traits:
            {
                // A trait is a perk the player has: the ones that were let go are taken back
                const std::vector<FalloutScript::FormId> picked = mChargen.traits();
                for (const FalloutScript::FormId trait : mChargen.givenTraits())
                    if (std::find(picked.begin(), picked.end(), trait) == picked.end())
                        mProgress.removePerk(mPlayer, trait);
                for (const FalloutScript::FormId trait : picked)
                    if (mProgress.perkRank(mPlayer, trait) == 0)
                        mProgress.addPerk(mPlayer, trait);
                mChargen.setGivenTraits(picked);
                break;
            }
            case FalloutScript::ChargenPage::Name:
            case FalloutScript::ChargenPage::Race:
                // They are kept by the making of the character, and everything that asks reads them there
                break;
        }
        beginChargenPage();
    }

    namespace
    {
        /// The globals of the game that are the clock of the world: GameHour, GameDaysPassed and TimeScale. The world
        /// keeps them under the names that Morrowind has for them. Null for any other global.
        const OFWorld::GlobalVariableName* worldClock(std::string_view editorId)
        {
            static constexpr OFWorld::GlobalVariableName hour = OFWorld::Globals::sGameHour;
            static constexpr OFWorld::GlobalVariableName days = OFWorld::Globals::sDaysPassed;
            static constexpr OFWorld::GlobalVariableName scale = OFWorld::Globals::sTimeScale;
            if (Misc::StringUtils::ciEqual(editorId, "GameHour"))
                return &hour;
            if (Misc::StringUtils::ciEqual(editorId, "GameDaysPassed"))
                return &days;
            if (Misc::StringUtils::ciEqual(editorId, "TimeScale"))
                return &scale;
            return nullptr;
        }
    }

    double FalloutScripts::gameHour()
    {
        const OFBase::World* world = OFBase::Environment::get().getWorld();
        return world != nullptr ? world->getGlobalFloat(OFWorld::Globals::sGameHour) : 0.0;
    }

    double FalloutScripts::gameDaysPassed()
    {
        const OFBase::World* world = OFBase::Environment::get().getWorld();
        return world != nullptr ? world->getGlobalFloat(OFWorld::Globals::sDaysPassed) : 0.0;
    }

    namespace
    {
        /// The games count the months from 0 (the GECK documents GameMonth as 0 to 11)
        constexpr int calendarMonthBase = 0;
        /// A new game of the world starts counting its days at 1
        constexpr double newGameDaysPassed = 1.0;

        /// 0 for GameYear, 1 for GameMonth, 2 for GameDay, -1 for any other global
        int datePartOf(std::string_view editorId)
        {
            if (Misc::StringUtils::ciEqual(editorId, "GameYear"))
                return 0;
            if (Misc::StringUtils::ciEqual(editorId, "GameMonth"))
                return 1;
            if (Misc::StringUtils::ciEqual(editorId, "GameDay"))
                return 2;
            return -1;
        }
    }

    bool FalloutScripts::dateNow(FalloutScript::GameDate& date)
    {
        if (!mCalendarStart)
        {
            CalendarStart start;
            bool year = false;
            bool month = false;
            bool day = false;
            for (const ESM4::GlobalVariable& global : mStore.get<ESM4::GlobalVariable>())
            {
                switch (datePartOf(global.mEditorId))
                {
                    case 0:
                        year = true;
                        start.mDate.mYear = static_cast<int>(global.mValue);
                        break;
                    case 1:
                        month = true;
                        start.mDate.mMonth = static_cast<int>(global.mValue);
                        break;
                    case 2:
                        day = true;
                        start.mDate.mDay = static_cast<int>(global.mValue);
                        break;
                    default:
                        break;
                }
            }
            // Files that do not have the three globals (or are not loaded yet) have no date, and are asked again
            if (!year || !month || !day)
                return false;
            mCalendarStart = start;
        }
        const OFBase::World* world = OFBase::Environment::get().getWorld();
        if (world == nullptr)
            return false;
        // The days of the world pass from the new game's day, whatever the record of GameDaysPassed starts at
        // (a script can have stored a number that is not finite in it, which counts as no days)
        double passed = world->getGlobalFloat(OFWorld::Globals::sDaysPassed) - newGameDaysPassed;
        if (!std::isfinite(passed))
            passed = 0;
        const FalloutScript::Calendar calendar(calendarMonthBase);
        date = calendar.dateOf(calendar.dayNumber(mCalendarStart->mDate)
            + static_cast<long long>(std::clamp(std::floor(passed), 0.0, 1.0e9)) + mCalendarShift);
        return true;
    }

    bool FalloutScripts::currentDate(FalloutScript::GameDate& date)
    {
        const std::lock_guard lock(mCalendarMutex);
        return dateNow(date);
    }

    bool FalloutScripts::setDate(int part, double value)
    {
        const std::lock_guard lock(mCalendarMutex);
        FalloutScript::GameDate now;
        if (!dateNow(now))
            return false;
        FalloutScript::GameDate wanted = now;
        // A number that is not one is left to zero, as for the other globals
        const int whole = std::isnan(value) ? 0 : static_cast<int>(std::clamp(std::floor(value), -1.0e6, 1.0e6));
        if (part == 0)
            wanted.mYear = whole;
        else if (part == 1)
            wanted.mMonth = whole;
        else
            wanted.mDay = whole;
        const FalloutScript::Calendar calendar(calendarMonthBase);
        // The date goes on from the one the script gave; a day that does not exist in its month is the nearest one
        mCalendarShift += calendar.dayNumber(wanted) - calendar.dayNumber(now);
        return true;
    }

    bool FalloutScripts::getGlobal(FalloutScript::FormId global, double& value)
    {
        const ESM4::GlobalVariable* record = mStore.get<ESM4::GlobalVariable>().search(refId(global));
        if (record == nullptr)
            return false;
        if (const OFWorld::GlobalVariableName* clock = worldClock(record->mEditorId))
        {
            if (const OFBase::World* world = OFBase::Environment::get().getWorld())
            {
                value = world->getGlobalFloat(*clock);
                return true;
            }
        }
        // The date moves with the days that pass; a script that sets it moves the date to the one it gives
        if (const int part = datePartOf(record->mEditorId); part >= 0)
        {
            FalloutScript::GameDate date;
            if (currentDate(date))
            {
                value = part == 0 ? date.mYear : part == 1 ? date.mMonth : date.mDay;
                return true;
            }
        }
        const auto found = mGlobals.find(global);
        value = found != mGlobals.end() ? found->second : fitToType(record->mType, record->mValue);
        return true;
    }

    bool FalloutScripts::setGlobal(FalloutScript::FormId global, double value)
    {
        const ESM4::GlobalVariable* record = mStore.get<ESM4::GlobalVariable>().search(refId(global));
        if (record == nullptr)
            return false;
        if (const OFWorld::GlobalVariableName* clock = worldClock(record->mEditorId))
        {
            if (OFBase::World* world = OFBase::Environment::get().getWorld())
            {
                world->setGlobalFloat(*clock, static_cast<float>(value));
                return true;
            }
        }
        if (const int part = datePartOf(record->mEditorId); part >= 0 && setDate(part, value))
            return true;
        mGlobals[global] = fitToType(record->mType, value);
        return true;
    }

    FalloutScript::Instance* FalloutScripts::findInstance(FalloutScript::FormId owner)
    {
        if (FalloutScript::Instance* quest = mQuests.instance(owner))
            return quest;
        return mObjects.instance(owner);
    }

    void FalloutScripts::log(std::string_view message)
    {
        Log(Debug::Warning) << "Script: " << message;
    }

    const ESM4::Script* FalloutScripts::findScript(FalloutScript::FormId id) const
    {
        return mStore.get<ESM4::Script>().search(refId(id));
    }

    void FalloutScripts::forEachQuest(const std::function<void(const ESM4::Quest&)>& function) const
    {
        for (const ESM4::Quest& quest : mStore.get<ESM4::Quest>())
            function(quest);
    }
}
