#include "esm4npc.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <set>

#include <components/esm4/loadarma.hpp>
#include <components/esm4/loadarmo.hpp>
#include <components/esm4/loadclot.hpp>
#include <components/esm4/loadhair.hpp>
#include <components/esm4/loadhdpt.hpp>
#include <components/esm4/loadlvli.hpp>
#include <components/esm4/loadlvln.hpp>
#include <components/esm4/loadnpc.hpp>
#include <components/esm4/loadotft.hpp>
#include <components/esm4/loadpack.hpp>
#include <components/esm4/loadrace.hpp>
#include <components/esm4/packageschedule.hpp>
#include <components/esm4/wornarmor.hpp>

#include <components/misc/resourcehelpers.hpp>
#include <components/misc/strings/algorithm.hpp>

#include "../mwphysics/actor.hpp"
#include "../mwphysics/physicssystem.hpp"
#include "../mwworld/customdata.hpp"
#include "../mwworld/esmstore.hpp"

#include "esm4base.hpp"
#include "esm4sources.hpp"
#include "../mwbase/environment.hpp"
#include "../mwscript/falloutscripts.hpp"

namespace OFClass
{
    std::vector<const ESM4::HeadPart*> expandHeadParts(
        const std::vector<ESM::FormId>& ids, const std::function<const ESM4::HeadPart*(ESM::FormId)>& find)
    {
        std::vector<const ESM4::HeadPart*> parts;
        std::set<ESM::FormId> seen;
        const auto add = [&](const auto& self, ESM::FormId id) -> void {
            if (id.isZeroOrUnset() || !seen.insert(id).second)
                return;
            const ESM4::HeadPart* part = find(id);
            if (part == nullptr)
                return;
            parts.push_back(part);
            for (const ESM::FormId extra : part->mExtraParts)
                self(self, extra);
        };
        for (const ESM::FormId id : ids)
            add(add, id);
        return parts;
    }

    std::string falloutTexturePath(std::string_view icon)
    {
        if (icon.empty())
            return std::string();
        std::string path(icon);
        std::replace(path.begin(), path.end(), '\\', '/');
        if (path.size() >= 9 && Misc::StringUtils::ciEqual(std::string_view(path).substr(0, 9), "textures/"))
            return path;
        return "textures/" + path;
    }

