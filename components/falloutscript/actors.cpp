#include "actors.hpp"

#include <algorithm>
#include <limits>

#include "arguments.hpp"
#include "formlists.hpp"

namespace FalloutScript
{
    namespace
    {
        constexpr std::int64_t mostItems = std::numeric_limits<int>::max();
        /// Further than any count can be moved, so that a change that grows without end stays a number
        constexpr std::int64_t farthest = std::int64_t(1) << 40;
    }

    std::int64_t ActorState::ItemEdit::apply(std::int64_t start) const
    {
        return std::clamp(start + mChange, mLowest, mHighest);
    }

    void ActorState::ItemEdit::add(std::int64_t count)
    {
        mChange = std::min(mChange + count, farthest);
        mLowest = std::clamp<std::int64_t>(mLowest + count, 0, mostItems);
        mHighest = std::clamp<std::int64_t>(mHighest + count, 0, mostItems);
    }

    void ActorState::ItemEdit::remove(std::int64_t count)
    {
        mChange = std::max(mChange - count, -farthest);
        mLowest = std::clamp<std::int64_t>(mLowest - count, 0, mostItems);
        mHighest = std::clamp<std::int64_t>(mHighest - count, 0, mostItems);
    }

    ActorState::ActorState(ActorRecords& records)
        : mRecords(records)
    {
    }

    void ActorState::clear()
    {
        const std::lock_guard lock(mMutex);
        mHolders.clear();
        mDead.clear();
        mStartKnown.clear();
        mKillers.clear();
        mKillingLimbs.clear();
        mDeadCounts.clear();
        mDeadToCount.clear();
        mDeaths.clear();
        mChanges.clear();
    }

    void ActorState::resetItems(FormId id)
    {
        const std::lock_guard lock(mMutex);
        const auto found = mHolders.find(id);
        if (found == mHolders.end())
            return;
        Holder& entry = found->second;
        for (const auto& [item, count] : entry.mItems)
            if (count > 0)
                noteChange(id, item, -count);
        // Before the records could be asked what the holder has, the count that scripts gave it was its count
        // (removeCountLocked takes from the same): the inventory is cleared of it as of the rest
        if (!entry.mItemsKnown)
            for (const auto& [item, edit] : entry.mItemEdits)
                if (const std::int64_t pending = edit.apply(0); pending > 0)
                    noteChange(id, item, -static_cast<int>(pending));
        entry.mItems.clear();
        entry.mWorn.clear();
        entry.mItemEdits.clear();
        entry.mItemsKnown = false;
    }

    void ActorState::knowItems(FormId id, Holder& entry)
    {
        if (entry.mItemsKnown)
            return;
        std::vector<std::pair<FormId, int>> items;
        if (!mRecords.initialItems(id, items))
            return;
        entry.mItemsKnown = true;
        // The entries of the record are summed with their signs for each form, and the sum counts by its size
        // (FalloutNV.exe 0x4C8F30: 0x482A90 sums, 0x4C8F6F-0x4C8F7B takes the absolute value)
        std::map<FormId, std::int64_t> sums;
        for (const auto& [item, count] : items)
            if (item != 0)
                sums[item] += count;
        for (const auto& [item, sum] : sums)
            if (sum != 0)
                entry.mItems[item] = static_cast<int>(std::min<std::int64_t>(sum < 0 ? -sum : sum, mostItems));
        // What scripts did before the records could be asked is done to what the records say
        for (const auto& [item, edit] : entry.mItemEdits)
        {
            const auto held = entry.mItems.find(item);
            const std::int64_t result = edit.apply(held != entry.mItems.end() ? held->second : 0);
            if (result > 0)
                entry.mItems[item] = static_cast<int>(result);
            else if (held != entry.mItems.end())
                entry.mItems.erase(held);
        }
        entry.mItemEdits.clear();
    }

