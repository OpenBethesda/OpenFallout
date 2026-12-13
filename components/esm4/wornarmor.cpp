#include "wornarmor.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "levelled.hpp"

namespace ESM4
{
    namespace
    {
        // A chain of templates that is longer is a cycle or a mistake
        constexpr std::size_t maxTemplateDepth = 16;
        // A list that calculates for each item in its count is rolled once per item, and a list can hold lists that do
        // the same. The counts of the real records are a few at most; this many rolls in all, for one character, stop
        // a corrupt count of billions (or lists nested in lists with counts of thousands) from holding the game up,
        // and a list with dozens of entries has given every one of them long before.
        constexpr std::uint32_t maxRollsPerCharacter = 16384;
        // The most of a piece that a character is given (counts of nested lists multiply)
        constexpr std::uint64_t maxCopies = 0x7FFFFFFF;

        std::uint32_t multiply(std::uint64_t a, std::uint64_t b)
        {
            return static_cast<std::uint32_t>(std::min(a * b, maxCopies));
        }

        class ArmorCollector
        {
        public:
            ArmorCollector(const WornArmorSource& source, int level, LevelledRandom& random, WornArmorTrace* trace)
                : mSource(source)
                , mLevel(level)
                , mRandom(random)
                , mTrace(trace)
            {
            }

            void addEntry(ESM::FormId id, std::uint32_t count)
            {
                if (mTrace != nullptr)
                    ++mTrace->mItems;
                if (mSource.findArmor(id) != nullptr)
                {
                    if (mTrace != nullptr)
                        ++mTrace->mArmorListed;
                    add(id);
                }
                else if (mSource.findLevelledItem(id) != nullptr)
                {
                    if (mTrace != nullptr)
                        ++mTrace->mListsEntered;
                    expand(id, 0, count, 1);
                }
                else if (mTrace != nullptr)
                    ++mTrace->mOtherItems;
            }

            CharacterArmor take()
            {
                return CharacterArmor{ std::move(mArmor), std::move(mFromLists), std::move(mOtherFromLists) };
            }

        private:
            void add(ESM::FormId id)
            {
                const Armor* armor = mSource.findArmor(id);
                if (armor != nullptr && std::find(mArmor.begin(), mArmor.end(), armor) == mArmor.end())
                    mArmor.push_back(armor);
            }

            // A piece that a list gave: it is worn like any other, and carried as many times as the lists gave it
            void addFromList(ESM::FormId id, std::uint32_t copies)
            {
                add(id);
                const Armor* armor = mSource.findArmor(id);
                if (armor == nullptr)
                    return;
                const auto given = std::find_if(mFromLists.begin(), mFromLists.end(),
                    [armor](const ListedArmor& piece) { return piece.mArmor == armor; });
                if (given == mFromLists.end())
                    mFromLists.push_back({ armor, copies });
                else
                    given->mCount = multiply(1, std::uint64_t(given->mCount) + copies);
            }

            // A thing that is no armour that a list gave: carried as many times as the lists gave it
            void addOtherFromList(ESM::FormId id, std::uint32_t copies)
            {
                const auto given = std::find_if(mOtherFromLists.begin(), mOtherFromLists.end(),
                    [id](const ListedItem& item) { return item.mItem == id; });
                if (given == mOtherFromLists.end())
                    mOtherFromLists.push_back({ id, copies });
                else
                    given->mCount = multiply(1, std::uint64_t(given->mCount) + copies);
            }

