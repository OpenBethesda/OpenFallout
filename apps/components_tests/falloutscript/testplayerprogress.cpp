#include "scriptbuilder.hpp"

#include <components/falloutscript/objects.hpp>
#include <components/falloutscript/playerprogress.hpp>
#include <components/falloutscript/savecharacters.hpp>
#include <components/falloutscript/savestate.hpp>
#include <components/falloutscript/vanillacommands.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <limits>
#include <map>
#include <utility>
#include <vector>

namespace
{
    using namespace testing;
    using namespace FalloutScriptTest;
    using FalloutScript::FormId;
    using FalloutScript::ObjectScripts;
    using FalloutScript::PlayerProgress;
    namespace BlockType = FalloutScript::BlockType;

    constexpr FormId player = 0x00000014;
    constexpr FormId companion = 0x01000100;
    constexpr FormId toughness = 0x01000200;
    constexpr FormId otherPerk = 0x01000201;
    constexpr FormId note = 0x01000300;
    constexpr FormId otherNote = 0x01000301;
    constexpr FormId scriptOfPlayer = 0x01002000;

    constexpr std::uint32_t integerVariable = 1;

    // The codes of the commands in the table of the games
    constexpr std::uint16_t OpRewardXP = 0x1177;
    constexpr std::uint16_t OpRewardKarma = 0x1204;
    constexpr std::uint16_t OpSetLevel = 0x1133;
    constexpr std::uint16_t OpResetXP = 0x126D;
    constexpr std::uint16_t OpGetXPForNextLevel = 0x1215;
    constexpr std::uint16_t OpAddPerk = 0x1176;
    constexpr std::uint16_t OpRemovePerk = 0x11A8;
    constexpr std::uint16_t OpHasPerk = 0x11C1;
    constexpr std::uint16_t OpAddNote = 0x117C;
    constexpr std::uint16_t OpRemoveNote = 0x117D;
    constexpr std::uint16_t OpGetHasNote = 0x117E;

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
        PlayerProgress mProgress;

        Runner() { FalloutScript::addPlayerProgressCommands(mInterpreter, mProgress); }

        /// Runs the script in the OnActivate block of the object `owner`
        void run(FormId owner, const ScriptBuilder& builder)
        {
            ESM4::Script& record = mScripts[scriptOfPlayer];
            record.mId = ESM::FormId::fromUint32(scriptOfPlayer);
            record.mScript = builder.definition();
            mObjects.add(owner, scriptOfPlayer);
            mObjects.trigger(owner, BlockType::OnActivate);
        }