    void ActorState::knowFactions(FormId id, Holder& entry)
    {
        if (entry.mFactionsKnown)
            return;
        std::vector<std::pair<FormId, int>> factions;
        if (!mRecords.initialFactions(id, factions))
            return;
        entry.mFactionsKnown = true;
        for (const auto& [faction, rank] : factions)
            if (faction != 0 && rank >= 0)
                entry.mFactions.emplace(faction, rank);
        // What scripts did before the records could be asked is the later word, a removal as much as a rank
        for (const auto& [faction, rank] : entry.mFactionEdits)
        {
            if (rank <= recordDecides)
            {
                const bool listed = std::any_of(
                    factions.begin(), factions.end(), [faction](const auto& f) { return f.first == faction; });
                if (listed && rank < recordDecides)
                    entry.mFactions[faction] = recordDecides - 1 - rank;
                else if (listed)
                    entry.mFactions.try_emplace(faction, 0);
                else
                    entry.mFactions.erase(faction);
            }
            else if (rank < 0)
                entry.mFactions.erase(faction);
            else
                entry.mFactions[faction] = rank;
        }
        // (the removals stay, as the marks of what scripts took away)
        std::erase_if(
            entry.mFactionEdits, [](const auto& edit) { return edit.second >= 0 || edit.second <= recordDecides; });
    }

    int ActorState::heldLocked(FormId id, FormId item)
    {
        Holder& entry = holder(id);
        knowItems(id, entry);
        if (!entry.mItemsKnown)
        {
            const auto edit = entry.mItemEdits.find(item);
            return edit == entry.mItemEdits.end() ? 0 : static_cast<int>(edit->second.apply(0));
        }
        const auto found = entry.mItems.find(item);
        return found == entry.mItems.end() ? 0 : found->second;
    }

    int ActorState::itemCount(FormId id, FormId item)
    {
        const std::lock_guard lock(mMutex);
        return heldLocked(id, item);
    }

    void ActorState::addItem(FormId id, FormId item, int count)
    {
        const std::lock_guard lock(mMutex);
        addCountLocked(id, item, count);
    }

    int ActorState::addCountLocked(FormId id, FormId item, int count)
    {
        if (item == 0 || count <= 0)
            return 0;
        Holder& entry = holder(id);
        knowItems(id, entry);
        if (!entry.mItemsKnown)
        {
            entry.mItemEdits[item].add(count);
            noteChange(id, item, count);
            return count;
        }
        int& held = entry.mItems[item];
        const int before = held;
        held = static_cast<int>(std::min<std::int64_t>(std::int64_t(held) + count, mostItems));
        noteChange(id, item, held - before);
        return held - before;
    }

    int ActorState::copyKey(int condition, int mods)
    {
        return std::clamp(condition, 0, int(fullCondition)) | (std::clamp(mods, 0, int(allMods)) << 10);
    }

    void ActorState::addItem(FormId id, FormId item, int count, int condition, int mods)
    {
        const std::lock_guard lock(mMutex);
        const int added = addCountLocked(id, item, count);
        const int key = copyKey(condition, mods);
        if (added > 0 && key != fullCondition)
            holder(id).mWorn[item][key] += added;
    }

    std::map<int, int> ActorState::wornLocked(FormId id, FormId item)
    {
        Holder& entry = holder(id);
        const auto found = entry.mWorn.find(item);
        if (found == entry.mWorn.end())
            return {};
        // The worn copies are some of the copies there are: when there are fewer, the best of the worn ones are the
        // ones that are not there
        std::int64_t excess = -std::int64_t(heldLocked(id, item));
        for (const auto& [key, number] : found->second)
            excess += number;
        for (const int key : orderedKeys(found->second))
        {
            if (excess <= 0)
                break;
            int& number = found->second[key];
            const int taken = static_cast<int>(std::min<std::int64_t>(excess, number));
            number -= taken;
            excess -= taken;
            if (number <= 0)
                found->second.erase(key);
        }
        if (found->second.empty())
        {
            entry.mWorn.erase(found);
            return {};
        }
        return found->second;
    }

    std::vector<int> ActorState::orderedKeys(const std::map<int, int>& worn)
    {
        std::vector<int> keys;
        keys.reserve(worn.size());
        for (const auto& [key, number] : worn)
            keys.push_back(key);
        std::stable_sort(keys.begin(), keys.end(), [](int a, int b) {
            if (keyMods(a) != keyMods(b))
                return keyMods(a) < keyMods(b);
            return keyCondition(a) > keyCondition(b);
        });
        return keys;
    }