    FalloutNpcParts falloutNpcParts(const ESM4::Race& race, bool isFemale, const ESM4::Hair* hair,
        const std::vector<const ESM4::HeadPart*>& headParts, const std::vector<const ESM4::Armor*>& armor, bool player,
        const FalloutAddOns& addOns, ESM::FormId weaponList)
    {
        // Which of the pieces show, and the parts of the body they cover
        const ESM4::WornPieces worn = ESM4::wornPieces(armor, isFemale);
        const auto addOnsOf = [&](ESM::FormId list) {
            return addOns && !list.isZeroOrUnset() ? addOns(list) : std::vector<const ESM4::ArmorAddon*>();
        };

        // What is in each biped slot: a form, with the model it shows (16 bytes from biped+0x2C)
        constexpr int slotCount = 20;
        struct InSlot
        {
            const void* mForm = nullptr;
            const ESM::Path* mModel = nullptr;
            std::uint32_t mSlots = 0;
            std::uint8_t mModelFlags = 0; // bit 0: of a character that is not the player it waits for the head
        };
        std::array<InSlot, slotCount> biped{};

        // First the race's parts of the body: the upper body, left hand and right hand (0x4AB250; the fourth is only
        // the texture of the upper body)
        constexpr int sFirstBodySlot = 2;
        constexpr int sBodySlotCount = 3;
        for (int i = 0; i < sBodySlotCount; ++i)
            biped[sFirstBodySlot + i].mForm = &race;

        // 0x4ABAD0: a form empties the slots it covers, the whole of another form that is in one of them but only that
        // slot of the race, and goes into the lowest of them
        const auto put = [&](const InSlot& form) {
            for (int slot = 0; slot < slotCount; ++slot)
            {
                const void* const old = biped[slot].mForm;
                if ((form.mSlots & (1u << slot)) == 0 || old == nullptr || old == form.mForm)
                    continue;
                if (old == &race)
                    biped[slot] = {};
                else
                    for (InSlot& other : biped)
                        if (other.mForm == old)
                            other = {};
            }
            if (form.mSlots != 0)
                biped[std::countr_zero(form.mSlots)] = form;
        };
        const auto putAddOns = [&](ESM::FormId list) {
            for (const ESM4::ArmorAddon* part : addOnsOf(list))
            {
                const bool female = isFemale && !part->mModelFemale.empty();
                put({ part, female ? &part->mModelFemale : &part->mModelMale,
                    part->mBodyTemplate.bodyPart & ESM4::bipedSlotMask,
                    female ? part->mModelFlagsFemale : part->mModelFlagsMale });
            }
        };
        // 0x4C8C10: the piece that covers a slot. Its add-on parts count for the head, the hair and the hat only
        const auto coveringPiece = [&](int slot) -> const ESM4::WornPiece* {
            const std::uint32_t bit = 1u << slot;
            for (const ESM4::WornPiece& piece : worn.mPieces)
            {
                if ((piece.mSlots & bit) != 0)
                    return &piece;
                if ((bit & (ESM4::Armor::FO3_Head | ESM4::Armor::FO3_Hair | ESM4::Armor::FO3_Hat)) != 0)
                    for (const ESM4::ArmorAddon* part : addOnsOf(piece.mArmor->mBipedModels))
                        if ((part->mBodyTemplate.bodyPart & bit) != 0)
                            return &piece;
            }
            return nullptr;
        };
        // 0x606050: what is worn in each slot goes on with its add-on parts (0x6061B0), the left hand last but for the
        // weapon, so that the glove of the Pip-Boy comes over that of a suit
        const auto wearIn = [&](int slot) {
            if (const ESM4::WornPiece* piece = coveringPiece(slot))
            {
                put({ piece->mArmor, piece->mModel, piece->mSlots, piece->mModelFlags });
                putAddOns(piece->mArmor->mBipedModels);
            }
        };
        constexpr int sLeftHand = 3;
        constexpr int sWeapon = 5;
        for (int slot = 0; slot < slotCount; ++slot)
            if (slot != sLeftHand && slot != sWeapon)
                wearIn(slot);
        wearIn(sLeftHand);
        putAddOns(weaponList);

        FalloutNpcParts result;
        // FalloutNV.exe 0x6062E0 (Fallout3.exe 0x556210): the head slot hides the whole head with its hair (0x606371),
        // the hat slot changes the hair for the one that fits under a hat (0x6064BA), and the hair slot hides the hair
        // but not that one (0x60646C). The headband slot is not asked about.
        result.mHatOn = coveringPiece(std::countr_zero(ESM4::Armor::FO3_Hat + 0u)) != nullptr;
        result.mHairCovered = coveringPiece(std::countr_zero(ESM4::Armor::FO3_Hair + 0u)) != nullptr;

        // The slots of the head: what is worn there hangs on the head bone when its file does not say where it goes
        constexpr std::uint32_t headSlots = ESM4::Armor::FO3_Head | ESM4::Armor::FO3_Hair | ESM4::Armor::FO3_Headband
            | ESM4::Armor::FO3_Hat | ESM4::Armor::FO3_EyeGlasses | ESM4::Armor::FO3_NoseRing | ESM4::Armor::FO3_Earrings
            | ESM4::Armor::FO3_Mask | ESM4::Armor::FO3_MouthObject;
        // Of a character that is not the player, one whose model has flag bit 0 waits for the head (0x4AC66A to
        // 0x4AC6CF, 0x4ABE05; the settings bLoadHelmetsInBackground, bUseMultiThreadedFaceGen and bUseFaceGenHeads
        // are 1). A form with no model shows nothing.
        const auto show = [&](int slot, bool afterHead) {
            const InSlot& in = biped[slot];
            if (in.mModel == nullptr || in.mModel->empty() || (!player && (in.mModelFlags & 1) != 0) != afterHead)
                return;
            result.mParts.push_back(
                { in.mModel->getOriginal(), std::string(), FalloutPartKind::Worn, (in.mSlots & headSlots) != 0, slot });
        };

        const std::vector<ESM4::Race::BodyPart>& body = isFemale ? race.mBodyPartsFemale : race.mBodyPartsMale;
        // First the slots in their order (the loop of 0x4AC1E0 at the load of the 3D, 0x605E0F)
        for (int slot = 0; slot < slotCount; ++slot)
        {
            const std::size_t i = static_cast<std::size_t>(slot - sFirstBodySlot);
            if (biped[slot].mForm != &race)
                show(slot, false);
            else if (i < body.size() && !body[i].mesh.empty())
            {
                // The picture of the upper body may be the one of its own entry, or the fourth entry that has only a
                // picture
                std::string_view texture = body[i].texture;
                if (i == 0 && texture.empty() && body.size() > sBodySlotCount)
                    texture = body[sBodySlotCount].texture;
                result.mParts.push_back({ body[i].mesh, falloutTexturePath(texture),
                    i == 0 ? FalloutPartKind::Body : FalloutPartKind::Hand, false, slot });
            }
        }

        // Then the head (0x441744: 0x4418B0 runs 0x43ED90 after the load, then 0x43FB80). Its parts go in the order of
        // 0x654720: those of the race but the eyes, the hair (0x655320), the eyes (0x6558B0), and the head parts of the
        // character, each followed by its extra parts (0x6144D8 to 0x614528)
        const bool face = coveringPiece(std::countr_zero(ESM4::Armor::FO3_Head + 0u)) == nullptr;
        const std::vector<ESM4::Race::BodyPart>& parts = isFemale ? race.mHeadPartsFemale : race.mHeadParts;
        // The parts of the head of the race are, in order, the head, the ears (a picture only), the mouth, the upper
        // and lower teeth, the tongue, and the left and right eye
        constexpr std::size_t sFirstEye = 6;
        const auto racePart = [&](std::size_t i) {
            result.mParts.push_back({ parts[i].mesh, falloutTexturePath(parts[i].texture),
                i == 0               ? FalloutPartKind::Head
                    : i >= sFirstEye ? FalloutPartKind::Eye
                                     : FalloutPartKind::Face });
        };
        // The loop of the 8 parts takes one only when it has both a model and a picture (0x654801 to 0x654FA9: 0x48CEE0
        // on lists +0x94 and +0xA4). No race of the games gives the ears a model or the eyes a picture, so the ears are
        // never shown and the eyes come after the hair, from 0x6558B0: left then right, when both have a model
        // (0x65500C, 0x655018).
        if (face)
            for (std::size_t i = 0; i < 8 && i < parts.size(); ++i)
                if (!parts[i].mesh.empty() && !parts[i].texture.empty())
                    racePart(i);
        if (face && hair != nullptr && !hair->mModel.empty() && (!result.mHairCovered || result.mHatOn))
            result.mParts.push_back(
                { hair->mModel.getOriginal(), falloutTexturePath(hair->mIcon), FalloutPartKind::Hair, true });
        if (face && parts.size() >= 8 && !parts[6].mesh.empty() && !parts[7].mesh.empty())
        {
            racePart(6);
            racePart(7);
        }
        if (face)
            for (const ESM4::HeadPart* part : headParts)
                if (part != nullptr && !part->mModel.empty())
                    result.mParts.push_back(
                        { part->mModel.getOriginal(), std::string(), FalloutPartKind::HeadPart, true });

        // Last the pieces that waited, in the order of their slots (0x43FB80)
        for (int slot = 0; slot < slotCount; ++slot)
            show(slot, true);
        return result;
    }

