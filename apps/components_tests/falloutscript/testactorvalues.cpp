#include "scriptbuilder.hpp"

#include <components/falloutscript/actors.hpp>
#include <components/falloutscript/actorvalues.hpp>
#include <components/falloutscript/objects.hpp>
#include <components/falloutscript/playerprogress.hpp>
#include <components/falloutscript/vanillacommands.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <thread>
#include <utility>
#include <vector>

namespace
{
    using namespace testing;
    using namespace FalloutScriptTest;
    using FalloutScript::ActorState;
    using FalloutScript::ActorValues;
    using FalloutScript::FormId;
    using FalloutScript::ObjectScripts;
    using FalloutScript::PlayerProgress;
    namespace ActorValue = FalloutScript::ActorValue;
    namespace BlockType = FalloutScript::BlockType;

    constexpr FormId guard = 0x01000100;
    constexpr FormId thePlayer = 0x00000014;
    constexpr FormId scriptOfGuards = 0x01002000;

    // The numbers of some of the actor values in the games
    constexpr int variable01 = 62;
    constexpr int perceptionCondition = 25;
    constexpr int barter = 32;

    // The codes of the commands in the table of the games
    constexpr std::uint16_t OpGetActorValue = 0x100E;
    constexpr std::uint16_t OpSetActorValue = 0x100F;
    constexpr std::uint16_t OpModActorValue = 0x1010;
    constexpr std::uint16_t OpGetDead = 0x102E;
    constexpr std::uint16_t OpGetLevel = 0x1050;
    constexpr std::uint16_t OpKillActor = 0x108B;
    constexpr std::uint16_t OpResurrectActor = 0x108C;
    constexpr std::uint16_t OpGetBaseActorValue = 0x1115;
    constexpr std::uint16_t OpForceActorValue = 0x110E;
    constexpr std::uint16_t OpGetHealthPercentage = 0x11AF;
    constexpr std::uint16_t OpGetPermanentActorValue = 0x11EF;
    constexpr std::uint16_t OpDamageActorValue = 0x1181;
    constexpr std::uint16_t OpRestoreActorValue = 0x1182;
    constexpr std::uint16_t OpRewardXP = 0x1177;
    constexpr std::uint16_t OpResetHealth = 0x1150;

    class NoRecords : public FalloutScript::ActorRecords
    {
    public:
        bool initialItems(FormId, std::vector<std::pair<FormId, int>>&) override { return true; }
        bool initialFactions(FormId, std::vector<std::pair<FormId, int>>&) override { return true; }
    };

    // Records that give the guard level 7 and everyone next to it a level above the player's
    class LevelRecords : public FalloutScript::ActorValueRecords
    {
    public:
        bool initialValues(FormId, std::vector<std::pair<int, double>>&) override { return true; }
        bool levelOf(FormId actor, int playerLevel, int& level) override
        {
            if (actor == guard)
                level = 7;
            else if (actor == guard + 1)
                level = playerLevel + 1;
            else
                return false;
            return true;
        }
        bool hasProcess(FormId actor) override { return mNoProcess.count(actor) == 0; }
        bool isDisabled(FormId actor) override { return mDisabled.count(actor) != 0; }
        bool isChild(FormId actor) override { return mChildren.count(actor) != 0; }
        bool has3D(FormId actor) override { return mNo3D.count(actor) == 0; }
        std::optional<double> minFatigue() override { return mMinFatigue; }
        bool takesFatigueLoss(FormId actor) override { return mNoFatigueLoss.count(actor) == 0; }
        void resurrectProcess(FormId actor, bool has3D) override { mResurrected.emplace_back(actor, has3D); }
        void resurrectBody(FormId actor) override { mBodies.push_back(actor); }

        std::set<FormId> mNoProcess;
        std::set<FormId> mDisabled;
        std::set<FormId> mChildren;
        std::set<FormId> mNo3D;
        std::optional<double> mMinFatigue;
        std::set<FormId> mNoFatigueLoss;
        std::vector<std::pair<FormId, bool>> mResurrected;
        std::vector<FormId> mBodies;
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
        NoRecords mRecords;
        ActorState mActors{ mRecords };
        LevelRecords mLevels;
        ActorValues mValues{ &mLevels };
        PlayerProgress mProgress;

        Runner()
        {
            FalloutScript::addActorCommands(mInterpreter, mActors);
            FalloutScript::addPlayerProgressCommands(mInterpreter, mProgress);
            FalloutScript::addActorValueCommands(mInterpreter, mValues, mActors, mProgress);
        }

        /// Runs the script in the OnActivate block of the object `owner`
        void run(FormId owner, const ScriptBuilder& builder)
        {
            ESM4::Script& record = mScripts[scriptOfGuards];
            record.mId = ESM::FormId::fromUint32(scriptOfGuards);
            record.mScript = builder.definition();
            mObjects.add(owner, scriptOfGuards);
            mObjects.trigger(owner, BlockType::OnActivate);
        }

        double variable(FormId owner, std::uint32_t index)
        {
            FalloutScript::Instance* instance = mObjects.instance(owner);
            return instance != nullptr ? instance->variable(index) : -1;
        }
    };

    // The first argument of the commands is the number of the actor value, written bare in two bytes
    Bytes valueOnly(int value)
    {
        return arguments(1).u16(static_cast<std::uint16_t>(value));
    }

    Bytes valueAndInteger(int value, std::int32_t amount)
    {
        return arguments(2).u16(static_cast<std::uint16_t>(value)).add(intArg(amount));
    }

    Bytes valueAndFloat(int value, double amount)
    {
        return arguments(2).u16(static_cast<std::uint16_t>(value)).add(floatArg(amount));
    }

