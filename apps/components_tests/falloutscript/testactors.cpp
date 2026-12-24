#include "scriptbuilder.hpp"

#include <components/falloutscript/actors.hpp>
#include <components/falloutscript/actorvalues.hpp>
#include <components/falloutscript/equipment.hpp>
#include <components/falloutscript/formlists.hpp>
#include <components/falloutscript/objects.hpp>
#include <components/falloutscript/playerprogress.hpp>
#include <components/falloutscript/savecharacters.hpp>
#include <components/falloutscript/savestate.hpp>
#include <components/falloutscript/vanillacommands.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <utility>
#include <vector>

namespace
{
    using namespace testing;
    using namespace FalloutScriptTest;
    using FalloutScript::ActorState;
    using FalloutScript::FormId;
    using FalloutScript::ObjectScripts;
    namespace BlockType = FalloutScript::BlockType;

    constexpr FormId guard = 0x01000100;
    constexpr FormId crate = 0x01000101;
    constexpr FormId player = 0x01000014;
    constexpr FormId scriptOfGuards = 0x01002000;
    constexpr FormId caps = 0x0100F001;
    constexpr FormId stimpak = 0x0100F002;
    constexpr FormId ncr = 0x01004000;
    constexpr FormId legion = 0x01004001;

    constexpr std::uint32_t integerVariable = 1;

    // The codes of the commands in the table of the games
    constexpr std::uint16_t OpAddItem = 0x1002;
    constexpr std::uint16_t OpGetDead = 0x102E;
    constexpr std::uint16_t OpGetDeadCount = 0x1054;
    constexpr std::uint16_t OpGetHealthPercentage = 0x11AF;
    constexpr std::uint16_t OpGetItemCount = 0x102F;
    constexpr std::uint16_t OpGetInFaction = 0x1047;
    constexpr std::uint16_t OpGetFactionRank = 0x1049;
    constexpr std::uint16_t OpRemoveItem = 0x1052;
    constexpr std::uint16_t OpRemoveAllItems = 0x10AD;
    constexpr std::uint16_t OpDuplicateAllItems = 0x114B;
    constexpr std::uint16_t OpSetFactionRank = 0x1089;
    constexpr std::uint16_t OpKillActor = 0x108B;
    constexpr std::uint16_t OpResurrectActor = 0x108C;
    constexpr std::uint16_t OpAddToFaction = 0x117F;
    constexpr std::uint16_t OpRemoveFromFaction = 0x1180;

    class FakeRecords : public FalloutScript::ActorRecords, public FalloutScript::ItemRecords
    {
    public:
        // (no item is anything that can be worn: RemoveAllItems moves them all)
        bool itemInfo(FormId, FalloutScript::ItemInfo&) override { return false; }

        std::map<FormId, std::vector<std::pair<FormId, int>>> mItems;
        std::map<FormId, std::vector<std::pair<FormId, int>>> mGiven; // by levelled lists
        std::map<FormId, std::vector<std::pair<FormId, int>>> mFactions;
        std::set<FormId> mUnknown;
        std::set<FormId> mStartDead;
        std::map<FormId, FormId> mBases;
        std::set<FormId> mNonHolders;
        std::set<FormId> mQuestItems;
        std::set<FormId> mNonPlayable;
        std::set<FormId> mNotBound;
        std::set<FormId> mScripted;
        int mItemQuestions = 0;

        bool hasScript(FormId item) override { return mScripted.count(item) != 0; }
        bool holdsItems(FormId holder) override { return mNonHolders.count(holder) == 0; }
        bool hasQuestItemFlag(FormId item) override { return mQuestItems.count(item) != 0; }
        bool isNonPlayable(FormId item) override { return mNonPlayable.count(item) != 0; }
        bool isPlayer(FormId reference) override { return reference == player; }
        bool isBoundObject(FormId form) override { return mNotBound.count(form) == 0; }

        bool initiallyDead(FormId actor, bool& dead) override
        {
            if (mUnknown.count(actor) != 0)
                return false;
            dead = mStartDead.count(actor) != 0;
            return true;
        }

        bool baseFormOf(FormId reference, FormId& base) override
        {
            const auto found = mBases.find(reference);
            if (found == mBases.end())
                return false;
            base = found->second;
            return true;
        }

        bool initialItems(FormId holder, std::vector<std::pair<FormId, int>>& items) override
        {
            ++mItemQuestions;
            if (mUnknown.count(holder) != 0)
                return false;
            items = mItems[holder];
            return true;
        }

        bool containerItems(FormId holder, std::vector<std::pair<FormId, int>>& items,
            std::vector<std::pair<FormId, int>>& given) override
        {
            given = mGiven[holder];
            return initialItems(holder, items);
        }

        bool initialFactions(FormId actor, std::vector<std::pair<FormId, int>>& factions) override
        {
            if (mUnknown.count(actor) != 0)
                return false;
            factions = mFactions[actor];
            return true;
        }
    };

    struct Runner
    {
        FalloutScript::CommandTable mCommands = FalloutScript::vanillaCommands(FalloutScript::Game::NewVegas);
        TestHost mHost;
        FalloutScript::Interpreter mInterpreter{ mHost, mCommands };
        std::map<FormId, ESM4::Script> mScripts;
        ObjectScripts mObjects{ mInterpreter, [this](FormId id) -> const ESM4::Script* {
                                   const auto found = mScripts.find(id);
                                   return found == mScripts.end() ? nullptr : &found->second;
                               } };
        FakeRecords mRecords;
        ActorState mState{ mRecords };
        FalloutScript::Equipment mEquipment{ mRecords, mState };
        FalloutScript::ActorValues mValues;
        FalloutScript::PlayerProgress mProgress;

        Runner()
        {
            FalloutScript::addActorCommands(mInterpreter, mState);
            FalloutScript::addEquipmentCommands(mInterpreter, mEquipment);
            // The commands about the health of a character
            FalloutScript::addActorValueCommands(mInterpreter, mValues, mState, mProgress);
        }

        void run(const ScriptBuilder& builder)
        {
            ESM4::Script& record = mScripts[scriptOfGuards];
            record.mId = ESM::FormId::fromUint32(scriptOfGuards);
            record.mScript = builder.definition();
            mObjects.add(guard, scriptOfGuards);
            mObjects.trigger(guard, BlockType::OnActivate);
        }

        double variable(std::uint32_t index)
        {
            FalloutScript::Instance* instance = mObjects.instance(guard);
            return instance != nullptr ? instance->variable(index) : -1;
        }
    };

    Bytes itemArgs(std::uint16_t item, std::int32_t count)
    {
        return arguments(2).add(refArg(item)).add(intArg(count));
    }

    TEST(FalloutScriptActorStateTest, the_entries_of_a_record_are_summed_with_their_signs_and_count_by_size)
    {
        // FalloutNV.exe 0x4C8F30: a signed sum per form (0x482A90), then its absolute value (0x4C8F6F-0x4C8F7B)
        FakeRecords records;
        records.mItems[guard] = { { caps, -3 }, { stimpak, 2 }, { stimpak, -5 }, { caps, 0 } };
        ActorState state(records);
        EXPECT_EQ(state.itemCount(guard, caps), 3);
        EXPECT_EQ(state.itemCount(guard, stimpak), 3);
    }

    TEST(FalloutScriptActorStateTest, a_holder_has_what_its_record_holds_until_a_script_changes_it)
    {
        FakeRecords records;
        records.mItems[guard] = { { caps, 40 }, { stimpak, 2 } };
        ActorState state(records);

        EXPECT_EQ(state.itemCount(guard, caps), 40);
        state.addItem(guard, caps, 10);
        // The record is not read again
        records.mItems[guard] = { { caps, 1 } };
        EXPECT_EQ(state.itemCount(guard, caps), 50);
        EXPECT_EQ(state.itemCount(guard, stimpak), 2);
        EXPECT_EQ(state.itemCount(crate, caps), 0);
    }