        double variable(FormId owner, std::uint32_t index)
        {
            FalloutScript::Instance* instance = mObjects.instance(owner);
            return instance != nullptr ? instance->variable(index) : -1;
        }
    };

    TEST(FalloutScriptPlayerProgressTest, experience_adds_up_and_stays_above_zero)
    {
        PlayerProgress progress;

        progress.rewardExperience(150);
        progress.rewardExperience(50);
        EXPECT_EQ(progress.experience(), 200);
        progress.rewardExperience(-500);
        EXPECT_EQ(progress.experience(), 0);
    }

    TEST(FalloutScriptPlayerProgressTest, experience_stops_at_the_largest_number)
    {
        PlayerProgress progress;

        progress.rewardExperience(std::numeric_limits<int>::max());
        progress.rewardExperience(std::numeric_limits<int>::max());

        EXPECT_EQ(progress.experience(), std::numeric_limits<int>::max());
    }

    TEST(FalloutScriptPlayerProgressTest, the_level_follows_the_experience_in_steps_that_grow_by_150)
    {
        EXPECT_EQ(PlayerProgress::levelFor(-5), 1);
        EXPECT_EQ(PlayerProgress::levelFor(0), 1);
        EXPECT_EQ(PlayerProgress::levelFor(199), 1);
        EXPECT_EQ(PlayerProgress::levelFor(200), 2);
        EXPECT_EQ(PlayerProgress::levelFor(549), 2);
        EXPECT_EQ(PlayerProgress::levelFor(550), 3);
        EXPECT_EQ(PlayerProgress::levelFor(1049), 3);
        EXPECT_EQ(PlayerProgress::levelFor(1050), 4);
        EXPECT_EQ(PlayerProgress::levelFor(1699), 4);
        EXPECT_EQ(PlayerProgress::levelFor(1700), 5);
        EXPECT_EQ(PlayerProgress::levelFor(29449), 19);
        EXPECT_EQ(PlayerProgress::levelFor(29450), 20);
        // The largest number of experience is a level, not an overflow
        const long long highest = PlayerProgress::levelFor(std::numeric_limits<int>::max());
        EXPECT_GT(highest, 4000);
        EXPECT_LT(highest, 7000);
        EXPECT_LE((highest - 1) * (75 * highest + 50), std::numeric_limits<int>::max());
        EXPECT_GT(highest * (75 * (highest + 1) + 50), std::numeric_limits<int>::max());
    }

    TEST(FalloutScriptPlayerProgressTest, the_level_reached_is_told_from_the_experience)
    {
        PlayerProgress progress;
        EXPECT_EQ(progress.reachedLevel(), 1);

        progress.rewardExperience(650);
        EXPECT_EQ(progress.reachedLevel(), 3);
        progress.rewardExperience(-200);
        EXPECT_EQ(progress.reachedLevel(), 2);
    }

    TEST(FalloutScriptPlayerProgressTest, the_player_is_at_a_new_level_when_its_screen_is_done)
    {
        // fallout-rules.md E.unclear 3: the stored level goes up by one when the screen of the level up closes
        // (FalloutNV.exe 0x7851F2 calls 0x8D5270), not when the experience gets there
        PlayerProgress progress;
        progress.rewardExperience(650);
        EXPECT_EQ(progress.level(), 1);
        ASSERT_TRUE(progress.awardNextLevel(5).has_value());
        EXPECT_EQ(progress.level(), 1);
        progress.finishLevel();
        EXPECT_EQ(progress.level(), 2);
        ASSERT_TRUE(progress.awardNextLevel(5).has_value());
        progress.finishLevel();
        EXPECT_EQ(progress.level(), 3);
        // a screen that was not handed out raises nothing
        progress.finishLevel();
        EXPECT_EQ(progress.level(), 3);
    }

    TEST(FalloutScriptPlayerProgressTest, karma_moves_both_ways_within_its_limits)
    {
        PlayerProgress progress;

        progress.rewardKarma(-250);
        EXPECT_EQ(progress.karma(), -250);
        progress.rewardKarma(300);
        EXPECT_EQ(progress.karma(), 50);
        progress.rewardKarma(5000);
        EXPECT_EQ(progress.karma(), PlayerProgress::karmaLimit);
        progress.rewardKarma(std::numeric_limits<int>::min());
        EXPECT_EQ(progress.karma(), -PlayerProgress::karmaLimit);
    }

    TEST(FalloutScriptPlayerProgressTest, a_perk_gains_a_rank_each_time_it_is_added_and_goes_at_once)
    {
        PlayerProgress progress;

        EXPECT_EQ(progress.perkRank(player, toughness), 0);
        progress.addPerk(player, toughness);
        EXPECT_EQ(progress.perkRank(player, toughness), 1);
        progress.addPerk(player, toughness);
        EXPECT_EQ(progress.perkRank(player, toughness), 2);
        // Another character and another perk are not changed
        EXPECT_EQ(progress.perkRank(companion, toughness), 0);
        EXPECT_EQ(progress.perkRank(player, otherPerk), 0);
        progress.removePerk(player, toughness);
        EXPECT_EQ(progress.perkRank(player, toughness), 0);
    }

    TEST(FalloutScriptPlayerProgressTest, no_perk_is_added_to_nobody_or_for_nothing)
    {
        PlayerProgress progress;

        progress.addPerk(0, toughness);
        progress.addPerk(player, 0);

        EXPECT_EQ(progress.perkRank(0, toughness), 0);
        EXPECT_EQ(progress.perkRank(player, 0), 0);
    }

    TEST(FalloutScriptPlayerProgressTest, notes_are_added_and_removed)
    {
        PlayerProgress progress;

        EXPECT_FALSE(progress.hasNote(note));
        progress.addNote(note);
        progress.addNote(note);
        EXPECT_TRUE(progress.hasNote(note));
        EXPECT_FALSE(progress.hasNote(otherNote));
        progress.removeNote(note);
        EXPECT_FALSE(progress.hasNote(note));
        progress.addNote(0);
        EXPECT_FALSE(progress.hasNote(0));
    }

    TEST(FalloutScriptPlayerProgressTest, clearing_forgets_everything)
    {
        PlayerProgress progress;
        progress.rewardExperience(100);
        progress.rewardKarma(100);
        progress.addPerk(player, toughness);
        progress.addNote(note);

        progress.clear();

        EXPECT_EQ(progress.experience(), 0);
        EXPECT_EQ(progress.karma(), 0);
        EXPECT_EQ(progress.perkRank(player, toughness), 0);
        EXPECT_FALSE(progress.hasNote(note));
    }

    TEST(FalloutScriptPlayerProgressCommandsTest, a_script_rewards_experience_and_karma)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpRewardXP, arguments(1).add(intArg(120)))
            + command(OpRewardXP, arguments(1).add(intArg(30))) + command(OpRewardKarma, arguments(1).add(intArg(-45)))
            + end());

        setup.run(player, builder);

        EXPECT_EQ(setup.mProgress.experience(), 150);
        EXPECT_EQ(setup.mProgress.karma(), -45);
        EXPECT_THAT(setup.mHost.mLog, IsEmpty());
    }

    TEST(FalloutScriptPlayerProgressCommandsTest, a_script_sets_the_level_of_the_player_and_takes_its_experience)
    {
        Runner levelled;
        ScriptBuilder levelling;
        levelling.code(
            scriptName() + begin(BlockType::OnActivate) + command(OpSetLevel, arguments(1).add(intArg(5))) + end());
        levelled.run(player, levelling);
        EXPECT_EQ(levelled.mProgress.level(), 5);
        EXPECT_EQ(levelled.mProgress.experience(), 1050); // what level 4 starts at (0x8d535c)

        Runner reset;
        ScriptBuilder resetting;
        resetting.code(scriptName() + begin(BlockType::OnActivate) + command(OpRewardXP, arguments(1).add(intArg(300)))
            + command(OpResetXP, arguments(0)) + end());
        reset.run(player, resetting);
        EXPECT_EQ(reset.mProgress.level(), 1);
        EXPECT_EQ(reset.mProgress.experience(), 0);
        EXPECT_THAT(reset.mHost.mLog, IsEmpty());
    }

    TEST(FalloutScriptPlayerProgressCommandsTest, the_experience_for_the_next_level_is_what_is_still_needed)
    {
        // xp(level + 1) - XP from the level the player has (0x5a593c-0x5a5951)
        Runner setup;
        setup.mProgress.rewardExperience(120);
        EXPECT_EQ(setup.mInterpreter.call(OpGetXPForNextLevel, player, false, {}), 80.0);
        setup.mProgress.setLevel(3); // the experience of level 2, 200
        EXPECT_EQ(setup.mInterpreter.call(OpGetXPForNextLevel, player, false, {}), 1050.0 - 200.0);
    }

    TEST(FalloutScriptPlayerProgressCommandsTest,
        the_level_of_someone_else_leaves_the_player_alone_but_reset_xp_does_not)
    {
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t target = builder.form(companion);
        builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpRewardXP, arguments(1).add(intArg(300)))
            + command(OpSetLevel, arguments(1).add(intArg(9)), target) + command(OpResetXP, arguments(0), target)
            + end());

        setup.run(player, builder);

        // ResetXP takes the player's experience whatever it runs on (0x5de9f0)
        EXPECT_EQ(setup.mProgress.experience(), 0);
        EXPECT_EQ(setup.mProgress.level(), 1);
        EXPECT_THAT(setup.mHost.mLog, IsEmpty());
    }

    TEST(FalloutScriptPlayerProgressCommandsTest, a_script_gives_and_takes_perks_of_its_object)
    {
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t perk = builder.form(toughness);
        const std::uint16_t other = builder.form(otherPerk);
        const Bytes hasPerk = callToken(OpHasPerk, arguments(1).add(refArg(perk)));
        builder.code(scriptName() + begin(BlockType::OnActivate) + setTo(var('s', 1), hasPerk)
            + command(OpAddPerk, arguments(1).add(refArg(perk))) + setTo(var('s', 2), hasPerk)
            + command(OpAddPerk, arguments(1).add(refArg(perk)))
            // The second argument asks about the player's team list, which this perk is not in
            + setTo(var('s', 3), callToken(OpHasPerk, arguments(2).add(refArg(perk)).add(intArg(1))))
            + setTo(var('s', 4), callToken(OpHasPerk, arguments(2).add(refArg(perk)).add(intArg(0))))
            + setTo(var('s', 5), callToken(OpHasPerk, arguments(1).add(refArg(other))))
            + command(OpRemovePerk, arguments(1).add(refArg(perk))) + setTo(var('s', 6), hasPerk) + end());
        builder.variable(1, integerVariable, "before")
            .variable(2, integerVariable, "once")
            .variable(3, integerVariable, "forTeammates")
            .variable(4, integerVariable, "notForTeammates")
            .variable(5, integerVariable, "other")
            .variable(6, integerVariable, "removed");

        setup.run(player, builder);

        EXPECT_EQ(setup.variable(player, 1), 0);
        EXPECT_EQ(setup.variable(player, 2), 1);
        EXPECT_EQ(setup.variable(player, 3), 0);
        EXPECT_EQ(setup.variable(player, 4), 1);
        EXPECT_EQ(setup.variable(player, 5), 0);
        EXPECT_EQ(setup.variable(player, 6), 0);
        // The two ranks went with the perk
        EXPECT_EQ(setup.mProgress.perkRank(player, toughness), 0);
        EXPECT_THAT(setup.mHost.mLog, IsEmpty());
    }

    TEST(FalloutScriptPlayerProgressCommandsTest, only_the_player_has_perks)
    {
        // The Character perk functions are stubs (0x8D0300, 0x8D05E0)
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t perk = builder.form(toughness);
        const std::uint16_t target = builder.form(companion);
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + command(OpAddPerk, arguments(1).add(refArg(perk)), target)
            + setTo(var('s', 1), callToken(OpHasPerk, arguments(1).add(refArg(perk)), target))
            + setTo(var('s', 2), callToken(OpHasPerk, arguments(1).add(refArg(perk)))) + end());
        builder.variable(1, integerVariable, "companion").variable(2, integerVariable, "self");

        setup.run(player, builder);

        EXPECT_EQ(setup.variable(player, 1), 0);
        EXPECT_EQ(setup.variable(player, 2), 0);
        EXPECT_EQ(setup.mProgress.perkRank(companion, toughness), 0);
    }

    TEST(FalloutScriptPlayerProgressCommandsTest, add_perk_stops_at_the_ranks_of_the_perk)
    {
        Runner setup;
        setup.mProgress.setPerkRanks([](FormId) { return 2; });
        for (int i = 0; i < 3; ++i)
            setup.mInterpreter.call(OpAddPerk, player, true, { { static_cast<double>(toughness), {}, false } });
        EXPECT_EQ(setup.mProgress.perkRank(player, toughness), 2);
    }

    TEST(FalloutScriptPlayerProgressCommandsTest, the_team_list_is_apart_from_the_players_own_perks)
    {
        // 0x963790 / 0x963900 / 0x9639E0 with team 1: the list +0xAD4, ranks capped as for the own list
        Runner setup;
        setup.mProgress.setPerkRanks([](FormId) { return 2; });
        const auto call = [&](std::uint16_t op, FormId perk, int team) {
            return setup.mInterpreter.call(op, player, true,
                { { static_cast<double>(perk), {}, false }, { static_cast<double>(team), {}, false } });
        };
        for (int i = 0; i < 3; ++i)
            call(OpAddPerk, toughness, 1);
        call(OpAddPerk, otherPerk, 1);
        EXPECT_EQ(setup.mProgress.teamPerkRank(toughness), 2);
        EXPECT_EQ(setup.mProgress.perkRank(player, toughness), 0);
        EXPECT_EQ(call(OpHasPerk, toughness, 1), 1.0);
        EXPECT_EQ(call(OpHasPerk, toughness, 0), 0.0);
        // The newest is the head (0x963894-0x9638BA)
        EXPECT_THAT(setup.mProgress.teamPerks(),
            ElementsAre(std::pair<FormId, int>{ otherPerk, 1 }, std::pair<FormId, int>{ toughness, 2 }));
        // An own perk leaves the team list alone, and the team's remove takes the entry out
        call(OpAddPerk, toughness, 0);
        call(OpRemovePerk, toughness, 1);
        EXPECT_EQ(setup.mProgress.perkRank(player, toughness), 1);
        EXPECT_EQ(call(OpHasPerk, toughness, 1), 0.0);
        EXPECT_THAT(setup.mProgress.teamPerks(), ElementsAre(std::pair<FormId, int>{ otherPerk, 1 }));
        // A teammate's own call hits the Character stubs
        setup.mInterpreter.call(
            OpAddPerk, companion, true, { { static_cast<double>(toughness), {}, false }, { 1.0, {}, false } });
        EXPECT_EQ(setup.mProgress.teamPerkRank(toughness), 0);

        // Saved with the progress (version 2), and an older save has none
        FalloutScript::SaveWriter out;
        FalloutScript::writeProgress(setup.mProgress, out);
        const std::string bytes = out.take();
        FalloutScript::PlayerProgress loaded;
        FalloutScript::SaveReader in(bytes);
        FalloutScript::readProgress(loaded, in, FalloutScript::progressSectionVersion);
        EXPECT_THAT(loaded.teamPerks(), ElementsAre(std::pair<FormId, int>{ otherPerk, 1 }));
    }

    TEST(FalloutScriptPlayerProgressTest, each_load_turns_the_perk_list_round_and_builds_the_entries_from_its_head)
    {
        constexpr FormId first = 0x00031001;
        constexpr FormId second = 0x00031002;
        constexpr FormId third = 0x00031003;
        FalloutScript::PlayerProgress progress;
        progress.addPerk(player, first);
        progress.addPerk(player, second);
        progress.addPerk(player, third);
        // A new rank puts the perk's entries in last but leaves it where it is in the list
        progress.addPerk(player, first);
        using Perk = std::pair<FormId, int>;
        EXPECT_THAT(progress.perksOf(player), ElementsAre(Perk{ second, 1 }, Perk{ third, 1 }, Perk{ first, 2 }));
        EXPECT_THAT(progress.perkList(player), ElementsAre(Perk{ third, 1 }, Perk{ second, 1 }, Perk{ first, 2 }));
        progress.setTeamPerkRank(first, 1);
        progress.setTeamPerkRank(second, 1);
        EXPECT_THAT(progress.teamPerks(), ElementsAre(Perk{ second, 1 }, Perk{ first, 1 }));

        const auto reload = [](FalloutScript::PlayerProgress& from, FalloutScript::PlayerProgress& to) {
            FalloutScript::SaveWriter out;
            FalloutScript::writeProgress(from, out);
            const std::string bytes = out.take();
            FalloutScript::SaveReader in(bytes);
            FalloutScript::readProgress(to, in, FalloutScript::progressSectionVersion);
            EXPECT_TRUE(in.atEnd());
        };
        // Saved newest first and pushed to the front again: the oldest is the head, its entries go in first
        FalloutScript::PlayerProgress once;
        reload(progress, once);
        EXPECT_THAT(once.perksOf(player), ElementsAre(Perk{ first, 2 }, Perk{ second, 1 }, Perk{ third, 1 }));
        EXPECT_THAT(once.perkList(player), ElementsAre(Perk{ first, 2 }, Perk{ second, 1 }, Perk{ third, 1 }));
        EXPECT_THAT(once.teamPerks(), ElementsAre(Perk{ first, 1 }, Perk{ second, 1 }));
        // And the next load turns it round again
        FalloutScript::PlayerProgress twice;
        reload(once, twice);
        EXPECT_THAT(twice.perksOf(player), ElementsAre(Perk{ third, 1 }, Perk{ second, 1 }, Perk{ first, 2 }));
        EXPECT_THAT(twice.teamPerks(), ElementsAre(Perk{ second, 1 }, Perk{ first, 1 }));
    }

    TEST(FalloutScriptPlayerProgressCommandsTest, a_script_adds_and_removes_notes)
    {
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t first = builder.form(note);
        const std::uint16_t second = builder.form(otherNote);
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + setTo(var('s', 1), callToken(OpGetHasNote, arguments(1).add(refArg(first))))
            + command(OpAddNote, arguments(1).add(refArg(first))) + command(OpAddNote, arguments(1).add(refArg(second)))
            + setTo(var('s', 2), callToken(OpGetHasNote, arguments(1).add(refArg(first))))
            + command(OpRemoveNote, arguments(1).add(refArg(first)))
            + setTo(var('s', 3), callToken(OpGetHasNote, arguments(1).add(refArg(first))))
            + setTo(var('s', 4), callToken(OpGetHasNote, arguments(1).add(refArg(second)))) + end());
        builder.variable(1, integerVariable, "before")
            .variable(2, integerVariable, "added")
            .variable(3, integerVariable, "removed")
            .variable(4, integerVariable, "kept");

        setup.run(player, builder);

        EXPECT_EQ(setup.variable(player, 1), 0);
        EXPECT_EQ(setup.variable(player, 2), 1);
        EXPECT_EQ(setup.variable(player, 3), 0);
        EXPECT_EQ(setup.variable(player, 4), 1);
        EXPECT_THAT(setup.mHost.mLog, IsEmpty());
    }

    // Only a note the player did not hold is told to the player (FalloutNV.exe 0x966A70: a held note leaves the text
    // empty and 0x7753AC shows nothing)
    TEST(FalloutScriptPlayerProgressTest, only_a_new_note_is_told)
    {
        PlayerProgress progress;
        std::vector<FormId> told;
        progress.setNoteNotice([&told](FormId added) { told.push_back(added); });
        progress.addNote(note);
        progress.addNote(note);
        progress.addNote(otherNote);
        EXPECT_THAT(told, ElementsAre(note, otherNote));
    }

    // Fallout3.exe 0x48C3AD: Fallout 3 has 26 counters
    TEST(FalloutScriptPlayerProgressTest, fallout_3_has_fewer_counters)
    {
        PlayerProgress progress;
        FalloutScript::LevellingRules rules;
        rules.mGame = FalloutScript::Game::Fallout3;
        progress.setRules(rules);
        progress.modifyMiscStat(25, 1);
        progress.modifyMiscStat(26, 1);
        EXPECT_EQ(progress.miscStat(25), 1);
        EXPECT_EQ(progress.miscStat(26), 0);
    }

    TEST(FalloutScriptPlayerProgressTest, a_counter_of_the_pipboy_tells_its_listener_what_it_gained)
    {
        PlayerProgress progress;
        std::vector<std::pair<int, int>> told;
        progress.setMiscStatListener([&](int stat, int amount) { told.emplace_back(stat, amount); });
        progress.modifyMiscStat(27, 1);
        progress.modifyMiscStat(3, 40);
        progress.modifyMiscStat(3, 0);
        // A counter the games do not have counts for nothing, as far as the listener is concerned
        progress.modifyMiscStat(FalloutScript::miscStatCount, 1);
        progress.modifyMiscStat(-1, 1);
        EXPECT_THAT(told, ElementsAre(Pair(27, 1), Pair(3, 40)));
        // The listener is told after the change, and may ask for the counter
        progress.setMiscStatListener([&](int stat, int) { told.emplace_back(stat, progress.miscStat(stat)); });
        progress.modifyMiscStat(3, 2);
        EXPECT_EQ(told.back(), std::make_pair(3, 42));
        progress.setMiscStatListener(nullptr);
        progress.modifyMiscStat(3, 2);
        EXPECT_EQ(told.size(), 3u);
    }
}