    TEST(FalloutScriptActorValuesTest, an_actor_value_nobody_set_starts_at_what_a_fresh_character_has)
    {
        ActorValues values;

        EXPECT_EQ(values.current(guard, ActorValue::strength), 5);
        EXPECT_EQ(values.current(guard, ActorValue::luck), 5);
        EXPECT_EQ(values.current(guard, ActorValue::health), 100);
        EXPECT_EQ(values.current(guard, ActorValue::fatigue), 100);
        EXPECT_EQ(values.current(guard, perceptionCondition), 100);
        EXPECT_EQ(values.current(guard, barter), 15);
        EXPECT_EQ(values.current(guard, variable01), 0);
        EXPECT_EQ(values.current(guard, ActorValue::karma), 0);
    }

    // Records that give the guard stronger arms and a stronger heart, and count how often they are asked
    class GuardRecords : public FalloutScript::ActorValueRecords
    {
    public:
        bool initialValues(FormId actor, std::vector<std::pair<int, double>>& values) override
        {
            ++mAsked;
            if (!mKnown || actor != guard)
                return mKnown;
            values = { { ActorValue::strength, 8 }, { ActorValue::health, 250 }, { barter, 60 }, { 4000, 1 } };
            return true;
        }

        bool mKnown = true;
        int mAsked = 0;
    };

    TEST(FalloutScriptActorValuesTest, a_base_that_is_forgotten_gives_way_to_the_starting_value_and_keeps_the_modifier)
    {
        ActorValues values;
        const FormId player = 0x14;
        const int sneak = ActorValue::sneak;
        // The skills are worked out (the player's follow its SPECIAL, fallout-rules.md E.1.9)
        EXPECT_TRUE(ActorValues::isDerived(sneak));
        EXPECT_FALSE(values.hasBase(player, sneak));
        values.setBase(player, sneak, 40);
        values.modify(player, sneak, 5);
        EXPECT_TRUE(values.hasBase(player, sneak));
        EXPECT_EQ(values.current(player, sneak), 45);
        values.resetBase(player, sneak);
        EXPECT_FALSE(values.hasBase(player, sneak));
        EXPECT_EQ(values.current(player, sneak), ActorValues::startingValue(sneak) + 5);
    }

    TEST(FalloutScriptActorValuesTest, an_actor_value_nobody_set_starts_at_what_the_record_says)
    {
        GuardRecords records;
        ActorValues values(&records);

        EXPECT_EQ(values.current(guard, ActorValue::strength), 8);
        EXPECT_EQ(values.base(guard, ActorValue::health), 250);
        EXPECT_EQ(values.permanent(guard, barter), 60);
        // what the record does not say is a fresh character's
        EXPECT_EQ(values.current(guard, ActorValue::luck), 5);
        EXPECT_EQ(values.current(guard, variable01), 0);
        // a character with no values in its record, and a number that is not an actor value
        EXPECT_EQ(values.current(guard + 1, ActorValue::strength), 5);
        EXPECT_EQ(values.current(guard, 4000), 0);
    }

    TEST(FalloutScriptActorValuesTest, the_record_is_asked_once_and_what_scripts_did_goes_on_top_of_it)
    {
        GuardRecords records;
        ActorValues values(&records);

        values.damage(guard, ActorValue::health, 50);
        values.modify(guard, ActorValue::strength, 2);
        EXPECT_EQ(values.current(guard, ActorValue::health), 200);
        EXPECT_EQ(values.current(guard, ActorValue::strength), 10);
        values.setBase(guard, ActorValue::strength, 3);
        EXPECT_EQ(values.current(guard, ActorValue::strength), 5);
        EXPECT_EQ(values.base(guard, barter), 60);
        EXPECT_EQ(records.mAsked, 1);

        // a new game asks again
        values.clear();
        EXPECT_EQ(values.current(guard, ActorValue::strength), 8);
        EXPECT_EQ(records.mAsked, 2);
    }

    TEST(FalloutScriptActorValuesTest, a_reference_the_host_can_not_tell_is_asked_again)
    {
        GuardRecords records;
        records.mKnown = false;
        ActorValues values(&records);

        EXPECT_EQ(values.current(guard, ActorValue::strength), 5);
        EXPECT_EQ(values.current(guard, ActorValue::strength), 5);
        EXPECT_EQ(records.mAsked, 2);

        records.mKnown = true;
        EXPECT_EQ(values.current(guard, ActorValue::strength), 8);
        EXPECT_EQ(values.current(guard, ActorValue::health), 250);
        EXPECT_EQ(records.mAsked, 3);
    }

    TEST(FalloutScriptActorValuesTest, the_value_is_the_base_and_the_modifier_less_the_damage)
    {
        ActorValues values;

        values.setBase(guard, variable01, 10);
        values.modify(guard, variable01, 5);
        values.damage(guard, variable01, 4);

        EXPECT_EQ(values.base(guard, variable01), 10);
        EXPECT_EQ(values.permanent(guard, variable01), 15);
        EXPECT_EQ(values.current(guard, variable01), 11);
        // Another character and another actor value are not changed
        EXPECT_EQ(values.current(thePlayer, variable01), 0);
        EXPECT_EQ(values.current(guard, variable01 + 1), 0);
    }

    TEST(FalloutScriptActorValuesTest, a_skill_is_read_from_0_to_100_whatever_is_stored)
    {
        ActorValues values;
        constexpr int repair = 39;

        values.setBase(guard, repair, 100);
        values.modify(guard, repair, 20);
        EXPECT_EQ(values.base(guard, repair), 100);
        EXPECT_EQ(values.permanent(guard, repair), 100);
        EXPECT_EQ(values.current(guard, repair), 100);

        // A penalty of 35 against the stored 120 shows 85, and the points added under it (the level-up menu allows 15)
        // are kept in the base, which shows 100 again
        values.modify(guard, repair, -35);
        EXPECT_EQ(values.current(guard, repair), 85);
        values.addBase(guard, repair, 15, 0);
        EXPECT_EQ(values.base(guard, repair), 115);
        EXPECT_EQ(values.current(guard, repair), 100);

        values.damage(guard, repair, 200);
        EXPECT_EQ(values.current(guard, repair), 0);
        // Another actor value keeps going past 100
        values.setBase(guard, variable01, 250);
        EXPECT_EQ(values.current(guard, variable01), 250);
    }