    TEST(FalloutScriptActorStateTest, removing_more_than_is_held_takes_what_there_is)
    {
        FakeRecords records;
        ActorState state(records);
        state.addItem(player, caps, 5);

        EXPECT_EQ(state.removeItem(player, caps, 3), 3);
        EXPECT_EQ(state.removeItem(player, caps, 10), 2);
        EXPECT_EQ(state.itemCount(player, caps), 0);
        EXPECT_EQ(state.removeItem(player, caps, 1), 0);
    }

    TEST(FalloutScriptActorStateTest, copies_are_at_full_condition_unless_they_were_given_less)
    {
        FakeRecords records;
        records.mItems[guard] = { { stimpak, 2 } };
        ActorState state(records);
        EXPECT_THAT(
            state.conditions(guard, stimpak), ElementsAre(Field(&ActorState::ConditionStack::mCondition, 1000)));
        state.addItem(guard, stimpak, 3, 400);
        state.addItem(guard, stimpak, 1, 750);
        EXPECT_EQ(state.itemCount(guard, stimpak), 6);
        const std::vector<ActorState::ConditionStack> stacks = state.conditions(guard, stimpak);
        ASSERT_EQ(stacks.size(), 3u);
        // The best first
        EXPECT_EQ(stacks[0].mCondition, 1000);
        EXPECT_EQ(stacks[0].mCount, 2);
        EXPECT_EQ(stacks[1].mCondition, 750);
        EXPECT_EQ(stacks[1].mCount, 1);
        EXPECT_EQ(stacks[2].mCondition, 400);
        EXPECT_EQ(stacks[2].mCount, 3);
        // More than full is full
        state.addItem(guard, stimpak, 1, 5000);
        EXPECT_EQ(state.conditions(guard, stimpak).front().mCount, 3);
    }

    TEST(FalloutScriptActorStateTest, removing_without_a_condition_takes_the_full_copies_first_and_then_the_best)
    {
        FakeRecords records;
        ActorState state(records);
        state.addItem(player, stimpak, 1);
        state.addItem(player, stimpak, 2, 300);
        state.addItem(player, stimpak, 1, 600);
        EXPECT_EQ(state.removeItem(player, stimpak, 2), 2);
        // The full copy and the one at 600 are gone
        const std::vector<ActorState::ConditionStack> stacks = state.conditions(player, stimpak);
        ASSERT_EQ(stacks.size(), 1u);
        EXPECT_EQ(stacks[0].mCondition, 300);
        EXPECT_EQ(stacks[0].mCount, 2);
        EXPECT_EQ(state.removeItem(player, stimpak, 5), 2);
        EXPECT_TRUE(state.conditions(player, stimpak).empty());
    }

    TEST(FalloutScriptActorStateTest, a_copy_is_taken_by_its_condition)
    {
        FakeRecords records;
        ActorState state(records);
        state.addItem(player, stimpak, 2);
        state.addItem(player, stimpak, 2, 300);
        EXPECT_EQ(state.removeItem(player, stimpak, 5, 300), 2);
        EXPECT_EQ(state.itemCount(player, stimpak), 2);
        // None of that condition are left
        EXPECT_EQ(state.removeItem(player, stimpak, 1, 300), 0);
        EXPECT_EQ(state.removeItem(player, stimpak, 1, 1000), 1);
        EXPECT_EQ(state.itemCount(player, stimpak), 1);
        EXPECT_EQ(state.removeItem(player, stimpak, 1, 999), 0);
    }

    TEST(FalloutScriptActorStateTest, copies_with_other_mods_are_stacks_of_their_own)
    {
        FakeRecords records;
        ActorState state(records);
        state.addItem(player, stimpak, 3);
        // One copy of full condition gets the mod of the first slot, another at 600 the mods of two slots
        EXPECT_EQ(state.setCopy(player, stimpak, 1000, 0, 1000, 1), 1);
        EXPECT_EQ(state.setCopy(player, stimpak, 1000, 0, 600, 3), 1);
        EXPECT_EQ(state.itemCount(player, stimpak), 3);
        const std::vector<ActorState::ConditionStack> stacks = state.conditions(player, stimpak);
        ASSERT_EQ(stacks.size(), 3u);
        // The best condition first, and of one condition the copy with fewer mods
        EXPECT_EQ(stacks[0].mCondition, 1000);
        EXPECT_EQ(stacks[0].mMods, 0);
        EXPECT_EQ(stacks[1].mCondition, 1000);
        EXPECT_EQ(stacks[1].mMods, 1);
        EXPECT_EQ(stacks[2].mCondition, 600);
        EXPECT_EQ(stacks[2].mMods, 3);
        EXPECT_EQ(stacks[2].copy(), ActorState::allMods == 7 ? (600 | (3 << 10)) : 0);
    }

    TEST(FalloutScriptActorStateTest, a_copy_with_mods_is_taken_by_its_mods)
    {
        FakeRecords records;
        ActorState state(records);
        state.addItem(player, stimpak, 2);
        state.addItem(player, stimpak, 1, 1000, 2);
        // The plain copies and the modded one are not the same copy
        EXPECT_EQ(state.removeItem(player, stimpak, 5, 1000, 4), 0);
        EXPECT_EQ(state.removeItem(player, stimpak, 5, 1000, 2), 1);
        EXPECT_EQ(state.itemCount(player, stimpak), 2);
        EXPECT_EQ(state.removeItem(player, stimpak, 5, 1000), 2);
        EXPECT_TRUE(state.conditions(player, stimpak).empty());
    }

    TEST(FalloutScriptActorStateTest, removing_without_a_copy_takes_the_ones_with_mods_last)
    {
        FakeRecords records;
        ActorState state(records);
        state.addItem(player, stimpak, 1, 1000, 1);
        state.addItem(player, stimpak, 1, 900);
        state.addItem(player, stimpak, 1);
        EXPECT_EQ(state.removeItem(player, stimpak, 2), 2);
        const std::vector<ActorState::ConditionStack> stacks = state.conditions(player, stimpak);
        ASSERT_EQ(stacks.size(), 1u);
        EXPECT_EQ(stacks[0].mMods, 1);
    }

    TEST(FalloutScriptActorStateTest, a_copy_with_mods_wears_and_is_mended_and_keeps_its_mods)
    {
        FakeRecords records;
        ActorState state(records);
        state.addItem(player, stimpak, 1, 1000, 5);
        EXPECT_EQ(state.setCondition(player, stimpak, 1000, 800, 1, 5), 1);
        const std::vector<ActorState::ConditionStack> stacks = state.conditions(player, stimpak);
        ASSERT_EQ(stacks.size(), 1u);
        EXPECT_EQ(stacks[0].mCondition, 800);
        EXPECT_EQ(stacks[0].mMods, 5);
        // The same condition without the mods is another copy, and none is there
        EXPECT_EQ(state.setCondition(player, stimpak, 800, 700), 0);
    }

    TEST(FalloutScriptActorStateTest, copies_wear_and_are_mended_without_changing_how_many_there_are)
    {
        FakeRecords records;
        ActorState state(records);
        state.addItem(player, stimpak, 3);
        EXPECT_EQ(state.setCondition(player, stimpak, 1000, 900), 1);
        EXPECT_EQ(state.setCondition(player, stimpak, 900, 850), 1);
        EXPECT_EQ(state.itemCount(player, stimpak), 3);
        const std::vector<ActorState::ConditionStack> stacks = state.conditions(player, stimpak);
        ASSERT_EQ(stacks.size(), 2u);
        EXPECT_EQ(stacks[0].mCount, 2);
        EXPECT_EQ(stacks[1].mCondition, 850);
        // A copy that is not there to wear, and one that is already at the condition, change nothing
        EXPECT_EQ(state.setCondition(player, stimpak, 700, 600), 0);
        EXPECT_EQ(state.setCondition(player, stimpak, 850, 850), 0);
        // Mending takes it back to full, and more than there are is what there are
        EXPECT_EQ(state.setCondition(player, stimpak, 850, 1000, 4), 1);
        EXPECT_EQ(state.conditions(player, stimpak).size(), 1u);
        EXPECT_EQ(state.setCondition(player, stimpak, 1000, 0, 9), 3);
        EXPECT_EQ(state.conditions(player, stimpak).front().mCondition, 0);
    }

