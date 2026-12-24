#include "actors.hpp"

#include <algorithm>
#include <limits>
#include <utility>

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
        mScriptHolders.clear();
        mMoved.clear();
        mGone.clear();
        mTakenOff.clear();
    }

    void ActorState::resetItems(FormId id)
    {
        const std::lock_guard lock(mMutex);
        const auto found = mHolders.find(id);
        if (found == mHolders.end())
            return;
        Holder& entry = found->second;
        // Before the records could be asked what the holder has, the count that scripts gave it was its count: the
        // inventory is cleared of it as of the rest
        std::vector<FormId> items;
        for (const auto& [item, count] : entry.mBase)
            items.push_back(item);
        for (const Entry& change : entry.mEntries)
            if (baseCount(entry, change.mItem) == 0)
                items.push_back(change.mItem);
        for (const FormId item : items)
            if (const std::int64_t count = countOf(entry, item); count > 0)
                noteChange(id, item, -static_cast<int>(count));
        for (const Entry& change : entry.mEntries)
            for (const Stack& stack : change.mStacks)
                if (stack.mScript != 0)
                    mGone.push_back(stack.mScript);
        entry.mBase.clear();
        entry.mEntries.clear();
        entry.mItemEdits.clear();
        entry.mItemsKnown = false;
        entry.mScriptCopies.reset();
        mScriptHolders.erase(id);
    }

    std::int64_t ActorState::baseCount(const Holder& holder, FormId item)
    {
        for (const auto& [listed, count] : holder.mBase)
            if (listed == item)
                return count;
        return 0;
    }

    ActorState::Entry* ActorState::find(Holder& holder, FormId item)
    {
        const auto found = std::find_if(
            holder.mEntries.begin(), holder.mEntries.end(), [item](const Entry& entry) { return entry.mItem == item; });
        return found == holder.mEntries.end() ? nullptr : &*found;
    }

    ActorState::Entry& ActorState::findOrAdd(Holder& holder, FormId item)
    {
        if (Entry* found = find(holder, item))
            return *found;
        return holder.mEntries.emplace_back(Entry{ item, 0, {} });
    }

    std::int64_t ActorState::countOf(Holder& holder, FormId item)
    {
        if (!holder.mItemsKnown)
        {
            const auto edit = holder.mItemEdits.find(item);
            return edit == holder.mItemEdits.end() ? 0 : edit->second.apply(0);
        }
        const Entry* entry = find(holder, item);
        return baseCount(holder, item) + (entry != nullptr ? entry->mDelta : 0);
    }

    void ActorState::changeCount(Holder& holder, Entry& entry, std::int64_t change)
    {
        if (holder.mItemsKnown)
            entry.mDelta += change;
        else if (change > 0)
            holder.mItemEdits[entry.mItem].add(change);
        else if (change < 0)
            holder.mItemEdits[entry.mItem].remove(-change);
    }

    void ActorState::dropEmpty(Holder& holder, FormId item)
    {
        Entry* entry = find(holder, item);
        if (entry == nullptr)
            return;
        // 0x4C6367: no copies left, no stacks left (0x470470)
        if (countOf(holder, item) <= 0)
            entry->mStacks.clear();
        holder.mScriptCopies.reset();
        if (holder.mItemsKnown && entry->mDelta == 0 && entry->mStacks.empty())
            holder.mEntries.erase(holder.mEntries.begin() + (entry - holder.mEntries.data()));
    }

    void ActorState::knowItems(FormId id, Holder& entry)
    {
        if (entry.mItemsKnown)
            return;
        std::vector<std::pair<FormId, int>> items;
        std::vector<std::pair<FormId, int>> given;
        if (!mRecords.containerItems(id, items, given))
            return;
        // What scripts did before the records could be asked is done to what the records say, after what the levelled
        // lists gave (0x4D1440)
        const std::vector<Entry> pending = std::move(entry.mEntries);
        const std::map<FormId, ItemEdit> edits = std::move(entry.mItemEdits);
        entry.mEntries.clear();
        entry.mItemEdits.clear();
        entry.mItemsKnown = true;
        // The entries of the record are summed with their signs for each form, and the sum counts by its size
        // (FalloutNV.exe 0x4C8F30: 0x482A90 sums, 0x4C8F6F-0x4C8F7B takes the absolute value)
        std::map<FormId, std::int64_t> sums;
        for (const auto& [item, count] : items)
            if (item != 0)
                sums[item] += count;
        for (const auto& [item, count] : items)
            if (const auto sum = sums.extract(item); !sum.empty() && sum.mapped() != 0)
                entry.mBase.emplace_back(
                    item, static_cast<int>(std::min<std::int64_t>(std::abs(sum.mapped()), mostItems)));
        for (const auto& [item, count] : given)
            if (item != 0 && count > 0)
            {
                Entry& change = findOrAdd(entry, item);
                change.mDelta = std::min(change.mDelta + count, mostItems - baseCount(entry, item));
            }
        for (const Entry& made : pending)
        {
            Entry& change = findOrAdd(entry, made.mItem);
            change.mStacks = made.mStacks;
            if (const auto edit = edits.find(made.mItem); edit != edits.end())
            {
                const std::int64_t base = baseCount(entry, made.mItem);
                change.mDelta = edit->second.apply(base + change.mDelta) - base;
            }
            dropEmpty(entry, made.mItem);
        }
    }

    ActorState::Holder& ActorState::known(FormId id)
    {
        Holder& entry = holder(id);
        knowItems(id, entry);
        return entry;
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

    int ActorState::itemCount(FormId id, FormId item)
    {
        const std::lock_guard lock(mMutex);
        return static_cast<int>(std::max<std::int64_t>(countOf(known(id), item), 0));
    }

    int ActorState::scriptItemCount(FormId id, FormId item)
    {
        const std::lock_guard lock(mMutex);
        const std::int64_t count = countOf(known(id), item);
        return static_cast<int>(count < 0 ? -count : count);
    }

    int ActorState::copyKey(int condition, int mods)
    {
        return (condition == mendedCondition ? condition : std::clamp(condition, 0, int(fullCondition)))
            | (std::clamp(mods, 0, int(allMods)) << 10);
    }

    void ActorState::addItem(FormId id, FormId item, int count)
    {
        const std::lock_guard lock(mMutex);
        addLocked(id, item, count, fullCondition, 0);
    }

    void ActorState::addItem(FormId id, FormId item, int count, int condition, int mods)
    {
        const std::lock_guard lock(mMutex);
        addLocked(id, item, count, copyKey(condition, mods), 0);
    }

    void ActorState::addOwned(FormId id, FormId item, int count, int copy, FormId owner)
    {
        const std::lock_guard lock(mMutex);
        addLocked(id, item, count, copyKey(keyCondition(copy), keyMods(copy)), owner);
    }

    int ActorState::addLocked(FormId id, FormId item, int count, int key, FormId owner)
    {
        if (item == 0 || count <= 0)
            return 0;
        Holder& entry = known(id);
        Entry& change = findOrAdd(entry, item);
        // 0x4C323A: a count below nothing is forgotten
        if (countOf(entry, item) < 0)
            change.mDelta = -baseCount(entry, item);
        const int added = static_cast<int>(std::min<std::int64_t>(count, mostItems - countOf(entry, item)));
        changeCount(entry, change, added);
        if (added > 0 && (key != fullCondition || owner != 0))
        {
            // 0x4C2F09 to 0x4C3108: into the first stack that is like it, else a new one at the front. An owner is
            // never like another (0x4126F7), nor is a copy that is on
            const auto like = std::find_if(change.mStacks.begin(), change.mStacks.end(), [&](const Stack& stack) {
                return owner == 0 && stack.mOwner == 0 && !stack.mWorn && stack.mKey == key && stack.mScript == 0;
            });
            if (like != change.mStacks.end())
                like->mCount += added;
            else
                change.mStacks.insert(change.mStacks.begin(), Stack{ key, owner, added, false });
        }
        dropEmpty(entry, item);
        noteChange(id, item, added, numberCopies(entry, item, true));
        return added;
    }

    void ActorState::stampOwner(FormId id, FormId item, FormId owner, int count)
    {
        if (item == 0 || owner == 0 || count <= 0)
            return;
        const std::lock_guard lock(mMutex);
        Holder& entry = known(id);
        std::int64_t plain = countOf(entry, item);
        if (const Entry* change = find(entry, item))
            for (const Stack& stack : change->mStacks)
                plain -= stack.mCount;
        if (plain <= 0)
            return;
        Entry& change = findOrAdd(entry, item);
        change.mStacks.insert(change.mStacks.begin(),
            Stack{ fullCondition, owner, static_cast<int>(std::min<std::int64_t>(count, plain)), false });
    }

    std::map<FormId, int> ActorState::owners(FormId id, FormId item)
    {
        const std::lock_guard lock(mMutex);
        std::map<FormId, int> result;
        Holder& entry = known(id);
        // Plain copies go without a word to the owned stacks, which can name more copies than are left
        std::int64_t left = countOf(entry, item);
        if (const Entry* change = find(entry, item))
            for (const Stack& stack : change->mStacks)
                if (const std::int64_t count = std::min<std::int64_t>(stack.mCount, left);
                    stack.mOwner != 0 && count > 0)
                {
                    result[stack.mOwner] += static_cast<int>(count);
                    left -= count;
                }
        return result;
    }

    std::vector<ActorState::ConditionStack> ActorState::conditions(FormId id, FormId item)
    {
        const std::lock_guard lock(mMutex);
        return conditionsLocked(known(id), item);
    }

    std::vector<ActorState::ConditionStack> ActorState::conditionsLocked(Holder& holder, FormId item)
    {
        std::map<int, std::int64_t> counts;
        if (const Entry* change = find(holder, item))
            for (const Stack& stack : change->mStacks)
                if (stack.mKey != fullCondition)
                    counts[stack.mKey] += stack.mCount;
        // The best first; of two of one condition the one with fewer mods
        std::vector<int> keys;
        for (const auto& [key, count] : counts)
            keys.push_back(key);
        std::stable_sort(keys.begin(), keys.end(), [](int a, int b) {
            if (keyCondition(a) != keyCondition(b))
                return keyCondition(a) > keyCondition(b);
            return keyMods(a) < keyMods(b);
        });
        std::vector<ConditionStack> stacks;
        std::int64_t left = countOf(holder, item);
        for (const int key : keys)
        {
            const int count = static_cast<int>(std::min(counts[key], left)); // 0x4C993E
            if (count > 0)
                stacks.push_back({ keyCondition(key), count, keyMods(key) });
            left -= std::max(count, 0);
        }
        if (left > 0)
            stacks.insert(stacks.begin(), { fullCondition, static_cast<int>(left), 0 });
        return stacks;
    }

    int ActorState::removeItem(FormId id, FormId item, int count, int condition, int mods)
    {
        const std::lock_guard lock(mMutex);
        if (item == 0 || count <= 0)
            return 0;
        const int key = copyKey(condition, mods);
        Holder& entry = known(id);
        int left = 0;
        for (const ConditionStack& stack : conditionsLocked(entry, item))
            if (stack.copy() == key)
                left = std::min(count, stack.mCount);
        if (left <= 0)
            return 0;
        const int removed = left;
        Entry& change = findOrAdd(entry, item);
        changeCount(entry, change, -removed);
        if (key == fullCondition)
        {
            // Plain copies, which the stacks with an owner hear nothing of; the one that is on goes last
            std::int64_t plain = countOf(entry, item) + removed;
            for (const Stack& stack : change.mStacks)
                if (stack.mKey != fullCondition || stack.mWorn || stack.mScript != 0)
                    plain -= stack.mCount;
            left -= static_cast<int>(std::clamp<std::int64_t>(plain, 0, left));
        }
        for (const bool worn : { false, true })
            for (std::size_t i = 0; left > 0 && i < change.mStacks.size();)
            {
                Stack& stack = change.mStacks[i];
                if (stack.mKey != key || stack.mWorn != worn)
                {
                    ++i;
                    continue;
                }
                const int taken = std::min(left, stack.mCount);
                left -= taken;
                stack.mCount -= taken;
                if (stack.mCount <= 0)
                {
                    noteLeaves(id, item, stack);
                    change.mStacks.erase(change.mStacks.begin() + i);
                }
            }
        dropEmpty(entry, item);
        noteChange(id, item, -removed);
        return removed;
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
        Holder& entry = known(id);
        int changed = 0;
        for (const ConditionStack& stack : conditionsLocked(entry, item))
            if (stack.copy() == from)
                changed = std::min(count, stack.mCount);
        // One copy at a time, as the repair and mod menus do (0x7B5F41 to 0x7B60D4, 0x783BFE to 0x783E49)
        for (int i = 0; i < changed; ++i)
        {
            Entry& change = findOrAdd(entry, item);
            std::vector<Stack>& stacks = change.mStacks;
            const auto at = [&](bool worn) {
                return std::find_if(stacks.begin(), stacks.end(),
                    [&](const Stack& stack) { return stack.mKey == from && stack.mWorn == worn; });
            };
            std::int64_t plain = from == fullCondition ? countOf(entry, item) : 0;
            for (const Stack& stack : stacks)
                plain -= stack.mCount;
            auto source = at(false);
            if (source == stacks.end() && plain <= 0)
                source = at(true);
            const bool stacked = source != stacks.end();
            Stack made = stacked ? *source : Stack();
            made.mKey = to;
            made.mCount = 1;
            const bool bare = to == fullCondition && made.mOwner == 0 && !made.mWorn && made.mScript == 0;
            const auto like = std::find_if(stacks.begin(), stacks.end(), [&](const Stack& stack) {
                return stack.mKey == to && stack.mOwner == made.mOwner && stack.mWorn == made.mWorn
                    && stack.mScript == 0 && made.mScript == 0;
            });
            const bool merges = like != stacks.end();
            if (!bare && !merges && stacked && source->mCount == 1)
            {
                source->mKey = to;
                continue;
            }
            if (!bare && merges)
                ++like->mCount;
            if (stacked && --source->mCount <= 0)
                stacks.erase(source);
            if (!bare && !merges)
                stacks.insert(stacks.begin(), made);
            dropEmpty(entry, item);
        }
        return changed;
    }

    int ActorState::removeItem(FormId id, FormId item, int count)
    {
        const std::lock_guard lock(mMutex);
        return removeLocked(id, item, count);
    }

    int ActorState::removeItemByScript(FormId id, FormId item, int count)
    {
        const std::lock_guard lock(mMutex);
        if (item == 0 || count <= 0)
            return 0;
        // 0x4C3D05 to 0x4C3ED3: the copy that is on comes off, and goes first when it has something of its own
        Entry* change = find(known(id), item);
        if (change == nullptr)
            return removeLocked(id, item, count);
        const auto on = std::find_if(
            change->mStacks.begin(), change->mStacks.end(), [](const Stack& stack) { return stack.mWorn; });
        if (on == change->mStacks.end())
            return removeLocked(id, item, count);
        const bool own = on->mKey != fullCondition || on->mOwner != 0 || on->mScript != 0;
        noteLeaves(id, item, *on);
        change->mStacks.erase(on);
        if (!own)
            return removeLocked(id, item, count);
        changeCount(known(id), *change, -1);
        dropEmpty(known(id), item);
        noteChange(id, item, -1);
        return 1 + removeLocked(id, item, count - 1);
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
            if (countOf(known(id), item) < count)
                return false;
        for (const auto& [item, count] : total)
            removeLocked(id, item, static_cast<int>(std::min<std::int64_t>(count, mostItems)));
        return true;
    }

    int ActorState::removeLocked(FormId id, FormId item, int count)
    {
        if (item == 0 || count <= 0)
            return 0;
        Holder& entry = known(id);
        const std::int64_t total = countOf(entry, item);
        if (!entry.mItemsKnown && total <= 0)
        {
            // What it has is not known yet: the removal is made to what the records say
            changeCount(entry, findOrAdd(entry, item), -count);
            return 0;
        }
        const int removed = static_cast<int>(std::clamp<std::int64_t>(total, 0, count));
        if (removed <= 0)
            return 0;
        Entry& change = findOrAdd(entry, item);
        // 0x4C4D57: the plain copies are those beyond the stacks with a condition or mods and the one that is on; a
        // stack with only an owner is not looked at
        std::int64_t plain = total;
        for (const Stack& stack : change.mStacks)
            if (stack.mWorn || stack.mKey != fullCondition || stack.mScript != 0)
                plain -= stack.mCount;
        int left = removed - static_cast<int>(std::clamp<std::int64_t>(plain, 0, removed));
        // 0x4C53CF: then the stacks from the front, whatever they are
        while (left > 0 && !change.mStacks.empty())
        {
            Stack& stack = change.mStacks.front();
            const int taken = std::min(left, stack.mCount);
            left -= taken;
            stack.mCount -= taken;
            if (stack.mCount <= 0)
            {
                noteLeaves(id, item, stack);
                change.mStacks.erase(change.mStacks.begin());
            }
        }
        // (a holder whose records are not known loses what it was asked for, and not only what it is known to have)
        changeCount(entry, change, entry.mItemsKnown ? -removed : -count);
        dropEmpty(entry, item);
        noteChange(id, item, -removed);
        return removed;
    }

    std::vector<ActorState::Stack> ActorState::stacks(FormId id, FormId item)
    {
        const std::lock_guard lock(mMutex);
        const Entry* change = find(known(id), item);
        return change != nullptr ? std::vector<Stack>(change->mStacks.begin(), change->mStacks.end())
                                 : std::vector<Stack>();
    }

    int ActorState::takeAll(FormId id, FormId item, std::vector<Stack>& stacks)
    {
        const std::lock_guard lock(mMutex);
        stacks.clear();
        Holder& entry = known(id);
        const std::int64_t total = countOf(entry, item);
        if (item == 0 || total <= 0)
            return 0;
        Entry& change = findOrAdd(entry, item);
        stacks.swap(change.mStacks);
        std::int64_t moved = 0;
        for (const Stack& stack : stacks)
        {
            moved += stack.mCount;
            noteLeaves(id, item, stack);
        }
        const int plain = static_cast<int>(std::max<std::int64_t>(total - moved, 0));
        changeCount(entry, change, -(moved + plain));
        dropEmpty(entry, item);
        noteChange(id, item, -static_cast<int>(std::min(moved + plain, mostItems)));
        return plain;
    }

    int ActorState::putOn(FormId id, FormId item, int copy)
    {
        const std::lock_guard lock(mMutex);
        Holder& entry = known(id);
        std::int64_t plain = countOf(entry, item);
        if (item == 0 || plain <= 0)
            return -1;
        Entry& change = findOrAdd(entry, item);
        for (const Stack& stack : change.mStacks)
        {
            if (stack.mWorn)
                return stack.mKey;
            plain -= stack.mCount;
        }
        std::vector<Stack>& stacks = change.mStacks;
        const auto named = std::find_if(
            stacks.begin(), stacks.end(), [copy](const Stack& stack) { return copy < 0 || stack.mKey == copy; });
        if (plain > 0 && (copy < 0 || copy == fullCondition))
            stacks.insert(stacks.begin(), Stack{ fullCondition, 0, 1, true });
        else if (named == stacks.end())
        {
            dropEmpty(entry, item);
            return -1;
        }
        else if (named->mCount <= 1)
        {
            named->mWorn = true;
            return named->mKey;
        }
        else
        {
            Stack one = *named;
            one.mCount = 1;
            one.mWorn = true;
            --named->mCount;
            stacks.insert(stacks.begin(), one);
        }
        return stacks.front().mKey;
    }

    void ActorState::takeOff(FormId id, FormId item)
    {
        const std::lock_guard lock(mMutex);
        Holder& entry = known(id);
        Entry* change = find(entry, item);
        if (change == nullptr)
            return;
        std::vector<Stack>& stacks = change->mStacks;
        const auto on = std::find_if(stacks.begin(), stacks.end(), [](const Stack& stack) { return stack.mWorn; });
        if (on == stacks.end())
            return;
        on->mWorn = false;
        on->mLocked = false;
        const auto like = std::find_if(stacks.begin(), stacks.end(), [&](const Stack& stack) {
            return &stack != &*on && stack.mKey == on->mKey && stack.mOwner == 0 && on->mOwner == 0 && !stack.mWorn
                && stack.mScript == 0;
        });
        if (on->mScript != 0)
        {
            mTakenOff[{ id, item }] = on->mScript;
            return; // it has something of its own still
        }
        if (on->mKey == fullCondition && on->mOwner == 0)
            stacks.erase(on);
        else if (like != stacks.end())
        {
            like->mCount += on->mCount;
            stacks.erase(on);
        }
        // 0x4C1440 to 0x4C1469: with no stack left an entry goes whose count is nothing, or just that of the base
        // container (the exe loses those copies)
        if (entry.mItemsKnown && stacks.empty() && (change->mDelta == 0 || change->mDelta == baseCount(entry, item)))
            entry.mEntries.erase(entry.mEntries.begin() + (change - entry.mEntries.data()));
    }

    int ActorState::copyOn(FormId id, FormId item)
    {
        const std::lock_guard lock(mMutex);
        if (const Entry* change = find(known(id), item))
            for (const Stack& stack : change->mStacks)
                if (stack.mWorn)
                    return stack.mKey;
        return -1;
    }

    void ActorState::setLockedOn(FormId id, FormId item, bool locked)
    {
        const std::lock_guard lock(mMutex);
        if (Entry* change = find(known(id), item))
            for (Stack& stack : change->mStacks)
                if (stack.mWorn)
                    stack.mLocked = locked;
    }

    bool ActorState::lockedOn(FormId id, FormId item)
    {
        const std::lock_guard lock(mMutex);
        const Entry* change = deadLocked(id) ? nullptr : find(known(id), item);
        return change != nullptr && std::any_of(change->mStacks.begin(), change->mStacks.end(), [](const Stack& stack) {
            return stack.mWorn && stack.mLocked;
        });
    }

    bool ActorState::setConditionOn(FormId id, FormId item, int condition)
    {
        const std::lock_guard lock(mMutex);
        if (Entry* change = find(known(id), item))
            for (Stack& stack : change->mStacks)
                if (stack.mWorn)
                {
                    stack.mKey = copyKey(condition, keyMods(stack.mKey));
                    return true;
                }
        return false;
    }

    bool ActorState::items(FormId id, std::vector<std::pair<FormId, int>>& result)
    {
        const std::lock_guard lock(mMutex);
        Holder& entry = known(id);
        if (!entry.mItemsKnown)
            return false;
        result.clear();
        const auto list = [&](FormId item) {
            if (const std::int64_t count = countOf(entry, item); count > 0)
                result.emplace_back(item, static_cast<int>(count));
        };
        for (const auto& [item, count] : entry.mBase)
            list(item);
        for (const Entry& change : entry.mEntries)
            if (baseCount(entry, change.mItem) == 0)
                list(change.mItem);
        return true;
    }

    void ActorState::noteLeaves(FormId holder, FormId item, const Stack& stack)
    {
        if (stack.mScript != 0)
            mMoved[item].push_back(stack.mScript);
        if (stack.mScript != 0 && stack.mWorn)
            mTakenOff[{ holder, item }] = stack.mScript;
    }

    std::vector<std::uint32_t> ActorState::numberCopies(Holder& holder, FormId item, bool moved)
    {
        std::vector<std::uint32_t> numbers;
        if (!holder.mItemsKnown || !mRecords.hasScript(item))
            return numbers;
        std::int64_t plain = countOf(holder, item);
        if (plain <= 0)
            return numbers;
        const auto number = [&](Stack stack) {
            stack.mCount = 1;
            const auto found = moved ? mMoved.find(item) : mMoved.end();
            if (found != mMoved.end() && !found->second.empty())
            {
                stack.mScript = found->second.front();
                found->second.erase(found->second.begin());
            }
            else
                stack.mScript = ++mLastScript;
            numbers.push_back(stack.mScript);
            return stack;
        };
        std::vector<Stack>& stacks = findOrAdd(holder, item).mStacks;
        for (std::size_t i = 0; i < stacks.size(); ++i)
        {
            plain -= stacks[i].mCount;
            if (stacks[i].mScript != 0)
                continue;
            const int copies = stacks[i].mCount;
            stacks[i] = number(stacks[i]);
            for (int copy = 1; copy < copies; ++copy)
            {
                Stack another = stacks[i];
                another.mWorn = another.mLocked = false;
                stacks.insert(stacks.begin() + i, number(another));
                ++i;
            }
        }
        for (; plain > 0; --plain)
            stacks.insert(stacks.begin(), number(Stack()));
        holder.mScriptCopies.reset();
        return numbers;
    }

    const std::vector<ActorState::ScriptCopy>& ActorState::scriptCopiesLocked(FormId id)
    {
        Holder& entry = known(id);
        if (!entry.mScriptCopies)
        {
            for (std::size_t i = 0; i < entry.mBase.size(); ++i)
                numberCopies(entry, entry.mBase[i].first, false);
            for (std::size_t i = 0; i < entry.mEntries.size(); ++i)
                numberCopies(entry, entry.mEntries[i].mItem, false);
            std::vector<ScriptCopy>& copies = entry.mScriptCopies.emplace();
            for (const Entry& change : entry.mEntries)
                for (const Stack& stack : change.mStacks)
                    if (stack.mScript != 0)
                        copies.push_back({ change.mItem, stack.mScript });
            if (copies.empty())
                mScriptHolders.erase(id);
            else
                mScriptHolders.insert(id);
        }
        return *entry.mScriptCopies;
    }

    std::vector<ActorState::ScriptCopy> ActorState::scriptCopies(FormId holder)
    {
        const std::lock_guard lock(mMutex);
        return scriptCopiesLocked(holder);
    }

    std::set<FormId> ActorState::scriptHolders() const
    {
        const std::lock_guard lock(mMutex);
        return mScriptHolders;
    }

    std::uint32_t ActorState::scriptOn(FormId id, FormId item)
    {
        const std::lock_guard lock(mMutex);
        scriptCopiesLocked(id);
        if (const Entry* change = find(known(id), item))
            for (const Stack& stack : change->mStacks)
                if (stack.mWorn)
                    return stack.mScript;
        const auto off = mTakenOff.find({ id, item });
        return off != mTakenOff.end() ? off->second : 0;
    }

    std::uint32_t ActorState::removals(FormId id) const
    {
        const std::lock_guard lock(mMutex);
        const auto found = mHolders.find(id);
        return found != mHolders.end() ? found->second.mRemovals : 0;
    }

    bool ActorState::takeScriptCopy(FormId id, FormId item, std::uint32_t script, Stack& taken)
    {
        const std::lock_guard lock(mMutex);
        Holder& entry = known(id);
        Entry* change = find(entry, item);
        if (change == nullptr || script == 0)
            return false;
        const auto copy = std::find_if(change->mStacks.begin(), change->mStacks.end(),
            [script](const Stack& stack) { return stack.mScript == script; });
        if (copy == change->mStacks.end())
            return false;
        taken = *copy;
        noteLeaves(id, item, *copy);
        change->mStacks.erase(copy);
        changeCount(entry, *change, -1);
        dropEmpty(entry, item);
        noteChange(id, item, -1);
        return true;
    }

    std::uint32_t ActorState::takeMoved(FormId item)
    {
        const std::lock_guard lock(mMutex);
        const auto found = mMoved.find(item);
        if (found == mMoved.end() || found->second.empty())
            return 0;
        const std::uint32_t number = found->second.front();
        found->second.erase(found->second.begin());
        return number;
    }

    std::uint32_t ActorState::giveMoved(FormId item)
    {
        const std::lock_guard lock(mMutex);
        std::vector<std::uint32_t>& moved = mMoved[item];
        moved.insert(moved.begin(), ++mLastScript);
        return moved.front();
    }

    std::vector<std::uint32_t> ActorState::takeGone()
    {
        const std::lock_guard lock(mMutex);
        return std::exchange(mGone, {});
    }

    void ActorState::noteChange(FormId holder, FormId item, int count, std::vector<std::uint32_t> scripts)
    {
        if (Holder& entry = mHolders[holder]; count < 0)
            ++entry.mRemovals;
        if (count != 0)
            scriptCopiesLocked(holder);
        constexpr std::size_t mostChanges = 4096;
        if (count != 0 && mChanges.size() < mostChanges)
            mChanges.push_back({ holder, item, count, std::move(scripts) });
        if (count != 0 && mChangeListener)
            mChangeListener(holder);
    }

    std::vector<ActorState::ItemChange> ActorState::takeChanges()
    {
        const std::lock_guard lock(mMutex);
        std::vector<ItemChange> changes;
        changes.swap(mChanges);
        for (const auto& [item, numbers] : mMoved)
            mGone.insert(mGone.end(), numbers.begin(), numbers.end());
        mMoved.clear();
        mTakenOff.clear();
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
        // 0x5BE31E: the exe kills nothing that 0x8BD700 guards (the command still succeeds)
        if (mKillGuard && mKillGuard(actor))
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

    void ActorState::setKillGuard(std::function<bool(FormId)> guard)
    {
        mKillGuard = std::move(guard);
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
                    const int removed = state.removeItemByScript(call.mReference, each, intArgument(call, 1));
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
                count += state.scriptItemCount(call.mReference, each);
            return count;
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
