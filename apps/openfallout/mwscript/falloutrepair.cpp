#include "falloutscripts.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>

#include <components/esm4/loadalch.hpp>
#include <components/esm4/loadammo.hpp>
#include <components/esm4/loadarmo.hpp>
#include <components/esm4/loadbook.hpp>
#include <components/esm4/loadccrd.hpp>
#include <components/esm4/loadcmny.hpp>
#include <components/esm4/loadflst.hpp>
#include <components/esm4/loadimod.hpp>
#include <components/esm4/loadingr.hpp>
#include <components/esm4/loadkeym.hpp>
#include <components/esm4/loadligh.hpp>
#include <components/esm4/loadmisc.hpp>
#include <components/esm4/loadnote.hpp>
#include <components/esm4/loadweap.hpp>
#include <components/falloutscript/perks.hpp>
#include <components/falloutscript/wear.hpp>
#include <components/misc/strings/lower.hpp>

#include "../mwbase/environment.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/ptr.hpp"

namespace OFScript
{
    namespace
    {
        namespace AV = FalloutScript::ActorValue;

        constexpr FalloutScript::FormId capsNumber = 0x0000000F;
        /// The statistic that counts the items repaired (FalloutNV.exe 0x7B5F5F adds to the one of the number 0x22)
        constexpr int itemsRepairedStat = 0x22;
        /// The record flag of an item that belongs to a quest
        constexpr std::uint32_t questItemFlag = 0x400;

        ESM::RefId refId(FalloutScript::FormId id)
        {
            const ESM::FormId form = ESM::FormId::fromUint32(id);
            return form.isZeroOrUnset() ? ESM::RefId() : ESM::RefId::formIdRefId(form);
        }

        /// A copy whose health in percent rounds up to the whole: nothing left to repair in the list of copies that
        /// repair an item of the same kind (FalloutNV.exe 0x7B6C00)
        bool nearlyWhole(int condition)
        {
            return (condition + 9) / 10 >= 100;
        }

        /// What a repair leaves is the copy's own health, the whole of it too (NV 0x7B5F5A, 0x7B813E)
        int keptCondition(int condition)
        {
            return condition >= FalloutScript::ActorState::fullCondition ? FalloutScript::mendedCondition : condition;
        }
    }

    const FalloutScript::Repair::Settings& FalloutScripts::repairSettings()
    {
        const std::lock_guard lock(mDerivedSettingsMutex);
        if (!mRepairSettings)
        {
            const std::map<std::string, double>& settings = gameSettingValues();
            mRepairSettings = FalloutScript::Repair::Settings::fromGameSettings(
                [&settings](std::string_view name) -> std::optional<double> {
                    const auto found = settings.find(Misc::StringUtils::lowerCase(name));
                    return found != settings.end() ? std::optional<double>(found->second) : std::nullopt;
                });
        }
        return *mRepairSettings;
    }

    FalloutScripts::RepairStat FalloutScripts::repairStatAt(FalloutScript::FormId item, int condition, int mods)
    {
        RepairStat stat;
        FalloutScript::ItemInfo info;
        if (!itemInfo(item, info))
            return stat;
        if (info.mKind == FalloutScript::ItemKind::Weapon)
        {
            stat.mDamage = static_cast<int>(std::ceil(weaponCardDamage(item, condition, mods) - 1e-9));
        }
        else if (info.mKind == FalloutScript::ItemKind::Armor)
        {
            // The executable works the whole number of the threshold and of the rating with the factor of the condition,
            // and shows the whole number of that (0x646360)
            const FalloutScript::Wear::Settings& wear = wearSettings();
            const double fraction = FalloutScript::conditionShare(condition);
            stat.mThreshold = static_cast<int>(FalloutScript::Wear::armorShown(wear, std::trunc(info.mThreshold), fraction));
            stat.mRating = static_cast<int>(FalloutScript::Wear::armorShown(wear, info.mRating, fraction));
        }
        return stat;
    }

    namespace
    {
        /// The weight class of an armor: 1 heavy, 2 medium, 0 light (clothing too), by the general flags of the record
        /// (FalloutNV.exe 0x514410)
        int armorClass(const ESM4::Armor& armor)
        {
            if ((armor.mGeneralFlags & ESM4::Armor::FO3_HeavyArmor) != 0)
                return 1;
            if ((armor.mGeneralFlags & 0x08) != 0)
                return 2;
            return 0;
        }
    }

    bool FalloutScripts::isQuestItem(FalloutScript::FormId item)
    {
        return hasQuestItemFlag(item);
    }