    std::vector<std::string> falloutNpcModels(const ESM4::Race& race, bool isFemale, const ESM4::Hair* hair,
        const std::vector<const ESM4::HeadPart*>& headParts, const std::vector<const ESM4::Armor*>& armor)
    {
        std::vector<std::string> models;
        for (FalloutNpcPart& part : falloutNpcParts(race, isFemale, hair, headParts, armor).mParts)
            models.push_back(std::move(part.mModel));
        return models;
    }

    std::string falloutHeadModel(const ESM4::Race& race, bool isFemale)
    {
        const std::vector<ESM4::Race::BodyPart>& parts = isFemale ? race.mHeadPartsFemale : race.mHeadParts;
        return parts.empty() ? std::string() : parts.front().mesh;
    }

    std::string falloutBodyModel(const ESM4::Race& race, bool isFemale)
    {
        const std::vector<ESM4::Race::BodyPart>& parts = isFemale ? race.mBodyPartsFemale : race.mBodyPartsMale;
        return parts.empty() ? std::string() : parts.front().mesh;
    }

    template <class LevelledRecord, class TargetRecord>
    static std::vector<const TargetRecord*> withBaseTemplates(
        const TargetRecord* rec, int level = OFClass::ESM4Impl::sDefaultLevel)
    {
        std::vector<const TargetRecord*> res{ rec };
        while (true)
        {
            const TargetRecord* newRec
                = OFClass::ESM4Impl::resolveLevelled<ESM4::LevelledNpc, ESM4::Npc>(rec->mBaseTemplate, level);
            if (!newRec || newRec == rec)
                return res;
            res.push_back(rec = newRec);
        }
    }

