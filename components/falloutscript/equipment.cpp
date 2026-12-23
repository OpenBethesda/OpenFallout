#include "equipment.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "actors.hpp"
#include "actorvalues.hpp"
#include "arguments.hpp"
#include "wear.hpp"

namespace FalloutScript
{
    Equipment::Equipment(ItemRecords& records, ActorState& state)
        : mRecords(records)
        , mState(state)
    {
    }

    void Equipment::clear()
    {
        const std::lock_guard lock(mMutex);
        mWorn.clear();
        mChanges.clear();
        ++mRevision;
    }

    void Equipment::reset(FormId actor)
    {
        const std::lock_guard lock(mMutex);
        if (mWorn.erase(actor) > 0)
            ++mArmorRevisions[actor];
    }

    void Equipment::noteChange(FormId actor, FormId item, bool worn)
    {
        ItemInfo info;
        if (mRecords.itemInfo(item, info) && info.mKind == ItemKind::Armor)
            ++mArmorRevisions[actor];
        constexpr std::size_t mostChanges = 1024;
        if (mChanges.size() < mostChanges)
            mChanges.push_back({ actor, item, worn });
    }

    std::uint32_t Equipment::revision(FormId actor) const
    {
        const std::lock_guard lock(mMutex);
        const auto found = mArmorRevisions.find(actor);
        return mRevision + (found != mArmorRevisions.end() ? found->second : 0);
    }

    std::vector<Equipment::WornChange> Equipment::takeChanges()
    {
        const std::lock_guard lock(mMutex);
        // What a script took away since nothing asked about the character is off it now, so its item hears of it
        for (auto& [actor, worn] : mWorn)
            tidy(actor, worn);
        std::vector<WornChange> changes;
        changes.swap(mChanges);
        return changes;
    }

    Equipment::Worn& Equipment::wornOf(FormId actor)
    {
        Worn& worn = mWorn[actor];
        if (worn.mSeeded || actor == 0)
            return worn;
        // The host may not be able to tell yet (a character made while the game runs is known to the thread of the
        // frame only); it is asked again the next time
        std::vector<FormId> armor;
        if (!mRecords.startingArmor(actor, armor))
            return worn;
        worn.mSeeded = true;
        // What was put on before the host could tell stays on, over what the character started in
        std::uint32_t covered = 0;
        for (const FormId item : worn.mArmor)
        {
            ItemInfo info;
            if (mRecords.itemInfo(item, info))
                covered |= info.mSlots;
        }
        std::vector<FormId> starting;
        for (const FormId item : armor)
        {
            ItemInfo info;
            if (!mRecords.itemInfo(item, info) || info.mKind != ItemKind::Armor || mState.itemCount(actor, item) <= 0)
                continue;
            // The first piece to cover a part of the body is the one worn, as in the model the character is shown in
            if ((info.mSlots & covered) != 0)
                continue;
            covered |= info.mSlots;
            starting.push_back(item);
        }
        worn.mArmor.insert(worn.mArmor.begin(), starting.begin(), starting.end());
        return worn;
    }

    void Equipment::tidy(FormId actor, Worn& worn)
    {
        // What a script took away (RemoveItem, RemoveAllItems) or gave away is off the character, which its item
        // hears as it does when the character takes it off
        if (worn.mWeapon != 0 && mState.itemCount(actor, worn.mWeapon) <= 0)
        {
            noteChange(actor, worn.mWeapon, false);
            worn.mWeapon = 0;
            worn.mWeaponMods = 0;
            worn.mDrawn = false;
        }
        if (worn.mAmmo != 0 && mState.itemCount(actor, worn.mAmmo) <= 0)
        {
            noteChange(actor, worn.mAmmo, false);
            worn.mAmmo = 0;
        }
        worn.mArmor.erase(std::remove_if(worn.mArmor.begin(), worn.mArmor.end(),
                              [&](FormId item) {
                                  if (mState.itemCount(actor, item) > 0)
                                      return false;
                                  noteChange(actor, item, false);
                                  worn.mArmorConditions.erase(item);
                                  return true;
                              }),
            worn.mArmor.end());
        // The copy that is on is gone when the character has no copy like it (a script took it away and left others):
        // another copy of the item is on then
        if (worn.mWeapon != 0)
            worn.mWeaponCondition
                = chooseCopy(actor, worn.mWeapon, worn.mWeaponCondition, worn.mWeaponMods, worn.mWeaponMods);
        for (const FormId item : worn.mArmor)
        {
            const auto set = worn.mArmorConditions.find(item);
            int noMods = 0;
            const int condition = chooseCopy(
                actor, item, set == worn.mArmorConditions.end() ? ActorState::fullCondition : set->second, 0, noMods);
            if (condition >= ActorState::fullCondition)
                worn.mArmorConditions.erase(item);
            else
                worn.mArmorConditions[item] = condition;
        }
    }