            // Adds the list `count` times: a list that calculates for each item in its count gives a new roll for every
            // item, any other gives the same entries each time, which adds no armour that is not there already (but
            // as many copies of it). A list that uses all is rolled once, as the flag supersedes the other two. The
            // copies are those that the lists around this one multiply in.
            void expand(ESM::FormId listId, std::size_t depth, std::uint32_t count, std::uint32_t copies)
            {
                const LevelledItem* list = mSource.findLevelledItem(listId);
                if (list == nullptr)
                    return;
                if (depth >= maxLevelledDepth)
                {
                    if (mTrace != nullptr)
                        ++mTrace->mListsTooDeep;
                    return;
                }

                const std::uint32_t rolls
                    = list->calcEachItemInCount() && !list->useAll() ? std::max<std::uint32_t>(count, 1) : 1;
                const std::uint32_t perRoll = rolls > 1 ? copies : multiply(copies, std::max<std::uint32_t>(count, 1));
                for (std::uint32_t roll = 0; roll < rolls && mRollsLeft > 0; ++roll)
                    rollOnce(listId, *list, depth, perRoll);
            }

            // The chance in a hundred that the list gives nothing: the value of the global variable that the list
            // names with the fraction cut off, if the file has it, and otherwise the chance that the list holds
            int chanceNone(const LevelledItem& list)
            {
                if (list.mGlobal.isZeroOrUnset())
                    return list.chanceNone();
                const GlobalVariable* global = mSource.findGlobal(list.mGlobal);
                if (global == nullptr)
                    return list.chanceNone();
                if (mTrace != nullptr)
                    ++mTrace->mListsWithGlobalChance;
                return levelledChanceFromGlobal(global->mValue);
            }

            void rollOnce(ESM::FormId listId, const LevelledItem& list, std::size_t depth, std::uint32_t copies)
            {
                if (mRollsLeft == 0)
                    return;
                --mRollsLeft;
                LevelledRules rules;
                rules.mChanceNone = chanceNone(list);
                rules.mAllLevels = list.calcAllLvlLessThanPlayer();
                rules.mUseAll = list.useAll();
                std::vector<LevelledChoice> chosen;
                std::vector<LVLO> storage;
                switch (chooseLevelledEntries(levelledEntriesOf(listId, list.mLvlObject, storage), rules, mLevel, mRandom, chosen))
                {
                    case LevelledOutcome::EmptyByChance:
                        if (mTrace != nullptr)
                            ++mTrace->mListsEmptyByChance;
                        return;
                    case LevelledOutcome::EmptyByLevel:
                        if (mTrace != nullptr)
                            ++mTrace->mListsEmptyByLevel;
                        return;
                    case LevelledOutcome::Chosen:
                        break;
                }
                if (rules.mUseAll && mTrace != nullptr)
                    ++mTrace->mListsUsingAll;

                for (const LevelledChoice& entry : chosen)
                {
                    if (mSource.findArmor(entry.mItem) != nullptr)
                    {
                        if (mTrace != nullptr)
                            ++mTrace->mArmorFromLists;
                        addFromList(
                            entry.mItem, multiply(copies, static_cast<std::uint32_t>(std::max(entry.mCount, 1))));
                    }
                    else if (mSource.findLevelledItem(entry.mItem) != nullptr)
                        expand(entry.mItem, depth + 1, static_cast<std::uint32_t>(entry.mCount), copies);
                    else if (!entry.mItem.isZeroOrUnset())
                        addOtherFromList(
                            entry.mItem, multiply(copies, static_cast<std::uint32_t>(std::max(entry.mCount, 1))));
                }
            }

            const WornArmorSource& mSource;
            int mLevel;
            LevelledRandom& mRandom;
            WornArmorTrace* mTrace;
            std::uint32_t mRollsLeft = maxRollsPerCharacter;
            std::vector<const Armor*> mArmor;
            std::vector<ListedArmor> mFromLists;
            std::vector<ListedItem> mOtherFromLists;
        };
    }

    int actorLevel(const Npc& npc, int playerLevel)
    {
        if (!npc.mIsFONV)
            return playerLevel;
        return levelFromConfig(npc.mBaseConfig.fo3, playerLevel);
    }