    bool FalloutScripts::hasQuestItemFlag(FalloutScript::FormId item)
    {
        // The form flag 0x400 of any item (form vfunc 0x94 = 0x401190)
        const ESM::RefId record = refId(item);
        std::optional<std::uint32_t> flags;
        const auto look = [&]<typename T>() {
            if (!flags)
                if (const T* found = mStore.get<T>().search(record))
                    flags = found->mFlags;
        };
        look.template operator()<ESM4::Weapon>();
        look.template operator()<ESM4::Armor>();
        look.template operator()<ESM4::Ammunition>();
        look.template operator()<ESM4::Potion>();
        look.template operator()<ESM4::MiscItem>();
        look.template operator()<ESM4::Book>();
        look.template operator()<ESM4::Ingredient>();
        look.template operator()<ESM4::Key>();
        look.template operator()<ESM4::Note>();
        look.template operator()<ESM4::ItemMod>();
        look.template operator()<ESM4::Light>();
        look.template operator()<ESM4::CaravanCard>();
        look.template operator()<ESM4::CaravanMoney>();
        return flags && (*flags & questItemFlag) != 0;
    }

    bool FalloutScripts::isNonPlayable(FalloutScript::FormId item)
    {
        // The biped flag 0x40 of an armor (0x480D90 for form types 0x18, 0x1A and 0x60: ARMO, and CLOT and ARMA, which
        // are never items in the files of these games)
        const ESM4::Armor* armor = mStore.get<ESM4::Armor>().search(refId(item));
        return armor != nullptr && (armor->mGeneralFlags & ESM4::Armor::FO3_NonPlayable) != 0;
    }

    bool FalloutScripts::repairsWith(FalloutScript::FormId item, FalloutScript::FormId other)
    {
        const ESM::RefId record = refId(item);
        const ESM::RefId otherRecord = refId(other);
        // The list as the scripts have it now: its record and what AddFormToFormList put in it since
        const auto listHas = [this, other](const ESM::FormId& list) {
            if (list.isZeroOrUnset() || !list.hasContentFile() || list.mContentFile > 0xfe)
                return false;
            return mFormLists.contains(list.toUint32(), other);
        };
        if (const ESM4::Weapon* weapon = mStore.get<ESM4::Weapon>().search(record))
        {
            if (listHas(weapon->mRepairList))
                return true;
            // The perk that lets one weapon repair another of the same kind: a weapon for the player with the same skill
            // and the same way of being held (the exe's 0x47BB50 for the entry point 0x30)
            const ESM4::Weapon* candidate = mStore.get<ESM4::Weapon>().search(otherRecord);
            return candidate != nullptr && weapon->mHasGameData && candidate->mHasGameData
                && mPerks.apply(FalloutScript::EntryPoint::repairWithSimilar, mPlayer, 0.0) > 0
                && (candidate->mGame.mFlags1 & ESM4::Weapon::GameData::NonPlayable) == 0
                && candidate->mGame.mSkill == weapon->mGame.mSkill
                && candidate->mGame.mAnimationType == weapon->mGame.mAnimationType;
        }
        if (const ESM4::Armor* armor = mStore.get<ESM4::Armor>().search(record))
        {
            if (listHas(armor->mRepairList))
                return true;
            // The same perk lets one armor repair another of the same weight class (light, medium or heavy by the
            // general flags of the record) that is worn as the same kind of thing (body or head), when the other
            // is playable (FalloutNV.exe 0x47BB50 with 0x514410, Mac round 12AY R4 B4)
            const ESM4::Armor* candidate = mStore.get<ESM4::Armor>().search(otherRecord);
            return candidate != nullptr && mPerks.apply(FalloutScript::EntryPoint::repairWithSimilar, mPlayer, 0.0) > 0
                && (candidate->mGeneralFlags & ESM4::Armor::FO3_NonPlayable) == 0
                && armorClass(*candidate) == armorClass(*armor) && candidate->mEquipmentType == armor->mEquipmentType;
        }
        return false;
    }