    int ActorState::availableLocked(FormId id, FormId item, int key)
    {
        const std::map<int, int> worn = wornLocked(id, item);
        if (key == fullCondition)
        {
            int total = 0;
            for (const auto& [at, number] : worn)
                total += number;
            return std::max(0, heldLocked(id, item) - total);
        }
        const auto found = worn.find(key);
        return found == worn.end() ? 0 : found->second;
    }

    void ActorState::takeWornLocked(FormId id, FormId item, int key, int count)
    {
        if (key == fullCondition)
            return;
        Holder& entry = holder(id);
        const auto stored = entry.mWorn.find(item);
        if (stored == entry.mWorn.end())
            return;
        const auto stack = stored->second.find(key);
        if (stack == stored->second.end())
            return;
        stack->second -= count;
        if (stack->second <= 0)
            stored->second.erase(stack);
        if (stored->second.empty())
            entry.mWorn.erase(stored);
    }

    std::vector<ActorState::ConditionStack> ActorState::conditions(FormId id, FormId item)
    {
        const std::lock_guard lock(mMutex);
        std::vector<ConditionStack> stacks;
        const int held = heldLocked(id, item);
        const std::map<int, int> worn = wornLocked(id, item);
        int total = 0;
        for (const auto& [key, number] : worn)
            total += number;
        if (held - total > 0)
            stacks.push_back({ fullCondition, held - total, 0 });
        // The best first; of two of one condition the one with fewer mods
        std::vector<int> keys = orderedKeys(worn);
        std::stable_sort(keys.begin(), keys.end(), [](int a, int b) {
            if (keyCondition(a) != keyCondition(b))
                return keyCondition(a) > keyCondition(b);
            return keyMods(a) < keyMods(b);
        });
        for (const int key : keys)
            stacks.push_back({ keyCondition(key), worn.at(key), keyMods(key) });
        return stacks;
    }

    int ActorState::removeItem(FormId id, FormId item, int count, int condition, int mods)
    {
        const std::lock_guard lock(mMutex);
        if (item == 0 || count <= 0)
            return 0;
        const int key = copyKey(condition, mods);
        const int taken = std::min(count, availableLocked(id, item, key));
        if (taken <= 0)
            return 0;
        takeWornLocked(id, item, key, taken);
        return removeCountLocked(id, item, taken);
    }

    int ActorState::setCondition(FormId id, FormId item, int from, int to, int count, int mods)
    {
        return setCopy(id, item, from, mods, to, mods, count);
    }

    int ActorState::setCopy(
        FormId id, FormId item, int fromCondition, int fromMods, int toCondition, int toMods, int count)
    {
        const std::lock_guard lock(mMutex);
        const int from = copyKey(fromCondition, fromMods);
        const int to = copyKey(toCondition, toMods);
        if (item == 0 || count <= 0 || from == to)
            return 0;
        const int changed = std::min(count, availableLocked(id, item, from));
        if (changed <= 0)
            return 0;
        takeWornLocked(id, item, from, changed);
        if (to != fullCondition)
            holder(id).mWorn[item][to] += changed;
        return changed;
    }

    int ActorState::removeItem(FormId id, FormId item, int count)
    {
        const std::lock_guard lock(mMutex);
        return removeLocked(id, item, count);
    }

    bool ActorState::takeItems(FormId id, const std::vector<std::pair<FormId, int>>& wanted)
    {
        const std::lock_guard lock(mMutex);
        // The same item may be named more than once
        std::map<FormId, std::int64_t> total;
        for (const auto& [item, count] : wanted)
            if (item != 0 && count > 0)
                total[item] += count;
        for (const auto& [item, count] : total)
            if (heldLocked(id, item) < count)
                return false;
        for (const auto& [item, count] : total)
            removeLocked(id, item, static_cast<int>(std::min<std::int64_t>(count, mostItems)));
        return true;
    }