    static const ESM4::Npc* chooseTemplate(const std::vector<const ESM4::Npc*>& recs, uint16_t flag)
    {
        for (const auto* rec : recs)
            if (!rec->takesFromTemplate(flag))
                return rec;
        return nullptr;
    }

    // What chooses among the entries of a levelled list: the same character is dressed the same each time, and two
    // characters of one base record are not necessarily dressed alike.
    static std::uint32_t equipmentSeed(const OFWorld::ConstPtr& ptr, const ESM4::Npc& base)
    {
        return ESM4Impl::actorSeed(ptr, base.mId);
    }

    class ESM4NpcCustomData : public OFWorld::TypedCustomData<ESM4NpcCustomData>
    {
    public:
        const ESM4::Npc* mTraits;
        const ESM4::Npc* mBaseData;
        // The record that has the skeleton of a Fallout character (the race of a Fallout character has none), if any
        const ESM4::Npc* mSkeletonRecord = nullptr;
        const ESM4::Race* mRace;
        bool mIsFemale;
        // Whether the game gave the look (setLook): its face is made while the game runs, not the one of the record
        bool mLookGiven = false;

        // TODO: Use InventoryStore instead (currently doesn't support ESM4 objects)
        std::vector<const ESM4::Armor*> mEquippedArmor;
        ESM::FormId mWeaponParts;
        std::vector<const ESM4::Clothing*> mEquippedClothing;
        std::vector<const ESM4::AIPackage*> mPackages;

        ESM4NpcCustomData& asESM4NpcCustomData() override { return *this; }
        const ESM4NpcCustomData& asESM4NpcCustomData() const override { return *this; }
    };