    int Equipment::chooseCopy(FormId actor, FormId item, int asked, int askedMods, int& mods)
    {
        const std::vector<ActorState::ConditionStack> stacks = mState.conditions(actor, item);
        if (stacks.empty())
        {
            mods = 0;
            return ActorState::fullCondition;
        }
        if (asked >= 0)
            for (const ActorState::ConditionStack& stack : stacks)
                if (stack.mCondition == asked && stack.mMods == askedMods)
                {
                    mods = askedMods;
                    return asked;
                }
        mods = stacks.front().mMods;
        return stacks.front().mCondition;
    }

    int Equipment::conditionOn(const Worn& worn, FormId item) const
    {
        if (worn.mWeapon == item)
            return worn.mWeaponCondition;
        const auto set = worn.mArmorConditions.find(item);
        return set == worn.mArmorConditions.end() ? ActorState::fullCondition : set->second;
    }

    void Equipment::wearArmor(FormId actor, Worn& worn, FormId item, const ItemInfo& info, bool note, int condition)
    {
        // What covers any of the same parts of the body comes off
        const auto covers = [&](FormId other) {
            ItemInfo otherInfo;
            return !mRecords.itemInfo(other, otherInfo) || (otherInfo.mSlots & info.mSlots) != 0;
        };
        if (note)
            for (const FormId other : worn.mArmor)
                if (covers(other))
                    noteChange(actor, other, false);
        for (const FormId other : worn.mArmor)
            if (covers(other))
                worn.mArmorConditions.erase(other);
        worn.mArmor.erase(std::remove_if(worn.mArmor.begin(), worn.mArmor.end(), covers), worn.mArmor.end());
        worn.mArmor.push_back(item);
        if (condition < ActorState::fullCondition)
            worn.mArmorConditions[item] = condition;
        else
            worn.mArmorConditions.erase(item);
    }

    Equipment::Outcome Equipment::equip(FormId actor, FormId item, int condition, int mods)
    {
        ItemInfo info;
        if (actor == 0 || item == 0 || !mRecords.itemInfo(item, info))
            return Outcome::NotEquippable;
        if (info.mKind != ItemKind::Weapon && info.mKind != ItemKind::Armor && info.mKind != ItemKind::Ammo)
            return Outcome::NotEquippable;
        if (mState.itemCount(actor, item) <= 0)
            return Outcome::NotCarried;

        const std::lock_guard lock(mMutex);
        Worn& worn = wornOf(actor);
        tidy(actor, worn);
        // The copy that goes on: the one that was asked for, else the one that is on already, else the best
        const bool on = (info.mKind == ItemKind::Weapon && worn.mWeapon == item)
            || (info.mKind == ItemKind::Armor
                && std::find(worn.mArmor.begin(), worn.mArmor.end(), item) != worn.mArmor.end());
        const bool weaponOn = info.mKind == ItemKind::Weapon && worn.mWeapon == item;
        int copyMods = 0;
        const int copy = chooseCopy(actor, item, condition >= 0 ? condition : (on ? conditionOn(worn, item) : -1),
            condition >= 0 ? mods : (weaponOn ? worn.mWeaponMods : 0), copyMods);
        if (condition >= 0 && (copy != condition || copyMods != mods))
            return Outcome::NotCarried;
        // A weapon or a piece of armor with no health left does not go on (one that is on and breaks stays on)
        if ((info.mKind == ItemKind::Weapon || info.mKind == ItemKind::Armor) && copy <= 0
            && !(on && conditionOn(worn, item) == copy))
            return Outcome::Broken;
        switch (info.mKind)
        {
            case ItemKind::Weapon:
                if (worn.mWeapon == item)
                {
                    if (copy == worn.mWeaponCondition && copyMods == worn.mWeaponMods)
                        return Outcome::AlreadyEquipped;
                    // Another copy of the weapon in the hands: nothing is put on or taken off
                    worn.mWeaponCondition = copy;
                    worn.mWeaponMods = copyMods;
                    return Outcome::Equipped;
                }
                if (worn.mWeapon != 0)
                    noteChange(actor, worn.mWeapon, false);
                worn.mWeapon = item;
                worn.mWeaponCondition = copy;
                worn.mWeaponMods = copyMods;
                break;
            case ItemKind::Ammo:
                if (worn.mAmmo == item)
                    return Outcome::AlreadyEquipped;
                if (worn.mAmmo != 0)
                    noteChange(actor, worn.mAmmo, false);
                worn.mAmmo = item;
                break;
            case ItemKind::Armor:
                if (on)
                {
                    if (copy == conditionOn(worn, item))
                        return Outcome::AlreadyEquipped;
                    if (copy < ActorState::fullCondition)
                        worn.mArmorConditions[item] = copy;
                    else
                        worn.mArmorConditions.erase(item);
                    return Outcome::Equipped;
                }
                wearArmor(actor, worn, item, info, true, copy);
                break;
            default:
                break;
        }
        noteChange(actor, item, true);
        return Outcome::Equipped;
    }