    TEST(FalloutScriptActorStateTest, a_new_game_forgets_the_condition_of_the_copies)
    {
        FakeRecords records;
        ActorState state(records);
        state.addItem(player, stimpak, 2, 100);
        state.clear();
        state.addItem(player, stimpak, 2);
        EXPECT_EQ(state.conditions(player, stimpak).size(), 1u);
        EXPECT_EQ(state.conditions(player, stimpak).front().mCondition, 1000);
    }

    TEST(FalloutScriptActorStateTest, worn_copies_a_holder_does_not_have_before_its_record_is_read_count_for_nothing)
    {
        FakeRecords records;
        records.mUnknown.insert(crate);
        records.mItems[crate] = { { stimpak, 1 } };
        ActorState state(records);
        state.addItem(crate, stimpak, 2, 200);
        EXPECT_EQ(state.itemCount(crate, stimpak), 2);
        records.mUnknown.clear();
        // The record adds its copy, at full condition
        EXPECT_EQ(state.itemCount(crate, stimpak), 3);
        const std::vector<ActorState::ConditionStack> stacks = state.conditions(crate, stimpak);
        ASSERT_EQ(stacks.size(), 2u);
        EXPECT_EQ(stacks[0].mCount, 1);
        EXPECT_EQ(stacks[1].mCondition, 200);
        EXPECT_EQ(stacks[1].mCount, 2);
    }

    // NV 0x482A90, 0x4C94F0: the base container's items keep their place, what the levelled lists gave comes after
    TEST(FalloutScriptActorStateTest, the_items_of_the_base_container_come_first_and_keep_their_place)
    {
        FakeRecords records;
        records.mItems[crate] = { { stimpak, 2 }, { caps, 5 }, { stimpak, 1 } };
        records.mGiven[crate] = { { ncr, 1 }, { caps, 1 } };
        ActorState state(records);
        std::vector<std::pair<FormId, int>> items;
        ASSERT_TRUE(state.items(crate, items));
        EXPECT_EQ(items, (std::vector<std::pair<FormId, int>>{ { stimpak, 3 }, { caps, 6 }, { ncr, 1 } }));
        EXPECT_EQ(state.removeItem(crate, stimpak, 3), 3);
        state.addItem(crate, stimpak, 1);
        ASSERT_TRUE(state.items(crate, items));
        EXPECT_EQ(items, (std::vector<std::pair<FormId, int>>{ { stimpak, 1 }, { caps, 6 }, { ncr, 1 } }));
    }

    TEST(FalloutScriptActorStateTest, taking_items_takes_all_of_them_or_none)
    {
        FakeRecords records;
        ActorState state(records);
        state.addItem(player, caps, 5);
        state.addItem(player, stimpak, 1);

        // One of the two is short: nothing is taken
        EXPECT_FALSE(state.takeItems(player, { { caps, 3 }, { stimpak, 2 } }));
        EXPECT_EQ(state.itemCount(player, caps), 5);
        EXPECT_EQ(state.itemCount(player, stimpak), 1);
        // The same item named twice counts both times
        EXPECT_FALSE(state.takeItems(player, { { caps, 3 }, { caps, 3 } }));
        EXPECT_EQ(state.itemCount(player, caps), 5);
        EXPECT_TRUE(state.takeItems(player, { { caps, 3 }, { caps, 2 }, { stimpak, 1 } }));
        EXPECT_EQ(state.itemCount(player, caps), 0);
        EXPECT_EQ(state.itemCount(player, stimpak), 0);
        // Nothing to take is taken
        EXPECT_TRUE(state.takeItems(player, {}));
    }

    TEST(FalloutScriptActorStateTest, a_count_that_is_not_positive_changes_nothing)
    {
        FakeRecords records;
        ActorState state(records);
        state.addItem(player, caps, 5);

        state.addItem(player, caps, 0);
        state.addItem(player, caps, -3);
        EXPECT_EQ(state.removeItem(player, caps, -2), 0);
        EXPECT_EQ(state.itemCount(player, caps), 5);
    }

    TEST(FalloutScriptActorStateTest, a_count_does_not_overflow)
    {
        FakeRecords records;
        ActorState state(records);
        state.addItem(player, caps, 2147483647);
        state.addItem(player, caps, 100);

        EXPECT_EQ(state.itemCount(player, caps), 2147483647);
    }

    TEST(FalloutScriptActorStateTest, a_holder_the_records_can_not_tell_is_asked_again)
    {
        FakeRecords records;
        records.mUnknown.insert(guard);
        records.mItems[guard] = { { caps, 40 } };
        ActorState state(records);

        EXPECT_EQ(state.itemCount(guard, caps), 0);
        state.addItem(guard, stimpak, 1);

        records.mUnknown.clear();
        EXPECT_EQ(state.itemCount(guard, caps), 40);
        EXPECT_EQ(state.itemCount(guard, stimpak), 1);
        const int questions = records.mItemQuestions;
        EXPECT_EQ(state.itemCount(guard, caps), 40);
        EXPECT_EQ(records.mItemQuestions, questions);
    }

    TEST(FalloutScriptActorStateTest, a_removal_made_before_the_records_can_be_read_is_made_to_what_they_say)
    {
        FakeRecords records;
        records.mUnknown.insert(guard);
        records.mItems[guard] = { { caps, 40 }, { stimpak, 2 } };
        ActorState state(records);

        // Counted from nothing until the records can be read
        state.addItem(guard, ncr, 3);
        EXPECT_EQ(state.removeItem(guard, ncr, 2), 2);
        EXPECT_EQ(state.removeItem(guard, caps, 15), 0);
        EXPECT_EQ(state.itemCount(guard, ncr), 1);
        EXPECT_EQ(state.itemCount(guard, caps), 0);
        state.removeItem(guard, stimpak, 5);
        state.addItem(guard, stimpak, 1);

        records.mUnknown.clear();
        EXPECT_EQ(state.itemCount(guard, caps), 25);
        // Five taken from two leave none, and the one added after that is the only one
        EXPECT_EQ(state.itemCount(guard, stimpak), 1);
        EXPECT_EQ(state.itemCount(guard, ncr), 1);
    }

    TEST(FalloutScriptActorStateTest, changes_made_before_the_records_can_be_read_keep_their_order)
    {
        FakeRecords records;
        records.mUnknown.insert(guard);
        records.mUnknown.insert(crate);
        records.mItems[guard] = { { caps, 4 } };
        records.mItems[crate] = { { caps, 4 } };
        ActorState state(records);

        state.removeItem(guard, caps, 10);
        state.addItem(guard, caps, 5);
        state.addItem(crate, caps, 5);
        state.removeItem(crate, caps, 3);
        state.addItem(crate, caps, 10);

        records.mUnknown.clear();
        // The count does not go below 0 in the middle of the changes: 4 - 10 is 0, and 0 + 5 is 5
        EXPECT_EQ(state.itemCount(guard, caps), 5);
        // 4 + 5 - 3 + 10
        EXPECT_EQ(state.itemCount(crate, caps), 16);
    }

    TEST(FalloutScriptActorStateTest, changes_that_never_end_are_still_numbers)
    {
        FakeRecords records;
        records.mUnknown.insert(guard);
        records.mItems[guard] = { { caps, 7 } };
        ActorState state(records);

        for (int i = 0; i < 100; ++i)
            state.addItem(guard, caps, 2147483647);
        state.removeItem(guard, caps, 5);

        records.mUnknown.clear();
        EXPECT_EQ(state.itemCount(guard, caps), 2147483647 - 5);
    }