    ESM4NpcCustomData& ESM4Npc::getCustomData(const OFWorld::ConstPtr& ptr)
    {
        // Note: the argument is ConstPtr because this function is used in `getModel` and `getName`
        // which are virtual and work with ConstPtr. `getModel` and `getName` use custom data
        // because they require a lot of work including levelled records resolving and it would be
        // stupid to not to cache the results. Maybe we should stop using ConstPtr at all
        // to avoid such workarounds.
        OFWorld::RefData& refData = const_cast<OFWorld::RefData&>(ptr.getRefData());

        if (auto* data = refData.getCustomData())
            return data->asESM4NpcCustomData();

        auto data = std::make_unique<ESM4NpcCustomData>();

        const OFWorld::ESMStore* store = OFBase::Environment::get().getESMStore();
        const ESM4::Npc* const base = ptr.get<ESM4::Npc>()->mBase;
        const StoreWornArmorSource armorSource(*store);
        const std::uint32_t seed = equipmentSeed(ptr, *base);
        // Fallout chooses among the characters of a levelled template by the level of the character; the games before
        // it keep what they did.
        const ESM4::SpawnRoll roll = ESM4Impl::actorRoll(ptr);
        auto npcRecs = base->mIsFONV ? ESM4::templateChain(armorSource, *base, roll.mLevel, seed, nullptr, roll.mLevelMod)
                                     : withBaseTemplates<ESM4::LevelledNpc, ESM4::Npc>(base);

        data->mTraits = chooseTemplate(npcRecs, ESM4::Npc::Template_UseTraits);

        if (data->mTraits == nullptr)
            Log(Debug::Warning) << "Traits are not found for ESM4 NPC base record: \"" << base->mEditorId << "\" ("
                                << ESM::RefId(base->mId) << ")";

        data->mBaseData = chooseTemplate(npcRecs, ESM4::Npc::Template_UseBaseData);

        // The one that the template flags leave the model with, else the first of the records that has one. Fallout
        // names a marker as the model of a character that is not in the world.
        const auto hasSkeleton = [](const ESM4::Npc* rec) {
            return !rec->mModel.empty() && !ESM4Impl::isMarkerModel(rec->mModel.getNormalized().value());
        };
        if (const ESM4::Npc* rec = chooseTemplate(npcRecs, ESM4::Npc::Template_UseModel); rec && hasSkeleton(rec))
            data->mSkeletonRecord = rec;
        else if (const auto found = std::find_if(npcRecs.begin(), npcRecs.end(), hasSkeleton); found != npcRecs.end())
            data->mSkeletonRecord = *found;

        if (data->mBaseData == nullptr)
            Log(Debug::Warning) << "Base data is not found for ESM4 NPC base record: \"" << base->mEditorId << "\" ("
                                << ESM::RefId(base->mId) << ")";

        if (data->mTraits != nullptr)
        {
            data->mRace = store->get<ESM4::Race>().find(data->mTraits->mRace);
            if (data->mTraits->mIsTES4)
                data->mIsFemale = data->mTraits->mBaseConfig.tes4.flags & ESM4::Npc::TES4_Female;
            else if (data->mTraits->mIsFONV)
                data->mIsFemale = data->mTraits->mBaseConfig.fo3.flags & ESM4::Npc::FO3_Female;
            else if (data->mTraits->mIsFO4)
                data->mIsFemale
                    = data->mTraits->mBaseConfig.fo4.flags & ESM4::Npc::TES5_Female; // FO4 flags are the same as TES5
            else
                data->mIsFemale = data->mTraits->mBaseConfig.tes5.flags & ESM4::Npc::TES5_Female;
        }

        if (base->mIsFONV)
        {
            data->mEquippedArmor = ESM4::wornArmor(armorSource, *base, roll.mLevel, seed, nullptr, roll.mLevelMod);
            for (const ESM::FormId package : ESM4::characterPackages(npcRecs))
                data->mPackages.push_back(store->get<ESM4::AIPackage>().search(package));
        }
        else if (auto inv = chooseTemplate(npcRecs, ESM4::Npc::Template_UseInventory))
        {
            for (const ESM4::InventoryItem& item : inv->mInventory)
            {
                if (auto* armor
                    = ESM4Impl::resolveLevelled<ESM4::LevelledItem, ESM4::Armor>(ESM::FormId::fromUint32(item.item)))
                    data->mEquippedArmor.push_back(armor);
                else if (data->mTraits != nullptr && data->mTraits->mIsTES4)
                {
                    const auto* clothing = ESM4Impl::resolveLevelled<ESM4::LevelledItem, ESM4::Clothing>(
                        ESM::FormId::fromUint32(item.item));
                    if (clothing)
                        data->mEquippedClothing.push_back(clothing);
                }
            }
            if (!inv->mDefaultOutfit.isZeroOrUnset())
            {
                if (const ESM4::Outfit* outfit = store->get<ESM4::Outfit>().search(inv->mDefaultOutfit))
                {
                    for (ESM::FormId itemId : outfit->mInventory)
                        if (auto* armor = ESM4Impl::resolveLevelled<ESM4::LevelledItem, ESM4::Armor>(itemId))
                            data->mEquippedArmor.push_back(armor);
                }
                else
                    Log(Debug::Error) << "Outfit not found: " << ESM::RefId(inv->mDefaultOutfit);
            }
        }

        ESM4NpcCustomData& res = *data;
        refData.setCustomData(std::move(data));
        return res;
    }

    const std::vector<const ESM4::Armor*>& ESM4Npc::getEquippedArmor(const OFWorld::Ptr& ptr)
    {
        return getCustomData(ptr).mEquippedArmor;
    }

    const std::vector<const ESM4::Clothing*>& ESM4Npc::getEquippedClothing(const OFWorld::Ptr& ptr)
    {
        return getCustomData(ptr).mEquippedClothing;
    }

    const std::vector<const ESM4::AIPackage*>& ESM4Npc::getPackages(const OFWorld::Ptr& ptr)
    {
        return getCustomData(ptr).mPackages;
    }

    const ESM4::Npc* ESM4Npc::getTraitsRecord(const OFWorld::Ptr& ptr)
    {
        return getCustomData(ptr).mTraits;
    }

    const ESM4::Race* ESM4Npc::getRace(const OFWorld::Ptr& ptr)
    {
        return getCustomData(ptr).mRace;
    }

    namespace
    {
        /// The sex of the record, or the one SexChange gave the base (NV 0x5C66D6 sets the flag of the base); a look
        /// that was given (the player's body, the face screen) keeps its own
        bool femaleOf(const OFWorld::ConstPtr& ptr, const ESM4NpcCustomData& data)
        {
            if (!data.mLookGiven)
                if (const OFScript::FalloutScripts* scripts = OFBase::Environment::get().getFalloutScripts())
                    if (const std::optional<bool> given = scripts->femaleGivenToBase(ptr.get<ESM4::Npc>()->mBase->mId))
                        return *given;
            return data.mIsFemale;
        }
    }

