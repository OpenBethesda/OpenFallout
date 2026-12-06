#include "scriptbuilder.hpp"

#include <components/falloutscript/extendercommands.hpp>
#include <components/falloutscript/switches.hpp>
#include <components/falloutscript/vanillacommands.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

namespace
{
    using namespace testing;
    using namespace FalloutScriptTest;
    using FalloutScript::FormId;

    constexpr std::uint16_t OpSetPCYoung = 0x11E6;
    constexpr std::uint16_t OpAutoDisplayObjectives = 0x1225;
    constexpr std::uint16_t OpResetPipboyManager = 0x1201;

    struct Runner
    {
        FalloutScript::CommandTable mCommands = FalloutScript::vanillaCommands(FalloutScript::Game::NewVegas);
        TestHost mHost;
        FalloutScript::Interpreter mInterpreter{ mHost, mCommands };
        FalloutScript::Switches mSwitches;

        Runner() { FalloutScript::addSwitchCommands(mInterpreter, mSwitches); }

        double call(std::uint16_t opcode, std::vector<double> numbers = {})
        {
            std::vector<FalloutScript::Value> arguments;
            for (const double number : numbers)
                arguments.push_back({ number, {}, false });
            return mInterpreter.call(opcode, 0, false, std::move(arguments));
        }
    };

    TEST(FalloutScriptSwitchesTest, a_switch_that_is_set_is_kept_as_it_was_set)
    {
        Runner run;
        EXPECT_EQ(run.mSwitches.get("SetPCYoung"), 0);
        run.call(OpSetPCYoung, { 1 });
        EXPECT_EQ(run.mSwitches.get("SetPCYoung"), 1);
        run.call(OpSetPCYoung, { 0 });
        EXPECT_EQ(run.mSwitches.get("SetPCYoung"), 0);
    }

    TEST(FalloutScriptSwitchesTest, a_switch_without_an_argument_is_on_and_one_with_0_is_off)
    {
        Runner run;
        run.call(OpAutoDisplayObjectives);
        EXPECT_EQ(run.mSwitches.get("AutoDisplayObjectives"), 1);
        run.call(OpAutoDisplayObjectives, { 0 });
        EXPECT_EQ(run.mSwitches.get("AutoDisplayObjectives"), 0);
    }

    TEST(FalloutScriptSwitchesTest, a_command_that_does_nothing_says_so_once_and_gives_nothing)
    {
        Runner run;
        EXPECT_EQ(run.call(OpResetPipboyManager, {}), 0.0);
        EXPECT_EQ(run.call(OpResetPipboyManager, {}), 0.0);
        ASSERT_EQ(run.mHost.mLog.size(), 1u);
        EXPECT_THAT(run.mHost.mLog[0], HasSubstr("ResetPipboyManager"));
        EXPECT_THAT(run.mHost.mLog[0], HasSubstr("does nothing"));
    }

    TEST(FalloutScriptSwitchesTest, every_command_that_does_nothing_is_one_the_games_have)
    {
        FalloutScript::CommandTable newVegas = FalloutScript::vanillaCommands(FalloutScript::Game::NewVegas);
        FalloutScript::addExtenderCommands(newVegas, FalloutScript::Game::NewVegas);
        FalloutScript::CommandTable fallout3 = FalloutScript::vanillaCommands(FalloutScript::Game::Fallout3);
        std::size_t count = 0;
        const FalloutScript::IgnoredCommand* commands = FalloutScript::ignoredCommands(count);
        ASSERT_GT(count, 0u);
        for (std::size_t i = 0; i < count; ++i)
            EXPECT_TRUE(newVegas.find(commands[i].mName) != nullptr || fallout3.find(commands[i].mName) != nullptr)
                << commands[i].mName;
    }

    TEST(FalloutScriptSwitchesTest, a_saved_game_brings_the_switches_back)
    {
        FalloutScript::Switches switches;
        switches.set("AutoDisplayObjectives", 1);
        switches.set("SetPCYoung", 0);
        switches.set("AutoDisplayObjectives", 1);
        FalloutScript::SaveWriter out;
        FalloutScript::writeSwitches(switches, out);
        const std::string bytes = out.take();

        FalloutScript::Switches loaded;
        FalloutScript::SaveReader in(bytes);
        FalloutScript::readSwitches(loaded, in, FalloutScript::switchesSectionVersion);
        EXPECT_TRUE(in.atEnd());
        EXPECT_EQ(loaded.get("AutoDisplayObjectives"), 1);
        // A switch that is off is the same as one never set
        EXPECT_EQ(loaded.all().count("SetPCYoung"), 0u);
        loaded.clear();
        EXPECT_TRUE(loaded.all().empty());
    }
}