    TEST(FalloutScriptActorStateTest, a_faction_left_before_the_records_can_be_read_stays_left)
    {
        FakeRecords records;
        records.mUnknown.insert(guard);
        records.mFactions[guard] = { { ncr, 3 }, { legion, 1 } };
        ActorState state(records);

        state.removeFromFaction(guard, ncr);
        state.setFactionRank(guard, legion, -1);
        state.setFactionRank(guard, caps, 2);
        EXPECT_EQ(state.factionRank(guard, ncr), -1);
        EXPECT_EQ(state.factionRank(guard, caps), 2);

        records.mUnknown.clear();
        EXPECT_EQ(state.factionRank(guard, ncr), -1);
        EXPECT_EQ(state.factionRank(guard, legion), -1);
        EXPECT_EQ(state.factionRank(guard, caps), 2);
    }

    TEST(FalloutScriptActorStateTest, an_actor_is_dead_until_it_is_brought_back)
    {
        FakeRecords records;
        ActorState state(records);

        EXPECT_TRUE(state.setDead(guard, true));
        EXPECT_TRUE(state.isDead(guard));
        EXPECT_FALSE(state.isDead(crate));
        // Only the call that kills an actor that is alive says so
        EXPECT_FALSE(state.setDead(guard, true));
        EXPECT_TRUE(state.setDead(guard, false));
        EXPECT_FALSE(state.setDead(guard, false));
        EXPECT_FALSE(state.isDead(guard));
        EXPECT_FALSE(state.setDead(0, true));
        EXPECT_FALSE(state.isDead(0));
    }

    TEST(FalloutScriptActorStateTest, the_killing_blow_is_kept_with_the_death)
    {
        FakeRecords records;
        ActorState state(records);

        EXPECT_EQ(state.killingLimb(guard), -1);
        state.setDead(guard, true, 0x01000200, 3);
        EXPECT_EQ(state.killingLimb(guard), 3);
        // Back to life, the blow is forgotten, and a death that no blow caused has none
        state.setDead(guard, false);
        EXPECT_EQ(state.killingLimb(guard), -1);
        state.setDead(guard, true);
        EXPECT_EQ(state.killingLimb(guard), -1);
    }

    TEST(FalloutScriptActorStateTest, the_host_is_told_of_a_death_as_it_happens_and_once)
    {
        FakeRecords records;
        ActorState state(records);
        std::vector<FormId> told;
        bool deadWhenTold = false;
        state.setDeathListener([&](FormId actor) {
            told.push_back(actor);
            // The state can be asked from the listener: no lock is held
            deadWhenTold = state.isDead(actor);
        });

        state.setDead(guard, true);
        EXPECT_THAT(told, ElementsAre(guard));
        EXPECT_TRUE(deadWhenTold);
        // Nothing changed, nothing is told; neither is a revival
        state.setDead(guard, true);
        state.setDead(guard, false);
        EXPECT_THAT(told, ElementsAre(guard));
        // A death after the revival is a new one, and so many deaths between two frames are all told
        state.setDead(guard, true);
        for (FormId actor = 0x01001000; actor < 0x01001000 + 1100; ++actor)
            state.setDead(actor, true);
        EXPECT_EQ(told.size(), 2u + 1100u);
    }

    TEST(FalloutScriptActorStateTest, a_held_transition_lets_its_holder_mark_a_death_and_stops_the_others)
    {
        FakeRecords records;
        ActorState state(records);
        std::vector<FormId> told;
        state.setDeathListener([&](FormId actor) { told.push_back(actor); });

        std::atomic<bool> killed = false;
        std::thread other;
        {
            const auto held = state.holdTransitions();
            // The holder may take the lock again by marking a death itself
            state.setDead(guard, true);
            other = std::thread([&] {
                state.setDead(crate, true);
                killed = true;
            });
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            EXPECT_FALSE(killed);
            EXPECT_FALSE(state.isDead(crate));
        }
        other.join();
        EXPECT_TRUE(killed);
        EXPECT_TRUE(state.isDead(crate));
        EXPECT_THAT(told, ElementsAre(guard, crate));
    }

    TEST(FalloutScriptActorStateTest, a_revival_waits_for_the_cleanup_of_the_death)
    {
        FakeRecords records;
        ActorState state(records);
        std::mutex mutex;
        std::condition_variable changed;
        bool inListener = false;
        bool release = false;
        bool revived = false;
        state.setDeathListener([&](FormId) {
            std::unique_lock lock(mutex);
            inListener = true;
            changed.notify_all();
            // Nobody gets out before the test says so (or the test is lost)
            changed.wait_for(lock, std::chrono::seconds(5), [&] { return release; });
        });

        std::thread killer([&] { state.setDead(guard, true); });
        {
            std::unique_lock lock(mutex);
            ASSERT_TRUE(changed.wait_for(lock, std::chrono::seconds(5), [&] { return inListener; }));
        }
        // The actor is dead as soon as the state changed; the revival has to wait for the listener to end
        EXPECT_TRUE(state.isDead(guard));
        std::thread reviver([&] {
            state.setDead(guard, false);
            const std::lock_guard lock(mutex);
            revived = true;
            changed.notify_all();
        });
        {
            std::unique_lock lock(mutex);
            EXPECT_FALSE(changed.wait_for(lock, std::chrono::milliseconds(100), [&] { return revived; }));
            release = true;
            changed.notify_all();
        }
        killer.join();
        reviver.join();
        EXPECT_TRUE(revived);
        EXPECT_FALSE(state.isDead(guard));
    }

    TEST(FalloutScriptActorStateTest, a_character_falls_only_when_the_host_says_so)
    {
        FakeRecords records;
        ActorState state(records);
        EXPECT_FALSE(state.falls(guard));
        state.setFallHandler([](FormId actor) { return actor == guard; });
        EXPECT_TRUE(state.falls(guard));
        EXPECT_FALSE(state.falls(guard + 1));
        EXPECT_FALSE(state.falls(0));
    }

    TEST(FalloutScriptActorStateTest, kill_leaves_an_actor_that_the_guard_keeps_and_asks_nothing_else)
    {
        FakeRecords records;
        ActorState state(records);
        bool asked = false;
        state.setFallHandler([&](FormId) {
            asked = true;
            return false;
        });
        // 0x8BD700: invulnerable, a ghost or a child
        state.setKillGuard([](FormId actor) { return actor == guard; });
        EXPECT_FALSE(state.kill(guard));
        EXPECT_FALSE(state.isDead(guard));
        EXPECT_FALSE(asked);
        EXPECT_TRUE(state.kill(guard + 1));
        EXPECT_TRUE(state.isDead(guard + 1));
    }

    TEST(FalloutScriptActorStateTest, a_new_game_forgets_the_killing_blows_of_the_old_one)
    {
        FakeRecords records;
        ActorState state(records);

        state.setDead(guard, true, 0x01000200, 3);
        state.clear();
        EXPECT_FALSE(state.isDead(guard));
        // The same form dies again, by a script: it has no part of the body that a blow struck
        state.setDead(guard, true);
        EXPECT_EQ(state.killingLimb(guard), -1);
    }