    void Equipment::wearBestArmor(FormId actor)
    {
        std::vector<std::pair<FormId, int>> held;
        if (actor == 0 || !mState.items(actor, held))
            return;
        WearSettings provider;
        {
            const std::lock_guard lock(mMutex);
            provider = mWearSettings;
        }
        const Wear::Settings settings = provider ? provider() : Wear::Settings();
        struct Piece
        {
            FormId mItem;
            std::uint32_t mSlots;
            int mCondition;
            double mScore;
        };
        std::vector<Piece> pieces;
        for (const auto& [item, count] : held)
        {
            ItemInfo info;
            if (count <= 0 || !mRecords.itemInfo(item, info) || info.mKind != ItemKind::Armor)
                continue;
            for (const ActorState::ConditionStack& stack : mState.conditions(actor, item))
            {
                // The executables hand the health in points to the curve that takes a share of it (0x4C84AE-0x4C84EF,
                // 0x48826D-0x4882A7), so in New Vegas wear does not count until half a point is left
                const double health = info.mHealth * static_cast<double>(stack.mCondition) / ActorState::fullCondition;
                // A copy with a condition of its own is passed over with no health (0x4C849D)
                if (health <= 0 && stack.mCondition < ActorState::fullCondition)
                    continue;
                const double rating = std::trunc(info.mRating);
                const double score = settings.mFallout3
                    ? rating * (settings.mArmorBase + (settings.mArmorMax - settings.mArmorBase) * health) // 0x582720
                    : rating * Wear::armorFactor(health) + info.mThreshold; // 0x646360, 0x4C84FD
                pieces.push_back({ item, info.mSlots, stack.mCondition, score });
            }
        }
        // Everything comes off first (0x60481D -> 0x4BFE50, Fallout3.exe 0x487120), so what was worn has no say; a copy
        // that is on stays on when another is only as good
        std::vector<const Piece*> chosen;
        std::uint32_t covered = 0; // by what is put on the upper body
        for (std::uint32_t slot = 1; slot < (1u << 20); slot <<= 1)
        {
            const Piece* best = nullptr;
            for (const Piece& piece : pieces)
                if ((piece.mSlots & slot) != 0
                    && (best == nullptr || piece.mScore > best->mScore
                        || (piece.mScore == best->mScore && piece.mItem == best->mItem
                            && isEquipped(actor, piece.mItem, piece.mCondition))))
                    best = &piece;
            if (best == nullptr || (covered & slot) != 0
                || std::any_of(chosen.begin(), chosen.end(), [&](const Piece* on) { return on->mItem == best->mItem; }))
                continue;
            if (slot == BipedSlot::upperBody)
                covered = best->mSlots;
            else if ((best->mSlots & BipedSlot::upperBody) != 0)
                continue; // what covers the upper body too is put on for that part only (0x60498A-0x6049AE)
            std::erase_if(chosen, [&](const Piece* on) { return (on->mSlots & best->mSlots) != 0; });
            chosen.push_back(best);
        }
        for (const FormId worn : armor(actor))
            if (std::none_of(chosen.begin(), chosen.end(), [&](const Piece* on) { return on->mItem == worn; }))
                unequip(actor, worn);
        for (const Piece* piece : chosen)
            equip(actor, piece->mItem, piece->mCondition);
    }