    TEST(FalloutScriptActorValuesTest, adding_to_the_base_leaves_the_modifier_and_the_damage_and_stops_at_the_minimum)
    {
        ActorValues values;

        values.setBase(guard, variable01, 80);
        values.modify(guard, variable01, -20);
        values.addBase(guard, variable01, -10, 0);
        EXPECT_EQ(values.base(guard, variable01), 70);
        EXPECT_EQ(values.current(guard, variable01), 50);
        values.addBase(guard, variable01, -500, 0);
        EXPECT_EQ(values.base(guard, variable01), 0);
        // from what the actor has until a script sets it
        values.addBase(thePlayer, ActorValue::strength, 2, 0);
        EXPECT_EQ(values.base(thePlayer, ActorValue::strength), ActorValues::startingValue(ActorValue::strength) + 2);
    }

    TEST(FalloutScriptActorValuesTest, restoring_takes_damage_back_but_does_not_add_to_the_value)
    {
        ActorValues values;

        values.damage(guard, ActorValue::health, 30);
        values.restore(guard, ActorValue::health, 10);
        EXPECT_EQ(values.current(guard, ActorValue::health), 80);
        values.restore(guard, ActorValue::health, 500);
        EXPECT_EQ(values.current(guard, ActorValue::health), 100);
        // Nothing was damaged, so there is nothing to take back
        values.restore(guard, ActorValue::fatigue, 20);
        EXPECT_EQ(values.current(guard, ActorValue::fatigue), 100);
    }

    TEST(FalloutScriptActorValuesTest, forcing_a_value_makes_it_the_current_one_whatever_changed_it)
    {
        ActorValues values;
        values.setBase(guard, variable01, 10);
        values.modify(guard, variable01, 5);
        values.damage(guard, variable01, 4);

        values.setCurrent(guard, variable01, 50);

        EXPECT_EQ(values.current(guard, variable01), 50);
        // The base and the damage stay, the permanent modifier moved
        EXPECT_EQ(values.base(guard, variable01), 10);
        EXPECT_EQ(values.permanent(guard, variable01), 54);
        // Forcing a value nobody set moves the modifier from the starting value
        values.setCurrent(guard, ActorValue::health, 30);
        EXPECT_EQ(values.base(guard, ActorValue::health), 100);
        EXPECT_EQ(values.current(guard, ActorValue::health), 30);
    }

    TEST(FalloutScriptActorValuesTest, damage_is_never_less_than_none)
    {
        ActorValues values;
        values.damage(guard, ActorValue::health, 10);

        values.damage(guard, ActorValue::health, -20);
        EXPECT_EQ(values.current(guard, ActorValue::health), 100);
        values.damage(guard, ActorValue::health, 5);
        EXPECT_EQ(values.current(guard, ActorValue::health), 95);
        values.restore(guard, ActorValue::health, 50);
        EXPECT_EQ(values.current(guard, ActorValue::health), 100);
    }

    TEST(FalloutScriptActorValuesTest, healing_takes_all_the_damage_back)
    {
        ActorValues values;
        values.damage(guard, ActorValue::health, 250);

        EXPECT_EQ(values.current(guard, ActorValue::health), -150);
        values.heal(guard, ActorValue::health);
        EXPECT_EQ(values.current(guard, ActorValue::health), 100);
    }

    TEST(FalloutScriptActorValuesTest, healing_brings_back_a_value_that_a_script_took_away_altogether)
    {
        ActorValues values;
        values.setCurrent(guard, ActorValue::health, 0);
        ASSERT_EQ(values.current(guard, ActorValue::health), 0);

        values.heal(guard, ActorValue::health);

        EXPECT_EQ(values.current(guard, ActorValue::health), 100);
        // a modifier that leaves something of the value stays
        values.modify(guard, ActorValue::health, 20);
        values.damage(guard, ActorValue::health, 50);
        values.heal(guard, ActorValue::health);
        EXPECT_EQ(values.current(guard, ActorValue::health), 120);
    }

    TEST(FalloutScriptActorValuesTest, nobody_and_numbers_that_are_no_actor_values_change_nothing)
    {
        ActorValues values;

        values.setBase(0, variable01, 10);
        values.setBase(guard, -1, 10);
        values.setBase(guard, ActorValue::count, 10);
        values.modify(guard, 5000, 10);

        EXPECT_EQ(values.current(0, variable01), 0);
        EXPECT_FALSE(ActorValues::isValid(-1));
        EXPECT_FALSE(ActorValues::isValid(ActorValue::count));
        EXPECT_TRUE(ActorValues::isValid(0));
    }

    TEST(FalloutScriptActorValuesTest, amounts_that_are_not_numbers_stay_numbers)
    {
        ActorValues values;

        values.setBase(guard, variable01, std::numeric_limits<double>::quiet_NaN());
        EXPECT_EQ(values.current(guard, variable01), 0);
        values.modify(guard, variable01, std::numeric_limits<double>::infinity());
        values.modify(guard, variable01, std::numeric_limits<double>::infinity());
        values.damage(guard, variable01, -std::numeric_limits<double>::infinity());
        EXPECT_TRUE(std::isfinite(values.current(guard, variable01)));
    }