    // FalloutNV.exe 0x89ECAE: the count goes up when one dies and stays when it comes back to life
    TEST(FalloutScriptActorStateTest, the_dead_are_counted_by_the_form_they_were_made_from)
    {
        FakeRecords records;
        constexpr FormId raider = 0x0100A000;
        constexpr FormId other = 0x0100A001;
        records.mBases
            = { { 0x01000201, raider }, { 0x01000202, raider }, { 0x01000203, raider }, { 0x01000204, other } };
        ActorState state(records);

        EXPECT_EQ(state.deadCount(raider), 0);
        state.setDead(0x01000201, true);
        state.setDead(0x01000202, true);
        state.setDead(0x01000204, true);
        // a reference the records can not tell is not counted
        state.setDead(0x01000299, true);
        EXPECT_EQ(state.deadCount(raider), 2);
        EXPECT_EQ(state.deadCount(other), 1);
        state.setDead(0x01000201, false);
        EXPECT_EQ(state.deadCount(raider), 2);
        state.setDead(0x01000201, true);
        EXPECT_EQ(state.deadCount(raider), 3);
    }

    TEST(FalloutScriptActorStateTest, factions_come_from_the_record_and_scripts_change_them)
    {
        FakeRecords records;
        records.mFactions[guard] = { { ncr, 2 } };
        ActorState state(records);

        EXPECT_EQ(state.factionRank(guard, ncr), 2);
        EXPECT_EQ(state.factionRank(guard, legion), -1);
        state.setFactionRank(guard, legion, 0);
        state.setFactionRank(guard, ncr, 4);
        EXPECT_EQ(state.factionRank(guard, legion), 0);
        EXPECT_EQ(state.factionRank(guard, ncr), 4);
        state.removeFromFaction(guard, ncr);
        EXPECT_EQ(state.factionRank(guard, ncr), -1);
        state.setFactionRank(guard, legion, -1);
        EXPECT_EQ(state.factionRank(guard, legion), -1);
    }

    TEST(FalloutScriptActorStateTest, resetting_an_inventory_that_was_not_known_yet_takes_back_what_was_added)
    {
        FakeRecords records;
        records.mUnknown.insert(guard);
        ActorState state(records);

        state.addItem(guard, stimpak, 7);
        ASSERT_THAT(state.takeChanges(), ElementsAre(Field(&ActorState::ItemChange::mCount, 7)));

        state.resetItems(guard);

        const std::vector<ActorState::ItemChange> changes = state.takeChanges();
        ASSERT_EQ(changes.size(), 1u);
        EXPECT_EQ(changes[0].mHolder, guard);
        EXPECT_EQ(changes[0].mItem, stimpak);
        EXPECT_EQ(changes[0].mCount, -7);
    }

    TEST(FalloutScriptActorStateTest, each_copy_of_an_item_with_a_script_has_a_number_that_goes_with_it)
    {
        FakeRecords records;
        records.mScripted = { stimpak };
        records.mItems[guard] = { { caps, 40 }, { stimpak, 2 } };
        records.mItems[crate] = {};
        ActorState state(records);

        // What the record gives gets its numbers when they are asked for, and no event
        const std::vector<ActorState::ScriptCopy> first = state.scriptCopies(guard);
        ASSERT_EQ(first.size(), 2u);
        EXPECT_NE(first[0].mScript, first[1].mScript);
        EXPECT_THAT(state.scriptHolders(), ElementsAre(guard));
        EXPECT_THAT(state.takeChanges(), IsEmpty());

        state.addItem(guard, stimpak, 2);
        const std::vector<ActorState::ItemChange> added = state.takeChanges();
        ASSERT_EQ(added.size(), 1u);
        ASSERT_EQ(added[0].mScripts.size(), 2u);
        EXPECT_EQ(state.itemCount(guard, stimpak), 4);
        EXPECT_EQ(state.scriptCopies(guard).size(), 4u);

        // One that is taken and given to another keeps its number
        ActorState::Stack taken;
        const std::uint32_t before = state.removals(guard);
        ASSERT_TRUE(state.takeScriptCopy(guard, stimpak, added[0].mScripts[1], taken));
        EXPECT_FALSE(state.takeScriptCopy(guard, stimpak, added[0].mScripts[1], taken));
        EXPECT_NE(state.removals(guard), before);
        state.addItem(crate, stimpak, 1);
        ASSERT_EQ(state.scriptCopies(crate).size(), 1u);
        EXPECT_EQ(state.scriptCopies(crate)[0].mScript, added[0].mScripts[1]);
        EXPECT_THAT(state.scriptHolders(), ElementsAre(guard, crate));
        state.takeChanges();
        EXPECT_THAT(state.takeGone(), IsEmpty());

        // One that nobody is given is gone
        EXPECT_EQ(state.removeItem(crate, stimpak, 1), 1);
        EXPECT_THAT(state.scriptHolders(), ElementsAre(guard));
        state.takeChanges();
        EXPECT_THAT(state.takeGone(), ElementsAre(added[0].mScripts[1]));
    }

    TEST(FalloutScriptActorStateTest, a_holder_lists_what_it_has_and_the_changes_are_told_once)
    {
        FakeRecords records;
        records.mItems[guard] = { { caps, 40 } };
        ActorState state(records);

        std::vector<std::pair<FormId, int>> items;
        ASSERT_TRUE(state.items(guard, items));
        EXPECT_THAT(items, ElementsAre(std::make_pair(caps, 40)));
        // Reading the record is no change
        EXPECT_THAT(state.takeChanges(), IsEmpty());

        state.addItem(guard, stimpak, 2);
        state.removeItem(guard, caps, 100);
        state.removeItem(guard, ncr, 1);

        const std::vector<ActorState::ItemChange> changes = state.takeChanges();
        ASSERT_EQ(changes.size(), 2u);
        EXPECT_EQ(changes[0].mItem, stimpak);
        EXPECT_EQ(changes[0].mCount, 2);
        EXPECT_EQ(changes[1].mItem, caps);
        // Only what the holder had can be taken away
        EXPECT_EQ(changes[1].mCount, -40);
        EXPECT_EQ(changes[1].mHolder, guard);
        EXPECT_THAT(state.takeChanges(), IsEmpty());

        ASSERT_TRUE(state.items(guard, items));
        EXPECT_THAT(items, ElementsAre(std::make_pair(stimpak, 2)));
    }

    TEST(FalloutScriptActorStateTest, a_holder_that_is_not_known_yet_has_no_list)
    {
        FakeRecords records;
        records.mUnknown.insert(crate);
        ActorState state(records);

        std::vector<std::pair<FormId, int>> items;
        EXPECT_FALSE(state.items(crate, items));
        state.addItem(crate, caps, 5);
        EXPECT_FALSE(state.items(crate, items));

        records.mUnknown.clear();
        ASSERT_TRUE(state.items(crate, items));
        EXPECT_THAT(items, ElementsAre(std::make_pair(caps, 5)));
    }