    void Equipment::setUseHandler(std::function<void(FormId, FormId)> handler)
    {
        const std::lock_guard lock(mMutex);
        mUseHandler = std::move(handler);
    }

    void Equipment::useCarried(FormId actor, FormId item)
    {
        std::function<void(FormId, FormId)> handler;
        {
            const std::lock_guard lock(mMutex);
            handler = mUseHandler;
        }
        if (handler && mState.itemCount(actor, item) > 0)
            handler(actor, item);
    }

    bool Equipment::unequip(FormId actor, FormId item)
    {
        if (actor == 0)
            return false;
        const std::lock_guard lock(mMutex);
        Worn& worn = wornOf(actor);
        tidy(actor, worn);
        if (worn.mWeapon == item)
        {
            worn.mWeapon = 0;
            worn.mWeaponMods = 0;
            worn.mDrawn = false;
            worn.mAmmo = 0; // the ammunition that was chosen goes with the weapon (0x88DA6E-0x88DA90)
            noteChange(actor, item, false);
            return true;
        }
        if (worn.mAmmo == item)
        {
            worn.mAmmo = 0;
            noteChange(actor, item, false);
            return true;
        }
        const auto armor = std::find(worn.mArmor.begin(), worn.mArmor.end(), item);
        if (armor == worn.mArmor.end())
            return false;
        worn.mArmor.erase(armor);
        worn.mArmorConditions.erase(item);
        noteChange(actor, item, false);
        return true;
    }

    bool Equipment::isEquipped(FormId actor, FormId item, int condition, int mods)
    {
        return equippedCondition(actor, item) == std::clamp(condition, 0, int(ActorState::fullCondition))
            && equippedMods(actor, item) == mods;
    }

    int Equipment::equippedMods(FormId actor, FormId item)
    {
        if (item == 0 || actor == 0)
            return 0;
        const std::lock_guard lock(mMutex);
        Worn& worn = wornOf(actor);
        tidy(actor, worn);
        return worn.mWeapon == item ? worn.mWeaponMods : 0;
    }

    int Equipment::equippedCondition(FormId actor, FormId item)
    {
        if (item == 0 || actor == 0)
            return -1;
        const std::lock_guard lock(mMutex);
        Worn& worn = wornOf(actor);
        tidy(actor, worn);
        if (worn.mAmmo == item)
            return ActorState::fullCondition;
        if (worn.mWeapon != item && std::find(worn.mArmor.begin(), worn.mArmor.end(), item) == worn.mArmor.end())
            return -1;
        return conditionOn(worn, item);
    }

    bool Equipment::setEquippedCondition(FormId actor, FormId item, int condition)
    {
        if (item == 0 || actor == 0)
            return false;
        condition = std::clamp(condition, 0, int(ActorState::fullCondition));
        const std::lock_guard lock(mMutex);
        Worn& worn = wornOf(actor);
        tidy(actor, worn);
        const bool weapon = worn.mWeapon == item;
        if (!weapon && std::find(worn.mArmor.begin(), worn.mArmor.end(), item) == worn.mArmor.end())
            return false;
        const int before = conditionOn(worn, item);
        if (before == condition)
            return true;
        // The copy that is on is the one that changes
        if (mState.setCondition(actor, item, before, condition, 1, weapon ? worn.mWeaponMods : 0) < 1)
            return false;
        if (weapon)
            worn.mWeaponCondition = condition;
        else if (condition < ActorState::fullCondition)
            worn.mArmorConditions[item] = condition;
        else
            worn.mArmorConditions.erase(item);
        return true;
    }