    std::optional<FalloutScripts::RepairView> FalloutScripts::repairView(FalloutScript::FormId item, int condition)
    {
        FalloutScript::ItemInfo info;
        if (item == 0 || !itemInfo(item, info)
            || (info.mKind != FalloutScript::ItemKind::Weapon && info.mKind != FalloutScript::ItemKind::Armor))
            return std::nullopt;
        const std::vector<FalloutScript::ActorState::ConditionStack> stacks = mActors.conditions(mPlayer, item);
        if (stacks.empty())
            return std::nullopt;
        // No copy named: the one that is on, else the best
        if (condition < 0)
        {
            condition = mEquipment.equippedCopy(mPlayer, item);
            if (condition < 0)
                condition = stacks.front().copy();
        }
        if (std::none_of(stacks.begin(), stacks.end(),
                [condition](const FalloutScript::ActorState::ConditionStack& stack) {
                    return stack.copy() == condition;
                }))
            return std::nullopt;
        // From here the number names the copy; the condition and the mods are what it is made of
        const int mods = FalloutScript::copyMods(condition);
        condition = FalloutScript::copyCondition(condition);

        RepairView view;
        view.mItem = item;
        view.mCondition = condition;
        view.mMods = mods;
        view.mWorn = mEquipment.isEquipped(mPlayer, item, condition, mods);
        view.mSkill = static_cast<int>(mActorValues.current(mPlayer, AV::repair));
        view.mStat = repairStatAt(item, condition, mods);
        const FalloutScript::Repair::Settings settings = repairSettings();

        // What the copy does at each condition a donor could leave it in (a stack of alike donors asks once)
        std::map<int, RepairStat> statsAt;
        std::vector<PipboyItem> rows = pipboyItems(mPlayer);
        for (const PipboyItem& row : rows)
            if (row.mId == item)
            {
                view.mName = row.mName;
                view.mIcon = row.mIcon;
                break;
            }
        for (const PipboyItem& row : rows)
        {
            if (!row.mHasCondition || row.mCount <= 0 || row.mHidden)
                continue;
            // The executable turns a candidate down when it is a quest item, a copy of the same item as well (Mac
            // round 12AW F6)
            if (isQuestItem(row.mId))
                continue;
            int units = row.mCount;
            bool wornUnit = row.mEquipped;
            if (row.mId == item)
            {
                // A copy of the same item that is whole or nearly is no use; the copy that is repaired is not its own
                // donor, and the copy that is on is not used up
                if (nearlyWhole(row.mCondition))
                    continue;
                if (row.mCondition == condition && row.mMods == mods)
                {
                    units -= 1;
                    wornUnit = false;
                }
                else if (wornUnit)
                {
                    units -= 1;
                    wornUnit = false;
                }
            }
            else
            {
                if (!repairsWith(item, row.mId))
                    continue;
            }
            for (int unit = 0; unit < units; ++unit)
            {
                RepairDonor donor;
                donor.mItem = row.mId;
                donor.mCondition = row.mCondition;
                donor.mMods = row.mMods;
                donor.mName = row.mName;
                donor.mWorn = wornUnit && unit == 0;
                donor.mResult = FalloutScript::Repair::repairedCondition(view.mSkill, condition, row.mCondition, settings);
                const auto known = statsAt.find(donor.mResult);
                donor.mStat = known != statsAt.end() ? known->second
                                                     : statsAt.emplace(donor.mResult, repairStatAt(item, donor.mResult, mods))
                                                           .first->second;
                view.mDonors.push_back(std::move(donor));
            }
        }
        // The weakest donor first (the one that is worth least to the player), the one that is on first of two alike
        std::stable_sort(view.mDonors.begin(), view.mDonors.end(), [](const RepairDonor& a, const RepairDonor& b) {
            if (a.mCondition != b.mCondition)
                return a.mCondition < b.mCondition;
            return a.mWorn && !b.mWorn;
        });
        return view;
    }

    bool FalloutScripts::canRepairItem(FalloutScript::FormId item, int condition)
    {
        const std::optional<RepairView> view = repairView(item, condition);
        // A copy whose health in percent rounds up to the whole needs none; any other has a thing to repair it with
        return view && !nearlyWhole(view->mCondition) && !view->mDonors.empty();
    }