    TEST(FalloutScriptActorValueCommandsTest, a_script_sets_changes_hurts_and_heals_an_actor_value)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + setTo(var('f', 1), callToken(OpGetActorValue, valueOnly(variable01)))
            + command(OpSetActorValue, valueAndInteger(variable01, 7))
            + command(OpModActorValue, valueAndInteger(variable01, 3))
            + setTo(var('f', 2), callToken(OpGetActorValue, valueOnly(variable01)))
            + setTo(var('f', 3), callToken(OpGetBaseActorValue, valueOnly(variable01)))
            + command(OpDamageActorValue, valueAndFloat(variable01, 4))
            + setTo(var('f', 4), callToken(OpGetActorValue, valueOnly(variable01)))
            + setTo(var('f', 5), callToken(OpGetPermanentActorValue, valueOnly(variable01)))
            + command(OpRestoreActorValue, valueAndFloat(variable01, 100))
            + setTo(var('f', 6), callToken(OpGetActorValue, valueOnly(variable01))) + end());
        builder.variable(1, 0, "before")
            .variable(2, 0, "set and changed")
            .variable(3, 0, "base")
            .variable(4, 0, "hurt")
            .variable(5, 0, "permanent")
            .variable(6, 0, "healed");

        setup.run(guard, builder);

        EXPECT_EQ(setup.variable(guard, 1), 0);
        EXPECT_EQ(setup.variable(guard, 2), 10);
        EXPECT_EQ(setup.variable(guard, 3), 7);
        EXPECT_EQ(setup.variable(guard, 4), 6);
        EXPECT_EQ(setup.variable(guard, 5), 10);
        EXPECT_EQ(setup.variable(guard, 6), 10);
        EXPECT_THAT(setup.mHost.mLog, IsEmpty());
    }

    TEST(FalloutScriptActorValueCommandsTest, forcing_a_value_makes_it_the_current_one)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpModActorValue, valueAndInteger(barter, 10))
            + command(OpDamageActorValue, valueAndFloat(barter, 5))
            + command(OpForceActorValue, valueAndInteger(barter, 60))
            + setTo(var('f', 1), callToken(OpGetActorValue, valueOnly(barter))) + end());
        builder.variable(1, 0, "forced");

        setup.run(guard, builder);

        EXPECT_EQ(setup.variable(guard, 1), 60);
        EXPECT_THAT(setup.mHost.mLog, IsEmpty());
    }

    TEST(FalloutScriptActorValueCommandsTest, a_number_that_is_no_actor_value_answers_nothing_and_changes_nothing)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpSetActorValue, valueAndInteger(5000, 9))
            + setTo(var('f', 1), callToken(OpGetActorValue, valueOnly(5000))) + end());
        builder.variable(1, 0, "answer");

        setup.run(guard, builder);

        EXPECT_EQ(setup.variable(guard, 1), 0);
        EXPECT_THAT(setup.mHost.mLog, IsEmpty());
    }

    TEST(FalloutScriptActorValueCommandsTest, damage_to_the_health_waits_for_a_death_or_revival_in_progress)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + command(OpDamageActorValue, valueAndFloat(ActorValue::health, 100)) + end());
        std::atomic<bool> done = false;
        std::thread script;
        {
            const auto held = setup.mActors.holdTransitions();
            script = std::thread([&] {
                setup.run(guard, builder);
                done = true;
            });
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            EXPECT_FALSE(done);
            EXPECT_FALSE(setup.mActors.isDead(guard));
        }
        script.join();
        EXPECT_TRUE(done);
        EXPECT_TRUE(setup.mActors.isDead(guard));
    }

    TEST(FalloutScriptActorValueCommandsTest, a_character_with_less_than_a_point_of_health_is_dead)
    {
        // The games kill an actor whose health is below 1.0 after a change of it (FalloutNV.exe 0x898650), not at 0
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + command(OpSetActorValue, valueAndInteger(ActorValue::health, 10))
            + command(OpDamageActorValue, valueAndFloat(ActorValue::health, 9.5f)) + end());

        setup.run(guard, builder);

        EXPECT_DOUBLE_EQ(setup.mValues.current(guard, ActorValue::health), 0.5);
        EXPECT_TRUE(setup.mActors.isDead(guard));
    }

    TEST(FalloutScriptActorValueCommandsTest, a_health_set_below_a_point_by_a_command_kills_as_damage_does)
    {
        // Rule D1 holds whatever lowered the health: ForceActorValue, SetActorValue and ModActorValue too. They take
        // a whole number, so 0.5 is 0 and -9.5 is -9 (0x5bdcd0)
        for (const std::uint16_t command : { OpForceActorValue, OpSetActorValue, OpModActorValue })
        {
            Runner setup;
            ScriptBuilder builder;
            builder.code(scriptName() + begin(BlockType::OnActivate)
                + FalloutScriptTest::command(OpSetActorValue, valueAndInteger(ActorValue::health, 9))
                + FalloutScriptTest::command(
                    command, valueAndFloat(ActorValue::health, command == OpModActorValue ? -9.5f : 0.5f))
                + end());

            setup.run(guard, builder);

            EXPECT_DOUBLE_EQ(setup.mValues.current(guard, ActorValue::health), 0) << "command " << command;
            EXPECT_TRUE(setup.mActors.isDead(guard)) << "command " << command;
        }
    }

    TEST(FalloutScriptActorValueCommandsTest, a_character_is_alive_again_only_with_its_health_back)
    {
        Runner setup;
        double healthWhenSeenAlive = -1;
        std::thread probe;
        setup.mActors.setReviveHandler([&](FormId actor) {
            // Someone who wants to know the state as soon as the actor is alive has to wait for the health
            probe = std::thread([&, actor] {
                const auto held = setup.mActors.holdTransitions();
                healthWhenSeenAlive = setup.mValues.current(actor, ActorValue::health);
            });
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        });
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + command(OpDamageActorValue, valueAndFloat(ActorValue::health, 100))
            + command(OpResurrectActor, arguments(1).add(intArg(1))) + end());

        setup.run(guard, builder);
        probe.join();

        EXPECT_FALSE(setup.mActors.isDead(guard));
        EXPECT_GT(healthWhenSeenAlive, 0);
    }

    // Whether the script gets through while a death or revival is in progress (it does not wait for the lock)
    bool runsWhileATransitionIsHeld(const ScriptBuilder& builder)
    {
        Runner setup;
        std::atomic<bool> done = false;
        std::thread script;
        bool ranMeanwhile = false;
        {
            const auto held = setup.mActors.holdTransitions();
            script = std::thread([&] {
                setup.run(guard, builder);
                done = true;
            });
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            ranMeanwhile = done;
        }
        script.join();
        return ranMeanwhile;
    }

    TEST(FalloutScriptActorValueCommandsTest, every_change_to_the_health_waits_for_a_death_or_revival_in_progress)
    {
        for (const std::uint16_t command : { OpSetActorValue, OpModActorValue, OpForceActorValue, OpRestoreActorValue })
        {
            ScriptBuilder health;
            health.code(scriptName() + begin(BlockType::OnActivate)
                + FalloutScriptTest::command(command, valueAndFloat(ActorValue::health, 50)) + end());
            EXPECT_FALSE(runsWhileATransitionIsHeld(health)) << "command " << command;
            // Another actor value has no part in a death
            ScriptBuilder barterValue;
            barterValue.code(scriptName() + begin(BlockType::OnActivate)
                + FalloutScriptTest::command(command, valueAndFloat(barter, 50)) + end());
            EXPECT_TRUE(runsWhileATransitionIsHeld(barterValue)) << "command " << command;
        }
        ScriptBuilder reset;
        reset.code(scriptName() + begin(BlockType::OnActivate) + FalloutScriptTest::command(OpResetHealth, arguments(0))
            + end());
        EXPECT_FALSE(runsWhileATransitionIsHeld(reset));
    }

    TEST(FalloutScriptActorValueCommandsTest, damage_takes_a_share_of_the_health_and_enough_of_it_kills)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + setTo(var('f', 1), callToken(OpGetHealthPercentage, arguments(0)))
            + command(OpDamageActorValue, valueAndFloat(ActorValue::health, 25))
            + setTo(var('f', 2), callToken(OpGetHealthPercentage, arguments(0)))
            + setTo(var('s', 3), callToken(OpGetDead, arguments(0)))
            + command(OpDamageActorValue, valueAndFloat(ActorValue::health, 75))
            + setTo(var('f', 4), callToken(OpGetHealthPercentage, arguments(0)))
            + setTo(var('s', 5), callToken(OpGetDead, arguments(0)))
            + setTo(var('f', 6), callToken(OpGetActorValue, valueOnly(ActorValue::health)))
            + command(OpResurrectActor, arguments(1).add(intArg(1)))
            + setTo(var('f', 7), callToken(OpGetHealthPercentage, arguments(0)))
            + setTo(var('s', 8), callToken(OpGetDead, arguments(0))) + end());
        builder.variable(1, 0, "all")
            .variable(2, 0, "three quarters")
            .variable(3, 1, "alive")
            .variable(4, 0, "none")
            .variable(5, 1, "dead")
            .variable(6, 0, "health of the dead")
            .variable(7, 0, "back")
            .variable(8, 1, "alive again");

        setup.run(guard, builder);

        EXPECT_FLOAT_EQ(setup.variable(guard, 1), 1.0f);
        EXPECT_FLOAT_EQ(setup.variable(guard, 2), 0.75f);
        EXPECT_EQ(setup.variable(guard, 3), 0);
        EXPECT_EQ(setup.variable(guard, 4), 0);
        EXPECT_EQ(setup.variable(guard, 5), 1);
        EXPECT_EQ(setup.variable(guard, 6), 0);
        EXPECT_FLOAT_EQ(setup.variable(guard, 7), 1.0f);
        EXPECT_EQ(setup.variable(guard, 8), 0);
        EXPECT_THAT(setup.mHost.mLog, IsEmpty());
    }

    TEST(FalloutScriptActorValueCommandsTest, damage_does_not_kill_a_character_that_falls_instead)
    {
        Runner setup;
        setup.mActors.setFallHandler([](FormId actor) { return actor == guard; });
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + command(OpDamageActorValue, valueAndFloat(ActorValue::health, 100))
            + setTo(var('s', 1), callToken(OpGetDead, arguments(0)))
            + setTo(var('f', 2), callToken(OpGetActorValue, valueOnly(ActorValue::health))) + end());
        builder.variable(1, 1, "dead").variable(2, 0, "health");

        setup.run(guard, builder);

        EXPECT_EQ(setup.variable(guard, 1), 0);
        EXPECT_EQ(setup.variable(guard, 2), 0);
        EXPECT_FALSE(setup.mActors.isDead(guard));
        EXPECT_THAT(setup.mHost.mLog, IsEmpty());
    }

    // A death writes no health (0x89D900, KillActor) and the current value has no test of life (0x8805F0)
    TEST(FalloutScriptActorValueCommandsTest, a_character_killed_by_a_script_keeps_its_health)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpKillActor, arguments(0))
            + setTo(var('f', 1), callToken(OpGetActorValue, valueOnly(ActorValue::health)))
            + setTo(var('f', 2), callToken(OpGetHealthPercentage, arguments(0))) + end());
        builder.variable(1, 0, "health").variable(2, 0, "share");

        setup.run(guard, builder);

        EXPECT_TRUE(setup.mActors.isDead(guard));
        EXPECT_GT(setup.variable(guard, 1), 0);
        EXPECT_EQ(setup.variable(guard, 2), 1);
    }

    TEST(FalloutScriptActorValueCommandsTest, only_the_story_rewards_change_karma_and_experience)
    {
        // Flag 0x4000 of Karma and XP: SetAV, ModAV, ForceAV, DamageAV and RestoreAV leave them alone (0x5bdd41)
        Runner setup;
        setup.mProgress.rewardKarma(-40);
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + command(OpSetActorValue, valueAndInteger(ActorValue::karma, 100))
            + command(OpModActorValue, valueAndInteger(ActorValue::karma, -30))
            + command(OpDamageActorValue, valueAndFloat(ActorValue::karma, 5))
            + command(OpRestoreActorValue, valueAndFloat(ActorValue::karma, 5))
            + setTo(var('f', 1), callToken(OpGetActorValue, valueOnly(ActorValue::karma)))
            + command(OpRewardXP, arguments(1).add(intArg(250)))
            + command(OpForceActorValue, valueAndInteger(ActorValue::experience, 100))
            + setTo(var('f', 2), callToken(OpGetActorValue, valueOnly(ActorValue::experience))) + end());
        builder.variable(1, 0, "karma").variable(2, 0, "xp");

        setup.run(thePlayer, builder);

        EXPECT_EQ(setup.variable(thePlayer, 1), -40);
        EXPECT_EQ(setup.variable(thePlayer, 2), 250);
        EXPECT_EQ(setup.mProgress.karma(), -40);
        EXPECT_EQ(setup.mProgress.experience(), 250);
        EXPECT_THAT(setup.mHost.mLog, IsEmpty());
    }

    TEST(FalloutScriptActorValueCommandsTest, no_script_sets_the_karma_of_anyone_else_either)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + command(OpSetActorValue, valueAndInteger(ActorValue::karma, 30))
            + setTo(var('f', 1), callToken(OpGetActorValue, valueOnly(ActorValue::karma))) + end());
        builder.variable(1, 0, "karma");

        setup.run(guard, builder);

        EXPECT_EQ(setup.variable(guard, 1), 0);
        EXPECT_EQ(setup.mProgress.karma(), 0);
    }

    TEST(FalloutScriptActorValueCommandsTest, the_ai_values_stay_within_their_choices_and_only_set_changes_them)
    {
        // Aggression 0 has 4 choices (0x66f2be): SetAV clamps to 0..3 (0x880750-0x8807af); ModAV, ForceAV and
        // DamageAV leave it (0x880ca1, 0x880e51, 0x88117f)
        constexpr int aggression = 0;
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + command(OpSetActorValue, valueAndInteger(aggression, 7))
            + setTo(var('f', 1), callToken(OpGetActorValue, valueOnly(aggression)))
            + command(OpSetActorValue, valueAndInteger(aggression, -2))
            + setTo(var('f', 2), callToken(OpGetActorValue, valueOnly(aggression)))
            + command(OpSetActorValue, valueAndInteger(aggression, 2))
            + command(OpModActorValue, valueAndInteger(aggression, 1))
            + command(OpForceActorValue, valueAndInteger(aggression, 0))
            + command(OpDamageActorValue, valueAndFloat(aggression, 1))
            + setTo(var('f', 3), callToken(OpGetActorValue, valueOnly(aggression))) + end());
        builder.variable(1, 0, "too high").variable(2, 0, "too low").variable(3, 0, "left alone");

        setup.run(guard, builder);

        EXPECT_EQ(setup.variable(guard, 1), 3);
        EXPECT_EQ(setup.variable(guard, 2), 0);
        EXPECT_EQ(setup.variable(guard, 3), 2);
    }

    TEST(FalloutScriptActorValueCommandsTest, damage_and_restore_go_by_the_size_of_the_amount)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpSetActorValue, valueAndInteger(barter, 50))
            + command(OpDamageActorValue, valueAndFloat(barter, -20))
            + setTo(var('f', 1), callToken(OpGetActorValue, valueOnly(barter)))
            + command(OpRestoreActorValue, valueAndFloat(barter, -5))
            + setTo(var('f', 2), callToken(OpGetActorValue, valueOnly(barter)))
            + command(OpRestoreActorValue, valueAndFloat(barter, 100))
            + setTo(var('f', 3), callToken(OpGetActorValue, valueOnly(barter))) + end());
        builder.variable(1, 0, "damaged").variable(2, 0, "restored").variable(3, 0, "no more than the damage");

        setup.run(guard, builder);

        EXPECT_EQ(setup.variable(guard, 1), 30);
        EXPECT_EQ(setup.variable(guard, 2), 35);
        EXPECT_EQ(setup.variable(guard, 3), 50);
    }

    // FalloutNV.exe 0x92CF88: the rads and the needs keep their damage as a sum of at least 0 that is added to them
    TEST(FalloutScriptActorValueCommandsTest, damage_raises_the_rads_and_restore_lowers_them_to_none)
    {
        constexpr int rads = 54;
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpDamageActorValue, valueAndFloat(rads, 30))
            + setTo(var('f', 1), callToken(OpGetActorValue, valueOnly(rads)))
            + command(OpDamageActorValue, valueAndFloat(rads, -10))
            + setTo(var('f', 2), callToken(OpGetActorValue, valueOnly(rads)))
            + command(OpRestoreActorValue, valueAndFloat(rads, -50))
            + setTo(var('f', 3), callToken(OpGetActorValue, valueOnly(rads)))
            + command(OpRestoreActorValue, valueAndFloat(rads, 100))
            + setTo(var('f', 4), callToken(OpGetActorValue, valueOnly(rads))) + end());
        builder.variable(1, 0).variable(2, 0).variable(3, 0).variable(4, 0);

        setup.run(guard, builder);

        EXPECT_EQ(setup.variable(guard, 1), 30);
        EXPECT_EQ(setup.variable(guard, 2), 20);
        EXPECT_EQ(setup.variable(guard, 3), 20);
        EXPECT_EQ(setup.variable(guard, 4), 0);
    }

    TEST(FalloutScriptActorValueCommandsTest, reset_health_also_restores_the_head_and_limbs)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + command(OpDamageActorValue, valueAndFloat(ActorValue::health, 40))
            + command(OpDamageActorValue, valueAndFloat(ActorValue::firstCondition, 60))
            + command(OpDamageActorValue, valueAndFloat(ActorValue::lastCondition, 100))
            + command(OpResetHealth, arguments(0)) + end());

        setup.run(guard, builder);

        EXPECT_EQ(setup.mValues.current(guard, ActorValue::health), setup.mValues.permanent(guard, ActorValue::health));
        EXPECT_EQ(setup.mValues.current(guard, ActorValue::firstCondition), 100);
        EXPECT_EQ(setup.mValues.current(guard, ActorValue::lastCondition), 100);
    }

    TEST(FalloutScriptActorValueCommandsTest,
        resurrect_1_sets_the_health_to_its_base_and_anything_else_forgets_the_values)
    {
        // FalloutNV.exe 0x89F780: with 1 and the 3D loaded the health goes to the base by the damage path
        // (0x89F861-0x89F8C5); otherwise the set values, the modifiers and, but for the player, the damage go
        // (0x89F944-0x89FA2A)
        Runner setup;
        const double full = setup.mValues.permanent(guard, ActorValue::health);
        ScriptBuilder hurt;
        hurt.code(scriptName() + begin(BlockType::OnActivate)
            + command(OpDamageActorValue, valueAndFloat(ActorValue::health, 30))
            + command(OpModActorValue, valueAndInteger(ActorValue::strength, 2))
            + command(OpResurrectActor, arguments(1).add(intArg(0))) + end());
        setup.run(guard, hurt);
        EXPECT_EQ(setup.mValues.current(guard, ActorValue::health), full);
        EXPECT_EQ(setup.mValues.modifier(guard, ActorValue::strength), 0);
        setup.run(thePlayer, hurt);
        EXPECT_EQ(setup.mValues.current(thePlayer, ActorValue::health), full - 30);
        EXPECT_EQ(setup.mValues.modifier(thePlayer, ActorValue::strength), 0);
        // The guard goes back to a process (0x89FA60-0x89FB49); the player keeps its own (0x89FA54)
        EXPECT_THAT(setup.mLevels.mResurrected, ElementsAre(Pair(guard, true)));
        // Every call, the player's too, takes the body's saved data first (0x89F7BD-0x89F7FB)
        EXPECT_THAT(setup.mLevels.mBodies, ElementsAre(guard, thePlayer));

        // With 1 a modifier stays and the health is the base all the same
        Runner second;
        ScriptBuilder raised;
        raised.code(scriptName() + begin(BlockType::OnActivate)
            + command(OpModActorValue, valueAndInteger(ActorValue::health, 20))
            + command(OpDamageActorValue, valueAndFloat(ActorValue::health, 5))
            + command(OpResurrectActor, arguments(1).add(intArg(1))) + end());
        second.run(guard, raised);
        EXPECT_EQ(second.mValues.current(guard, ActorValue::health), full);
        EXPECT_EQ(second.mValues.modifier(guard, ActorValue::health), 20);
        // Without its 3D the actor is cleared as for any other number
        EXPECT_THAT(second.mLevels.mResurrected, IsEmpty());
        second.mLevels.mNo3D.insert(guard);
        second.run(guard, raised);
        EXPECT_EQ(second.mValues.modifier(guard, ActorValue::health), 0);
        EXPECT_EQ(second.mValues.current(guard, ActorValue::health), full);
        EXPECT_THAT(second.mLevels.mResurrected, ElementsAre(Pair(guard, false)));
    }

    TEST(FalloutScriptActorValueCommandsTest, an_actor_with_no_process_or_disabled_reads_its_base_or_its_record)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + setTo(var('f', 1), callToken(OpGetActorValue, valueOnly(ActorValue::strength))) + end());
        builder.variable(1, 0, "strength");
        setup.mValues.setBase(guard, ActorValue::strength, 7.5);
        setup.mValues.modify(guard, ActorValue::strength, 2);
        setup.run(guard, builder);
        EXPECT_EQ(setup.variable(guard, 1), 9.5);
        // No process (0x8805FC): the base as a whole number
        setup.mLevels.mNoProcess.insert(guard);
        setup.run(guard, builder);
        EXPECT_EQ(setup.variable(guard, 1), 7);
        // Disabled (0x59C533): what the record gives, whatever scripts set
        setup.mLevels.mDisabled.insert(guard);
        setup.run(guard, builder);
        EXPECT_EQ(setup.variable(guard, 1), 5);
    }

    TEST(FalloutScriptActorValueCommandsTest, get_actor_value_reads_a_skill_past_100)
    {
        // 0x59C558 calls the owner's vfunc 0xC, not the clamping 0x66EF50
        constexpr int repair = 39;
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + setTo(var('f', 1), callToken(OpGetActorValue, valueOnly(repair))) + end());
        builder.variable(1, 0, "repair");
        setup.mValues.setBase(guard, repair, 100);
        setup.mValues.modify(guard, repair, 20);
        setup.run(guard, builder);
        EXPECT_EQ(setup.variable(guard, 1), 120);
        EXPECT_EQ(setup.mValues.current(guard, repair), 100);
    }

    TEST(FalloutScriptActorValueCommandsTest, fatigue_stops_at_its_floor_and_a_condition_at_nothing)
    {
        Runner setup;
        setup.mLevels.mMinFatigue = -30.0;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + command(OpDamageActorValue, valueAndFloat(ActorValue::fatigue, 200))
            + command(OpDamageActorValue, valueAndFloat(ActorValue::firstCondition, 150)) + end());
        setup.run(guard, builder);
        EXPECT_EQ(setup.mValues.current(guard, ActorValue::fatigue), -30);
        EXPECT_EQ(setup.mValues.current(guard, ActorValue::firstCondition), 0);
        setup.run(guard, builder);
        EXPECT_EQ(setup.mValues.current(guard, ActorValue::fatigue), -30);
        EXPECT_EQ(setup.mValues.current(guard, ActorValue::firstCondition), 0);
        // Fallout 3 has no floor (no setting)
        Runner fallout3;
        fallout3.run(guard, builder);
        EXPECT_EQ(fallout3.mValues.current(guard, ActorValue::fatigue), -100);
    }

    TEST(FalloutScriptActorValueCommandsTest, a_creature_without_a_collision_object_loses_no_fatigue)
    {
        // vfunc 0x38C, asked by ModActorValue 0x880C79, ForceActorValue 0x880E09 and DamageActorValue 0x881139
        Runner setup;
        setup.mLevels.mNoFatigueLoss.insert(guard);
        const double full = setup.mValues.current(guard, ActorValue::fatigue);
        ScriptBuilder loss;
        loss.code(scriptName() + begin(BlockType::OnActivate)
            + command(OpDamageActorValue, valueAndFloat(ActorValue::fatigue, 50))
            + command(OpModActorValue, valueAndInteger(ActorValue::fatigue, -10))
            + command(OpForceActorValue, valueAndInteger(ActorValue::fatigue, static_cast<int>(full) - 20)) + end());
        setup.run(guard, loss);
        EXPECT_EQ(setup.mValues.current(guard, ActorValue::fatigue), full);
        // Everyone else loses it
        setup.mLevels.mNoFatigueLoss.clear();
        setup.run(guard, loss);
        EXPECT_LT(setup.mValues.current(guard, ActorValue::fatigue), full);
    }

    TEST(FalloutScriptActorValueCommandsTest, a_child_loses_no_health_and_only_a_loss_of_health_kills)
    {
        Runner setup;
        setup.mLevels.mChildren.insert(guard);
        const double full = setup.mValues.current(guard, ActorValue::health);
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + command(OpDamageActorValue, valueAndFloat(ActorValue::health, 500))
            + command(OpModActorValue, valueAndInteger(ActorValue::health, -500)) + end());
        setup.run(guard, builder);
        // DamageActorValue stored nothing (0x5BDFAF), ModActorValue did, and the child is not dead (0x89D961)
        EXPECT_EQ(setup.mValues.current(guard, ActorValue::health), full - 500);
        EXPECT_FALSE(setup.mActors.isDead(guard));

        // A rise of the health asks nothing (0x880D2F), even when the health stays below 1
        Runner second;
        second.mValues.setBase(guard, ActorValue::health, -5);
        ScriptBuilder rise;
        rise.code(scriptName() + begin(BlockType::OnActivate)
            + command(OpModActorValue, valueAndInteger(ActorValue::health, 1)) + end());
        second.run(guard, rise);
        EXPECT_FALSE(second.mActors.isDead(guard));
    }

    TEST(FalloutScriptActorValueCommandsTest,
        the_level_of_the_player_is_its_stored_level_and_anyone_elses_is_the_records)
    {
        Runner setup;
        // the experience of level 2, and the screen of that level done (the stored level, fallout-rules.md E.unclear 3)
        setup.mProgress.rewardExperience(250);
        setup.mProgress.awardNextLevel(5);
        setup.mProgress.finishLevel();
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + setTo(var('f', 1), callToken(OpGetLevel, arguments(0))) + end());
        builder.variable(1, 0, "level");

        setup.run(thePlayer, builder);
        EXPECT_EQ(setup.variable(thePlayer, 1), 2);
        setup.run(guard, builder);
        EXPECT_EQ(setup.variable(guard, 1), 7);
        // a share of the level of the player is the records' to work out
        setup.run(guard + 1, builder);
        EXPECT_EQ(setup.variable(guard + 1, 1), 3);
        // a reference the records do not know as a character has no level
        setup.run(guard + 2, builder);
        EXPECT_EQ(setup.variable(guard + 2, 1), 0);
        EXPECT_THAT(setup.mHost.mLog, IsEmpty());
    }

    TEST(FalloutScriptActorValueCommandsTest, without_records_no_one_but_the_player_has_a_level)
    {
        ActorValues values;

        EXPECT_FALSE(values.levelOf(guard, 4));
        EXPECT_FALSE(values.levelOf(0, 4));
    }

    class FloorRecords : public FalloutScript::ActorValueRecords
    {
    public:
        bool initialValues(FormId, std::vector<std::pair<int, double>>&) override { return true; }
        std::optional<double> minFatigue() override { return -30.0; }
    };

    TEST(FalloutScriptActorValuesTest, damage_to_fatigue_stops_at_the_floor_of_new_vegas)
    {
        FloorRecords records;
        ActorValues values(&records);
        values.setBase(guard, ActorValue::fatigue, 50);
        values.damage(guard, ActorValue::fatigue, 100);
        EXPECT_EQ(values.current(guard, ActorValue::fatigue), -30.0);
        // at the floor, more damage does nothing (0x88120E)
        values.damage(guard, ActorValue::fatigue, 10);
        EXPECT_EQ(values.current(guard, ActorValue::fatigue), -30.0);
        // other values have no floor
        values.setBase(guard, ActorValue::health, 50);
        values.damage(guard, ActorValue::health, 100);
        EXPECT_EQ(values.current(guard, ActorValue::health), -50.0);
    }
}