    int ActorState::removeLocked(FormId id, FormId item, int count)
    {
        if (item == 0 || count <= 0)
            return 0;
        // Which copies go: those of full condition first, then the worn ones from the best to the worst, and the ones
        // with mods last
        const std::map<int, int> worn = wornLocked(id, item);
        int wornTotal = 0;
        for (const auto& [key, number] : worn)
            wornTotal += number;
        const int full = std::max(0, heldLocked(id, item) - wornTotal);
        const int removed = removeCountLocked(id, item, count);
        int fromWorn = std::max(0, removed - full);
        for (const int key : orderedKeys(worn))
        {
            if (fromWorn <= 0)
                break;
            const int taken = std::min(fromWorn, worn.at(key));
            takeWornLocked(id, item, key, taken);
            fromWorn -= taken;
        }
        return removed;
    }

    int ActorState::removeCountLocked(FormId id, FormId item, int count)
    {
        if (item == 0 || count <= 0)
            return 0;
        Holder& entry = holder(id);
        knowItems(id, entry);
        if (!entry.mItemsKnown)
        {
            // What it had is not known yet; it loses the count that it would have had from nothing
            ItemEdit& edit = entry.mItemEdits[item];
            const std::int64_t before = edit.apply(0);
            edit.remove(count);
            const int removed = static_cast<int>(before - edit.apply(0));
            noteChange(id, item, -removed);
            return removed;
        }
        const auto found = entry.mItems.find(item);
        if (found == entry.mItems.end())
            return 0;
        const int removed = std::min(count, found->second);
        found->second -= removed;
        if (found->second <= 0)
            entry.mItems.erase(found);
        noteChange(id, item, -removed);
        return removed;
    }

    bool ActorState::items(FormId id, std::vector<std::pair<FormId, int>>& result)
    {
        const std::lock_guard lock(mMutex);
        Holder& entry = holder(id);
        knowItems(id, entry);
        if (!entry.mItemsKnown)
            return false;
        result.assign(entry.mItems.begin(), entry.mItems.end());
        return true;
    }

    void ActorState::noteChange(FormId holder, FormId item, int count)
    {
        constexpr std::size_t mostChanges = 4096;
        if (count != 0 && mChanges.size() < mostChanges)
            mChanges.push_back({ holder, item, count });
    }

    std::vector<ActorState::ItemChange> ActorState::takeChanges()
    {
        const std::lock_guard lock(mMutex);
        std::vector<ItemChange> changes;
        changes.swap(mChanges);
        return changes;
    }

    bool ActorState::isDead(FormId actor) const
    {
        const std::lock_guard lock(mMutex);
        return deadLocked(actor);
    }

    bool ActorState::deadLocked(FormId actor) const
    {
        if (actor != 0 && mStartKnown.count(actor) == 0)
        {
            // A reference whose record gives it no health starts dead, and what scripts did to it is done to that
            bool dead = false;
            if (mRecords.initiallyDead(actor, dead))
            {
                mStartKnown.insert(actor);
                if (dead)
                    mDead.insert(actor);
            }
        }
        return mDead.count(actor) != 0;
    }

    bool ActorState::setDead(FormId actor, bool dead, FormId killer, int limb, FormId weapon)
    {
        if (actor == 0)
            return false;
        const std::lock_guard transition(mTransitionMutex);
        if (dead)
        {
            {
                const std::lock_guard lock(mMutex);
                // One that starts dead is dead already
                if (deadLocked(actor) || !mDead.insert(actor).second)
                    return false;
                settleDeadCounts();
                FormId base = 0;
                if (mRecords.baseFormOf(actor, base))
                {
                    std::int16_t& count = mDeadCounts[base];
                    count = static_cast<std::int16_t>(count + 1);
                }
                else
                    mDeadToCount.push_back(actor); // counted once its base is known (settleDeadCounts)
                constexpr std::size_t mostDeaths = 1024;
                if (mDeaths.size() < mostDeaths)
                    mDeaths.push_back({ actor, killer, weapon });
                if (killer != 0)
                    mKillers[actor] = killer;
                // A death that no blow caused has no part of the body
                mKillingLimbs.erase(actor);
                if (limb >= 0)
                    mKillingLimbs[actor] = limb;
            }
            // The host reacts to the death as it happens, with the lock free
            if (mDeathListener)
                mDeathListener(actor);
            return true;
        }
        const std::lock_guard lock(mMutex);
        // One that starts dead is found out first, so that it does not die again when it is asked about later; one
        // whose record can not be read yet is not asked about it later either, since it was brought back after the
        // record said what it said
        deadLocked(actor);
        mStartKnown.insert(actor);
        mKillers.erase(actor);
        mKillingLimbs.erase(actor);
        return mDead.erase(actor) != 0;
    }