    int FalloutScripts::repairItem(
        FalloutScript::FormId item, int condition, FalloutScript::FormId donorItem, int donorCondition)
    {
        const std::optional<RepairView> view = repairView(item, condition);
        if (!view || nearlyWhole(view->mCondition))
            return -1;
        const auto donor = std::find_if(view->mDonors.begin(), view->mDonors.end(), [&](const RepairDonor& candidate) {
            return candidate.mItem == donorItem && FalloutScript::copyOf(candidate.mCondition, candidate.mMods) == donorCondition;
        });
        if (donor == view->mDonors.end())
            return -1;
        const int result = keptCondition(donor->mResult);
        // The donor is used up, one copy of it; the copy of another kind that is on comes off with its last copy
        // (only the copies that are alike count: another copy of the donor with its own condition stays in the pack)
        if (donorItem != item && mEquipment.isEquippedCopy(mPlayer, donorItem, donorCondition))
        {
            int alike = 0;
            for (const FalloutScript::ActorState::ConditionStack& held : mActors.conditions(mPlayer, donorItem))
                if (held.copy() == donorCondition)
                    alike = held.mCount;
            if (alike <= 1)
            {
                mEquipment.setLocked(mPlayer, donorItem, false); // used up, locked or not
                mEquipment.unequip(mPlayer, donorItem);
            }
        }
        if (mActors.removeCopy(mPlayer, donorItem, 1, donorCondition) <= 0)
            return -1;
        // The copy that is repaired stays on if it was on (the executable changes its list in place, and a list that is
        // worn is not merged with another), and keeps its mods
        if (view->mWorn && mEquipment.isEquipped(mPlayer, item, view->mCondition, view->mMods))
            mEquipment.setEquippedCondition(mPlayer, item, result);
        else
            mActors.setCondition(mPlayer, item, view->mCondition, result, 1, view->mMods);
        mProgress.modifyMiscStat(itemsRepairedStat, 1);
        return FalloutScript::copyOf(result, view->mMods);
    }

    // ---- The repair services of a vendor ----

    bool FalloutScripts::openRepairServices(FalloutScript::FormId vendor)
    {
        // The command is run on a character that repairs for the player; the player's own call is nothing
        if (vendor == 0 || vendor == mPlayer)
            return false;
        const std::lock_guard lock(mRepairMutex);
        mRepairServices = RepairServices{ vendor, std::string(), ++mRepairSerial, -1 };
        return true;
    }

    std::optional<FalloutScripts::RepairServices> FalloutScripts::repairServices()
    {
        std::optional<RepairServices> menu;
        {
            const std::lock_guard lock(mRepairMutex);
            menu = mRepairServices;
        }
        if (!menu)
            return menu;
        // The skill of the vendor is read once, when the menu opens, and never again (FalloutNV.exe 0x7B76EE); the name
        // is the one of its reference, which only the thread of the frame may look up
        if (menu->mSkill < 0 || menu->mName.empty())
        {
            if (menu->mSkill < 0)
                menu->mSkill = static_cast<int>(mActorValues.current(menu->mVendor, AV::repair));
            const OFWorld::Ptr ptr = findReference(menu->mVendor);
            if (!ptr.isEmpty())
                menu->mName = std::string(ptr.getClass().getName(ptr));
            const std::lock_guard lock(mRepairMutex);
            if (mRepairServices && mRepairServices->mSerial == menu->mSerial)
            {
                mRepairServices->mSkill = std::max(menu->mSkill, 0);
                mRepairServices->mName = menu->mName;
            }
            menu->mSkill = std::max(menu->mSkill, 0);
        }
        return menu;
    }

    void FalloutScripts::closeRepairServices()
    {
        FalloutScript::FormId vendor = 0;
        {
            const std::lock_guard lock(mRepairMutex);
            if (mRepairServices)
                vendor = mRepairServices->mVendor;
            mRepairServices.reset();
        }
        // The vendor says a line of the topic of subtype RepairExit when a conversation is open (FalloutNV.exe 0x7B78E0 and
        // 0x7640A0)
        if (vendor != 0)
        {
            FalloutScript::FormId topic = 0;
            {
                const std::lock_guard lock(mDialogueMutex);
                if (mDialogue.active())
                    topic = mDialogue.findTopic("RepairExit");
            }
            if (topic != 0)
                sayTopic(vendor, topic, 0, false, false);
        }
    }