    int Equipment::wear(FormId actor, FormId item, double points)
    {
        ItemInfo info;
        if (actor == 0 || item == 0 || points <= 0 || !mRecords.itemInfo(item, info) || info.mHealth <= 0)
            return -1;
        const int before = equippedCondition(actor, item);
        if (before < 0)
            return -1;
        if (before == 0)
            return 0;
        int lost = 0;
        WearListener listener;
        {
            const std::lock_guard lock(mMutex);
            lost = Wear::tenthsLost(points, info.mHealth, mWearRemainders[{ actor, item }]);
            listener = mWearListener;
        }
        if (lost <= 0)
            return before;
        const int after = std::max(before - lost, 0);
        if (!setEquippedCondition(actor, item, after))
            return before;
        if (listener)
            listener(actor, item, before, after);
        return after;
    }

    void Equipment::setWearListener(WearListener listener)
    {
        const std::lock_guard lock(mMutex);
        mWearListener = std::move(listener);
    }

    void Equipment::addWithHealth(FormId actor, FormId item, int count, double fraction)
    {
        if (actor == 0 || item == 0 || count <= 0)
            return;
        ItemInfo info;
        int condition = ActorState::fullCondition;
        if (mRecords.itemInfo(item, info) && info.mHealth > 0 && fraction < 1.0)
            condition = std::clamp(static_cast<int>(std::lround(fraction * ActorState::fullCondition)), 0,
                static_cast<int>(ActorState::fullCondition));
        mState.addItem(actor, item, count, condition);
    }

    double Equipment::weaponPercent(FormId actor)
    {
        const FormId held = weapon(actor);
        const int condition = held != 0 ? equippedCondition(actor, held) : -1;
        return condition >= 0 ? static_cast<double>(condition) * 100.0 / ActorState::fullCondition : 100.0;
    }

    bool Equipment::setWeaponPercent(FormId actor, double percent)
    {
        const FormId held = weapon(actor);
        ItemInfo info;
        if (held == 0 || !mRecords.itemInfo(held, info))
            return false;
        const int now = equippedCondition(actor, held);
        if (now < 0)
            return false;
        const double target = std::max(percent, 0.0) / 100.0 * ActorState::fullCondition;
        if (target <= now)
            wear(actor, held, (now - target) / ActorState::fullCondition * info.mHealth);
        else if (info.mHealth > 0)
        {
            // The executable stops a point short of the most the weapon has (the cap is the health less one)
            const double cap = (info.mHealth - 1.0) / info.mHealth * ActorState::fullCondition;
            setEquippedCondition(actor, held, static_cast<int>(std::min(target, cap)));
        }
        return true;
    }

    bool Equipment::modWeaponPercent(FormId actor, double percent)
    {
        const FormId held = weapon(actor);
        const int now = held != 0 ? equippedCondition(actor, held) : -1;
        if (now < 0)
            return false;
        const double wanted = std::max(static_cast<double>(now) * 100.0 / ActorState::fullCondition + percent, 0.0);
        ItemInfo info;
        if (!mRecords.itemInfo(held, info))
            return false;
        const double target = wanted / 100.0 * ActorState::fullCondition;
        if (target <= now)
            wear(actor, held, (now - target) / ActorState::fullCondition * info.mHealth);
        else
            setEquippedCondition(actor, held, static_cast<int>(std::min(target, double(ActorState::fullCondition))));
        return true;
    }

    bool Equipment::isWorn(FormId actor, FormId item)
    {
        return isEquipped(actor, item) && ammo(actor) != item;
    }

    bool Equipment::isEquipped(FormId actor, FormId item)
    {
        if (item == 0 || actor == 0)
            return false;
        const std::lock_guard lock(mMutex);
        Worn& worn = wornOf(actor);
        tidy(actor, worn);
        return worn.mWeapon == item || worn.mAmmo == item
            || std::find(worn.mArmor.begin(), worn.mArmor.end(), item) != worn.mArmor.end();
    }

    FormId Equipment::weapon(FormId actor)
    {
        if (actor == 0)
            return 0;
        const std::lock_guard lock(mMutex);
        Worn& worn = wornOf(actor);
        tidy(actor, worn);
        return worn.mWeapon;
    }

    FormId Equipment::ammo(FormId actor)
    {
        if (actor == 0)
            return 0;
        const std::lock_guard lock(mMutex);
        Worn& worn = wornOf(actor);
        tidy(actor, worn);
        return worn.mAmmo;
    }

    std::vector<FormId> Equipment::armor(FormId actor)
    {
        if (actor == 0)
            return {};
        const std::lock_guard lock(mMutex);
        Worn& worn = wornOf(actor);
        tidy(actor, worn);
        return worn.mArmor;
    }