    bool ActorState::kill(FormId actor, FormId killer, int limb)
    {
        if (actor == 0)
            return false;
        // No blow, death or revival comes between the checks and the end
        const std::lock_guard transition(mTransitionMutex);
        if (isDead(actor) || falls(actor))
            return false;
        return setDead(actor, true, killer, limb);
    }

    void ActorState::setDeathListener(std::function<void(FormId)> listener)
    {
        mDeathListener = std::move(listener);
    }

    void ActorState::setItemNotice(std::function<void(FormId, FormId, int, ItemNotice)> notice)
    {
        mItemNotice = std::move(notice);
    }

    void ActorState::noticeItem(FormId holder, FormId item, int count, ItemNotice what)
    {
        if (mItemNotice && item != 0 && count > 0)
            mItemNotice(holder, item, count, what);
    }

    std::unique_lock<std::recursive_mutex> ActorState::holdTransitions()
    {
        return std::unique_lock(mTransitionMutex);
    }

    void ActorState::setReviveHandler(std::function<void(FormId)> handler)
    {
        mReviveHandler = std::move(handler);
    }

    void ActorState::revive(FormId actor)
    {
        if (actor == 0)
            return;
        setDead(actor, false);
        if (mReviveHandler)
            mReviveHandler(actor);
    }

    void ActorState::setFallHandler(std::function<bool(FormId)> handler)
    {
        mFallHandler = std::move(handler);
    }

    bool ActorState::falls(FormId actor)
    {
        return actor != 0 && mFallHandler && mFallHandler(actor);
    }

    int ActorState::killingLimb(FormId actor) const
    {
        const std::lock_guard lock(mMutex);
        const auto found = mKillingLimbs.find(actor);
        return mDead.count(actor) != 0 && found != mKillingLimbs.end() ? found->second : -1;
    }

    FormId ActorState::killerOf(FormId actor) const
    {
        const std::lock_guard lock(mMutex);
        const auto found = mKillers.find(actor);
        return found == mKillers.end() ? 0 : found->second;
    }

    std::vector<ActorState::Death> ActorState::takeDeaths()
    {
        const std::lock_guard lock(mMutex);
        std::vector<Death> deaths;
        deaths.swap(mDeaths);
        return deaths;
    }

    bool ActorState::factions(FormId actor, std::vector<std::pair<FormId, int>>& result)
    {
        const std::lock_guard lock(mMutex);
        Holder& entry = holder(actor);
        knowFactions(actor, entry);
        if (!entry.mFactionsKnown)
            return false;
        result.assign(entry.mFactions.begin(), entry.mFactions.end());
        return true;
    }

    bool ActorState::orderedFactions(FormId actor, std::vector<std::pair<FormId, int>>& result)
    {
        std::vector<std::pair<FormId, int>> listed;
        if (!mRecords.initialFactions(actor, listed))
            return false;
        const std::lock_guard lock(mMutex);
        Holder& entry = holder(actor);
        knowFactions(actor, entry);
        if (!entry.mFactionsKnown)
            return false;
        result.clear();
        std::set<FormId> seen;
        for (const auto& [faction, rank] : listed)
        {
            if (rank < 0 || !seen.insert(faction).second)
                continue;
            if (const auto now = entry.mFactions.find(faction); now != entry.mFactions.end())
                result.emplace_back(faction, now->second);
        }
        for (const FormId faction : entry.mFactionOrder)
            if (const auto now = entry.mFactions.find(faction);
                now != entry.mFactions.end() && seen.insert(faction).second)
                result.emplace_back(faction, now->second);
        // (a save made before the order was kept has the rest in the order of the forms)
        for (const auto& [faction, rank] : entry.mFactions)
            if (seen.insert(faction).second)
                result.emplace_back(faction, rank);
        return true;
    }

    bool ActorState::factionsChanged(FormId actor) const
    {
        const std::lock_guard lock(mMutex);
        const auto found = mHolders.find(actor);
        return found != mHolders.end() && found->second.mFactionsChanged;
    }