    std::vector<const Npc*> templateChain(
        const WornArmorSource& source, const Npc& npc, int playerLevel, std::uint32_t seed, WornArmorTrace* trace,
        int levelMod)
    {
        LevelledRandom random(seed ^ 0x5851F42Dull);
        std::vector<const Npc*> chain{ &npc };
        while (chain.size() < maxTemplateDepth)
        {
            const Npc& current = *chain.back();
            if (current.mBaseTemplate.isZeroOrUnset())
                break;
            // A list in the place of a template is resolved for the level of the player: the level that the record
            // names is one it takes from its template anyway, and 1 in nearly all of the records of the real files
            const Npc* next = resolveLevelledRecord<Npc>([&source](ESM::FormId id) { return source.findNpc(id); },
                [&source](ESM::FormId id) { return source.findLevelledNpc(id); }, current.mBaseTemplate, playerLevel,
                random, trace != nullptr ? &trace->mTemplateListsEmpty : nullptr, 0, levelMod);
            if (next == nullptr || std::find(chain.begin(), chain.end(), next) != chain.end())
                break;
            chain.push_back(next);
        }
        return chain;
    }

    const Npc* templateOwner(const std::vector<const Npc*>& chain, std::uint16_t flag)
    {
        for (const Npc* npc : chain)
            if (!npc->takesFromTemplate(flag))
                return npc;
        return nullptr;
    }

    std::vector<const Armor*> wornArmor(const WornArmorSource& source, const Npc& character, int playerLevel,
        std::uint32_t seed, WornArmorTrace* trace, int levelMod, std::optional<std::uint32_t> listSeed)
    {
        return characterArmor(source, character, playerLevel, seed, trace, levelMod, listSeed).mArmor;
    }

    CharacterArmor characterArmor(const WornArmorSource& source, const Npc& character, int playerLevel,
        std::uint32_t seed, WornArmorTrace* trace, int levelMod, std::optional<std::uint32_t> listSeed)
    {
        if (trace != nullptr)
            ++trace->mCharacters;

        // The template is the one that the placement chose, whatever seed the lists of the inventory are rolled with
        const std::vector<const Npc*> chain = templateChain(source, character, playerLevel, seed, trace, levelMod);
        const Npc* inventoryOwner = templateOwner(chain, Npc::Template_UseInventory);
        if (inventoryOwner == nullptr)
        {
            if (trace != nullptr)
                ++trace->mNoInventory;
            return {};
        }
        if (trace != nullptr && inventoryOwner != &character)
            ++trace->mInventoryFromTemplate;

        // The level of a character is the one of the record that has its stats
        const Npc* statsOwner = templateOwner(chain, Npc::Template_UseStats);
        const int level = actorLevel(statsOwner != nullptr ? *statsOwner : character, playerLevel);

        return inventoryArmor(source, inventoryOwner->mInventory, level, listSeed.value_or(seed), trace);
    }

    CharacterArmor inventoryArmor(const WornArmorSource& source, const std::vector<InventoryItem>& inventory, int level,
        std::uint32_t seed, WornArmorTrace* trace)
    {
        LevelledRandom random(seed);
        ArmorCollector collector(source, level, random, trace);
        for (const InventoryItem& item : inventory)
            collector.addEntry(ESM::FormId::fromUint32(item.item), item.count);
        return collector.take();
    }

    WornPieces wornPieces(const std::vector<const Armor*>& armor, bool isFemale)
    {
        WornPieces worn;
        for (const Armor* piece : armor)
        {
            if (piece == nullptr)
                continue;
            const std::uint32_t slots = piece->mArmorFlags & bipedSlotMask;
            const bool female = isFemale && !piece->mModelFemale.empty();
            const ESM::Path& model = female ? piece->mModelFemale : piece->mModelMale;
            if (slots == 0)
                ++worn.mWithoutSlots;
            else if (model.empty())
                ++worn.mWithoutModel;
            else if ((slots & worn.mCovered) != 0)
                ++worn.mOverlapping;
            else
            {
                worn.mCovered |= slots;
                worn.mPieces.push_back(
                    { piece, &model, slots, female ? piece->mModelFlagsFemale : piece->mModelFlagsMale });
            }
        }
        return worn;
    }
}
