#include "scriptbuilder.hpp"

#include <components/falloutscript/animationcommands.hpp>
#include <components/falloutscript/animgroups.hpp>
#include <components/falloutscript/objects.hpp>
#include <components/falloutscript/vanillacommands.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <map>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace
{
    using namespace testing;
    using namespace FalloutScriptTest;
    using FalloutScript::FormId;
    using FalloutScript::Game;
    using FalloutScript::ObjectScripts;
    namespace OpenState = FalloutScript::OpenState;
    namespace BlockType = FalloutScript::BlockType;

    constexpr FormId gate = 0x01000100;
    constexpr FormId lever = 0x01000200;
    constexpr FormId scriptOfGate = 0x01002000;

    constexpr std::uint32_t integerVariable = 1;

    constexpr std::uint16_t OpPlayGroup = 0x1013;
    constexpr std::uint16_t OpGetOpenState = 0x109D;
    constexpr std::uint16_t OpSetOpenState = 0x10DD;
    constexpr std::uint16_t OpIsAnimPlaying = 0x1128;

    constexpr int left = 5;
    constexpr int forward = 3;

    class FakeAnimations : public FalloutScript::AnimationWorld
    {
    public:
        std::map<FormId, std::set<std::string>> mGroups;
        std::set<std::pair<FormId, std::string>> mPlaying;
        std::vector<std::pair<FormId, std::string>> mPlayed;
        std::vector<std::optional<int>> mFlags;
        std::vector<std::tuple<FormId, std::string, FormId>> mIdles;
        std::vector<std::tuple<FormId, std::string, std::string>> mSwapped;

        bool hasGroup(FormId reference, std::string_view group) override
        {
            const auto found = mGroups.find(reference);
            return found != mGroups.end() && found->second.count(std::string(group)) != 0;
        }

        bool playGroup(FormId reference, std::string_view group, std::optional<int> flag) override
        {
            if (!hasGroup(reference, group))
                return false;
            mFlags.push_back(flag);
            mPlayed.emplace_back(reference, std::string(group));
            mPlaying.emplace(reference, std::string(group));
            return true;
        }

        bool isGroupPlaying(FormId reference, std::string_view group) override
        {
            for (const auto& [owner, name] : mPlaying)
                if (owner == reference && (group.empty() || name == group))
                    return true;
            return false;
        }

        bool playIdle(FormId reference, std::string_view name, FormId idle) override
        {
            mIdles.emplace_back(reference, std::string(name), idle);
            return true;
        }

        bool swapTexture(FormId reference, std::string_view shape, std::string_view texture) override
        {
            mSwapped.emplace_back(reference, std::string(shape), std::string(texture));
            return true;
        }

        void finish(FormId reference, const std::string& group) { mPlaying.erase({ reference, group }); }
    };

    struct Runner
    {
        FalloutScript::CommandTable mCommands = FalloutScript::vanillaCommands(Game::NewVegas);
        TestHost mHost;
        FalloutScript::Interpreter mInterpreter{ mHost, mCommands };
        std::map<FormId, ESM4::Script> mScripts;
        ObjectScripts mObjects{ mInterpreter, [this](FormId id) -> const ESM4::Script* {
                                   const auto found = mScripts.find(id);
                                   return found == mScripts.end() ? nullptr : &found->second;
                               } };
        FakeAnimations mAnimations;
        FalloutScript::OpenStates mStates;

        explicit Runner(Game game = Game::NewVegas)
        {
            FalloutScript::addAnimationCommands(mInterpreter, mStates, mAnimations, game);
        }

        void run(const ScriptBuilder& builder)
        {
            ESM4::Script& record = mScripts[scriptOfGate];
            record.mId = ESM::FormId::fromUint32(scriptOfGate);
            record.mScript = builder.definition();
            mObjects.add(gate, scriptOfGate);
            mObjects.trigger(gate, BlockType::OnActivate);
        }

        double variable(std::uint32_t index)
        {
            FalloutScript::Instance* instance = mObjects.instance(gate);
            return instance != nullptr ? instance->variable(index) : -1;
        }
    };

    // The group is written bare in two bytes, and the flag after it is a number
    Bytes group(int number, int flag)
    {
        return arguments(2).u16(static_cast<std::uint16_t>(number)).add(intArg(flag));
    }

    Bytes groupOnly(int number)
    {
        return arguments(1).u16(static_cast<std::uint16_t>(number));
    }

    Bytes flag(int value)
    {
        return arguments(1).add(intArg(value));
    }

    TEST(FalloutScriptAnimationCommandsTest, an_idle_is_played_by_its_name_or_its_form)
    {
        Runner run;
        FalloutScript::Value named;
        named.mText = "SitDown";
        named.mIsText = true;
        run.mInterpreter.call(0x1190, gate, true, { named });
        FalloutScript::Value form;
        form.mNumber = 0x3BCC;
        run.mInterpreter.call(0x1190, gate, true, { form });
        // On no one, or with nothing to play, it does nothing
        run.mInterpreter.call(0x1190, 0, false, { named });
        run.mInterpreter.call(0x1190, gate, true, {});
        ASSERT_EQ(run.mAnimations.mIdles.size(), 2u);
        EXPECT_EQ(run.mAnimations.mIdles[0], std::make_tuple(gate, std::string("SitDown"), FormId(0)));
        EXPECT_EQ(run.mAnimations.mIdles[1], std::make_tuple(gate, std::string(), FormId(0x3BCC)));
    }

    TEST(FalloutScriptAnimationCommandsTest, a_texture_name_without_an_extension_is_a_dds_file)
    {
        EXPECT_EQ(FalloutScript::textureFileName("clutter\\rorchachtest\\pipboycard01"),
            "clutter\\rorchachtest\\pipboycard01.dds");
        EXPECT_EQ(FalloutScript::textureFileName("clutter\\card.tga"), "clutter\\card.tga");
        EXPECT_EQ(FalloutScript::textureFileName("clutter.v2\\card"), "clutter.v2\\card.dds");
    }

    TEST(
        FalloutScriptAnimationCommandsTest, a_texture_is_swapped_on_the_shape_of_the_reference_the_first_argument_names)
    {
        Runner run;
        FalloutScript::Value target;
        target.mNumber = lever;
        FalloutScript::Value shape;
        shape.mText = "PipBoyCard01:0";
        shape.mIsText = true;
        FalloutScript::Value texture;
        texture.mText = "clutter\\rorchachtest\\pipboycard01";
        texture.mIsText = true;
        // The command is not called on a reference: the one it works on is its first argument
        run.mInterpreter.call(0x1269, 0, false, { target, shape, texture });
        run.mInterpreter.call(0x1269, gate, true, { target, shape, texture });

        ASSERT_EQ(run.mAnimations.mSwapped.size(), 2u);
        EXPECT_EQ(run.mAnimations.mSwapped[0],
            std::make_tuple(lever, std::string("PipBoyCard01:0"), std::string("clutter\\rorchachtest\\pipboycard01")));
        EXPECT_EQ(run.mAnimations.mSwapped[1], run.mAnimations.mSwapped[0]);
    }

    TEST(FalloutScriptAnimationCommandsTest, a_texture_is_not_swapped_without_a_reference_or_a_name_or_a_texture)
    {
        Runner run;
        FalloutScript::Value target;
        target.mNumber = lever;
        FalloutScript::Value none;
        FalloutScript::Value text;
        text.mText = "x";
        text.mIsText = true;
        run.mInterpreter.call(0x1269, 0, false, { none, text, text });
        run.mInterpreter.call(0x1269, 0, false, { target, text });
        run.mInterpreter.call(0x1269, 0, false, { target, none, text });
        run.mInterpreter.call(0x1269, 0, false, { target, text, none });
        run.mInterpreter.call(0x1269, 0, false, {});

        EXPECT_THAT(run.mAnimations.mSwapped, IsEmpty());
    }

    TEST(FalloutScriptAnimationGroupsTest, names_the_groups_that_scripts_call_by_number)
    {
        EXPECT_EQ(FalloutScript::animationGroupName(Game::NewVegas, 0), "Idle");
        EXPECT_EQ(FalloutScript::animationGroupName(Game::Fallout3, 3), "Forward");
        EXPECT_EQ(FalloutScript::animationGroupName(Game::NewVegas, 5), "Left");
        EXPECT_EQ(FalloutScript::animationGroupName(Game::Fallout3, 25), "Unequip");
    }

    TEST(FalloutScriptAnimationGroupsTest, has_the_table_of_each_game_whose_numbers_differ_from_97_on)
    {
        // Read from the executables: 183 groups in Fallout 3, 245 in New Vegas
        EXPECT_EQ(FalloutScript::animationGroupName(Game::Fallout3, 97), "PlaceMine");
        EXPECT_EQ(FalloutScript::animationGroupName(Game::NewVegas, 97), "AttackCustom1Power");
        EXPECT_EQ(FalloutScript::animationGroupName(Game::NewVegas, 102), "PlaceMine");
        EXPECT_EQ(FalloutScript::animationGroupName(Game::Fallout3, 142), "ReloadA");
        EXPECT_EQ(FalloutScript::animationGroupName(Game::Fallout3, 147), "ReloadF");
        EXPECT_EQ(FalloutScript::animationGroupName(Game::NewVegas, 177), "ReloadA");
        EXPECT_EQ(FalloutScript::animationGroupName(Game::Fallout3, 165), "Death");
        EXPECT_EQ(FalloutScript::animationGroupName(Game::NewVegas, 224), "Death");
        EXPECT_EQ(FalloutScript::animationGroupName(Game::Fallout3, 182), "JumpLandRight");
        EXPECT_EQ(FalloutScript::animationGroupName(Game::NewVegas, 244), "JumpLandRight");
        EXPECT_EQ(FalloutScript::animationGroupName(Game::NewVegas, 169), "stomp");
    }

    TEST(FalloutScriptAnimationGroupsTest, has_nothing_for_a_number_it_does_not_know)
    {
        EXPECT_TRUE(FalloutScript::animationGroupName(Game::NewVegas, -1).empty());
        EXPECT_TRUE(FalloutScript::animationGroupName(Game::Fallout3, 183).empty());
        EXPECT_TRUE(FalloutScript::animationGroupName(Game::NewVegas, 245).empty());
        EXPECT_TRUE(FalloutScript::animationGroupName(Game::Fallout3, 5000).empty());
    }

    TEST(FalloutScriptAnimationGroupsTest, a_variant_has_the_name_and_an_underscore_before_what_it_adds)
    {
        EXPECT_TRUE(FalloutScript::isGroupVariant("Forward_A", "Forward"));
        EXPECT_TRUE(FalloutScript::isGroupVariant("forward_a", "Forward"));
        EXPECT_TRUE(FalloutScript::isGroupVariant("SpecialIdle_Hit", "specialidle"));
        EXPECT_FALSE(FalloutScript::isGroupVariant("Forward", "Forward"));
        EXPECT_FALSE(FalloutScript::isGroupVariant("Forward_", "Forward"));
        EXPECT_FALSE(FalloutScript::isGroupVariant("FastForward_A", "Forward"));
        EXPECT_FALSE(FalloutScript::isGroupVariant("Forwards", "Forward"));
    }

    TEST(FalloutScriptAnimationGroupsTest, the_power_actions_are_the_groups_of_category_6_in_the_weapon_slot)
    {
        // NV 0x5F2670: the entries 92 to 101, 168 and 169 of 0x11977D8
        EXPECT_TRUE(FalloutScript::isPowerActionGroup("AttackPower"));
        EXPECT_TRUE(FalloutScript::isPowerActionGroup("attackcustom5power"));
        EXPECT_TRUE(FalloutScript::isPowerActionGroup("AttackForwardPower_A"));
        EXPECT_TRUE(FalloutScript::isPowerActionGroup("Counter"));
        EXPECT_TRUE(FalloutScript::isPowerActionGroup("stomp"));
        // PipBoy is of the category but plays in slot 2; an attack that is not a power attack is not
        EXPECT_FALSE(FalloutScript::isPowerActionGroup("PipBoy"));
        EXPECT_FALSE(FalloutScript::isPowerActionGroup("AttackLeft"));
        EXPECT_FALSE(FalloutScript::isPowerActionGroup(""));
    }

    TEST(FalloutScriptAnimationCommandsTest, a_script_plays_a_group_on_its_object)
    {
        Runner setup;
        setup.mAnimations.mGroups[gate] = { "Left" };
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpPlayGroup, group(left, 0))
            + setTo(var('s', 1), callToken(OpIsAnimPlaying, groupOnly(left)))
            + setTo(var('s', 2), callToken(OpIsAnimPlaying, groupOnly(forward)))
            + setTo(var('s', 3), callToken(OpIsAnimPlaying, arguments(0))) + end());
        builder.variable(1, integerVariable, "playing")
            .variable(2, integerVariable, "other")
            .variable(3, integerVariable, "any");

        setup.run(builder);

        EXPECT_THAT(setup.mAnimations.mPlayed, ElementsAre(Pair(gate, "Left")));
        EXPECT_EQ(setup.variable(1), 1);
        EXPECT_EQ(setup.variable(2), 0);
        EXPECT_EQ(setup.variable(3), 1);
        EXPECT_THAT(setup.mHost.mLog, IsEmpty());
    }

    TEST(FalloutScriptAnimationCommandsTest, a_script_plays_a_group_on_another_object)
    {
        Runner setup;
        setup.mAnimations.mGroups[lever] = { "Forward" };
        ScriptBuilder builder;
        const std::uint16_t other = builder.form(lever);
        builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpPlayGroup, group(forward, 1), other)
            + setTo(var('s', 1), callToken(OpIsAnimPlaying, groupOnly(forward), other))
            + setTo(var('s', 2), callToken(OpIsAnimPlaying, groupOnly(forward))) + end());
        builder.variable(1, integerVariable, "other plays").variable(2, integerVariable, "own plays");

        setup.run(builder);

        EXPECT_THAT(setup.mAnimations.mPlayed, ElementsAre(Pair(lever, "Forward")));
        EXPECT_EQ(setup.variable(1), 1);
        EXPECT_EQ(setup.variable(2), 0);
    }

    TEST(FalloutScriptAnimationCommandsTest, the_flag_of_a_group_goes_to_the_host_as_it_is)
    {
        Runner setup;
        setup.mAnimations.mGroups[gate] = { "Left", "Forward" };
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpPlayGroup, group(left, 0))
            + command(OpPlayGroup, group(forward, 1)) + command(OpPlayGroup, group(left, 5)) + end());

        setup.run(builder);

        EXPECT_THAT(setup.mAnimations.mFlags, ElementsAre(0, 1, 5));
    }

    TEST(FalloutScriptAnimationCommandsTest, a_group_the_table_does_not_have_plays_nothing)
    {
        Runner setup;
        setup.mAnimations.mGroups[gate] = { "Left" };
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpPlayGroup, group(9999, 0))
            + setTo(var('s', 1), callToken(OpIsAnimPlaying, groupOnly(9999))) + end());
        builder.variable(1, integerVariable, "playing");

        setup.run(builder);

        EXPECT_THAT(setup.mAnimations.mPlayed, IsEmpty());
        EXPECT_EQ(setup.variable(1), 0);
    }

    TEST(FalloutScriptAnimationCommandsTest, the_reloads_of_fallout_3_are_groups_there)
    {
        Runner setup(Game::Fallout3);
        setup.mAnimations.mGroups[gate] = { "ReloadB" };
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpPlayGroup, group(143, 0)) + end());

        setup.run(builder);

        EXPECT_THAT(setup.mAnimations.mPlayed, ElementsAre(Pair(gate, "ReloadB")));
    }

    TEST(FalloutScriptOpenStatesTest, an_object_is_closed_until_something_opens_it)
    {
        FakeAnimations animations;
        FalloutScript::OpenStates states;
        animations.mGroups[gate] = { "Open", "Close" };

        EXPECT_EQ(states.stateOf(gate, animations), OpenState::closed);
        EXPECT_FALSE(states.restsOpen(gate));
    }

    TEST(FalloutScriptOpenStatesTest, an_object_that_was_given_a_state_keeps_it)
    {
        FalloutScript::OpenStates states;
        EXPECT_FALSE(states.knows(gate));

        states.rest(gate, true);
        EXPECT_TRUE(states.knows(gate));
        EXPECT_TRUE(states.restsOpen(gate));

        // A door that was open by its record and was then closed is closed, not open again when it is loaded
        states.rest(gate, false);
        EXPECT_TRUE(states.knows(gate));
        EXPECT_FALSE(states.restsOpen(gate));
    }

    TEST(FalloutScriptOpenStatesTest, clearing_the_states_forgets_them)
    {
        FalloutScript::OpenStates states;
        states.rest(gate, true);

        states.clear();
        EXPECT_FALSE(states.knows(gate));
        EXPECT_FALSE(states.restsOpen(gate));
    }

    TEST(FalloutScriptOpenStatesTest, opening_an_object_takes_it_through_opening_to_open)
    {
        FakeAnimations animations;
        FalloutScript::OpenStates states;
        animations.mGroups[gate] = { "Open", "Close" };

        EXPECT_TRUE(states.request(gate, true, animations));
        EXPECT_THAT(animations.mPlayed, ElementsAre(Pair(gate, "Open")));
        EXPECT_EQ(states.stateOf(gate, animations), OpenState::opening);

        animations.finish(gate, "Open");
        EXPECT_EQ(states.stateOf(gate, animations), OpenState::open);
    }

    TEST(FalloutScriptOpenStatesTest, closing_an_object_takes_it_through_closing_to_closed)
    {
        FakeAnimations animations;
        FalloutScript::OpenStates states;
        animations.mGroups[gate] = { "Open", "Close" };
        states.rest(gate, true);

        EXPECT_TRUE(states.request(gate, false, animations));
        EXPECT_THAT(animations.mPlayed, ElementsAre(Pair(gate, "Close")));
        EXPECT_EQ(states.stateOf(gate, animations), OpenState::closing);

        animations.finish(gate, "Close");
        EXPECT_EQ(states.stateOf(gate, animations), OpenState::closed);
    }

    TEST(FalloutScriptOpenStatesTest, an_object_that_is_open_or_opening_is_not_opened_again)
    {
        FakeAnimations animations;
        FalloutScript::OpenStates states;
        animations.mGroups[gate] = { "Open", "Close" };

        EXPECT_TRUE(states.request(gate, true, animations));
        EXPECT_FALSE(states.request(gate, true, animations));
        animations.finish(gate, "Open");
        EXPECT_FALSE(states.request(gate, true, animations));
        EXPECT_THAT(animations.mPlayed, ElementsAre(Pair(gate, "Open")));
    }

    TEST(FalloutScriptOpenStatesTest, an_object_that_is_closed_or_closing_is_not_closed_again)
    {
        FakeAnimations animations;
        FalloutScript::OpenStates states;
        animations.mGroups[gate] = { "Open", "Close" };

        EXPECT_FALSE(states.request(gate, false, animations));
        states.rest(gate, true);
        EXPECT_TRUE(states.request(gate, false, animations));
        EXPECT_FALSE(states.request(gate, false, animations));
        EXPECT_THAT(animations.mPlayed, ElementsAre(Pair(gate, "Close")));
    }

    TEST(FalloutScriptOpenStatesTest, an_object_without_the_animations_only_rests)
    {
        FakeAnimations animations;
        FalloutScript::OpenStates states;
        // A switch that has an animation of its own and none of opening and closing
        animations.mGroups[lever] = { "Forward", "Left" };

        EXPECT_EQ(states.stateOf(lever, animations), OpenState::closed);
        EXPECT_TRUE(states.request(lever, true, animations));
        EXPECT_EQ(states.stateOf(lever, animations), OpenState::open);
        EXPECT_THAT(animations.mPlayed, IsEmpty());
    }

    TEST(FalloutScriptOpenStatesTest, an_object_with_only_one_of_the_animations_only_rests)
    {
        FakeAnimations animations;
        FalloutScript::OpenStates states;
        animations.mGroups[gate] = { "Open" };

        EXPECT_TRUE(states.request(gate, true, animations));
        EXPECT_EQ(states.stateOf(gate, animations), OpenState::open);
    }

    TEST(FalloutScriptOpenStatesTest, activating_an_object_opens_it_and_activating_it_again_closes_it)
    {
        FakeAnimations animations;
        FalloutScript::OpenStates states;
        animations.mGroups[gate] = { "Open", "Close" };

        EXPECT_TRUE(states.toggle(gate, animations));
        animations.finish(gate, "Open");
        EXPECT_FALSE(states.toggle(gate, animations));
        animations.finish(gate, "Close");
        EXPECT_TRUE(states.toggle(gate, animations));
        EXPECT_THAT(animations.mPlayed, ElementsAre(Pair(gate, "Open"), Pair(gate, "Close"), Pair(gate, "Open")));
    }

    TEST(FalloutScriptOpenStatesTest, an_object_that_rests_open_is_open_without_a_word_from_a_script)
    {
        FakeAnimations animations;
        FalloutScript::OpenStates states;
        animations.mGroups[gate] = { "Open", "Close" };

        states.rest(gate, true);

        EXPECT_EQ(states.stateOf(gate, animations), OpenState::open);
        EXPECT_THAT(animations.mPlayed, IsEmpty());
    }

    TEST(FalloutScriptAnimationCommandsTest, a_script_opens_a_door_and_reads_its_state)
    {
        Runner setup;
        setup.mAnimations.mGroups[gate] = { "Open", "Close" };
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + setTo(var('s', 1), callToken(OpGetOpenState, arguments(0))) + command(OpSetOpenState, flag(1))
            + setTo(var('s', 2), callToken(OpGetOpenState, arguments(0))) + command(OpSetOpenState, flag(1)) + end());
        builder.variable(1, integerVariable, "before").variable(2, integerVariable, "during");

        setup.run(builder);

        EXPECT_EQ(setup.variable(1), OpenState::closed);
        EXPECT_EQ(setup.variable(2), OpenState::opening);
        EXPECT_THAT(setup.mAnimations.mPlayed, ElementsAre(Pair(gate, "Open")));

        setup.mAnimations.finish(gate, "Open");
        EXPECT_EQ(setup.mStates.stateOf(gate, setup.mAnimations), OpenState::open);
    }

    TEST(FalloutScriptAnimationCommandsTest, a_script_closes_what_is_open)
    {
        Runner setup;
        setup.mAnimations.mGroups[gate] = { "Open", "Close" };
        setup.mStates.rest(gate, true);
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + setTo(var('s', 1), callToken(OpGetOpenState, arguments(0))) + command(OpSetOpenState, flag(0))
            + setTo(var('s', 2), callToken(OpGetOpenState, arguments(0))) + end());
        builder.variable(1, integerVariable, "before").variable(2, integerVariable, "during");

        setup.run(builder);

        EXPECT_EQ(setup.variable(1), OpenState::open);
        EXPECT_EQ(setup.variable(2), OpenState::closing);
    }

    // The switches of the reactor room (CG04) have no Open and no Close, and their script tests for a closed state
    TEST(FalloutScriptAnimationCommandsTest, a_switch_without_open_and_close_reads_as_closed)
    {
        Runner setup;
        setup.mAnimations.mGroups[gate] = { "Forward", "Left", "Backward", "SpecialIdle" };
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + setTo(var('s', 1), callToken(OpGetOpenState, arguments(0))) + command(OpPlayGroup, group(left, 0))
            + setTo(var('s', 2), callToken(OpGetOpenState, arguments(0))) + end());
        builder.variable(1, integerVariable, "before").variable(2, integerVariable, "after");

        setup.run(builder);

        EXPECT_EQ(setup.variable(1), OpenState::closed);
        EXPECT_EQ(setup.variable(2), OpenState::closed);
    }
}