    std::uint32_t Equipment::weaponAnimationType(FormId actor)
    {
        const FormId held = weapon(actor);
        ItemInfo info;
        return held != 0 && mRecords.itemInfo(held, info) ? info.mAnimationType : 0;
    }

    std::vector<Equipment::WornPiece> Equipment::wornArmor(FormId actor)
    {
        std::vector<WornPiece> pieces;
        if (actor == 0)
            return pieces;
        const std::lock_guard lock(mMutex);
        Worn& worn = wornOf(actor);
        tidy(actor, worn);
        for (const FormId item : worn.mArmor)
            pieces.push_back({ item, conditionOn(worn, item) });
        return pieces;
    }

    void Equipment::setWearSettings(WearSettings settings)
    {
        const std::lock_guard lock(mMutex);
        mWearSettings = std::move(settings);
    }

    template <class Pick>
    double Equipment::sumOfWornArmor(FormId actor, Pick pick)
    {
        WearSettings provider;
        {
            const std::lock_guard lock(mMutex);
            provider = mWearSettings;
        }
        const Wear::Settings newVegas;
        double total = 0;
        for (const WornPiece& piece : wornArmor(actor))
        {
            ItemInfo info;
            if (mRecords.itemInfo(piece.mItem, info))
                total += Wear::armorValue(provider ? provider() : newVegas, pick(info),
                    static_cast<double>(piece.mCondition) / ActorState::fullCondition);
        }
        return total;
    }

    double Equipment::armorRating(FormId actor)
    {
        return sumOfWornArmor(actor, [](const ItemInfo& info) { return info.mRating; });
    }

    double Equipment::cappedArmorRating(FormId actor)
    {
        WearSettings provider;
        {
            const std::lock_guard lock(mMutex);
            provider = mWearSettings;
        }
        const double cap = provider ? provider().mMaxRating : Wear::Settings().mMaxRating;
        const double rating = armorRating(actor);
        return cap > 0 ? std::min(rating, cap) : rating;
    }

    double Equipment::damageThreshold(FormId actor)
    {
        return sumOfWornArmor(actor, [](const ItemInfo& info) { return info.mThreshold; });
    }

    int Equipment::upperBodyClass(FormId actor)
    {
        WearSettings provider;
        {
            const std::lock_guard lock(mMutex);
            provider = mWearSettings;
        }
        const bool fallout3 = provider && provider().mFallout3;
        // the exe asks once for the worn entry on slot 2 (0x4C8C10); pieces that share a slot cannot be worn together
        for (const WornPiece& piece : wornArmor(actor))
        {
            ItemInfo info;
            if (!mRecords.itemInfo(piece.mItem, info) || info.mKind != ItemKind::Armor
                || (info.mSlots & BipedSlot::upperBody) == 0)
                continue;
            return (info.mGeneralFlags & (fallout3 ? 0x80 : 0x88)) != 0 ? 2 : 1;
        }
        return 0;
    }

    bool Equipment::inventoryWeight(FormId actor, double& weight)
    {
        std::vector<std::pair<FormId, int>> held;
        if (actor == 0 || !mState.items(actor, held))
            return false;
        weight = 0;
        for (const auto& [item, count] : held)
        {
            ItemInfo info;
            if (mRecords.itemInfo(item, info))
                weight += info.mWeight * count;
        }
        return true;
    }

    bool Equipment::weaponDrawn(FormId actor)
    {
        if (actor == 0)
            return false;
        const std::lock_guard lock(mMutex);
        Worn& worn = wornOf(actor);
        tidy(actor, worn);
        return worn.mDrawn && worn.mWeapon != 0;
    }

    void Equipment::setWeaponDrawn(FormId actor, bool drawn)
    {
        if (actor == 0)
            return;
        const std::lock_guard lock(mMutex);
        mWorn[actor].mDrawn = drawn;
    }