    bool ActorState::baseOf(FormId reference, FormId& base)
    {
        return mRecords.baseFormOf(reference, base);
    }

    void ActorState::settleDeadCounts() const
    {
        // One whose base is not known yet (an object made during play, before the references are back) waits
        std::erase_if(mDeadToCount, [this](FormId actor) {
            FormId base = 0;
            if (!mRecords.baseFormOf(actor, base))
                return false;
            std::int16_t& count = mDeadCounts[base];
            count = static_cast<std::int16_t>(count + 1);
            return true;
        });
    }

    int ActorState::deadCount(FormId base) const
    {
        const std::lock_guard lock(mMutex);
        settleDeadCounts();
        const auto found = mDeadCounts.find(base);
        return found == mDeadCounts.end() ? 0 : found->second;
    }

    int ActorState::factionRank(FormId actor, FormId faction)
    {
        const std::lock_guard lock(mMutex);
        Holder& entry = holder(actor);
        knowFactions(actor, entry);
        const std::map<FormId, int>& ranks = entry.mFactionsKnown ? entry.mFactions : entry.mFactionEdits;
        const auto found = ranks.find(faction);
        return found == ranks.end() ? -1 : std::max(found->second, -1);
    }

    void ActorState::setFactionRank(FormId actor, FormId faction, int rank)
    {
        if (faction == 0)
            return;
        const std::lock_guard lock(mMutex);
        Holder& entry = holder(actor);
        knowFactions(actor, entry);
        entry.mFactionsChanged = true;
        if (std::find(entry.mFactionOrder.begin(), entry.mFactionOrder.end(), faction) == entry.mFactionOrder.end())
            entry.mFactionOrder.insert(entry.mFactionOrder.begin(), faction);
        // A rank below -1 is kept in the exe's list of changes (0x436F20, 0x436F80) and only -1 there takes away a
        // faction the record gives: the actor is in the faction exactly when its record lists it (0x8B8E90). Before
        // the record can be read the edit waits for it (knowFactions).
        if (rank <= -2 && !entry.mFactionsKnown)
        {
            // The rank a script gave before stays the rank when the record lists the faction (0 after a removal)
            const auto before = entry.mFactionEdits.find(faction);
            if (before == entry.mFactionEdits.end())
                entry.mFactionEdits[faction] = recordDecides;
            else if (before->second > recordDecides)
                before->second = recordDecides - 1 - std::max(before->second, 0);
            return;
        }
        if (rank <= -2)
        {
            std::vector<std::pair<FormId, int>> factions;
            const bool listed = mRecords.initialFactions(actor, factions)
                && std::any_of(
                    factions.begin(), factions.end(), [faction](const auto& f) { return f.first == faction; });
            const auto now = entry.mFactions.find(faction);
            rank = !listed ? -1 : entry.mFactionsKnown && now != entry.mFactions.end() ? now->second : 0;
        }
        // A rank of -1 is the way to say that the actor is not in the faction
        if (entry.mFactionsKnown)
        {
            if (rank < 0)
            {
                entry.mFactions.erase(faction);
                entry.mFactionEdits[faction] = -1;
            }
            else
            {
                entry.mFactions[faction] = rank;
                entry.mFactionEdits.erase(faction);
            }
        }
        else
            entry.mFactionEdits[faction] = std::max(rank, -1);
    }

    bool ActorState::listedInFaction(FormId actor, FormId faction)
    {
        const std::lock_guard lock(mMutex);
        Holder& entry = holder(actor);
        knowFactions(actor, entry);
        if (faction == 0)
            return false;
        // Before the record can be read only what a script said counts
        if (!entry.mFactionsKnown)
        {
            const auto edit = entry.mFactionEdits.find(faction);
            return edit != entry.mFactionEdits.end() && edit->second >= 0;
        }
        // A rank of the record below 0 is not a rank the actor has (mFactions leaves it out), but 0x47EBF0 does not
        // look at the rank
        if (entry.mFactions.contains(faction))
            return true;
        if (entry.mFactionEdits.contains(faction))
            return false;
        // Only a rank below 0 is left out of mFactions by the record: one of 0 or more that is not there was taken
        // away (by a save of before the marks of removal, too)
        std::vector<std::pair<FormId, int>> factions;
        return mRecords.initialFactions(actor, factions)
            && std::any_of(factions.begin(), factions.end(),
                [faction](const auto& f) { return f.first == faction && f.second < 0; });
    }

