#include "scriptbuilder.hpp"

#include <components/falloutscript/animationcommands.hpp>
#include <components/falloutscript/animgroups.hpp>
#include <components/falloutscript/objects.hpp>
#include <components/falloutscript/savestate.hpp>
#include <components/falloutscript/saveworld.hpp>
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

        bool hasOpenState(FormId reference) override { return mNoOpenState.count(reference) == 0; }

        void finish(FormId reference, const std::string& group) { mPlaying.erase({ reference, group }); }

        Activation activationOf(FormId reference) override
        {
            const auto found = mActivation.find(reference);
            return found != mActivation.end() ? found->second : Activation::Activator;
        }
        bool isDestroyedObject(FormId reference) override { return mDestroyed.count(reference) != 0; }
        bool refusesActivationWithoutActivator(FormId reference) override { return mRefusing.count(reference) != 0; }
        std::vector<ActivationChild> activationChildren(FormId reference) override { return mChildren[reference]; }
        void activateBy(FormId target, FormId activator) override { mActivatedBy.emplace_back(target, activator); }
        void playActivationSound(FormId reference) override { mEvents.push_back("sound " + std::to_string(reference)); }
        void playOpenCloseSound(FormId, bool open) override { mEvents.push_back(open ? "open sound" : "close sound"); }
        void unlockDoor(FormId) override { mEvents.push_back("unlock"); }
        void chargeTerminalTheft(FormId) override { mEvents.push_back("karma"); }
        void forgetActivationWatchers(FormId reference) override { mWatchersForgotten.push_back(reference); }
        bool interfaceSwitchingModes() override { return mSwitchingModes; }
        void switchRadioStation(FormId, bool open) override { mEvents.push_back(open ? "radio on" : "radio off"); }
        bool linkRandomTeleport(FormId reference) override { return mNoDestination.count(reference) == 0; }
        FormId queueCellOf(FormId reference) override
        {
            const auto found = mCell.find(reference);
            return found != mCell.end() ? found->second : 0;
        }

        std::set<FormId> mNoOpenState;
        std::map<FormId, Activation> mActivation;
        std::set<FormId> mDestroyed;
        std::set<FormId> mRefusing;
        std::map<FormId, std::vector<ActivationChild>> mChildren;
        std::vector<std::pair<FormId, FormId>> mActivatedBy;
        std::vector<std::string> mEvents;
        std::map<FormId, FormId> mCell;
        std::vector<FormId> mWatchersForgotten;
        bool mSwitchingModes = false;
        std::set<FormId> mNoDestination;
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

    // The idle is named by its editor id, a string; a form does nothing (FalloutNV.exe 0x5CB35A)
    TEST(FalloutScriptAnimationCommandsTest, an_idle_is_played_by_its_name_and_not_by_a_form)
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
        ASSERT_EQ(run.mAnimations.mIdles.size(), 1u);
        EXPECT_EQ(run.mAnimations.mIdles[0], std::make_tuple(gate, std::string("SitDown"), FormId(0)));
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

    TEST(FalloutScriptAnimationCommandsTest, a_base_that_is_no_activator_terminal_container_or_door_has_state_0)
    {
        // 0x47A490 from 0x47B250
        Runner setup;
        setup.mAnimations.mGroups[gate] = { "Open", "Close" };
        setup.mAnimations.mNoOpenState.insert(gate);
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpSetOpenState, flag(1))
            + setTo(var('s', 1), callToken(OpGetOpenState, arguments(0))) + end());
        builder.variable(1, integerVariable, "state");

        setup.run(builder);

        EXPECT_EQ(setup.variable(1), OpenState::none);
        EXPECT_THAT(setup.mAnimations.mPlayed, IsEmpty());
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

    // SetOpenState activates with no activator (FalloutNV.exe 0x5CED86 / 0x5CEDB6 -> 0x573170)
    using Activation = FalloutScript::AnimationWorld::Activation;
    constexpr FormId wire = 0x01000300;

    void setOpenState(Runner& setup, int open)
    {
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpSetOpenState, flag(open)) + end());
        setup.run(builder);
    }

    TEST(FalloutScriptAnimationCommandsTest, closing_a_reference_of_state_0_activates_its_children_now)
    {
        Runner setup;
        setup.mAnimations.mNoOpenState.insert(gate);
        setup.mAnimations.mActivation[gate] = Activation::Other;
        // the last registered first (0x56A2AF); one with a delay waits for the cell (0x5455C0)
        setup.mAnimations.mChildren[gate] = { { wire, 0 }, { lever, 2.5f } };
        // Open does nothing to state 0 (0 is not above 2); Close does
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpSetOpenState, flag(1))
            + command(OpSetOpenState, flag(0)) + end());
        setup.run(builder);
        EXPECT_THAT(setup.mAnimations.mActivatedBy, ElementsAre(Pair(wire, gate)));
        EXPECT_THAT(setup.mAnimations.mPlayed, IsEmpty());
    }

    TEST(FalloutScriptAnimationCommandsTest, a_destroyed_object_or_one_only_its_parents_activate_is_left_alone)
    {
        for (const bool destroyed : { true, false })
        {
            Runner setup;
            setup.mAnimations.mGroups[gate] = { "Open", "Close" };
            setup.mAnimations.mChildren[gate] = { { wire, 0 } };
            (destroyed ? setup.mAnimations.mDestroyed : setup.mAnimations.mRefusing).insert(gate);
            setOpenState(setup, 1);
            EXPECT_THAT(setup.mAnimations.mPlayed, IsEmpty());
            EXPECT_THAT(setup.mAnimations.mActivatedBy, IsEmpty());
            EXPECT_EQ(setup.mStates.stateOf(gate, setup.mAnimations), OpenState::closed);
        }
    }

    TEST(FalloutScriptAnimationCommandsTest, a_static_refuses_before_its_children_and_an_idle_marker_is_done)
    {
        for (const Activation activation : { Activation::Static, Activation::IdleMarker, Activation::Container })
        {
            Runner setup;
            setup.mAnimations.mGroups[gate] = { "Open", "Close" };
            setup.mAnimations.mActivation[gate] = activation;
            setup.mAnimations.mChildren[gate] = { { wire, 0 } };
            setOpenState(setup, 1);
            EXPECT_THAT(setup.mAnimations.mPlayed, IsEmpty());
            // only the container (0x5736F0) gets to its children
            EXPECT_EQ(setup.mAnimations.mActivatedBy.size(), activation == Activation::Container ? 1u : 0u);
        }
    }

    TEST(FalloutScriptAnimationCommandsTest, a_door_is_unlocked_and_turns_with_its_sound)
    {
        Runner setup;
        setup.mAnimations.mGroups[gate] = { "Open", "Close" };
        setup.mAnimations.mActivation[gate] = Activation::Door;
        // while Open plays, Close (state 2 is below 3) activates it again but the turn waits (0x47A640)
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpSetOpenState, flag(1))
            + command(OpSetOpenState, flag(0)) + end());
        setup.run(builder);
        EXPECT_THAT(setup.mAnimations.mEvents, ElementsAre("unlock", "open sound", "unlock"));
        EXPECT_THAT(setup.mAnimations.mPlayed, ElementsAre(Pair(gate, "Open")));
        EXPECT_EQ(setup.mStates.stateOf(gate, setup.mAnimations), OpenState::opening);
    }

    TEST(FalloutScriptAnimationCommandsTest, an_activator_sounds_and_an_open_terminal_does_not_close)
    {
        Runner setup;
        setup.mAnimations.mActivation[gate] = Activation::Activator;
        setOpenState(setup, 1);
        // 0x8325B0 after the turn: open, so its station (if any) starts
        EXPECT_THAT(setup.mAnimations.mEvents, ElementsAre("sound " + std::to_string(gate), "radio on"));
        EXPECT_EQ(setup.mStates.stateOf(gate, setup.mAnimations), OpenState::open);
        EXPECT_THAT(setup.mAnimations.mWatchersForgotten, ElementsAre(gate));

        Runner terminal;
        terminal.mAnimations.mActivation[gate] = Activation::Terminal;
        // 0x50135C-0x501379: once open, the terminal goes to 0x5015F0 and is not turned back
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpSetOpenState, flag(1))
            + command(OpSetOpenState, flag(0)) + end());
        terminal.run(builder);
        EXPECT_THAT(terminal.mAnimations.mEvents, ElementsAre("karma"));
        EXPECT_EQ(terminal.mStates.stateOf(gate, terminal.mAnimations), OpenState::open);
    }

    // The children activated after a delay (FalloutNV.exe 0x56A290 queues on the cell 0x5455C0, the cell's tick
    // 0x54C740 -> 0x56A380 activates them)
    constexpr FormId cell = 0x01000400;
    constexpr FormId bulb = 0x01000500;

    void closeTheGateWithDelayedChildren(Runner& setup)
    {
        setup.mAnimations.mNoOpenState.insert(gate);
        setup.mAnimations.mActivation[gate] = Activation::Other;
        setup.mAnimations.mChildren[gate] = { { wire, 0 }, { lever, 2.5f }, { bulb, 1 } };
        setup.mAnimations.mCell[gate] = cell;
        setOpenState(setup, 0);
    }

    TEST(FalloutScriptAnimationCommandsTest, a_delayed_child_is_activated_by_its_parent_when_the_cells_time_reaches_it)
    {
        Runner setup;
        closeTheGateWithDelayedChildren(setup);
        auto& activated = setup.mAnimations.mActivatedBy;
        EXPECT_THAT(activated, ElementsAre(Pair(wire, gate)));
        EXPECT_TRUE(setup.mStates.waitsOnDelayedChildren(gate));

        setup.mStates.tickDelayedChildren(cell, 0.5f, setup.mAnimations);
        EXPECT_EQ(activated.size(), 1u);
        // 0.5 < 1 <= 1.0: the delay is reached on this frame
        setup.mStates.tickDelayedChildren(cell, 0.5f, setup.mAnimations);
        EXPECT_THAT(activated, ElementsAre(Pair(wire, gate), Pair(bulb, gate)));
        setup.mStates.tickDelayedChildren(cell, 1, setup.mAnimations);
        EXPECT_EQ(activated.size(), 2u);
        // Another cell's tick is not this one's
        setup.mStates.tickDelayedChildren(0x01000401, 5, setup.mAnimations);
        EXPECT_EQ(activated.size(), 2u);
        setup.mStates.tickDelayedChildren(cell, 0.5f, setup.mAnimations);
        EXPECT_THAT(activated, ElementsAre(Pair(wire, gate), Pair(bulb, gate), Pair(lever, gate)));
        // No delay is ahead: it has left the queue, unflagged (0x56A43C)
        EXPECT_FALSE(setup.mStates.waitsOnDelayedChildren(gate));
        setup.mStates.tickDelayedChildren(cell, 10, setup.mAnimations);
        EXPECT_EQ(activated.size(), 3u);
    }

    TEST(FalloutScriptAnimationCommandsTest, activating_a_queued_parent_again_does_not_start_its_time_over)
    {
        Runner setup;
        closeTheGateWithDelayedChildren(setup);
        setup.mStates.tickDelayedChildren(cell, 2, setup.mAnimations);
        // Open from closed: the gate has state 0, so only Close activates; call the activation itself
        EXPECT_TRUE(setup.mStates.activateWithoutActivator(gate, setup.mAnimations) == false);
        setup.mStates.tickDelayedChildren(cell, 0.5f, setup.mAnimations);
        EXPECT_THAT(setup.mAnimations.mActivatedBy,
            ElementsAre(Pair(wire, gate), Pair(bulb, gate), Pair(wire, gate), Pair(lever, gate)));
    }

    TEST(FalloutScriptAnimationCommandsTest, a_cell_without_runtime_data_queues_and_flags_nothing)
    {
        Runner setup;
        setup.mAnimations.mNoOpenState.insert(gate);
        setup.mAnimations.mActivation[gate] = Activation::Other;
        setup.mAnimations.mChildren[gate] = { { lever, 1 } };
        setOpenState(setup, 0);
        EXPECT_FALSE(setup.mStates.waitsOnDelayedChildren(gate));
        setup.mStates.tickDelayedChildren(0, 5, setup.mAnimations);
        EXPECT_THAT(setup.mAnimations.mActivatedBy, IsEmpty());
    }

    TEST(FalloutScriptAnimationCommandsTest, a_released_cell_loses_its_queue_and_a_load_queues_the_flagged_parent_anew)
    {
        Runner setup;
        closeTheGateWithDelayedChildren(setup);
        setup.mStates.tickDelayedChildren(cell, 2, setup.mAnimations);
        setup.mStates.releaseCell(cell);
        setup.mStates.tickDelayedChildren(cell, 5, setup.mAnimations);
        EXPECT_EQ(setup.mAnimations.mActivatedBy.size(), 2u);
        // The flag stays (0x5451B2 does not touch the references) and is saved; the sum is not
        EXPECT_TRUE(setup.mStates.waitsOnDelayedChildren(gate));
        FalloutScript::SaveWriter out;
        FalloutScript::writeOpenStates(setup.mStates, out);
        FalloutScript::OpenStates loaded;
        FalloutScript::SaveReader in(out.bytes());
        FalloutScript::readOpenStates(loaded, in, FalloutScript::openStatesSectionVersion);
        EXPECT_TRUE(in.atEnd());
        EXPECT_TRUE(loaded.waitsOnDelayedChildren(gate));
        // 0x42DBB4 starts the sum over and 0x5627C0 queues it again: the delays count from the load, so the bulb,
        // done before the save, is activated a second time
        loaded.referenceLoaded(gate, setup.mAnimations);
        loaded.tickDelayedChildren(cell, 2, setup.mAnimations);
        EXPECT_THAT(setup.mAnimations.mActivatedBy, ElementsAre(Pair(wire, gate), Pair(bulb, gate), Pair(bulb, gate)));
        loaded.tickDelayedChildren(cell, 0.5f, setup.mAnimations);
        EXPECT_THAT(setup.mAnimations.mActivatedBy.back(), Pair(lever, gate));
        // A parent that is not flagged is not queued by a load
        loaded.referenceLoaded(wire, setup.mAnimations);
        EXPECT_FALSE(loaded.waitsOnDelayedChildren(wire));
    }

    TEST(FalloutScriptAnimationCommandsTest, a_parent_leaves_the_cell_only_once_the_cell_has_counted_for_it)
    {
        Runner setup;
        closeTheGateWithDelayedChildren(setup);
        // A sum of 0 keeps it in the old cell's queue (0x56A250)
        setup.mStates.leaveCell(gate, cell);
        EXPECT_TRUE(setup.mStates.waitsOnDelayedChildren(gate));
        setup.mStates.tickDelayedChildren(cell, 0.5f, setup.mAnimations);
        setup.mStates.leaveCell(gate, cell);
        EXPECT_FALSE(setup.mStates.waitsOnDelayedChildren(gate));
        setup.mStates.tickDelayedChildren(cell, 5, setup.mAnimations);
        EXPECT_THAT(setup.mAnimations.mActivatedBy, ElementsAre(Pair(wire, gate)));
    }

    TEST(FalloutScriptAnimationCommandsTest, a_terminal_refuses_while_the_interface_switches_modes)
    {
        Runner setup;
        setup.mAnimations.mActivation[gate] = Activation::Terminal;
        setup.mAnimations.mSwitchingModes = true;
        setOpenState(setup, 1);
        EXPECT_THAT(setup.mAnimations.mEvents, IsEmpty());
        EXPECT_EQ(setup.mStates.stateOf(gate, setup.mAnimations), OpenState::closed);
    }

    TEST(FalloutScriptAnimationCommandsTest, a_random_teleport_door_with_no_destination_refuses_before_its_lock)
    {
        Runner setup;
        setup.mAnimations.mGroups[gate] = { "Open", "Close" };
        setup.mAnimations.mActivation[gate] = Activation::Door;
        setup.mAnimations.mNoDestination.insert(gate);
        setOpenState(setup, 1);
        EXPECT_THAT(setup.mAnimations.mEvents, IsEmpty());
        EXPECT_THAT(setup.mAnimations.mPlayed, IsEmpty());
    }

    TEST(FalloutScriptAnimationCommandsTest, the_parent_queued_last_is_ticked_first)
    {
        // 0x5455C0 puts the new parent at the head (0x5AE3D0) and the tick walks from the head (0x54C834)
        Runner setup;
        for (const FormId parent : { gate, lever })
        {
            setup.mAnimations.mNoOpenState.insert(parent);
            setup.mAnimations.mActivation[parent] = Activation::Other;
            setup.mAnimations.mCell[parent] = cell;
        }
        setup.mAnimations.mChildren[gate] = { { wire, 1 } };
        setup.mAnimations.mChildren[lever] = { { bulb, 1 } };
        setup.mStates.activateWithoutActivator(gate, setup.mAnimations);
        setup.mStates.activateWithoutActivator(lever, setup.mAnimations);
        setup.mStates.tickDelayedChildren(cell, 1, setup.mAnimations);
        EXPECT_THAT(setup.mAnimations.mActivatedBy, ElementsAre(Pair(bulb, lever), Pair(wire, gate)));
    }
}