    void addEquipmentCommands(Interpreter& interpreter, Equipment& equipment, FormLists* lists, ActorValues* values)
    {
        interpreter.setHandler("EquipItem", [&equipment](CallContext& call) {
            const FormId actor = call.mReference;
            const FormId item = formArgument(call, 0);
            // One that is worn already stays as it is, with no line (0x5D01B2)
            if (actor == 0 || item == 0 || equipment.isWorn(actor, item))
                return 0.0;
            using Notice = ActorState::ItemNotice;
            const Equipment::Outcome outcome = equipment.equip(actor, item);
            if (outcome == Equipment::Outcome::Broken)
                equipment.state().noticeItem(actor, item, 1, Notice::Broken); // 0x88CB1D, 0x88CC03
            if (outcome == Equipment::Outcome::Broken || outcome == Equipment::Outcome::Equipped
                || outcome == Equipment::Outcome::AlreadyEquipped)
                equipment.state().noticeItem(actor, item, 1, Notice::PutOnSound); // 0x88D1D6-0x88D232
            else if (outcome == Equipment::Outcome::NotEquippable)
                equipment.useCarried(actor, item);
            // The line comes even when nothing went on (0x5D0215-0x5D0286)
            if (intArgument(call, 2) == 0)
                equipment.state().noticeItem(actor, item, 1, Notice::Equipped);
            return 0.0;
        });
        interpreter.setHandler("UnequipItem", [&equipment](CallContext& call) {
            const FormId actor = call.mReference;
            const FormId item = formArgument(call, 0);
            // Only what is worn comes off (0x5D03EA-0x5D03F6), which ammunition is not
            if (actor == 0 || !equipment.isWorn(actor, item))
                return 0.0;
            using Notice = ActorState::ItemNotice;
            if (equipment.unequip(actor, item))
                equipment.state().noticeItem(actor, item, 1, Notice::TakenOffSound); // 0x88D93B, 0x88DAED
            if (intArgument(call, 2) == 0)
                equipment.state().noticeItem(actor, item, 1, Notice::Unequipped); // 0x5D0422-0x5D048E
            return 0.0;
        });
        // AddItem of a weapon itself (not out of a list) of a type below 10 gives copies at 0.999 of their health
        // (FalloutNV.exe 0x5B4CC6 marks the weapon, 0x5B4DCD-0x5B4DE4: the type byte of 0x446390 below 10, the float
        // 0.999 at 0x10231E0); everything else is the actor command
        if (Handler adding = interpreter.handlerOf("AddItem"))
            interpreter.setHandler("AddItem", [&equipment, adding](CallContext& call) {
                ItemInfo info;
                const FormId item = formArgument(call, 0);
                if (call.mReference != 0 && equipment.records().itemInfo(item, info) && info.mKind == ItemKind::Weapon
                    && info.mAnimationType < 10)
                {
                    equipment.addWithHealth(call.mReference, item, intArgument(call, 1), 0.999);
                    if (intArgument(call, 2) != 1)
                        equipment.state().noticeItem(
                            call.mReference, item, intArgument(call, 1), ActorState::ItemNotice::Added);
                    return 0.0;
                }
                return adding(call);
            });
        // RemoveItem takes the worn mark off the item before it takes any away, even when some copies stay (0x5B50F2 to
        // 0x5B5122: when the count left after the clamp to what is held is above 0). What 0x5B50E8 drops before the
        // test of the count is the extra 0x3E (0x41AB70 with 0 removes it, 0x41AC0E), not the worn mark: 0x575400 still
        // finds the item worn after it (0x5B5103).
        // A form list runs the whole path for each member in turn (0x5B4FAC)
        if (Handler removing = interpreter.handlerOf("RemoveItem"))
            interpreter.setHandler("RemoveItem", [&equipment, removing, lists](CallContext& call) {
                const FormId argument = formArgument(call, 0);
                if (call.mReference == 0 || argument == 0)
                    return removing(call);
                for (const FormId item : itemsOfArgument(equipment.state(), lists, argument))
                {
                    if (intArgument(call, 1) > 0 && equipment.state().itemCount(call.mReference, item) > 0
                        && equipment.isWorn(call.mReference, item))
                        equipment.unequip(call.mReference, item);
                    CallContext each = call;
                    each.mArguments[0].mNumber = static_cast<double>(item);
                    removing(each);
                    call.mFailed = call.mFailed || each.mFailed;
                }
                return 0.0;
            });
        // The health that a command gives an item is a fraction of the most it has (the name says percent; the executable
        // reads 0 to 1, Mac round 12AW S12). A copy that is not whole is a copy of its own.
        interpreter.setHandler("AddItemHealthPercent", [&equipment](CallContext& call) {
            const FormId item = formArgument(call, 0);
            // only an inventory object is added (vfunc 0xE4, 0x5D8F65-0x5D8F82); a key is one too
            if (item == 0 || !equipment.state().isBoundObject(item))
                return 0.0;
            const double health = call.mArguments.size() > 2 ? argument(call, 2) : 1.0;
            equipment.addWithHealth(call.mReference, item, intArgument(call, 1), std::isnan(health) ? 1.0 : health);
            // Told as AddItem tells it (0x5D9066, 0x4821A0)
            if (call.mReference != 0 && intArgument(call, 3) != 1)
                equipment.state().noticeItem(
                    call.mReference, item, intArgument(call, 1), ActorState::ItemNotice::Added);
            return 0.0;
        });
        // No actor or no high process: 0 (0x5A5276-0x5A52A1); no weapon or fists: 100 (0x5A52EA)
        interpreter.setHandler("GetWeaponHealthPerc", [&equipment](CallContext& call) {
            return call.mReference != 0 && equipment.records().hasHighProcess(call.mReference)
                ? equipment.weaponPercent(call.mReference)
                : 0.0;
        });
        interpreter.setHandler("SetWeaponHealthPerc", [&equipment](CallContext& call) {
            const double percent = call.mArguments.empty() ? 1.0 : argument(call, 0);
            if (call.mReference != 0 && !std::isnan(percent))
                equipment.setWeaponPercent(call.mReference, percent);
            return 0.0;
        });
        interpreter.setHandler("ModWeaponHealthPerc", [&equipment](CallContext& call) {
            const double percent = call.mArguments.empty() ? 0.0 : argument(call, 0);
            if (call.mReference != 0 && !std::isnan(percent))
                equipment.modWeaponPercent(call.mReference, percent);
            return 0.0;
        });
        interpreter.setHandler("GetEquipped", [&equipment](CallContext& call) {
            return call.mReference != 0 && equipment.isWorn(call.mReference, formArgument(call, 0)) ? 1.0 : 0.0;
        });
        interpreter.setHandler("IsWeaponOut", [&equipment](CallContext& call) {
            return call.mReference != 0 && equipment.weaponDrawn(call.mReference) ? 1.0 : 0.0;
        });
        // The weapon's animation type goes through the table 0x118A838 (0x5A0A61). No actor or no high process: 0
        // (0x5A09C4-0x5A09F9); an actor with one and no weapon: 1 (0x5A0A6F)
        interpreter.setHandler("GetWeaponAnimType", [&equipment](CallContext& call) {
            static constexpr int numbers[] = { 1, 2, 3, 4, 4, 5, 6, 5, 7, 8, 9, 10, 11, 9 };
            if (call.mReference == 0 || !equipment.records().hasHighProcess(call.mReference))
                return 0.0;
            if (equipment.weapon(call.mReference) == 0)
                return 1.0;
            const std::uint32_t type = equipment.weaponAnimationType(call.mReference);
            return type < std::size(numbers) ? static_cast<double>(numbers[type]) : 0.0;
        });
        // AV 0x12 through ActorValueOwner slot 3 (eval 0x5A0150 -> 0x8805F0): slot 1 (0x8803A0) is the value
        // SetActorValue stored (the list at actor+0xE0, 0x880660; not a skill, 0x88040B-0x880428), else the capped
        // worn-armor sum (0x8D22B0); the modifiers are added on top either way (0x907380, 0x92CE00)
        interpreter.setHandler("GetArmorRating", [&equipment, values](CallContext& call) {
            const FormId actor = call.mReference;
            if (actor == 0)
                return 0.0;
            if (values == nullptr)
                return equipment.cappedArmorRating(actor);
            constexpr int resist = ActorValue::damageResist;
            const double modifiers = values->unclamped(actor, resist) - values->base(actor, resist);
            return (values->hasBase(actor, resist) ? values->base(actor, resist) : equipment.cappedArmorRating(actor))
                + modifiers;
        });
        interpreter.setHandler("GetArmorRatingUpperBody", [&equipment](CallContext& call) {
            return call.mReference != 0 ? equipment.upperBodyClass(call.mReference) : 0.0;
        });
    }
}