    void ActorState::removeFromFaction(FormId actor, FormId faction)
    {
        setFactionRank(actor, faction, -1);
    }

    bool ActorState::removeFromAllFactions(FormId actor)
    {
        std::vector<std::pair<FormId, int>> listed;
        if (!mRecords.initialFactions(actor, listed))
            return false;
        const std::lock_guard lock(mMutex);
        Holder& entry = holder(actor);
        knowFactions(actor, entry);
        if (!entry.mFactionsKnown)
            return false;
        // 0x4370F0: every faction of the change list and of the record, whatever its rank, gets -1, and the list of
        // changes is made even when there is nothing in it (0x42E760)
        // (the changes there keep their place, 0x437160; each record faction not among them gets a new change at the
        // head, in the record's order, 0x4371CE-0x437210)
        entry.mFactionsChanged = true;
        for (const auto& [faction, rank] : listed)
            if (faction != 0)
            {
                entry.mFactionEdits[faction] = -1;
                if (std::find(entry.mFactionOrder.begin(), entry.mFactionOrder.end(), faction)
                    == entry.mFactionOrder.end())
                    entry.mFactionOrder.insert(entry.mFactionOrder.begin(), faction);
            }
        for (const auto& [faction, rank] : entry.mFactions)
            entry.mFactionEdits[faction] = -1;
        entry.mFactions.clear();
        return true;
    }

    std::vector<FormId> itemsOfArgument(ActorState& state, FormLists* lists, FormId item)
    {
        std::vector<FormId> items;
        if (lists == nullptr || state.isBoundObject(item) || !lists->members(item, items))
            return { item };
        std::erase_if(items, [&state](FormId member) { return member == 0 || !state.isBoundObject(member); });
        return items;
    }