    std::optional<FalloutScripts::ServiceView> FalloutScripts::serviceView()
    {
        const std::optional<RepairServices> menu = repairServices();
        if (!menu)
            return std::nullopt;
        const FalloutScript::Repair::Settings settings = repairSettings();
        ServiceView view;
        view.mSkill = menu->mSkill;
        view.mCap = FalloutScript::Repair::serviceCondition(menu->mSkill, settings);
        view.mCaps = mActors.itemCount(mPlayer, masterForm(capsNumber));
        // A copy is listed while its health in percent is below the most the settings let a repair reach, times ten (the
        // shop does not leave an item in a better condition than that): 90 in the executable, 100 in the data
        const int listedBelow = static_cast<int>(settings.mSkillMax * 100.0);
        for (const PipboyItem& row : pipboyItems(mPlayer))
        {
            if (!row.mHasCondition || row.mCount <= 0 || row.mHidden || row.mCondition >= listedBelow
                || isQuestItem(row.mId))
                continue;
            FalloutScript::ItemInfo info;
            if (!itemInfo(row.mId, info))
                continue;
            // Armor with neither a rating nor a threshold is not listed
            if (info.mKind == FalloutScript::ItemKind::Armor && !(info.mRating > 0) && !(info.mThreshold > 0))
                continue;
            if (info.mKind == FalloutScript::ItemKind::Weapon)
                if (const ESM4::Weapon* weapon = mStore.get<ESM4::Weapon>().search(refId(row.mId));
                    weapon != nullptr && weapon->mHasGameData
                    && (weapon->mGame.mFlags1 & ESM4::Weapon::GameData::NonPlayable) != 0)
                    continue;
            const int cost = FalloutScript::Repair::serviceCost(menu->mSkill, row.mCondition, itemValue(row.mId), settings);
            const RepairStat stat = repairStatAt(row.mId, row.mCondition, row.mMods);
            const RepairStat capStat = repairStatAt(row.mId, view.mCap, row.mMods);
            for (int unit = 0; unit < row.mCount; ++unit)
            {
                ServiceRow listed;
                listed.mItem = row.mId;
                listed.mCondition = row.mCondition;
                listed.mMods = row.mMods;
                listed.mName = row.mName;
                listed.mIcon = row.mIcon;
                listed.mWorn = row.mEquipped && unit == 0;
                listed.mCost = cost;
                listed.mCanPay = cost > 0 && cost <= view.mCaps;
                listed.mHealth = info.mHealth * FalloutScript::conditionShare(row.mCondition);
                listed.mStat = stat;
                listed.mCapStat = capStat;
                view.mTotal += cost;
                view.mRows.push_back(std::move(listed));
            }
        }
        // The rows that can be paid for come first, the healthiest of them first and the one that is on before another
        // alike; the others come after, the weakest first and the one that is on last (the executable's 0x7B7C40)
        std::stable_sort(view.mRows.begin(), view.mRows.end(), [](const ServiceRow& a, const ServiceRow& b) {
            if (a.mCanPay != b.mCanPay)
                return a.mCanPay;
            if (a.mHealth != b.mHealth)
                return a.mCanPay ? a.mHealth > b.mHealth : a.mHealth < b.mHealth;
            if (a.mWorn != b.mWorn)
                return a.mCanPay ? a.mWorn : b.mWorn;
            return false;
        });
        return view;
    }

    int FalloutScripts::repairService(FalloutScript::FormId item, int condition, bool worn, bool all)
    {
        const std::optional<ServiceView> view = serviceView();
        if (!view)
            return 0;
        std::vector<const ServiceRow*> chosen;
        int total = 0;
        if (all)
        {
            // The button is on only while the whole sum can be paid; every row that asks something is repaired
            if (!(view->mTotal > 0 && view->mTotal <= view->mCaps))
                return 0;
            for (const ServiceRow& row : view->mRows)
                if (row.mCanPay)
                    chosen.push_back(&row);
            total = view->mTotal;
        }
        else
        {
            const auto row = std::find_if(view->mRows.begin(), view->mRows.end(), [&](const ServiceRow& candidate) {
                return candidate.mItem == item && FalloutScript::copyOf(candidate.mCondition, candidate.mMods) == condition
                    && candidate.mWorn == worn;
            });
            const auto any = row != view->mRows.end() ? row
                                                      : std::find_if(view->mRows.begin(), view->mRows.end(),
                                                          [&](const ServiceRow& candidate) {
                                                              return candidate.mItem == item
                                                                  && FalloutScript::copyOf(candidate.mCondition, candidate.mMods) == condition;
                                                          });
            if (any == view->mRows.end() || !any->mCanPay)
                return 0;
            chosen.push_back(&*any);
            total = any->mCost;
        }
        int done = 0;
        for (const ServiceRow* row : chosen)
        {
            // The copy goes to the condition the vendor leaves things in, and stays on if it was on
            if (row->mWorn && mEquipment.isEquipped(mPlayer, row->mItem, row->mCondition, row->mMods))
                mEquipment.setEquippedCondition(mPlayer, row->mItem, keptCondition(view->mCap));
            else
                mActors.setCondition(mPlayer, row->mItem, row->mCondition, keptCondition(view->mCap), 1, row->mMods);
            ++done;
        }
        // One payment: the caps go from the player to the vendor
        const std::optional<RepairServices> menu = repairServices();
        if (done > 0 && menu)
            transferItems(mPlayer, menu->mVendor, masterForm(capsNumber), total);
        return done;
    }
}
