#include "equipment.hpp"

#include <algorithm>
#include <cmath>
#include <set>

#include "actors.hpp"
#include "arguments.hpp"
#include "formlists.hpp"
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
        mPowerArmorTraining = false;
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
            mChanges.push_back({ actor, item, worn, mState.scriptOn(actor, item) });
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
        worn.mMarked = false;
        return worn;
    }

    void Equipment::tidy(FormId actor, Worn& worn)
    {
        // What a script took away (RemoveItem, RemoveAllItems) or gave away is off the character, which its item
        // hears as it does when the character takes it off
        if (worn.mAmmo != 0 && mState.itemCount(actor, worn.mAmmo) <= 0)
        {
            noteChange(actor, worn.mAmmo, false);
            worn.mAmmo = 0;
        }
        // What is on is a stack of its own in the list of changes. One that has none yet (what a character starts in,
        // what a save from before the list had) is put on now
        if (!worn.mMarked)
        {
            const auto mark = [&](FormId item, int copy) {
                if (mState.putOn(actor, item, copy) < 0)
                    mState.putOn(actor, item);
            };
            if (worn.mWeapon != 0)
                mark(worn.mWeapon, copyOf(worn.mWeaponCondition, worn.mWeaponMods));
            for (const FormId item : worn.mArmor)
                mark(item, conditionOn(worn, item));
            worn.mMarked = true;
        }
        if (worn.mWeapon != 0)
        {
            const int copy = mState.copyOn(actor, worn.mWeapon);
            if (copy < 0)
            {
                noteChange(actor, worn.mWeapon, false);
                worn.mWeapon = 0;
                worn.mDrawn = false;
            }
            worn.mWeaponCondition = copy < 0 ? int(ActorState::fullCondition) : copyCondition(copy);
            worn.mWeaponMods = copy < 0 ? 0 : copyMods(copy);
        }
        std::erase_if(worn.mArmor, [&](FormId item) {
            const int copy = mState.copyOn(actor, item);
            worn.mArmorConditions.erase(item);
            if (copy < 0)
                noteChange(actor, item, false);
            else if (copyCondition(copy) != ActorState::fullCondition)
                worn.mArmorConditions[item] = copyCondition(copy);
            return copy < 0;
        });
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
            {
                mState.takeOff(actor, other);
                worn.mArmorConditions.erase(other);
            }
        worn.mArmor.erase(std::remove_if(worn.mArmor.begin(), worn.mArmor.end(), covers), worn.mArmor.end());
        worn.mArmor.push_back(item);
        if (condition != ActorState::fullCondition)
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
        // NV 0x88C8CC to 0x88C939: the player without the training does not put power armor on
        if (actor == mPlayer && info.mKind == ItemKind::Armor && info.mPowerArmor && !powerArmorTraining())
        {
            if (mPowerArmorRefused)
                mPowerArmorRefused();
            return Outcome::NeedsPowerArmorTraining;
        }
        if (mState.itemCount(actor, item) <= 0)
            return Outcome::NotCarried;

        const std::lock_guard lock(mMutex);
        Worn& worn = wornOf(actor);
        tidy(actor, worn);
        // The copy that goes on: the one that was asked for, else the one that is on already, else the best
        const bool on = (info.mKind == ItemKind::Weapon && worn.mWeapon == item)
            || (info.mKind == ItemKind::Armor
                && std::find(worn.mArmor.begin(), worn.mArmor.end(), item) != worn.mArmor.end());
        // Which copy: the one that was asked for, else the one that is on, else a plain one or the front stack's
        // (0x4C01E4 to 0x4C0527)
        const int asked = condition >= 0 ? copyOf(condition, mods) : -1;
        const bool wears = info.mKind != ItemKind::Ammo;
        const int before = wears ? mState.copyOn(actor, item) : -1;
        const bool swaps = on && asked >= 0 && asked != before; // another copy of what is on
        // 0x88DCAF: armor over a locked piece is not put on, without a word; 0x88DE30: a weapon asks for the hands,
        // which the player is told are not free
        if (info.mKind == ItemKind::Weapon && worn.mWeapon != 0 && (worn.mWeapon != item || swaps)
            && mState.lockedOn(actor, worn.mWeapon))
        {
            if (actor == mPlayer && mLockRefused)
                mLockRefused();
            return Outcome::Locked;
        }
        if (info.mKind == ItemKind::Armor && std::any_of(worn.mArmor.begin(), worn.mArmor.end(), [&](FormId other) {
                ItemInfo otherInfo;
                return (other != item || swaps) && mState.lockedOn(actor, other)
                    && (!mRecords.itemInfo(other, otherInfo) || (otherInfo.mSlots & info.mSlots) != 0);
            }))
            return Outcome::Locked;
        int copyNumber = ActorState::fullCondition;
        if (wears && !(on && asked < 0))
        {
            mState.takeOff(actor, item);
            copyNumber = mState.putOn(actor, item, asked);
        }
        else if (wears)
            copyNumber = before;
        const auto putBack = [&] {
            mState.takeOff(actor, item);
            if (on)
                mState.putOn(actor, item, before);
        };
        if (copyNumber < 0)
        {
            putBack();
            return Outcome::NotCarried;
        }
        const int copy = copyCondition(copyNumber);
        const int copyMods = FalloutScript::copyMods(copyNumber);
        // A weapon or a piece of armor with no health left does not go on (one that is on and breaks stays on)
        if ((info.mKind == ItemKind::Weapon || info.mKind == ItemKind::Armor) && copy <= 0
            && !(on && conditionOn(worn, item) == copy))
        {
            putBack();
            return Outcome::Broken;
        }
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
                {
                    mState.takeOff(actor, worn.mWeapon);
                    noteChange(actor, worn.mWeapon, false);
                }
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
                    if (copy != ActorState::fullCondition)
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

    void Equipment::setLocked(FormId actor, FormId item, bool locked)
    {
        mState.setLockedOn(actor, item, locked);
    }

    bool Equipment::isLocked(FormId actor, FormId item)
    {
        return mState.lockedOn(actor, item);
    }

    bool Equipment::unequip(FormId actor, FormId item)
    {
        if (actor == 0)
            return false;
        const std::lock_guard lock(mMutex);
        Worn& worn = wornOf(actor);
        tidy(actor, worn);
        if (mState.lockedOn(actor, item))
        {
            if (actor == mPlayer && mLockRefused)
                mLockRefused();
            return false;
        }
        if (worn.mWeapon == item)
        {
            mState.takeOff(actor, item);
            worn.mWeapon = 0;
            worn.mWeaponMods = 0;
            worn.mDrawn = false;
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
        mState.takeOff(actor, item);
        worn.mArmor.erase(armor);
        worn.mArmorConditions.erase(item);
        noteChange(actor, item, false);
        return true;
    }

    bool Equipment::isEquipped(FormId actor, FormId item, int condition, int mods)
    {
        return equippedCopy(actor, item) == copyOf(condition, mods);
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
        return std::min(ownCondition(actor, item), int(ActorState::fullCondition));
    }

    int Equipment::ownCondition(FormId actor, FormId item)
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
        if (condition != mendedCondition)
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
        if (!mState.setConditionOn(actor, item, condition))
            return false;
        if (weapon)
            worn.mWeaponCondition = condition;
        else if (condition != ActorState::fullCondition)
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
                total
                    += Wear::armorValue(provider ? provider() : newVegas, pick(info), conditionShare(piece.mCondition));
        }
        return total;
    }

    double Equipment::armorRating(FormId actor)
    {
        return sumOfWornArmor(actor, [](const ItemInfo& info) { return info.mRating; });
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
        const std::uint8_t heavy = provider && provider().mFallout3 ? 0x80 : 0x88;
        // The one worn entry that covers biped slot 2 (0x4C8C10), which must be armor (type 0x18, 0x5A2D70)
        for (const WornPiece& piece : wornArmor(actor))
        {
            ItemInfo info;
            if (mRecords.itemInfo(piece.mItem, info) && (info.mSlots & BipedSlot::upperBody) != 0)
                return info.mKind != ItemKind::Armor ? 0 : (info.mGeneralFlags & heavy) != 0 ? 2 : 1;
        }
        return 0;
    }

    void Equipment::tellWorn(FormId actor, FormId item, bool equipped)
    {
        if (actor != 0 && actor == mPlayer && mWornNotice)
            mWornNotice(item, equipped);
    }

    double Equipment::upperBodyRating(FormId actor)
    {
        return sumOfWornArmor(
            actor, [](const ItemInfo& info) { return (info.mSlots & BipedSlot::upperBody) != 0 ? info.mRating : 0.0; });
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

    int Equipment::inventoryRows(FormId holder)
    {
        std::vector<std::pair<FormId, int>> held;
        if (!mState.holdsItems(holder))
            return -2; // 0x5755A4, 0x5755F9
        if (!mState.items(holder, held))
            return 0;
        std::vector<FormId> base;
        if (mBaseContainer)
            base = mBaseContainer(holder);
        int rows = 0;
        for (const auto& [item, count] : held)
        {
            const std::vector<ActorState::Stack> stacks = mState.stacks(holder, item);
            const bool ofBase = std::find(base.begin(), base.end(), item) != base.end();
            bool worn = false;
            bool owned = false;
            int own = 0;
            for (const ActorState::Stack& stack : stacks)
            {
                worn = worn || stack.mWorn;
                // 0x41D120: an owner and a count alone make no row of the stack's own; 0x41D030: one row for all such
                if (!stack.mWorn && stack.mKey == ActorState::fullCondition)
                {
                    owned = owned || stack.mOwner != 0;
                    continue;
                }
                if (stack.mCount > 0)
                    ++rows;
                if (!stack.mWorn) // 0x4BC8F0
                    own += stack.mCount;
            }
            if (owned)
                ++rows;
            // 0x4C91B7-0x4C9201: an item of the base container has no row for the rest while a copy is worn; one that
            // came later has (0x4C9248-0x4C94BB)
            if (own < count && !(ofBase && worn))
                ++rows;
        }
        return rows;
    }

    void Equipment::removeAllItems(
        FormId source, FormId target, bool retain, bool quiet, const std::function<bool(FormId)>& leaves)
    {
        std::vector<std::pair<FormId, int>> held;
        if (source == 0 || !mState.items(source, held))
            return;
        const bool moves = target != 0 && target != source;
        const bool tell = target != 0 && target == mPlayer && !quiet && mItemAdded;
        const FormId stamp = moves && retain && mStampOwnerOf ? mStampOwnerOf(source) : 0;
        // 0x4CEA24 to 0x4CEA41: the plain copies of the first loop get the source's base form (an actor's extra 0x2E),
        // whatever the source is
        FormId base = 0;
        if (!(moves && retain && mState.baseOf(source, base)))
            base = 0;
        const FormId playerBase = moves && target == mPlayer && mPlayerBase ? mPlayerBase() : 0;
        // 0x892590: the player takes no stamp of its own base
        const auto owned = [&](FormId owner) { return owner != 0 && !(target == mPlayer && owner == playerBase); };
        constexpr FormId caps = 0xF;

        // 0x4CE3E9: the items of the base container first, in its order; then the rest (0x4CEC92)
        std::vector<std::pair<FormId, bool>> order;
        std::set<FormId> first;
        const auto holds = [&held](FormId item) {
            return std::any_of(held.begin(), held.end(), [item](const auto& entry) { return entry.first == item; });
        };
        if (mBaseContainer)
            for (const FormId item : mBaseContainer(source))
                if (holds(item) && first.insert(item).second)
                    order.emplace_back(item, true);
        for (const auto& entry : held)
            if (!first.contains(entry.first))
                order.emplace_back(entry.first, false);

        for (const auto& [item, firstLoop] : order)
        {
            if (leaves && leaves(item))
                continue;
            ItemInfo info;
            // 0x4CE4A8 to 0x4CE4C1, 0x4CEDC9: the player's quest items never move; a worn one is only taken off
            if (mRecords.itemInfo(item, info) && info.mQuestItem && source == mPlayer)
            {
                unequip(source, item);
                continue;
            }
            // 0x4CE580, 0x4CED23 to 0x4CED5D
            if (mState.keptByRemoveAll(source, item))
                continue;
            // Each stack goes with its own count, then the plain copies (0x4CEF82 to 0x4CF6A7); a worn copy is taken
            // off as it goes (0x4CE913)
            std::vector<ActorState::Stack> stacks;
            const int leftover = mState.takeAll(source, item, stacks);
            int total = leftover;
            for (const ActorState::Stack& stack : stacks)
                total += stack.mCount;
            if (moves)
            {
                for (const ActorState::Stack& stack : stacks)
                {
                    FormId owner = stack.mOwner != 0 ? stack.mOwner : (item != caps ? stamp : 0);
                    if (!owned(owner))
                        owner = 0;
                    mState.addOwned(target, item, stack.mCount, stack.mKey, owner);
                }
                const FormId owner = firstLoop ? base : (stacks.empty() && item != caps ? stamp : 0);
                mState.addOwned(target, item, leftover, ActorState::fullCondition, owned(owner) ? owner : 0);
            }
            if (!tell)
                continue;
            if (firstLoop)
            {
                if (leftover > 0)
                    mItemAdded(item, leftover);
            }
            else if (stacks.empty())
                mItemAdded(item, total);
            else
            {
                int left = total;
                for (const ActorState::Stack& stack : stacks)
                {
                    left -= stack.mCount;
                    mItemAdded(item, left > 1 ? stack.mCount : 1);
                }
                if (leftover > 0)
                    mItemAdded(item, leftover);
            }
        }
    }

    void Equipment::setPowerArmorTraining(bool can)
    {
        const std::lock_guard lock(mMutex);
        mPowerArmorTraining = can;
    }

    bool Equipment::powerArmorTraining() const
    {
        const std::lock_guard lock(mMutex);
        return mPowerArmorTraining;
    }

    void addEquipmentCommands(Interpreter& interpreter, Equipment& equipment, FormLists* lists)
    {
        // RemoveAllItems target, retain ownership, hide the notice (NV 0x5B5690); no result
        interpreter.setHandler("RemoveAllItems", [&equipment](CallContext& call) {
            if (call.mReference != 0)
                equipment.removeAllItems(
                    call.mReference, formArgument(call, 0), intArgument(call, 1) != 0, intArgument(call, 2) != 0);
            return 0.0;
        });
        // NV 0x5DC6A0: any value but 0 lets the player wear power armor; no result
        interpreter.setHandler("SetPCCanUsePowerArmor", [&equipment](CallContext& call) {
            equipment.setPowerArmorTraining(intArgument(call, 0) != 0);
            return 0.0;
        });
        // NV 0x5D0060: an item that is worn already is not put on again (0x5D0199); the player is told "<name> was
        // equipped." whatever came of it, unless the third argument is not 0 (0x5D0215 to 0x5D0286)
        interpreter.setHandler("EquipItem", [&equipment](CallContext& call) {
            const FormId item = formArgument(call, 0);
            if (call.mReference == 0 || item == 0)
                return 0.0;
            if (!equipment.isEquipped(call.mReference, item))
                equipment.equip(call.mReference, item);
            // The second argument locks it on (0x4C06D5), or no longer; on an item that is worn that is all (0x5D01AD)
            equipment.setLocked(call.mReference, item, intArgument(call, 1) > 0);
            if (intArgument(call, 2) == 0)
                equipment.tellWorn(call.mReference, item, true);
            return 0.0;
        });
        // NV 0x5D0300: only an item that is worn is taken off (0x5D03EA), and only then is the player told "<name> was
        // unequipped.", unless the third argument is not 0 (0x5D0422 to 0x5D046D)
        interpreter.setHandler("UnequipItem", [&equipment](CallContext& call) {
            const FormId item = formArgument(call, 0);
            if (call.mReference == 0 || item == 0)
                return 0.0;
            equipment.setLocked(call.mReference, item, false); // 0x5D0401
            if (equipment.unequip(call.mReference, item) && intArgument(call, 2) == 0)
                equipment.tellWorn(call.mReference, item, false);
            return 0.0;
        });
        // The health that a command gives an item is a fraction of the most it has (the name says percent; the executable
        // reads 0 to 1, Mac round 12AW S12). A copy that is not whole is a copy of its own.
        interpreter.setHandler("AddItemHealthPercent", [&equipment](CallContext& call) {
            const FormId item = formArgument(call, 0);
            const double health = call.mArguments.size() > 2 ? argument(call, 2) : 1.0;
            equipment.addWithHealth(call.mReference, item, intArgument(call, 1), std::isnan(health) ? 1.0 : health);
            return 0.0;
        });
        interpreter.setHandler("GetWeaponHealthPerc", [&equipment](CallContext& call) {
            return call.mReference != 0 ? equipment.weaponPercent(call.mReference) : 0.0;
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
        // NV 0x59DA90: a form list (type 0x55) is worn when any of its forms is, one level down (0x59DB13 to 0x59DB93)
        interpreter.setHandler("GetEquipped", [&equipment, lists](CallContext& call) {
            const FormId form = formArgument(call, 0);
            if (call.mReference == 0 || form == 0)
                return 0.0;
            std::vector<FormId> members;
            if (lists == nullptr || !lists->members(form, members))
                members.assign(1, form);
            for (const FormId member : members)
                if (equipment.isEquipped(call.mReference, member))
                    return 1.0;
            return 0.0;
        });
        interpreter.setHandler("IsWeaponOut", [&equipment](CallContext& call) {
            return call.mReference != 0 && equipment.weaponDrawn(call.mReference) ? 1.0 : 0.0;
        });
        interpreter.setHandler("GetWeaponAnimType", [&equipment](CallContext& call) {
            return call.mReference != 0 ? static_cast<double>(equipment.weaponAnimationType(call.mReference)) : 0.0;
        });
        interpreter.setHandler("GetArmorRating", [&equipment](CallContext& call) {
            return call.mReference != 0 ? equipment.armorRating(call.mReference) : 0.0;
        });
        interpreter.setHandler("GetArmorRatingUpperBody", [&equipment](CallContext& call) {
            return call.mReference != 0 ? static_cast<double>(equipment.upperBodyClass(call.mReference)) : 0.0;
        });
    }
}