    TEST(FalloutScriptActorCommandsTest, a_script_adds_and_removes_items_and_counts_them)
    {
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t item = builder.form(caps);
        const std::uint16_t other = builder.form(player);
        builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpAddItem, itemArgs(item, 10))
            + command(OpRemoveItem, itemArgs(item, 3)) + command(OpAddItem, itemArgs(item, 5), other)
            + setTo(var('s', 1), callToken(OpGetItemCount, arguments(1).add(refArg(item))))
            + setTo(var('s', 2), callToken(OpGetItemCount, arguments(1).add(refArg(item)), other)) + end());
        builder.variable(1, integerVariable, "own").variable(2, integerVariable, "players");

        setup.run(builder);

        EXPECT_EQ(setup.variable(1), 7);
        EXPECT_EQ(setup.variable(2), 5);
        EXPECT_THAT(setup.mHost.mLog, IsEmpty());
    }

    struct FakeFormLists : FalloutScript::FormListRecords
    {
        std::map<FormId, std::vector<FormId>> mLists;

        bool formListEntries(FormId list, std::vector<FormId>& entries) override
        {
            const auto found = mLists.find(list);
            if (found == mLists.end())
                return false;
            entries = found->second;
            return true;
        }
        bool baseFormOf(FormId, FormId&) override { return false; }
    };

    TEST(FalloutScriptActorCommandsTest, a_form_list_argument_stands_for_its_members_that_are_bound_objects)
    {
        constexpr FormId list = 0x00050000;
        constexpr FormId nested = 0x00050001;
        Runner setup;
        setup.mRecords.mNotBound = { list, nested };
        FakeFormLists records;
        records.mLists[list] = { caps, stimpak, nested };
        records.mLists[nested] = { caps };
        FalloutScript::FormLists lists(records);
        FalloutScript::addActorCommands(setup.mInterpreter, setup.mState, &lists);
        ScriptBuilder builder;
        const std::uint16_t items = builder.form(list);
        const std::uint16_t money = builder.form(caps);
        // AddItem gives each member the whole count (0x5B4D6A), the list in the list nothing; RemoveItem takes the
        // count of each (0x5B4FAC); GetItemCount adds the members up (0x59D9B6)
        builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpAddItem, itemArgs(items, 4))
            + command(OpRemoveItem, itemArgs(items, 1))
            + setTo(var('s', 1), callToken(OpGetItemCount, arguments(1).add(refArg(items))))
            + setTo(var('s', 2), callToken(OpGetItemCount, arguments(1).add(refArg(money)))) + end());
        builder.variable(1, integerVariable, "all").variable(2, integerVariable, "money");

        setup.run(builder);

        EXPECT_EQ(setup.variable(1), 6);
        EXPECT_EQ(setup.variable(2), 3);
    }

    TEST(FalloutScriptActorCommandsTest, a_script_moves_and_copies_all_items_to_another_holder)
    {
        Runner setup;
        setup.mRecords.mItems[guard] = { { caps, 10 }, { stimpak, 2 } };
        ScriptBuilder builder;
        const std::uint16_t other = builder.form(player);
        const std::uint16_t chest = builder.form(crate);
        const std::uint16_t money = builder.form(caps);
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + command(OpDuplicateAllItems, arguments(1).add(refArg(chest)))
            + setTo(var('s', 1), callToken(OpGetItemCount, arguments(1).add(refArg(money))))
            + setTo(var('s', 2), callToken(OpGetItemCount, arguments(1).add(refArg(money)), chest))
            + command(OpRemoveAllItems, arguments(1).add(refArg(other)))
            + setTo(var('s', 3), callToken(OpGetItemCount, arguments(1).add(refArg(money))))
            + setTo(var('s', 4), callToken(OpGetItemCount, arguments(1).add(refArg(money)), other)) + end());
        builder.variable(1, integerVariable, "kept")
            .variable(2, integerVariable, "copied")
            .variable(3, integerVariable, "left")
            .variable(4, integerVariable, "moved");

        setup.run(builder);

        EXPECT_EQ(setup.variable(1), 10);
        EXPECT_EQ(setup.variable(2), 10);
        EXPECT_EQ(setup.variable(3), 0);
        EXPECT_EQ(setup.variable(4), 10);
        EXPECT_THAT(setup.mHost.mLog, IsEmpty());
    }

    TEST(FalloutScriptActorCommandsTest, a_quest_item_of_the_player_and_an_item_that_is_not_playable_stay_put)
    {
        constexpr FormId outfit = 0x0100F003;
        Runner setup;
        setup.mRecords.mItems[player] = { { caps, 5 }, { stimpak, 1 } };
        setup.mRecords.mItems[crate] = { { stimpak, 2 }, { outfit, 1 } };
        setup.mRecords.mQuestItems = { stimpak };
        setup.mRecords.mNonPlayable = { outfit };
        ScriptBuilder builder;
        const std::uint16_t you = builder.form(player);
        const std::uint16_t chest = builder.form(crate);
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + command(OpRemoveAllItems, arguments(1).add(refArg(chest)), you)
            + command(OpRemoveAllItems, arguments(0), chest) + end());

        setup.run(builder);

        EXPECT_EQ(setup.mState.itemCount(player, stimpak), 1);
        EXPECT_EQ(setup.mState.itemCount(player, caps), 0);
        // The quest item of a holder that is not the player goes; what is not playable stays with anyone
        EXPECT_EQ(setup.mState.itemCount(crate, stimpak), 0);
        EXPECT_EQ(setup.mState.itemCount(crate, caps), 0);
        EXPECT_EQ(setup.mState.itemCount(crate, outfit), 1);
    }

    TEST(FalloutScriptActorCommandsTest, the_walk_takes_the_record_factions_then_the_changes_newest_first)
    {
        // 0x8B8CA0: the record's factions of rank 0 or more in its order, then the change list (extra 0x5E), whose
        // new entries go at the head (0x5AE3D0) and whose changed ones stay where they are (0x436F62)
        constexpr FormId khans = 0x01004010;
        constexpr FormId kings = 0x01004011;
        Runner setup;
        setup.mRecords.mFactions[guard] = { { ncr, 2 }, { legion, -1 } };
        setup.mState.setFactionRank(guard, khans, 0);
        setup.mState.setFactionRank(guard, kings, 1);
        setup.mState.setFactionRank(guard, legion, 1); // rank -1 in the record: it goes with the changes
        setup.mState.setFactionRank(guard, khans, 3); // stays behind kings
        setup.mState.setFactionRank(guard, ncr, -1);
        setup.mState.setFactionRank(guard, ncr, 4); // back at its place in the record
        std::vector<std::pair<FormId, int>> walk;
        ASSERT_TRUE(setup.mState.orderedFactions(guard, walk));
        EXPECT_THAT(walk, ElementsAre(Pair(ncr, 4), Pair(legion, 1), Pair(kings, 1), Pair(khans, 3)));
        // a save keeps the order
        FalloutScript::SaveWriter out;
        FalloutScript::writeActors(setup.mState, out);
        ActorState loaded(setup.mRecords);
        FalloutScript::SaveReader in(out.bytes());
        FalloutScript::readActors(loaded, in, FalloutScript::actorsSectionVersion);
        EXPECT_TRUE(in.atEnd());
        std::vector<std::pair<FormId, int>> again;
        ASSERT_TRUE(loaded.orderedFactions(guard, again));
        EXPECT_EQ(again, walk);
    }

    TEST(FalloutScriptActorCommandsTest, a_save_of_version_3_keeps_its_items_dead_counts_and_faction_order)
    {
        // Version 3 has the counts of the items in the place of the list of changes
        constexpr FormId raider = 0x01004020;
        FalloutScript::SaveWriter out;
        const auto counts = [&](std::initializer_list<std::pair<FormId, int>> entries) {
            out.count(entries.size());
            for (const auto& [form, value] : entries)
            {
                out.form(form);
                out.i32(value);
            }
        };
        out.count(1);
        out.form(guard);
        out.boolean(true); // the items are known
        out.boolean(true); // the factions are known
        counts({ { caps, 7 } });
        out.count(0); // edits of the items
        counts({ { ncr, 2 }, { legion, 1 } });
        counts({}); // edits of the factions
        for (int section = 0; section < 6; ++section)
            out.count(0); // the dead, the start of the dead, the killers, the limbs, the deaths and the changes
        counts({ { raider, 4 } });
        out.count(0); // the dead that wait to be counted
        out.count(1);
        out.form(guard);
        out.count(1);
        out.form(legion);
        const std::string bytes = out.take();
        Runner setup;
        setup.mRecords.mFactions[guard] = { { ncr, 2 } };
        FalloutScript::SaveReader in(bytes);
        FalloutScript::readActors(setup.mState, in, 3);
        EXPECT_TRUE(in.atEnd());
        EXPECT_EQ(setup.mState.itemCount(guard, caps), 7);
        EXPECT_EQ(setup.mState.deadCount(raider), 4);
        std::vector<std::pair<FormId, int>> walk;
        ASSERT_TRUE(setup.mState.orderedFactions(guard, walk));
        EXPECT_THAT(walk, ElementsAre(Pair(ncr, 2), Pair(legion, 1)));
    }

    TEST(FalloutScriptActorCommandsTest, faction_edits_made_before_the_record_is_read_wait_for_it)
    {
        Runner setup;
        setup.mRecords.mFactions[guard] = { { ncr, 2 }, { legion, -1 } };
        setup.mRecords.mUnknown.insert(guard);
        // -2: the record decides; 0: a script puts the guard in
        setup.mState.setFactionRank(guard, ncr, -2);
        setup.mState.setFactionRank(guard, legion, 0);
        EXPECT_TRUE(setup.mState.listedInFaction(guard, legion));
        EXPECT_FALSE(setup.mState.listedInFaction(guard, ncr));
        setup.mRecords.mUnknown.clear();
        EXPECT_EQ(setup.mState.factionRank(guard, ncr), 2);
        EXPECT_EQ(setup.mState.factionRank(guard, legion), 0);
    }

    TEST(FalloutScriptActorCommandsTest, a_rank_given_before_the_record_decides_is_the_same_read_or_not)
    {
        constexpr FormId khans = 0x0100F0F0;
        for (const bool unknown : { false, true })
        {
            Runner setup;
            setup.mRecords.mFactions[guard] = { { ncr, 3 }, { legion, 3 } };
            if (unknown)
                setup.mRecords.mUnknown.insert(guard);
            setup.mState.setFactionRank(guard, ncr, 5);
            setup.mState.setFactionRank(guard, ncr, -2);
            setup.mState.setFactionRank(guard, ncr, -2);
            setup.mState.setFactionRank(guard, legion, -1);
            setup.mState.setFactionRank(guard, legion, -2);
            setup.mState.setFactionRank(guard, khans, 5);
            setup.mState.setFactionRank(guard, khans, -2);
            setup.mRecords.mUnknown.clear();
            EXPECT_EQ(setup.mState.factionRank(guard, ncr), 5);
            EXPECT_EQ(setup.mState.factionRank(guard, legion), 0);
            EXPECT_EQ(setup.mState.factionRank(guard, khans), -1);
        }
    }

    TEST(FalloutScriptActorCommandsTest, removal_from_all_factions_takes_the_record_ones_at_any_rank)
    {
        Runner setup;
        setup.mRecords.mFactions[guard] = { { ncr, 2 }, { legion, -1 } };
        ASSERT_TRUE(setup.mState.listedInFaction(guard, legion));
        EXPECT_TRUE(setup.mState.removeFromAllFactions(guard));
        EXPECT_FALSE(setup.mState.listedInFaction(guard, legion));
        EXPECT_FALSE(setup.mState.listedInFaction(guard, ncr));
        EXPECT_EQ(setup.mState.factionRank(guard, ncr), -1);
        EXPECT_TRUE(setup.mState.factionsChanged(guard));
    }

    TEST(FalloutScriptActorCommandsTest, a_reference_that_holds_nothing_counts_no_items)
    {
        Runner setup;
        setup.mRecords.mItems[crate] = { { caps, 4 } };
        setup.mRecords.mNonHolders = { crate };
        ScriptBuilder builder;
        const std::uint16_t chest = builder.form(crate);
        const std::uint16_t money = builder.form(caps);
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + setTo(var('s', 1), callToken(OpGetItemCount, arguments(1).add(refArg(money)), chest)) + end());
        builder.variable(1, integerVariable, "count");

        setup.run(builder);

        EXPECT_EQ(setup.variable(1), 0);
    }

    TEST(FalloutScriptActorCommandsTest, moving_and_copying_all_items_keeps_the_condition_of_each_copy)
    {
        Runner setup;
        setup.mRecords.mItems[guard] = { { stimpak, 3 } };
        // One of the three is worn down to 400 (a tenth of a percent), the others are whole
        setup.mState.setCondition(guard, stimpak, 1000, 400, 1);
        ScriptBuilder builder;
        const std::uint16_t other = builder.form(player);
        const std::uint16_t chest = builder.form(crate);
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + command(OpDuplicateAllItems, arguments(1).add(refArg(chest)))
            + command(OpRemoveAllItems, arguments(1).add(refArg(other))) + end());

        setup.run(builder);

        const auto stacks = [&](FormId holder) {
            std::vector<std::pair<int, int>> result;
            for (const ActorState::ConditionStack& stack : setup.mState.conditions(holder, stimpak))
                result.emplace_back(stack.mCondition, stack.mCount);
            return result;
        };
        const std::vector<std::pair<int, int>> expected = { { 1000, 2 }, { 400, 1 } };
        EXPECT_EQ(stacks(crate), expected);
        EXPECT_EQ(stacks(player), expected);
        EXPECT_TRUE(stacks(guard).empty());
        EXPECT_THAT(setup.mHost.mLog, IsEmpty());
    }

    TEST(FalloutScriptActorCommandsTest, a_script_kills_and_brings_back_an_actor)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + setTo(var('s', 1), callToken(OpGetDead, arguments(0))) + command(OpKillActor, arguments(0))
            + setTo(var('s', 2), callToken(OpGetDead, arguments(0))) + command(OpResurrectActor, arguments(0))
            + setTo(var('s', 3), callToken(OpGetDead, arguments(0))) + end());
        builder.variable(1, integerVariable, "before")
            .variable(2, integerVariable, "killed")
            .variable(3, integerVariable, "back");

        setup.run(builder);

        EXPECT_EQ(setup.variable(1), 0);
        EXPECT_EQ(setup.variable(2), 1);
        EXPECT_EQ(setup.variable(3), 0);
        EXPECT_THAT(setup.mHost.mLog, IsEmpty());
    }

    TEST(FalloutScriptActorCommandsTest, killing_an_actor_that_the_host_lets_fall_does_not_kill_it)
    {
        Runner setup;
        std::vector<FormId> fell;
        setup.mState.setFallHandler([&](FormId actor) {
            fell.push_back(actor);
            return true;
        });
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpKillActor, arguments(0))
            + setTo(var('s', 1), callToken(OpGetDead, arguments(0))) + end());
        builder.variable(1, integerVariable, "dead");

        setup.run(builder);

        EXPECT_EQ(setup.variable(1), 0);
        EXPECT_THAT(fell, ElementsAre(guard));
        EXPECT_FALSE(setup.mState.isDead(guard));
        EXPECT_THAT(setup.mState.takeDeaths(), IsEmpty());
    }

    TEST(FalloutScriptActorCommandsTest, killing_an_actor_that_is_dead_already_asks_nothing_of_the_host)
    {
        Runner setup;
        int asked = 0;
        setup.mState.setFallHandler([&](FormId) {
            ++asked;
            return true;
        });
        setup.mState.setDead(guard, true);
        EXPECT_FALSE(setup.mState.kill(guard));
        EXPECT_EQ(asked, 0);
        EXPECT_TRUE(setup.mState.isDead(guard));
    }

    TEST(FalloutScriptActorCommandsTest, bringing_an_actor_back_tells_the_host)
    {
        Runner setup;
        std::vector<FormId> brought;
        setup.mState.setReviveHandler([&](FormId actor) {
            // The actor is alive again by the time the host is told
            EXPECT_FALSE(setup.mState.isDead(actor));
            brought.push_back(actor);
        });
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpResurrectActor, arguments(0))
            + command(OpKillActor, arguments(0)) + command(OpResurrectActor, arguments(0)) + end());

        setup.run(builder);

        EXPECT_THAT(brought, ElementsAre(guard, guard));
        EXPECT_FALSE(setup.mState.isDead(guard));
        EXPECT_THAT(setup.mHost.mLog, IsEmpty());
    }

    TEST(FalloutScriptActorCommandsTest, kill_actor_puts_the_death_on_the_limb_it_names)
    {
        // FalloutNV.exe 0x5BE2AD-0x5BE2B4: the killer, then the limb (default -1)
        Runner setup;
        setup.mInterpreter.call(OpKillActor, guard, true, { FalloutScript::Value{ 0 }, FalloutScript::Value{ 3 } });
        EXPECT_TRUE(setup.mState.isDead(guard));
        EXPECT_EQ(setup.mState.killingLimb(guard), 3);
    }

    TEST(FalloutScriptActorStateTest, an_actor_whose_record_gives_it_no_health_starts_dead)
    {
        FakeRecords records;
        records.mStartDead = { guard };
        ActorState state(records);
        std::vector<FormId> told;
        state.setDeathListener([&](FormId actor) { told.push_back(actor); });
        EXPECT_TRUE(state.isDead(guard));
        EXPECT_FALSE(state.isDead(player));
        // It was dead when it came into being: nothing dies, and a killing blow comes too late
        EXPECT_THAT(state.takeDeaths(), IsEmpty());
        EXPECT_FALSE(state.setDead(guard, true));
        EXPECT_THAT(told, IsEmpty());
        // A script can bring it back, and it stays alive
        EXPECT_TRUE(state.setDead(guard, false));
        EXPECT_FALSE(state.isDead(guard));
    }

    TEST(FalloutScriptActorStateTest, an_actor_that_is_brought_back_before_it_was_asked_about_stays_alive)
    {
        FakeRecords records;
        records.mStartDead = { guard };
        ActorState state(records);
        EXPECT_TRUE(state.setDead(guard, false));
        EXPECT_FALSE(state.isDead(guard));
        // Nothing about the record is known yet for one in a cell that is not loaded: it is asked again later
        records.mUnknown = { crate };
        records.mStartDead = { guard, crate };
        EXPECT_FALSE(state.isDead(crate));
        records.mUnknown.clear();
        EXPECT_TRUE(state.isDead(crate));
    }

    TEST(FalloutScriptActorStateTest, an_actor_brought_back_while_its_record_is_unreadable_stays_alive)
    {
        FakeRecords records;
        records.mUnknown = { guard };
        records.mStartDead = { guard };
        ActorState state(records);
        // The cell of the actor is not loaded: nothing is known, and the script brings it back all the same
        EXPECT_FALSE(state.setDead(guard, false));
        records.mUnknown.clear();
        EXPECT_FALSE(state.isDead(guard));
        // A later death is a death
        EXPECT_TRUE(state.setDead(guard, true));
        EXPECT_TRUE(state.isDead(guard));
    }

    TEST(FalloutScriptActorCommandsTest, a_script_counts_the_dead_of_a_base_form)
    {
        Runner setup;
        constexpr FormId raider = 0x0100A000;
        setup.mRecords.mBases = { { guard, raider }, { crate, raider } };
        ScriptBuilder builder;
        const std::uint16_t base = builder.form(raider);
        const std::uint16_t other = builder.form(crate);
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + setTo(var('s', 1), callToken(OpGetDeadCount, arguments(1).add(refArg(base))))
            + command(OpKillActor, arguments(0)) + command(OpKillActor, arguments(0), other)
            + setTo(var('s', 2), callToken(OpGetDeadCount, arguments(1).add(refArg(base)))) + end());
        builder.variable(1, integerVariable, "before").variable(2, integerVariable, "after");

        setup.run(builder);

        EXPECT_EQ(setup.variable(1), 0);
        EXPECT_EQ(setup.variable(2), 2);
        EXPECT_THAT(setup.mHost.mLog, IsEmpty());
    }

    // KillActor writes no health: the share stays (0x893590 has no test of life)
    TEST(FalloutScriptActorCommandsTest, an_actor_killed_by_a_script_keeps_its_share_of_health)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + setTo(var('f', 1), callToken(OpGetHealthPercentage, arguments(0))) + command(OpKillActor, arguments(0))
            + setTo(var('f', 2), callToken(OpGetHealthPercentage, arguments(0))) + end());
        builder.variable(1, 0, "alive").variable(2, 0, "dead");

        setup.run(builder);

        EXPECT_EQ(setup.variable(1), 1);
        EXPECT_EQ(setup.variable(2), 1);
        EXPECT_THAT(setup.mHost.mLog, IsEmpty());
    }

    TEST(FalloutScriptActorCommandsTest, a_script_works_with_the_factions_of_an_actor)
    {
        Runner setup;
        setup.mRecords.mFactions[guard] = { { ncr, 3 } };
        ScriptBuilder builder;
        const std::uint16_t first = builder.form(ncr);
        const std::uint16_t second = builder.form(legion);
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + setTo(var('s', 1), callToken(OpGetFactionRank, arguments(1).add(refArg(first))))
            + command(OpAddToFaction, itemArgs(second, 1))
            + setTo(var('s', 2), callToken(OpGetInFaction, arguments(1).add(refArg(second))))
            + command(OpSetFactionRank, itemArgs(second, 4))
            + setTo(var('s', 3), callToken(OpGetFactionRank, arguments(1).add(refArg(second))))
            + command(OpRemoveFromFaction, arguments(1).add(refArg(first)))
            + setTo(var('s', 4), callToken(OpGetInFaction, arguments(1).add(refArg(first)))) + end());
        builder.variable(1, integerVariable, "ranked")
            .variable(2, integerVariable, "joined")
            .variable(3, integerVariable, "promoted")
            .variable(4, integerVariable, "left");

        setup.run(builder);

        // GetFactionRank tells 1 for a member whatever its rank (FalloutNV.exe 0x8B8290)
        EXPECT_EQ(setup.variable(1), 1);
        EXPECT_EQ(setup.variable(2), 1);
        EXPECT_EQ(setup.variable(3), 1);
        EXPECT_EQ(setup.variable(4), 0);
        EXPECT_THAT(setup.mHost.mLog, IsEmpty());
    }

    // FalloutNV.exe 0x5D5390: the rank is kept as given, and a rank below 0 is not in the faction (0x8B8CCC)
    TEST(FalloutScriptActorCommandsTest, a_rank_below_minus_1_leaves_the_record_to_say)
    {
        // Only -1 takes away a faction the record gives (0x436F20, 0x436F80, 0x8B8E90)
        Runner setup;
        setup.mRecords.mFactions[guard] = { { ncr, 3 } };
        ScriptBuilder builder;
        const std::uint16_t listed = builder.form(ncr);
        const std::uint16_t other = builder.form(legion);
        builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpSetFactionRank, itemArgs(listed, -2))
            + setTo(var('s', 1), callToken(OpGetInFaction, arguments(1).add(refArg(listed))))
            + command(OpRemoveFromFaction, arguments(1).add(refArg(listed)))
            + command(OpSetFactionRank, itemArgs(listed, -5))
            + setTo(var('s', 2), callToken(OpGetInFaction, arguments(1).add(refArg(listed))))
            + command(OpAddToFaction, itemArgs(other, 1)) + command(OpSetFactionRank, itemArgs(other, -2))
            + setTo(var('s', 3), callToken(OpGetInFaction, arguments(1).add(refArg(other)))) + end());
        builder.variable(1, integerVariable, "kept")
            .variable(2, integerVariable, "back")
            .variable(3, integerVariable, "scriptOnly");

        setup.run(builder);

        EXPECT_EQ(setup.variable(1), 1);
        EXPECT_EQ(setup.variable(2), 1);
        EXPECT_EQ(setup.variable(3), 0);
    }

    TEST(FalloutScriptActorCommandsTest, adding_to_a_faction_at_a_rank_below_0_leaves_the_actor_out)
    {
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t faction = builder.form(ncr);
        builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpAddToFaction, itemArgs(faction, -2))
            + setTo(var('s', 1), callToken(OpGetFactionRank, arguments(1).add(refArg(faction)))) + end());
        builder.variable(1, integerVariable, "rank");

        setup.run(builder);

        EXPECT_EQ(setup.variable(1), -1);
    }
}