    void addActorCommands(Interpreter& interpreter, ActorState& state, FormLists* lists)
    {
        // An item argument that is no bound object but a form list stands for its members that are bound objects; a
        // list in the list is not looked into (NV AddItem 0x5B4D13, RemoveItem 0x5B4FAC, GetItemCount 0x59D9B6)
        const auto itemsOf = [&state, lists](FormId item) { return itemsOfArgument(state, lists, item); };
        interpreter.setHandler("AddItem", [&state, itemsOf](CallContext& call) {
            const FormId item = formArgument(call, 0);
            if (call.mReference == 0 || item == 0)
                return 0.0;
            const std::vector<FormId> items = itemsOf(item);
            for (const FormId each : items)
                state.addItem(call.mReference, each, intArgument(call, 1));
            // Only the last entry is told, and only a third number of 1 keeps it quiet (0x5B4DE9, 0x4824C2-0x4824DE)
            if (!items.empty() && intArgument(call, 2) != 1)
                state.noticeItem(call.mReference, items.back(), intArgument(call, 1), ActorState::ItemNotice::Added);
            return 0.0;
        });
        interpreter.setHandler("RemoveItem", [&state, itemsOf](CallContext& call) {
            const FormId item = formArgument(call, 0);
            if (call.mReference != 0 && item != 0)
                for (const FormId each : itemsOf(item))
                {
                    const int removed = state.removeItem(call.mReference, each, intArgument(call, 1));
                    // Each member is told, and any third number but 0 keeps it quiet (0x5B5160)
                    if (intArgument(call, 2) == 0)
                        state.noticeItem(call.mReference, each, removed, ActorState::ItemNotice::Removed);
                }
            return 0.0;
        });
        interpreter.setHandler("GetItemCount", [&state, itemsOf](CallContext& call) {
            const FormId item = formArgument(call, 0);
            // Only a container, character or creature holds anything (0x55D310)
            if (call.mReference == 0 || item == 0 || !state.holdsItems(call.mReference))
                return 0.0;
            double count = 0;
            for (const FormId each : itemsOf(item))
                count += state.itemCount(call.mReference, each);
            return count;
        });
        interpreter.setHandler("RemoveAllItems", [&state](CallContext& call) {
            // The items go to the reference that the script names, or are gone
            std::vector<std::pair<FormId, int>> held;
            if (call.mReference == 0 || !state.items(call.mReference, held))
                return 0.0;
            const FormId target = formArgument(call, 0);
            for (const auto& entry : held)
            {
                const FormId item = entry.first;
                if (state.keptByRemoveAll(call.mReference, item))
                    continue;
                // Each stack of copies goes with the condition it has
                for (const ActorState::ConditionStack& stack : state.conditions(call.mReference, item))
                {
                    const int removed
                        = state.removeItem(call.mReference, item, stack.mCount, stack.mCondition, stack.mMods);
                    if (target != 0 && target != call.mReference)
                        state.addItem(target, item, removed, stack.mCondition, stack.mMods);
                }
            }
            return 0.0;
        });
        interpreter.setHandler("DuplicateAllItems", [&state](CallContext& call) {
            std::vector<std::pair<FormId, int>> held;
            const FormId target = formArgument(call, 0);
            if (call.mReference == 0 || target == 0 || target == call.mReference || !state.items(call.mReference, held))
                return 0.0;
            for (const auto& entry : held)
                for (const ActorState::ConditionStack& stack : state.conditions(call.mReference, entry.first))
                    state.addItem(target, entry.first, stack.mCount, stack.mCondition, stack.mMods);
            return 0.0;
        });
        interpreter.setHandler("GetDead",
            [&state](CallContext& call) { return call.mReference != 0 && state.isDead(call.mReference) ? 1.0 : 0.0; });
        interpreter.setHandler("GetDeadCount", [&state](CallContext& call) {
            const FormId base = formArgument(call, 0);
            return base != 0 ? static_cast<double>(state.deadCount(base)) : 0.0;
        });
        interpreter.setHandler("KillActor", [&state](CallContext& call) {
            // The killer (default 0) and the limb (default -1) (FalloutNV.exe 0x5BE2AD-0x5BE2B4; the limb goes to
            // 0x8B51B0 after the death, 0x5BE41A-0x5BE445); the cause has no store here. An essential actor does not
            // die of it.
            state.kill(call.mReference, formArgument(call, 0), call.mArguments.size() > 1 ? intArgument(call, 1) : -1);
            return 0.0;
        });
        // FalloutNV.exe 0x5D5390 -> 0x8B8E20: the rank is kept as a signed byte, and -1 is the mark of one that is not
        // in the faction (membership is a rank above -1, 0x8B8CCC)
        interpreter.setHandler("AddToFaction", [&state](CallContext& call) {
            const FormId faction = formArgument(call, 0);
            if (call.mReference != 0 && faction != 0)
                state.setFactionRank(call.mReference, faction, static_cast<std::int8_t>(intArgument(call, 1)));
            return 0.0;
        });
        interpreter.setHandler("RemoveFromFaction", [&state](CallContext& call) {
            const FormId faction = formArgument(call, 0);
            if (call.mReference != 0 && faction != 0)
                state.removeFromFaction(call.mReference, faction);
            return 0.0;
        });
        interpreter.setHandler("SetFactionRank", [&state](CallContext& call) {
            const FormId faction = formArgument(call, 0);
            if (call.mReference != 0 && faction != 0)
                state.setFactionRank(call.mReference, faction, static_cast<std::int8_t>(intArgument(call, 1)));
            return 0.0;
        });
        interpreter.setHandler("GetInFaction", [&state](CallContext& call) {
            const FormId faction = formArgument(call, 0);
            return call.mReference != 0 && faction != 0 && state.factionRank(call.mReference, faction) >= 0 ? 1.0 : 0.0;
        });
        // FalloutNV.exe 0x59FC50 -> 0x8B8290 (Fallout3.exe 0x70B480): 1 for an actor in the faction, -1 otherwise;
        // the rank itself is never the answer (0x8B834E sets 1 when the faction is in the list 0x8B8CA0 builds)
        interpreter.setHandler("GetFactionRank", [&state](CallContext& call) {
            const FormId faction = formArgument(call, 0);
            return call.mReference != 0 && faction != 0 && state.factionRank(call.mReference, faction) >= 0 ? 1.0
                                                                                                            : -1.0;
        });
    }
}
