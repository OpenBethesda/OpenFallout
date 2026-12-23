#include "scriptbuilder.hpp"

#include <components/falloutscript/chargen.hpp>
#include <components/falloutscript/extendercommands.hpp>
#include <components/falloutscript/objects.hpp>
#include <components/falloutscript/savestate.hpp>
#include <components/falloutscript/vanillacommands.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <limits>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace
{
    using namespace testing;
    using namespace FalloutScriptTest;
    using FalloutScript::Chargen;
    using FalloutScript::ChargenPage;
    using FalloutScript::FormId;
    using FalloutScript::Game;
    using FalloutScript::ObjectScripts;
    namespace BlockType = FalloutScript::BlockType;

    constexpr int strength = 5;
    constexpr int perception = 6;
    constexpr int endurance = 7;
    constexpr int luck = 11;
    constexpr int barter = 32;
    constexpr int bigGuns = 33;
    constexpr int guns = 41;
    constexpr int survival = 44;
    constexpr int unarmed = 45;

    std::vector<int> numbersOf(const std::vector<FalloutScript::ChargenSkill>& skills)
    {
        std::vector<int> numbers;
        for (const FalloutScript::ChargenSkill& skill : skills)
            numbers.push_back(skill.mNumber);
        return numbers;
    }

    TEST(FalloutScriptChargenTest, a_new_character_has_five_in_each_attribute_and_five_points_to_give)
    {
        const Chargen chargen;
        for (int attribute = 5; attribute <= 11; ++attribute)
            EXPECT_EQ(chargen.attribute(attribute), 5);
        EXPECT_EQ(chargen.pointsLeft(), 5);
        // the numbers that are not attributes
        EXPECT_EQ(chargen.attribute(4), 0);
        EXPECT_EQ(chargen.attribute(12), 0);
    }

    TEST(FalloutScriptChargenTest, points_are_given_only_while_there_are_some_and_within_the_limits)
    {
        Chargen chargen;
        EXPECT_TRUE(chargen.adjustAttribute(strength, 3));
        EXPECT_EQ(chargen.attribute(strength), 8);
        EXPECT_EQ(chargen.pointsLeft(), 2);
        // two are left: one more fits, and so do two, but not three
        EXPECT_FALSE(chargen.adjustAttribute(perception, 3));
        EXPECT_EQ(chargen.attribute(perception), 5);
        EXPECT_TRUE(chargen.adjustAttribute(perception, 2));
        EXPECT_EQ(chargen.pointsLeft(), 0);
        EXPECT_FALSE(chargen.adjustAttribute(endurance, 1));
        // taking points back gives them to the others
        EXPECT_TRUE(chargen.adjustAttribute(strength, -4));
        EXPECT_EQ(chargen.attribute(strength), 4);
        EXPECT_TRUE(chargen.adjustAttribute(endurance, 1));
        EXPECT_EQ(chargen.pointsLeft(), 3);
    }

    TEST(FalloutScriptChargenTest, an_attribute_stays_between_one_and_ten)
    {
        Chargen chargen;
        EXPECT_TRUE(chargen.adjustAttribute(luck, -4));
        EXPECT_EQ(chargen.attribute(luck), 1);
        EXPECT_FALSE(chargen.adjustAttribute(luck, -1));
        EXPECT_EQ(chargen.attribute(luck), 1);
        EXPECT_EQ(chargen.pointsLeft(), 9);
        EXPECT_TRUE(chargen.adjustAttribute(strength, 5));
        EXPECT_EQ(chargen.attribute(strength), 10);
        EXPECT_FALSE(chargen.adjustAttribute(strength, 1));
        EXPECT_FALSE(chargen.adjustAttribute(3, 1));
        EXPECT_FALSE(chargen.adjustAttribute(12, 1));
    }

    TEST(FalloutScriptChargenTest, a_change_far_out_of_the_range_changes_nothing)
    {
        Chargen chargen;
        EXPECT_FALSE(chargen.adjustAttribute(strength, std::numeric_limits<int>::max()));
        EXPECT_FALSE(chargen.adjustAttribute(strength, std::numeric_limits<int>::min()));
        EXPECT_FALSE(chargen.adjustAttribute(strength, 10));
        EXPECT_FALSE(chargen.adjustAttribute(strength, -10));
        EXPECT_EQ(chargen.attribute(strength), 5);
    }

    TEST(FalloutScriptChargenTest, attributes_that_were_set_are_kept_within_the_limits_and_can_cost_more_than_there_is)
    {
        Chargen chargen;
        chargen.setAttributes({ 10, 10, 10, 10, 0, 12, 5 });
        EXPECT_EQ(chargen.attribute(strength), 10);
        EXPECT_EQ(chargen.attribute(9), 1);
        EXPECT_EQ(chargen.attribute(10), 10);
        EXPECT_EQ(chargen.pointsLeft(), 40 - 56);
        // nothing can be given, but points can be taken back
        EXPECT_FALSE(chargen.adjustAttribute(luck, 1));
        EXPECT_TRUE(chargen.adjustAttribute(strength, -1));
    }

    TEST(
        FalloutScriptChargenTest, a_skill_is_two_plus_twice_its_attribute_plus_half_the_luck_up_and_fifteen_when_tagged)
    {
        Chargen chargen;
        // Barter is governed by charisma: 2 + 2 * 5 + 5 / 2 rounded up (the games round the half of the luck up)
        EXPECT_EQ(chargen.skillValue(barter), 15);
        chargen.adjustAttribute(luck, 1);
        EXPECT_EQ(chargen.skillValue(barter), 2 + 10 + 3);
        ASSERT_TRUE(chargen.toggleTag(barter));
        EXPECT_EQ(chargen.skillValue(barter), 2 + 10 + 3 + 15);
        // the unarmed skill is governed by endurance
        chargen.adjustAttribute(endurance, 2);
        EXPECT_EQ(chargen.skillValue(unarmed), 2 + 14 + 3);
        EXPECT_EQ(chargen.skillValue(4), 0);
    }

    TEST(FalloutScriptChargenTest, the_skills_of_a_game_are_thirteen_and_differ_in_two)
    {
        const std::vector<int> fallout3 = numbersOf(Chargen::skillsOf(Game::Fallout3));
        const std::vector<int> newVegas = numbersOf(Chargen::skillsOf(Game::NewVegas));
        EXPECT_THAT(fallout3, ElementsAre(32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 45));
        EXPECT_THAT(newVegas, ElementsAre(32, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45));
        const Chargen vegas(Game::NewVegas);
        EXPECT_TRUE(vegas.isSkill(survival));
        EXPECT_FALSE(vegas.isSkill(bigGuns));
        EXPECT_EQ(Chargen::skillsOf(Game::NewVegas)[8].mEditorId, std::string("AVSmallGuns"));
        EXPECT_EQ(Chargen::skillsOf(Game::NewVegas)[11].mEditorId, std::string("AVThrowing"));
        EXPECT_EQ(Chargen::skillsOf(Game::Fallout3)[9].mEditorId, std::string("AVSmallGuns"));
        // The files name every actor value record with AV in front, and the text of a skill is found by that name
        for (const Game game : { Game::Fallout3, Game::NewVegas })
            for (const FalloutScript::ChargenSkill& skill : Chargen::skillsOf(game))
                EXPECT_EQ(std::string(skill.mEditorId).rfind("AV", 0), 0u) << skill.mEditorId;
    }

    TEST(FalloutScriptChargenTest, three_skills_are_tagged_and_a_tag_can_be_taken_off)
    {
        Chargen chargen;
        EXPECT_TRUE(chargen.toggleTag(guns));
        EXPECT_TRUE(chargen.toggleTag(barter));
        EXPECT_TRUE(chargen.toggleTag(survival));
        EXPECT_FALSE(chargen.toggleTag(unarmed));
        EXPECT_FALSE(chargen.tagged(unarmed));
        EXPECT_THAT(chargen.tags(), ElementsAre(barter, guns, survival));
        EXPECT_TRUE(chargen.toggleTag(guns));
        EXPECT_FALSE(chargen.tagged(guns));
        EXPECT_TRUE(chargen.toggleTag(unarmed));
        EXPECT_THAT(chargen.tags(), ElementsAre(barter, survival, unarmed));
    }

    TEST(FalloutScriptChargenTest, what_is_no_skill_of_the_game_is_not_tagged)
    {
        Chargen chargen(Game::NewVegas);
        EXPECT_FALSE(chargen.toggleTag(bigGuns));
        EXPECT_FALSE(chargen.toggleTag(strength));
        chargen.setTags({ bigGuns, barter, barter, guns, survival, unarmed });
        EXPECT_THAT(chargen.tags(), ElementsAre(barter, guns, survival));
    }

    TEST(FalloutScriptChargenTest, two_traits_are_picked_and_a_pick_can_be_let_go)
    {
        Chargen chargen;
        EXPECT_TRUE(chargen.toggleTrait(0x100));
        EXPECT_TRUE(chargen.toggleTrait(0x200));
        EXPECT_FALSE(chargen.toggleTrait(0x300));
        EXPECT_THAT(chargen.traits(), ElementsAre(0x100u, 0x200u));
        EXPECT_TRUE(chargen.toggleTrait(0x100));
        EXPECT_FALSE(chargen.hasTrait(0x100));
        EXPECT_TRUE(chargen.toggleTrait(0x300));
        EXPECT_THAT(chargen.traits(), ElementsAre(0x200u, 0x300u));
        EXPECT_FALSE(chargen.toggleTrait(0));
        chargen.setTraits({ 0x1, 0x1, 0, 0x2, 0x3 });
        EXPECT_THAT(chargen.traits(), ElementsAre(0x1u, 0x2u));
    }

    TEST(FalloutScriptChargenTest, a_name_is_cleaned_and_cut_to_the_length_that_fits)
    {
        Chargen chargen;
        EXPECT_EQ(chargen.setName("  Courier\tSix \n"), "CourierSix");
        EXPECT_EQ(chargen.name(), "CourierSix");
        EXPECT_EQ(chargen.setName("  The Chosen One  "), "The Chosen One");
        EXPECT_EQ(chargen.setName(""), "");
        const std::string longName(40, 'a');
        EXPECT_EQ(chargen.setName(longName), std::string(31, 'a'));
        // the cut does not split a character of UTF-8: 30 letters and a two-byte character end at 32
        const std::string accented = std::string(30, 'b') + "\xC3\xA9" + "xyz";
        EXPECT_EQ(chargen.setName(accented), std::string(30, 'b'));
        // a name that ends in a space after the cut loses it
        EXPECT_EQ(chargen.setName(std::string(30, 'c') + " dd"), std::string(30, 'c'));
    }

    TEST(FalloutScriptChargenTest, the_sex_and_race_are_none_until_the_player_picks)
    {
        Chargen chargen;
        EXPECT_FALSE(chargen.female().has_value());
        EXPECT_EQ(chargen.race(), 0u);
        chargen.setFemale(true);
        chargen.setRace(0x19);
        EXPECT_EQ(chargen.female(), std::optional<bool>(true));
        EXPECT_EQ(chargen.race(), 0x19u);
        chargen.clear();
        EXPECT_FALSE(chargen.female().has_value());
        EXPECT_EQ(chargen.race(), 0u);
    }

    TEST(FalloutScriptChargenTest, the_look_the_player_picked_keeps_step_with_the_sex_and_race)
    {
        Chargen chargen;
        EXPECT_FALSE(chargen.look().has_value());
        FalloutScript::FaceLook look;
        look.mRace = 0x19;
        look.mFemale = true;
        look.mHair = 0x44;
        look.mShape[3] = 0.5f;
        chargen.setLook(look);
        EXPECT_EQ(chargen.female(), std::optional<bool>(true));
        EXPECT_EQ(chargen.race(), 0x19u);
        ASSERT_TRUE(chargen.look().has_value());
        EXPECT_EQ(chargen.look()->mHair, 0x44u);
        EXPECT_FLOAT_EQ(chargen.look()->mShape[3], 0.5f);
        // The sex and race that a script sets are in the look too
        chargen.setFemale(false);
        chargen.setRace(0x20);
        EXPECT_FALSE(chargen.look()->mFemale);
        EXPECT_EQ(chargen.look()->mRace, 0x20u);
        chargen.clear();
        EXPECT_FALSE(chargen.look().has_value());
    }

    TEST(FalloutScriptChargenTest, the_screens_of_a_menu_come_one_after_the_other)
    {
        Chargen chargen;
        EXPECT_FALSE(chargen.menuOpen());
        EXPECT_EQ(chargen.page(), std::nullopt);
        EXPECT_EQ(chargen.finishPage(), std::nullopt);

        chargen.open({ ChargenPage::Special, ChargenPage::Skills }, { 3, 4 });
        EXPECT_TRUE(chargen.menuOpen());
        EXPECT_EQ(chargen.page(), std::optional<ChargenPage>(ChargenPage::Special));
        EXPECT_THAT(chargen.values(), ElementsAre(3, 4));
        const std::uint32_t first = chargen.serial();

        EXPECT_EQ(chargen.finishPage(), std::optional<ChargenPage>(ChargenPage::Special));
        EXPECT_EQ(chargen.page(), std::optional<ChargenPage>(ChargenPage::Skills));
        // the next screen is another one even if it were the same page
        EXPECT_NE(chargen.serial(), first);

        EXPECT_EQ(chargen.finishPage(), std::optional<ChargenPage>(ChargenPage::Skills));
        EXPECT_FALSE(chargen.menuOpen());
        EXPECT_EQ(chargen.page(), std::nullopt);
    }

    TEST(FalloutScriptChargenTest, the_character_is_a_new_one_until_the_player_has_been_through_special)
    {
        Chargen chargen;
        EXPECT_FALSE(chargen.specialMade());
        chargen.open({ ChargenPage::Name, ChargenPage::Special });
        chargen.finishPage();
        EXPECT_FALSE(chargen.specialMade());
        chargen.finishPage();
        EXPECT_TRUE(chargen.specialMade());
        chargen.clear();
        EXPECT_FALSE(chargen.specialMade());
    }

    TEST(FalloutScriptChargenTest, a_menu_asked_for_while_one_is_open_waits_its_turn)
    {
        Chargen chargen;
        chargen.open({ ChargenPage::Name }, { 1 });
        chargen.open({ ChargenPage::Race }, { 2 });
        EXPECT_EQ(chargen.page(), std::optional<ChargenPage>(ChargenPage::Name));
        EXPECT_THAT(chargen.values(), ElementsAre(1));
        chargen.finishPage();
        EXPECT_EQ(chargen.page(), std::optional<ChargenPage>(ChargenPage::Race));
        // and it has the values it was asked for with, not those of the menu before
        EXPECT_THAT(chargen.values(), ElementsAre(2));
    }

    TEST(FalloutScriptChargenTest, a_screen_has_the_number_of_the_menu_it_belongs_to)
    {
        Chargen chargen;
        EXPECT_EQ(chargen.menu(), 0);
        chargen.open({ ChargenPage::Race }, {}, 1036);
        chargen.open({ ChargenPage::Special, ChargenPage::Skills }, {}, 1048);
        EXPECT_EQ(chargen.menu(), 1036);
        chargen.finishPage();
        EXPECT_EQ(chargen.menu(), 1048);
        chargen.finishPage();
        EXPECT_EQ(chargen.menu(), 1048);
        chargen.finishPage();
        EXPECT_EQ(chargen.menu(), 0);
        EXPECT_FALSE(chargen.menuOpen());
    }

    TEST(FalloutScriptChargenTest, the_screen_of_the_sex_and_race_does_not_ask_for_a_name_by_itself)
    {
        Chargen chargen;
        chargen.open({ ChargenPage::Race });
        EXPECT_EQ(chargen.page(), std::optional<ChargenPage>(ChargenPage::Race));
        chargen.finishPage();
        EXPECT_FALSE(chargen.menuOpen());
    }

    TEST(FalloutScriptChargenTest, a_screen_of_special_gives_out_the_points_it_was_asked_for)
    {
        Chargen chargen;
        EXPECT_EQ(chargen.pointTotal(), 40);
        chargen.open({ ChargenPage::Special }, {}, 1060, 30);
        EXPECT_EQ(chargen.pointTotal(), 30);
        chargen.setAttributes({ 1, 1, 1, 1, 1, 1, 1 });
        EXPECT_EQ(chargen.pointsLeft(), 23);
        EXPECT_TRUE(chargen.adjustAttribute(5, 9));
        EXPECT_FALSE(chargen.adjustAttribute(6, 9 + 14));
        EXPECT_TRUE(chargen.adjustAttribute(6, 9));
        EXPECT_FALSE(chargen.adjustAttribute(7, 6));
        EXPECT_TRUE(chargen.adjustAttribute(7, 5));
        EXPECT_EQ(chargen.pointsLeft(), 0);
        // a count out of what the attributes can come to is brought within it
        chargen.finishPage();
        chargen.open({ ChargenPage::Special }, {}, 0, 500);
        EXPECT_EQ(chargen.pointTotal(), 70);
        chargen.finishPage();
        chargen.open({ ChargenPage::Special }, {}, 0, 2);
        EXPECT_EQ(chargen.pointTotal(), 7);
    }

    TEST(FalloutScriptChargenTest, the_second_screen_of_special_has_its_own_total)
    {
        Chargen chargen;
        chargen.open({ ChargenPage::Special }, {}, 0, 40);
        chargen.open({ ChargenPage::Special }, {}, 0, 2, true);
        EXPECT_EQ(chargen.pointTotal(), 40);
        chargen.finishPage();
        EXPECT_EQ(chargen.pointTotal(), 35 + 2);
    }

    TEST(FalloutScriptChargenTest, a_screen_of_skills_lets_as_many_be_tagged_as_it_was_asked_for)
    {
        Chargen chargen;
        EXPECT_EQ(chargen.tagsAllowed(), 3);
        chargen.open({ ChargenPage::Skills }, {}, 0, 1);
        EXPECT_EQ(chargen.tagsAllowed(), 1);
        EXPECT_TRUE(chargen.toggleTag(32));
        EXPECT_FALSE(chargen.toggleTag(41));
        chargen.setTags({ 41, 42, 43 });
        EXPECT_THAT(chargen.tags(), ElementsAre(41));
        chargen.finishPage();
        // the tags that are there stay when more are added
        chargen.open({ ChargenPage::Skills }, {}, 0, 2, true);
        EXPECT_EQ(chargen.tagsAllowed(), 3);
        chargen.finishPage();
        chargen.open({ ChargenPage::Skills }, {}, 0, 900);
        EXPECT_EQ(chargen.tagsAllowed(), static_cast<int>(chargen.skills().size()));
    }

    TEST(FalloutScriptChargenTest, a_skill_that_is_tagged_in_a_place_counts_as_tagged)
    {
        Chargen chargen;
        chargen.setAttributes({ 5, 5, 5, 5, 5, 5, 5 });
        const int untagged = chargen.skillValue(41);
        EXPECT_TRUE(chargen.setTagSlot(2, 41));
        EXPECT_TRUE(chargen.tagged(41));
        EXPECT_EQ(chargen.skillValue(41), untagged + Chargen::tagBonus);
        EXPECT_THAT(chargen.tags(), ElementsAre(41));
        EXPECT_TRUE(chargen.toggleTag(41));
        EXPECT_FALSE(chargen.tagged(41));
        EXPECT_FALSE(chargen.tagged(0));
    }

    TEST(FalloutScriptChargenTest, a_new_game_starts_with_the_tags_of_the_class_in_their_places)
    {
        Chargen chargen;
        chargen.setClassTags({ 41, -1, 38, 7 });
        EXPECT_THAT(chargen.tags(), ElementsAre(38, 41));
        // the place without a skill is free, the others are written over
        EXPECT_TRUE(chargen.setTagSlot(0, 40));
        EXPECT_THAT(chargen.tags(), ElementsAre(38, 40));
    }

    TEST(FalloutScriptChargenTest, a_screen_of_special_is_not_done_while_more_points_are_given_than_it_has)
    {
        Chargen chargen;
        chargen.open({ ChargenPage::Special }, {}, 0, 30);
        chargen.setAttributes({ 5, 5, 5, 5, 5, 5, 5 });
        EXPECT_EQ(chargen.pointsLeft(), -5);
        EXPECT_EQ(chargen.finishPage(), std::nullopt);
        EXPECT_EQ(chargen.page(), std::optional<ChargenPage>(ChargenPage::Special));
        EXPECT_FALSE(chargen.specialMade());

        // The points are taken back, and then the screen is done, also with some left
        EXPECT_TRUE(chargen.adjustAttribute(5, -3));
        EXPECT_TRUE(chargen.adjustAttribute(6, -2));
        EXPECT_EQ(chargen.pointsLeft(), 0);
        EXPECT_TRUE(chargen.adjustAttribute(6, -1));
        EXPECT_EQ(chargen.finishPage(), std::optional<ChargenPage>(ChargenPage::Special));
        EXPECT_TRUE(chargen.specialMade());
    }

    TEST(FalloutScriptChargenTest, a_screen_of_skills_tells_what_was_tagged_and_let_go_when_it_was_asked_to_add)
    {
        Chargen chargen;
        chargen.setTags({ 32, 41, 45 });
        chargen.open({ ChargenPage::Skills }, {}, 0, 1, true);
        EXPECT_EQ(chargen.tagsAllowed(), 4);
        EXPECT_TRUE(chargen.toggleTag(41));
        EXPECT_TRUE(chargen.toggleTag(34));
        EXPECT_EQ(chargen.finishPage(), std::optional<ChargenPage>(ChargenPage::Skills));
        EXPECT_TRUE(chargen.lastFinishAdded());
        EXPECT_THAT(chargen.lastTagged(), ElementsAre(34));
        EXPECT_THAT(chargen.lastUntagged(), ElementsAre(41));

        // A screen that sets the tags is not one that adds
        chargen.open({ ChargenPage::Skills }, {}, 0, 3);
        EXPECT_EQ(chargen.finishPage(), std::optional<ChargenPage>(ChargenPage::Skills));
        EXPECT_FALSE(chargen.lastFinishAdded());
        EXPECT_THAT(chargen.lastTagged(), IsEmpty());
        EXPECT_THAT(chargen.lastUntagged(), IsEmpty());
    }

    TEST(FalloutScriptChargenTest, fallout_3_has_no_screen_for_traits)
    {
        Chargen chargen(Game::Fallout3);
        EXPECT_FALSE(chargen.hasTraits());
        chargen.open({ ChargenPage::Traits });
        EXPECT_FALSE(chargen.menuOpen());
        chargen.open({ ChargenPage::Traits, ChargenPage::Skills });
        EXPECT_EQ(chargen.page(), std::optional<ChargenPage>(ChargenPage::Skills));
    }

    constexpr FormId crate = 0x01000100;
    constexpr FormId scriptOfCrates = 0x01002000;
    constexpr std::uint16_t OpShowRaceMenu = 0x10DA;
    constexpr std::uint16_t OpShowBarberMenu = 0x11F1;
    constexpr std::uint16_t OpShowPlasticSurgeonMenu = 0x11F2;
    constexpr std::uint16_t OpTtwShowGeneProjector = 0x3800;
    constexpr std::uint16_t OpShowNameMenu = 0x10DC;
    constexpr std::uint16_t OpGetPlayerName = 0x11E1;
    constexpr std::uint16_t OpSetInChargen = 0x10E7;
    constexpr std::uint16_t OpGetInCharGen = 0x127F;
    constexpr std::uint16_t OpShowSpecialBook = 0x11E8;
    constexpr std::uint16_t OpShowSpecialBookParams = 0x11EE;
    constexpr std::uint16_t OpShowChargenMenu = 0x1197;
    constexpr std::uint16_t OpShowChargenMenuParams = 0x11B2;
    constexpr std::uint16_t OpShowChargenMenuModValues = 0x11F9;
    constexpr std::uint16_t OpShowTraitMenu = 0x1268;
    constexpr std::uint16_t OpSexChange = 0x11E7;
    constexpr std::uint16_t OpSetSpecialPoints = 0x1218;
    constexpr std::uint16_t OpAddSpecialPoints = 0x1219;
    constexpr std::uint16_t OpSetTagSkills = 0x121A;
    constexpr std::uint16_t OpAddTagSkills = 0x121B;
    constexpr std::uint16_t OpSetPlayerTagSkill = 0x11CD;
    constexpr std::uint16_t OpIsPlayerTagSkill = 0x11CE;
    constexpr std::uint32_t integerVariable = 1;

    struct Runner
    {
        FalloutScript::CommandTable mCommands;
        TestHost mHost;
        FalloutScript::Interpreter mInterpreter;
        std::map<FormId, ESM4::Script> mScripts;
        ObjectScripts mObjects{ mInterpreter, [this](FormId id) -> const ESM4::Script* {
                                   const auto found = mScripts.find(id);
                                   return found == mScripts.end() ? nullptr : &found->second;
                               } };
        Chargen mChargen;
        int mOpened = 0;
        std::vector<FormId> mSexChanged;
        std::vector<bool> mNewFace;

        explicit Runner(Game game = Game::NewVegas)
            : mCommands(FalloutScript::vanillaCommands(game))
            , mInterpreter(mHost, mCommands)
            , mChargen(game)
        {
            FalloutScript::addExtenderCommands(mCommands, game);
            // The player (base 0x7) and a woman (0x01000200, base 0x01000100) are characters; 0x01000300 is a creature
            FalloutScript::addChargenCommands(
                mInterpreter, mChargen, [this] { ++mOpened; },
                [](FormId reference) -> std::optional<FalloutScript::CharacterBase> {
                    if (reference == 0x14)
                        return FalloutScript::CharacterBase{ 0x7, false };
                    if (reference == 0x01000200)
                        return FalloutScript::CharacterBase{ 0x01000100, true };
                    return std::nullopt;
                },
                [this](FormId reference, bool newFace) {
                    mSexChanged.push_back(reference);
                    mNewFace.push_back(newFace);
                });
        }

        void run(const ScriptBuilder& builder)
        {
            ESM4::Script& record = mScripts[scriptOfCrates];
            record.mId = ESM::FormId::fromUint32(scriptOfCrates);
            record.mScript = builder.definition();
            mObjects.add(crate, scriptOfCrates);
            mObjects.trigger(crate, BlockType::OnActivate);
        }
    };

    TEST(FalloutScriptChargenCommandsTest, the_menu_commands_open_their_screens)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpShowNameMenu, arguments(0))
            + command(OpShowRaceMenu, arguments(0)) + command(OpShowSpecialBook, arguments(0)) + end());
        setup.run(builder);

        EXPECT_EQ(setup.mOpened, 3);
        EXPECT_EQ(setup.mChargen.page(), std::optional<ChargenPage>(ChargenPage::Name));
        setup.mChargen.finishPage();
        EXPECT_EQ(setup.mChargen.page(), std::optional<ChargenPage>(ChargenPage::Race));
        setup.mChargen.finishPage();
        EXPECT_EQ(setup.mChargen.page(), std::optional<ChargenPage>(ChargenPage::Special));
        EXPECT_THAT(setup.mHost.mLog, IsEmpty());
    }

    TEST(FalloutScriptChargenCommandsTest, the_gene_projector_of_tale_of_two_wastelands_opens_the_menu_of_the_race)
    {
        // The bytes of the call in the quest CG00 (stage 60) of the plugin: the code, a length of 0, and then the next
        // statement; where Fallout 3 has ShowRaceMenu
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpTtwShowGeneProjector, arguments(0))
            + command(OpGetPlayerName, arguments(0)) + end());
        setup.run(builder);

        EXPECT_EQ(setup.mOpened, 2);
        EXPECT_EQ(setup.mChargen.page(), std::optional<ChargenPage>(ChargenPage::Race));
        EXPECT_EQ(setup.mChargen.menu(), 1036);
        setup.mChargen.finishPage();
        EXPECT_EQ(setup.mChargen.page(), std::optional<ChargenPage>(ChargenPage::Name));
        EXPECT_THAT(setup.mHost.mLog, IsEmpty());
        EXPECT_EQ(setup.mInterpreter.takeMissingSummary(), "");
    }

    TEST(FalloutScriptChargenCommandsTest, the_gene_projector_is_not_a_command_of_fallout_3)
    {
        Runner setup(Game::Fallout3);
        ScriptBuilder builder;
        builder.code(
            scriptName() + begin(BlockType::OnActivate) + command(OpTtwShowGeneProjector, arguments(0)) + end());
        setup.run(builder);

        EXPECT_FALSE(setup.mChargen.menuOpen());
        EXPECT_EQ(setup.mInterpreter.takeMissingSummary(), "0x3800 (script extender) 1");
    }

    TEST(FalloutScriptChargenCommandsTest, the_barber_and_the_surgeon_open_the_face_menu_in_their_own_modes)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpShowBarberMenu, arguments(0))
            + command(OpShowPlasticSurgeonMenu, arguments(0)) + command(OpShowRaceMenu, arguments(0)) + end());
        setup.run(builder);

        EXPECT_EQ(setup.mChargen.page(), std::optional<ChargenPage>(ChargenPage::Race));
        EXPECT_EQ(setup.mChargen.menu(), 1036);
        EXPECT_EQ(setup.mChargen.values(), std::vector<double>{ 2.0 });
        setup.mChargen.finishPage();
        EXPECT_EQ(setup.mChargen.page(), std::optional<ChargenPage>(ChargenPage::Race));
        EXPECT_EQ(setup.mChargen.values(), std::vector<double>{ 3.0 });
        setup.mChargen.finishPage();
        EXPECT_EQ(setup.mChargen.page(), std::optional<ChargenPage>(ChargenPage::Race));
        EXPECT_TRUE(setup.mChargen.values().empty());
        setup.mChargen.finishPage();
        EXPECT_FALSE(setup.mChargen.menuOpen());
        EXPECT_THAT(setup.mHost.mLog, IsEmpty());
    }

    TEST(FalloutScriptChargenCommandsTest, the_name_is_asked_for_after_the_race_as_the_scripts_of_the_games_do)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpShowRaceMenu, arguments(0))
            + command(OpGetPlayerName, arguments(0)) + end());
        setup.run(builder);

        EXPECT_EQ(setup.mChargen.page(), std::optional<ChargenPage>(ChargenPage::Race));
        EXPECT_EQ(setup.mChargen.menu(), 1036);
        setup.mChargen.finishPage();
        EXPECT_EQ(setup.mChargen.page(), std::optional<ChargenPage>(ChargenPage::Name));
        EXPECT_EQ(setup.mChargen.menu(), 1051);
        setup.mChargen.finishPage();
        EXPECT_FALSE(setup.mChargen.menuOpen());
        EXPECT_THAT(setup.mHost.mLog, IsEmpty());
    }

    TEST(FalloutScriptChargenCommandsTest, the_menus_have_the_numbers_the_games_give_them)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpShowSpecialBook, arguments(0))
            + command(OpSetSpecialPoints, arguments(1).add(intArg(40)))
            + command(OpSetTagSkills, arguments(1).add(intArg(3))) + command(OpShowTraitMenu, arguments(0)) + end());
        setup.run(builder);

        std::vector<int> menus;
        while (setup.mChargen.menuOpen())
        {
            menus.push_back(setup.mChargen.menu());
            setup.mChargen.finishPage();
        }
        EXPECT_THAT(menus, ElementsAre(1060, 1048, 1048, 1084));
    }

    // FalloutNV.exe 0x7C5FB3: the book without a number has 35 points
    TEST(FalloutScriptChargenCommandsTest, the_book_without_a_number_has_35_points)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpShowSpecialBook, arguments(0)) + end());
        setup.run(builder);
        ASSERT_TRUE(setup.mChargen.menuOpen());
        EXPECT_EQ(setup.mChargen.pointTotal(), 35);
    }

    // The book's number is the total of the seven as it is, and Done needs the seven to add up to it (FalloutNV.exe
    // 0x7C608F, 0x7C65B6)
    TEST(FalloutScriptChargenCommandsTest, the_book_is_done_only_when_the_seven_add_up_to_its_number)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + command(OpShowSpecialBookParams, arguments(1).add(intArg(80))) + end());
        setup.run(builder);
        ASSERT_TRUE(setup.mChargen.menuOpen());
        EXPECT_EQ(setup.mChargen.pointTotal(), 80);
        // Seven tens are 70, never 80: the screen cannot be done
        for (int attribute = 5; attribute < 12; ++attribute)
            while (setup.mChargen.adjustAttribute(attribute, 1))
            {
            }
        EXPECT_FALSE(setup.mChargen.finishPage());
    }

    // SetTagSkills n k with k other than 1 lets n new tags be picked beside those the player has (0x5D73A1-0x5D73B4)
    TEST(FalloutScriptChargenCommandsTest, set_tag_skills_with_a_second_number_not_1_does_not_count_the_tags_held)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + command(OpSetTagSkills, arguments(2).add(intArg(1)).add(intArg(1)))
            + command(OpSetTagSkills, arguments(2).add(intArg(1)).add(intArg(0))) + end());
        setup.run(builder);
        EXPECT_EQ(setup.mChargen.tagsAllowed(), 1);
        EXPECT_TRUE(setup.mChargen.toggleTag(32));
        setup.mChargen.finishPage();
        EXPECT_EQ(setup.mChargen.tagsAllowed(), 2);
        EXPECT_TRUE(setup.mChargen.toggleTag(41));
    }

    TEST(FalloutScriptChargenCommandsTest, the_menu_with_numbers_counts_the_tags_held_whatever_its_second_number)
    {
        // ShowChargenMenuParams opens the skills with the flag 1 (0x5D71B5); its second number is not read
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + command(OpSetTagSkills, arguments(2).add(intArg(1)).add(intArg(1)))
            + command(OpShowChargenMenuParams, arguments(3).add(intArg(0)).add(intArg(0)).add(intArg(2))) + end());
        setup.run(builder);
        EXPECT_TRUE(setup.mChargen.toggleTag(32));
        setup.mChargen.finishPage();
        EXPECT_EQ(setup.mChargen.tagsAllowed(), 2);
    }

    TEST(FalloutScriptChargenCommandsTest, the_menu_with_numbers_opens_the_screen_of_the_first_number_or_else_the_third)
    {
        {
            Runner setup;
            ScriptBuilder builder;
            builder.code(scriptName() + begin(BlockType::OnActivate)
                + command(OpShowChargenMenuParams, arguments(3).add(intArg(42)).add(intArg(0)).add(intArg(2))) + end());
            setup.run(builder);
            EXPECT_EQ(setup.mChargen.page(), std::optional<ChargenPage>(ChargenPage::Special));
            EXPECT_EQ(setup.mChargen.pointTotal(), 42);
            EXPECT_THAT(setup.mChargen.values(), ElementsAre(42, 0, 2));
            setup.mChargen.finishPage();
            EXPECT_FALSE(setup.mChargen.menuOpen());
            // Params sets (0x7062A0 add 0, 0x5D71B4)
            EXPECT_FALSE(setup.mChargen.lastFinishAdded());
        }
        {
            // ModValues adds (add 1, 0x5D7254)
            Runner setup;
            ScriptBuilder builder;
            builder.code(scriptName() + begin(BlockType::OnActivate)
                + command(OpShowChargenMenuModValues, arguments(3).add(intArg(3)).add(intArg(0)).add(intArg(0)))
                + end());
            setup.run(builder);
            EXPECT_EQ(setup.mChargen.page(), std::optional<ChargenPage>(ChargenPage::Special));
            setup.mChargen.finishPage();
            EXPECT_TRUE(setup.mChargen.lastFinishAdded());
        }
        {
            Runner setup;
            ScriptBuilder builder;
            builder.code(scriptName() + begin(BlockType::OnActivate)
                + command(OpShowChargenMenuParams, arguments(3).add(intArg(0)).add(intArg(5)).add(intArg(2))) + end());
            setup.run(builder);
            EXPECT_EQ(setup.mChargen.page(), std::optional<ChargenPage>(ChargenPage::Skills));
            EXPECT_EQ(setup.mChargen.tagsAllowed(), 2);
        }
        {
            // with no number, and without the numbers, the games open nothing; ShowChargenMenu has no parameter list,
            // so its parse fails and it stops the script (0x5D71A6)
            Runner setup;
            ScriptBuilder builder;
            builder.code(scriptName() + begin(BlockType::OnActivate)
                + command(OpShowChargenMenuParams, arguments(3).add(intArg(0)).add(intArg(4)).add(intArg(0)))
                + command(OpShowChargenMenu, arguments(0))
                // not reached: the failure stops the script
                + command(OpShowChargenMenuParams, arguments(3).add(intArg(42)).add(intArg(0)).add(intArg(0))) + end());
            setup.run(builder);
            EXPECT_FALSE(setup.mChargen.menuOpen());
            EXPECT_EQ(setup.mOpened, 0);
        }
    }

    TEST(FalloutScriptChargenCommandsTest, the_points_of_special_are_given_out_or_added_as_the_script_asks)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + command(OpSetSpecialPoints, arguments(1).add(intArg(33)))
            + command(OpAddSpecialPoints, arguments(1).add(intArg(2)))
            + command(OpSetSpecialPoints, arguments(1).add(intArg(0))) + end());
        setup.run(builder);

        // the call with 0 opens nothing
        EXPECT_EQ(setup.mOpened, 2);
        EXPECT_EQ(setup.mChargen.page(), std::optional<ChargenPage>(ChargenPage::Special));
        EXPECT_EQ(setup.mChargen.pointTotal(), 33);
        // the points that are added are on top of what the attributes come to when the screen opens
        setup.mChargen.setAttributes({ 3, 3, 3, 3, 3, 3, 3 });
        setup.mChargen.finishPage();
        EXPECT_EQ(setup.mChargen.page(), std::optional<ChargenPage>(ChargenPage::Special));
        EXPECT_EQ(setup.mChargen.pointTotal(), 21 + 2);
        setup.mChargen.setAttributes({ 4, 4, 4, 4, 4, 4, 4 });
        EXPECT_EQ(setup.mChargen.pointTotal(), 28 + 2);
        EXPECT_EQ(setup.mChargen.pointsLeft(), 2);
        setup.mChargen.finishPage();
        EXPECT_FALSE(setup.mChargen.menuOpen());
    }

    TEST(FalloutScriptChargenCommandsTest, a_count_that_is_huge_or_not_a_number_is_kept_within_what_a_screen_can_show)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + command(OpAddSpecialPoints, arguments(1).add(intArg(2147483647)))
            + command(OpSetTagSkills, arguments(1).add(intArg(-5))) + end());
        setup.run(builder);

        // the call with a negative count opens nothing, and the huge one gives what the limits allow
        EXPECT_EQ(setup.mOpened, 1);
        EXPECT_EQ(setup.mChargen.page(), std::optional<ChargenPage>(ChargenPage::Special));
        EXPECT_EQ(setup.mChargen.pointTotal(), 70);
    }

    TEST(FalloutScriptChargenCommandsTest, the_tags_are_picked_up_to_the_count_the_script_asks_for)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + command(OpSetTagSkills, arguments(2).add(intArg(2)).add(intArg(1)))
            + command(OpAddTagSkills, arguments(1).add(intArg(1))) + end());
        setup.run(builder);

        EXPECT_EQ(setup.mChargen.page(), std::optional<ChargenPage>(ChargenPage::Skills));
        EXPECT_EQ(setup.mChargen.tagsAllowed(), 2);
        EXPECT_TRUE(setup.mChargen.toggleTag(32));
        EXPECT_TRUE(setup.mChargen.toggleTag(41));
        EXPECT_FALSE(setup.mChargen.toggleTag(45));
        setup.mChargen.finishPage();
        // one more than the two that are tagged
        EXPECT_EQ(setup.mChargen.page(), std::optional<ChargenPage>(ChargenPage::Skills));
        EXPECT_EQ(setup.mChargen.tagsAllowed(), 3);
        EXPECT_TRUE(setup.mChargen.toggleTag(45));
        EXPECT_FALSE(setup.mChargen.toggleTag(43));
        EXPECT_THAT(setup.mChargen.tags(), ElementsAre(32, 41, 45));
    }

    TEST(FalloutScriptChargenCommandsTest, the_tags_a_script_puts_in_places_start_the_screen_of_skills)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.variable(1, integerVariable, "before");
        builder.variable(2, integerVariable, "other");
        builder.variable(3, integerVariable, "after");
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + setTo(var('s', 1), callToken(OpIsPlayerTagSkill, arguments(1).add(Bytes().u16(41))))
            + command(OpSetPlayerTagSkill, arguments(2).add(Bytes().u16(41)).add(intArg(0)))
            + command(OpSetPlayerTagSkill, arguments(2).add(Bytes().u16(34)).add(intArg(1)))
            + command(OpSetPlayerTagSkill, arguments(2).add(Bytes().u16(37)).add(intArg(2)))
            + setTo(var('s', 2), callToken(OpIsPlayerTagSkill, arguments(1).add(Bytes().u16(40))))
            + setTo(var('s', 3), callToken(OpIsPlayerTagSkill, arguments(1).add(Bytes().u16(41))))
            + command(OpSetTagSkills, arguments(1).add(intArg(3))) + end());
        setup.run(builder);

        EXPECT_EQ(setup.mObjects.instance(crate)->variable(1), 0);
        EXPECT_EQ(setup.mObjects.instance(crate)->variable(2), 0);
        EXPECT_EQ(setup.mObjects.instance(crate)->variable(3), 1);
        EXPECT_THAT(setup.mChargen.tags(), ElementsAre(34, 37, 41));
        // all three are tagged, so a fourth is not
        EXPECT_FALSE(setup.mChargen.toggleTag(40));
        // a skill put in a second place stays in the first too (FalloutNV.exe 0x5F6EA9), and is one tag; a number that
        // is no skill is no tag
        EXPECT_TRUE(setup.mChargen.setTagSlot(0, 34));
        EXPECT_THAT(setup.mChargen.tags(), ElementsAre(34, 37));
        // the fourth place is taken by the next skill that is ticked
        EXPECT_TRUE(setup.mChargen.toggleTag(41));
        EXPECT_THAT(setup.mChargen.tags(), ElementsAre(34, 37, 41));
        EXPECT_TRUE(setup.mChargen.setTagSlot(2, 34));
        EXPECT_THAT(setup.mChargen.tags(), ElementsAre(34, 41));
        EXPECT_FALSE(setup.mChargen.setTagSlot(0, 3));
        EXPECT_FALSE(setup.mChargen.setTagSlot(-1, 34));
        EXPECT_THAT(setup.mHost.mLog, IsEmpty());
    }

    // NV 0x5C65A0
    TEST(FalloutScriptChargenCommandsTest, sex_change_turns_the_sex_of_a_character_or_of_the_player)
    {
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t player = builder.form(0x14);
        const std::uint16_t woman = builder.form(0x01000200);
        builder.code(scriptName()
            + begin(BlockType::OnActivate)
            // a character changes its own base: the woman becomes a man, the player stays as it was
            + command(OpSexChange, arguments(2).add(Bytes().u16(0)).add(intArg(1)), woman)
            // the sex it has already does nothing
            + command(OpSexChange, arguments(2).add(Bytes().u16(0)).add(intArg(1)), woman)
            // with no number the player's sex turns over, from the record's (male)
            + command(OpSexChange, arguments(0), player) + end());
        setup.run(builder);
        EXPECT_EQ(setup.mChargen.baseFemale(0x01000100), std::optional<bool>(false));
        EXPECT_EQ(setup.mChargen.female(), std::optional<bool>(true));
        EXPECT_THAT(setup.mSexChanged, ElementsAre(FormId(0x01000200), FormId(0x14)));
        // a character never gets a new face (0x5C66E3); the player with no face argument keeps its own (0x5C65CC)
        EXPECT_THAT(setup.mNewFace, ElementsAre(false, false));

        // a creature (and anything that is not a character) changes the player; any number but 1 is male
        Runner again;
        ScriptBuilder other;
        const std::uint16_t beast = other.form(0x01000300);
        other.code(scriptName() + begin(BlockType::OnActivate)
            + command(OpSexChange, arguments(2).add(Bytes().u16(1)).add(intArg(1)), beast)
            + command(OpSexChange, arguments(2).add(Bytes().u16(2)).add(intArg(1)), beast) + end());
        again.run(other);
        EXPECT_EQ(again.mChargen.female(), std::optional<bool>(false));
        EXPECT_THAT(again.mSexChanged, ElementsAre(FormId(0x14), FormId(0x14)));
        // the player with a face argument of 1 takes the face of a preset
        EXPECT_THAT(again.mNewFace, ElementsAre(true, true));
    }

    TEST(FalloutScriptChargenCommandsTest, the_sex_given_to_a_base_comes_back_with_the_save)
    {
        Chargen chargen(Game::NewVegas);
        chargen.setBaseFemale(0x01000100, true);
        FalloutScript::SaveWriter out;
        chargen.write(out);
        Chargen loaded(Game::NewVegas);
        FalloutScript::SaveReader in(out.bytes());
        loaded.read(in, FalloutScript::chargenSectionVersion);
        EXPECT_TRUE(in.atEnd());
        EXPECT_EQ(loaded.baseFemale(0x01000100), std::optional<bool>(true));
        EXPECT_EQ(loaded.baseFemale(0x01000101), std::nullopt);
    }

    TEST(FalloutScriptChargenCommandsTest, sex_change_takes_a_number_or_turns_the_sex_over)
    {
        Runner male;
        ScriptBuilder back;
        const std::uint16_t me = back.form(0x14);
        back.code(scriptName() + begin(BlockType::OnActivate)
            + command(OpSexChange, arguments(2).add(Bytes().u16(1)).add(intArg(1)), me)
            + command(OpSexChange, arguments(2).add(Bytes().u16(0)).add(intArg(1)), me) + end());
        male.run(back);
        EXPECT_EQ(male.mChargen.female(), std::optional<bool>(false));

        // no number turns the sex over, and a number other than 1 is male (0x5C6699-0x5C66BA)
        Runner over;
        ScriptBuilder turn;
        const std::uint16_t self = turn.form(0x14);
        turn.code(scriptName() + begin(BlockType::OnActivate)
            + command(OpSexChange, arguments(2).add(Bytes().u16(0)).add(intArg(0)), self)
            + command(OpSexChange, arguments(0), self) + end());
        over.run(turn);
        EXPECT_EQ(over.mChargen.female(), std::optional<bool>(true));
        Runner two;
        ScriptBuilder number;
        const std::uint16_t mine = number.form(0x14);
        number.code(scriptName() + begin(BlockType::OnActivate)
            + command(OpSexChange, arguments(2).add(Bytes().u16(1)).add(intArg(1)), mine)
            + command(OpSexChange, arguments(2).add(Bytes().u16(2)).add(intArg(0)), mine) + end());
        two.run(number);
        EXPECT_EQ(two.mChargen.female(), std::optional<bool>(false));
        // a compiled -1 is the word 0xFFFF, which the parser widens with its sign (0x5ADFD3): it turns the sex over
        Runner compiled;
        ScriptBuilder minus;
        const std::uint16_t widened = minus.form(0x14);
        minus.code(scriptName() + begin(BlockType::OnActivate)
            + command(OpSexChange, arguments(2).add(Bytes().u16(1)).add(intArg(1)), widened)
            + command(OpSexChange, arguments(2).add(Bytes().u16(0xFFFF)).add(intArg(0)), widened) + end());
        compiled.run(minus);
        EXPECT_EQ(compiled.mChargen.female(), std::optional<bool>(false));
    }

    TEST(FalloutScriptChargenCommandsTest, the_parameters_of_a_menu_are_kept_with_it)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + command(OpShowSpecialBookParams, arguments(1).add(intArg(7))) + end());
        setup.run(builder);

        EXPECT_EQ(setup.mChargen.page(), std::optional<ChargenPage>(ChargenPage::Special));
        EXPECT_THAT(setup.mChargen.values(), ElementsAre(7));
    }

    TEST(FalloutScriptChargenCommandsTest, the_trait_menu_opens_in_new_vegas_and_in_no_other_game)
    {
        {
            Runner setup(Game::NewVegas);
            ScriptBuilder builder;
            builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpShowTraitMenu, arguments(0)) + end());
            setup.run(builder);
            EXPECT_EQ(setup.mChargen.page(), std::optional<ChargenPage>(ChargenPage::Traits));
        }
        {
            // the command is not in the table of Fallout 3, so the call is no command at all
            Runner setup(Game::Fallout3);
            EXPECT_EQ(setup.mCommands.find("ShowTraitMenu"), nullptr);
            setup.mChargen.open({ ChargenPage::Traits });
            EXPECT_FALSE(setup.mChargen.menuOpen());
        }
    }

    TEST(FalloutScriptChargenCommandsTest, the_flag_of_the_making_of_a_character_is_set_and_asked)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + setTo(var('s', 1), callToken(OpGetInCharGen, Bytes()))
            + command(OpSetInChargen, arguments(1).add(intArg(1)))
            + setTo(var('s', 2), callToken(OpGetInCharGen, Bytes()))
            + command(OpSetInChargen, arguments(1).add(intArg(0)))
            + setTo(var('s', 3), callToken(OpGetInCharGen, Bytes())) + end());
        builder.variable(1, integerVariable, "before")
            .variable(2, integerVariable, "during")
            .variable(3, integerVariable, "after");
        setup.run(builder);

        EXPECT_EQ(setup.mObjects.instance(crate)->variable(1), 0);
        EXPECT_EQ(setup.mObjects.instance(crate)->variable(2), 1);
        EXPECT_EQ(setup.mObjects.instance(crate)->variable(3), 0);
        EXPECT_FALSE(setup.mChargen.inChargen());
    }

    TEST(FalloutScriptChargenTest, the_sex_race_and_look_are_saved_and_come_back)
    {
        Chargen chargen(Game::NewVegas);
        FalloutScript::FaceLook look;
        look.mRace = 0x19;
        look.mFemale = true;
        look.mHair = 0x44;
        look.mHairLength = 0.25f;
        look.mEyes = 0x55;
        look.mHairColour = { 10, 20, 30 };
        look.mHeadParts = { 7, 9 };
        look.mShape[3] = 1.5f;
        look.mAsymmetric[29] = -0.5f;
        look.mTone[49] = 2.f;
        chargen.setLook(look);

        FalloutScript::SaveWriter out;
        chargen.write(out);
        Chargen loaded(Game::NewVegas);
        FalloutScript::SaveReader in(out.bytes());
        loaded.read(in, FalloutScript::chargenSectionVersion);
        EXPECT_TRUE(in.atEnd());
        EXPECT_EQ(loaded.female(), std::optional<bool>(true));
        EXPECT_EQ(loaded.race(), 0x19u);
        ASSERT_TRUE(loaded.look().has_value());
        EXPECT_EQ(*loaded.look(), look);
    }

    TEST(FalloutScriptChargenTest, the_name_is_saved_and_comes_back_with_or_without_a_look)
    {
        // The name typed at the start is what &PCName; puts in the text of messages and lines: a game loaded from a
        // save made after it was typed (New Vegas, VCG01 stage 60, Mac round vigor-master-saveload60-nv) still has it
        Chargen named(Game::NewVegas);
        ASSERT_EQ(named.setName("Courier Six"), "Courier Six");
        FalloutScript::SaveWriter out;
        named.write(out);
        Chargen loaded(Game::NewVegas);
        loaded.setName("Someone Else");
        FalloutScript::SaveReader in(out.bytes());
        loaded.read(in, FalloutScript::chargenSectionVersion);
        EXPECT_TRUE(in.atEnd());
        EXPECT_EQ(loaded.name(), "Courier Six");
        EXPECT_FALSE(loaded.look().has_value());

        FalloutScript::FaceLook look;
        look.mRace = 0x19;
        named.setLook(look);
        FalloutScript::SaveWriter withLook;
        named.write(withLook);
        Chargen again(Game::NewVegas);
        FalloutScript::SaveReader inAgain(withLook.bytes());
        again.read(inAgain, FalloutScript::chargenSectionVersion);
        EXPECT_TRUE(inAgain.atEnd());
        EXPECT_EQ(again.name(), "Courier Six");
        ASSERT_TRUE(again.look().has_value());
        EXPECT_EQ(*again.look(), look);
    }

    TEST(FalloutScriptChargenTest, a_save_of_version_1_has_no_name_and_still_loads)
    {
        // Version 1 ended with the look: the flags of the sex, the race and no look here
        FalloutScript::SaveWriter old;
        old.boolean(true);
        old.boolean(true);
        old.form(0x19);
        old.boolean(false);
        Chargen loaded(Game::NewVegas);
        loaded.setName("From Before");
        FalloutScript::SaveReader in(old.bytes());
        loaded.read(in, 1);
        EXPECT_TRUE(in.atEnd());
        EXPECT_EQ(loaded.female(), std::optional<bool>(true));
        EXPECT_EQ(loaded.race(), 0x19u);
        EXPECT_EQ(loaded.name(), "");
    }

    TEST(FalloutScriptChargenTest, a_form_of_a_plugin_that_is_not_loaded_is_lost_and_a_hairless_look_is_not)
    {
        Chargen chargen(Game::NewVegas);
        FalloutScript::FaceLook look;
        look.mRace = 0x19;
        look.mHair = 0x44;
        look.mEyes = 0x55;
        chargen.setLook(look);
        FalloutScript::SaveWriter out;
        chargen.write(out);

        // The plugin of the hair is gone: the hair is lost and the record's own stands when it is asked for
        Chargen loaded(Game::NewVegas);
        FalloutScript::SaveReader in(
            out.bytes(), [](FalloutScript::FormId form) -> std::optional<FalloutScript::FormId> {
                if (form == 0x44)
                    return std::nullopt;
                return form;
            });
        loaded.read(in, FalloutScript::chargenSectionVersion);
        ASSERT_TRUE(loaded.look().has_value());
        EXPECT_EQ(loaded.look()->mHair, 0u);
        EXPECT_TRUE(loaded.hasLostForms());
        FalloutScript::FaceLook record;
        record.mRace = 0x1;
        record.mHair = 0x66;
        record.mEyes = 0x77;
        loaded.resolveLostForms(record);
        EXPECT_FALSE(loaded.hasLostForms());
        EXPECT_EQ(loaded.look()->mHair, 0x66u);
        // What was not lost is kept
        EXPECT_EQ(loaded.look()->mRace, 0x19u);
        EXPECT_EQ(loaded.look()->mEyes, 0x55u);

        // A look that has no hair on purpose (the null form) keeps it, saved and loaded and asked for
        look.mHair = 0;
        chargen.setLook(look);
        FalloutScript::SaveWriter hairless;
        chargen.write(hairless);
        Chargen kept(Game::NewVegas);
        FalloutScript::SaveReader again(hairless.bytes());
        kept.read(again, FalloutScript::chargenSectionVersion);
        EXPECT_FALSE(kept.hasLostForms());
        kept.resolveLostForms(record);
        EXPECT_EQ(kept.look()->mHair, 0u);
    }

    TEST(FalloutScriptChargenTest, a_new_look_ends_what_a_load_lost)
    {
        Chargen chargen(Game::NewVegas);
        FalloutScript::FaceLook look;
        look.mRace = 0x19;
        look.mHair = 0x44;
        look.mEyes = 0x55;
        chargen.setLook(look);
        FalloutScript::SaveWriter out;
        chargen.write(out);
        Chargen loaded(Game::NewVegas);
        FalloutScript::SaveReader in(
            out.bytes(), [](FalloutScript::FormId form) -> std::optional<FalloutScript::FormId> {
                return form == 0x44 ? std::nullopt : std::optional<FalloutScript::FormId>(form);
            });
        loaded.read(in, FalloutScript::chargenSectionVersion);
        ASSERT_TRUE(loaded.hasLostForms());
        // The screen sets a look that has no hair on purpose: that is not lost
        FalloutScript::FaceLook bald = *loaded.look();
        bald.mHair = 0;
        loaded.setLook(bald);
        EXPECT_FALSE(loaded.hasLostForms());
        FalloutScript::FaceLook record;
        record.mHair = 0x66;
        loaded.resolveLostForms(record);
        EXPECT_EQ(loaded.look()->mHair, 0u);
    }

    TEST(FalloutScriptChargenTest, a_character_that_picked_nothing_saves_nothing_but_the_flags)
    {
        Chargen chargen(Game::NewVegas);
        FalloutScript::SaveWriter out;
        chargen.write(out);
        Chargen loaded(Game::NewVegas);
        loaded.setFemale(true);
        FalloutScript::SaveReader in(out.bytes());
        loaded.read(in, FalloutScript::chargenSectionVersion);
        EXPECT_TRUE(in.atEnd());
        EXPECT_FALSE(loaded.female().has_value());
        EXPECT_EQ(loaded.race(), 0u);
        EXPECT_FALSE(loaded.look().has_value());
    }

    TEST(FalloutScriptChargenTest, the_revision_changes_with_the_sex_the_race_and_the_look_for_whoever_draws_the_player)
    {
        Chargen chargen;
        const std::uint32_t start = chargen.revision();
        // asking changes nothing
        chargen.female();
        chargen.look();
        EXPECT_EQ(chargen.revision(), start);

        chargen.setFemale(true);
        const std::uint32_t sex = chargen.revision();
        EXPECT_NE(sex, start);

        chargen.setRace(0x1000);
        const std::uint32_t race = chargen.revision();
        EXPECT_NE(race, sex);

        FalloutScript::FaceLook look;
        look.mRace = 0x1000;
        look.mHair = 0x2000;
        chargen.setLook(look);
        const std::uint32_t looked = chargen.revision();
        EXPECT_NE(looked, race);

        chargen.clear();
        EXPECT_NE(chargen.revision(), looked);
    }
}