    bool ESM4Npc::isFemale(const OFWorld::Ptr& ptr)
    {
        return femaleOf(ptr, getCustomData(ptr));
    }

    bool ESM4Npc::isLookGiven(const OFWorld::Ptr& ptr)
    {
        return getCustomData(ptr).mLookGiven;
    }

    void ESM4Npc::setLook(const OFWorld::Ptr& ptr, const ESM4::Npc& traits)
    {
        ESM4NpcCustomData& data = getCustomData(ptr);
        const OFWorld::ESMStore* store = OFBase::Environment::get().getESMStore();
        data.mTraits = &traits;
        data.mLookGiven = true;
        if (const ESM4::Race* race = store->get<ESM4::Race>().search(traits.mRace))
            data.mRace = race;
        data.mIsFemale = traits.mIsFONV ? (traits.mBaseConfig.fo3.flags & ESM4::Npc::FO3_Female) != 0
                                        : (traits.mBaseConfig.tes5.flags & ESM4::Npc::TES5_Female) != 0;
        // The screen shows the head and the body of the race, not what the character was dressed in
        data.mEquippedArmor.clear();
        data.mWeaponParts = {};
        data.mEquippedClothing.clear();
    }

    void ESM4Npc::setWornArmor(
        const OFWorld::Ptr& ptr, const std::vector<const ESM4::Armor*>& armor, ESM::FormId weaponParts)
    {
        ESM4NpcCustomData& data = getCustomData(ptr);
        data.mEquippedArmor = armor;
        data.mWeaponParts = weaponParts;
        data.mEquippedClothing.clear();
    }

    ESM::FormId ESM4Npc::getWeaponParts(const OFWorld::Ptr& ptr)
    {
        return getCustomData(ptr).mWeaponParts;
    }

    VFS::Path::NormalizedView ESM4Npc::getModel(const OFWorld::ConstPtr& ptr) const
    {
        const ESM4NpcCustomData& data = getCustomData(ptr);
        if (data.mTraits == nullptr)
            return {};
        if (data.mTraits->mIsTES4)
            return data.mTraits->mModel.getNormalized();
        const ESM::Path& raceModel = femaleOf(ptr, data) ? data.mRace->mModelFemale : data.mRace->mModelMale;
        if (!raceModel.empty())
            return raceModel.getNormalized();
        // Fallout: the skeleton is in the record of the character
        if (data.mSkeletonRecord != nullptr)
            return data.mSkeletonRecord->mModel.getNormalized();
        return {};
    }

    void ESM4Npc::insertObjectPhysics(const OFWorld::Ptr& ptr, const std::string& model, const osg::Quat& rotation,
        OFPhysics::PhysicsSystem& physics) const
    {
        // The character controller, as the player's (the process tier says whether it moves the character)
        ESM4Impl::insertCharacterBody(ptr, physics);
    }

    std::unique_ptr<OFWorld::Action> ESM4Npc::activate(const OFWorld::Ptr& ptr, const OFWorld::Ptr& actor) const
    {
        if (ptr.get<ESM4::Npc>()->mBase->mIsFONV)
            if (std::unique_ptr<OFWorld::Action> talk = ESM4Impl::talkAction(ptr, actor))
                return talk;
        return Class::activate(ptr, actor);
    }

    std::string_view ESM4Npc::getName(const OFWorld::ConstPtr& ptr) const
    {
        // The name that a script gave the base record (SetActorFullName) is the one shown, for every reference of it
        if (OFScript::FalloutScripts* scripts = OFBase::Environment::get().getFalloutScripts())
            if (const std::string_view given = scripts->nameGivenToBase(ptr.get<ESM4::Npc>()->mBase->mId); !given.empty())
                return given;
        const ESM4::Npc* const baseData = getCustomData(ptr).mBaseData;
        if (baseData == nullptr)
            return {};
        // The name of the record that gives the traits (a template) that a script changed comes after the own one
        if (baseData != ptr.get<ESM4::Npc>()->mBase)
            if (OFScript::FalloutScripts* scripts = OFBase::Environment::get().getFalloutScripts())
                if (const std::string_view given = scripts->nameGivenToBase(baseData->mId); !given.empty())
                    return given;
        return baseData->mFullName;
    }
}
