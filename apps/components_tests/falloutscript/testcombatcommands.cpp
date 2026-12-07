#include "scriptbuilder.hpp"

#include <components/falloutscript/actors.hpp>
#include <components/falloutscript/combatcommands.hpp>
#include <components/falloutscript/combatstate.hpp>
#include <components/falloutscript/objects.hpp>
#include <components/falloutscript/vanillacommands.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <map>
#include <set>
#include <thread>
#include <utility>
#include <vector>

namespace
{
    using namespace testing;
    using namespace FalloutScriptTest;
    using FalloutScript::ActorState;
    using FalloutScript::CombatState;
    using FalloutScript::FormId;
    using FalloutScript::ObjectScripts;
    namespace BlockType = FalloutScript::BlockType;

    constexpr FormId guard = 0x01000100;
    constexpr FormId raider = 0x01000200;
    constexpr FormId ghoul = 0x01000300;
    constexpr FormId vault = 0x01001000;
    constexpr FormId gang = 0x01001001;
    constexpr FormId mutants = 0x01001002;
    constexpr FormId scriptOfGuards = 0x01002000;
    constexpr FormId guardBase = 0x01003000;

    constexpr std::uint32_t integerVariable = 1;

    constexpr std::uint16_t OpSetEssential = 0x1003;
    constexpr std::uint16_t OpStartCombat = 0x1016;
    constexpr std::uint16_t OpStopCombat = 0x1017;
    constexpr std::uint16_t OpGetDetected = 0x102D;
    constexpr std::uint16_t OpGetAttacked = 0x103F;
    constexpr std::uint16_t OpGetShouldAttack = 0x1042;
    constexpr std::uint16_t OpSetAlert = 0x105A;
    constexpr std::uint16_t OpGetIsAlerted = 0x105B;
    constexpr std::uint16_t OpSetEnemy = 0x1078;
    constexpr std::uint16_t OpSetAlly = 0x1079;
    constexpr std::uint16_t OpGetCombatTarget = 0x10E8;
    constexpr std::uint16_t OpSetUnconscious = 0x10F1;
    constexpr std::uint16_t OpGetUnconscious = 0x10F2;
    constexpr std::uint16_t OpSetRestrained = 0x10F3;
    constexpr std::uint16_t OpGetRestrained = 0x10F4;
    constexpr std::uint16_t OpStopCombatAlarmOnActor = 0x1101;
    constexpr std::uint16_t OpSetIgnoreFriendlyHits = 0x1151;
    constexpr std::uint16_t OpGetIgnoreFriendlyHits = 0x1152;
    constexpr std::uint16_t OpGetFriendHit = 0x1120;
    constexpr std::uint16_t OpIsInCombat = 0x1121;
    constexpr std::uint16_t OpIsEssential = 0x1162;
    constexpr std::uint16_t OpIsActorRefEssential = 0x1272;
    constexpr std::uint16_t OpGetHitLocation = 0x1187;
    constexpr std::uint16_t OpIsKiller = 0x1199;
    constexpr std::uint16_t OpGetFactionCombatReaction = 0x119B;
    constexpr std::uint16_t OpGetKillingBlowLimb = 0x11F0;
    constexpr std::uint16_t OpGetLastHitCritical = 0x11FE;
    constexpr std::uint16_t OpIsCombatTarget = 0x1203;
    constexpr std::uint16_t OpSetActorRefEssential = 0x1273;
    constexpr std::uint16_t OpGetActorFactionPlayerEnemy = 0x11CC;

    class FakeWorld : public FalloutScript::ActorRecords, public FalloutScript::CombatWorld
    {
    public:
        std::map<FormId, std::vector<std::pair<FormId, int>>> mFactions;
        std::map<FormId, FormId> mBases;
        std::set<FormId> mEssential;
        std::set<FormId> mCompanions;
        std::set<std::pair<FormId, FormId>> mSees;
        std::map<std::pair<FormId, FormId>, CombatState::Relation> mRecorded;
        std::set<FormId> mEnemiesOfPlayer;
        FormId mPlayer = 0;

        bool initialItems(FormId, std::vector<std::pair<FormId, int>>&) override { return true; }
        bool initialFactions(FormId actor, std::vector<std::pair<FormId, int>>& factions) override
        {
            factions = mFactions[actor];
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

        bool detects(FormId viewer, FormId target) override { return mSees.count({ viewer, target }) != 0; }
        bool essentialByRecord(FormId actor) override { return mEssential.count(actor) != 0; }
        bool playerEnemyOf(FormId faction, FormId target) override
        {
            return target == mPlayer && mEnemiesOfPlayer.count(faction) != 0;
        }
        bool essentialByMode(FormId actor) override { return mCompanions.count(actor) != 0; }
        std::vector<FormId> mAlarmsStopped;
        void alarmStopped(FormId actor) override { mAlarmsStopped.push_back(actor); }
        std::map<FormId, int> mAggression;
        int aggression(FormId actor) override
        {
            const auto found = mAggression.find(actor);
            return found == mAggression.end() ? 1 : found->second;
        }
        std::set<FormId> mNotCharacters;
        bool isCharacter(FormId reference) override { return mNotCharacters.count(reference) == 0; }
        std::set<FormId> mTalking;
        bool inConversation(FormId actor) override { return mTalking.count(actor) != 0; }
        std::optional<CombatState::Relation> recordedRelation(FormId first, FormId second) override
        {
            const auto found = mRecorded.find({ first, second });
            if (found != mRecorded.end())
                return found->second;
            const auto reverse = mRecorded.find({ second, first });
            if (reverse != mRecorded.end())
                return reverse->second;
            return std::nullopt;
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
        FakeWorld mWorld;
        ActorState mActors{ mWorld };
        CombatState mCombat;

        Runner()
        {
            mWorld.mFactions[guard] = { { vault, 0 } };
            mWorld.mFactions[raider] = { { gang, 0 } };
            mWorld.mFactions[ghoul] = { { mutants, 1 } };
            FalloutScript::addActorCommands(mInterpreter, mActors);
            FalloutScript::addCombatCommands(mInterpreter, mCombat, mActors, mWorld);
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

    Bytes oneArg(std::uint16_t form)
    {
        return arguments(1).add(refArg(form));
    }

    Bytes twoArgs(std::uint16_t first, std::uint16_t second)
    {
        return arguments(2).add(refArg(first)).add(refArg(second));
    }

    Bytes withFlags(std::uint16_t first, std::uint16_t second, std::int32_t one, std::int32_t other)
    {
        return arguments(4).add(refArg(first)).add(refArg(second)).add(intArg(one)).add(intArg(other));
    }

    TEST(FalloutScriptCombatCommandsTest, a_script_starts_and_stops_a_fight)
    {
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t enemy = builder.form(raider);
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + setTo(var('s', 1), callToken(OpIsInCombat, arguments(0))) + command(OpStartCombat, oneArg(enemy))
            + setTo(var('s', 2), callToken(OpIsInCombat, arguments(0)))
            + setTo(var('s', 3), callToken(OpGetCombatTarget, arguments(0))) + command(OpStopCombat, arguments(0))
            + setTo(var('s', 4), callToken(OpIsInCombat, arguments(0))) + end());
        builder.variable(1, integerVariable, "before")
            .variable(2, integerVariable, "during")
            .variable(3, integerVariable, "target")
            .variable(4, integerVariable, "after");

        setup.run(builder);

        EXPECT_EQ(setup.variable(1), 0);
        EXPECT_EQ(setup.variable(2), 1);
        EXPECT_EQ(setup.variable(3), static_cast<double>(raider));
        EXPECT_EQ(setup.variable(4), 0);
        EXPECT_THAT(setup.mHost.mLog, IsEmpty());
    }

    TEST(FalloutScriptCombatCommandsTest, no_fight_starts_with_the_dead_or_by_a_character_that_is_out)
    {
        Runner setup;
        setup.mActors.setDead(raider, true);
        setup.mCombat.setUnconscious(ghoul, true);
        ScriptBuilder builder;
        const std::uint16_t dead = builder.form(raider);
        builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpStartCombat, oneArg(dead))
            + setTo(var('s', 1), callToken(OpIsInCombat, arguments(0))) + end());
        builder.variable(1, integerVariable, "againstTheDead");

        setup.run(builder);

        EXPECT_EQ(setup.variable(1), 0);
        EXPECT_THAT(setup.mCombat.takeChanges(), IsEmpty());
        EXPECT_FALSE(FalloutScript::mayStartFight(setup.mCombat, setup.mActors, guard, raider));
        EXPECT_FALSE(FalloutScript::mayStartFight(setup.mCombat, setup.mActors, raider, guard));
        EXPECT_FALSE(FalloutScript::mayStartFight(setup.mCombat, setup.mActors, ghoul, guard));
        // A character that is out can still be fought
        EXPECT_TRUE(FalloutScript::mayStartFight(setup.mCombat, setup.mActors, guard, ghoul));
        EXPECT_FALSE(FalloutScript::mayStartFight(setup.mCombat, setup.mActors, guard, guard));
    }

    TEST(FalloutScriptCombatCommandsTest, a_fight_starts_only_when_the_actor_may_fight_the_target)
    {
        Runner setup;
        setup.mActors.setDead(raider, true);
        setup.mCombat.setUnconscious(ghoul, true);

        EXPECT_FALSE(FalloutScript::startFight(setup.mCombat, setup.mActors, guard, raider));
        EXPECT_FALSE(FalloutScript::startFight(setup.mCombat, setup.mActors, raider, guard));
        EXPECT_FALSE(FalloutScript::startFight(setup.mCombat, setup.mActors, ghoul, guard));
        EXPECT_FALSE(FalloutScript::startFight(setup.mCombat, setup.mActors, guard, guard));
        EXPECT_FALSE(setup.mCombat.inCombat(guard));
        EXPECT_FALSE(setup.mCombat.inCombat(ghoul));

        EXPECT_TRUE(FalloutScript::startFight(setup.mCombat, setup.mActors, guard, ghoul));
        EXPECT_EQ(setup.mCombat.target(guard), ghoul);
    }

    TEST(FalloutScriptCombatCommandsTest, bringing_an_actor_back_wakes_it)
    {
        Runner setup;
        setup.mActors.setReviveHandler([&](FormId actor) { setup.mCombat.setUnconscious(actor, false); });
        setup.mCombat.setUnconscious(raider, true);

        setup.mActors.revive(raider);

        EXPECT_FALSE(setup.mCombat.unconscious(raider));
        EXPECT_TRUE(FalloutScript::startFight(setup.mCombat, setup.mActors, raider, guard));
    }

    TEST(FalloutScriptCombatCommandsTest, a_script_tells_whom_the_character_fights)
    {
        Runner setup;
        setup.mCombat.start(guard, raider);
        ScriptBuilder builder;
        const std::uint16_t enemy = builder.form(raider);
        const std::uint16_t stranger = builder.form(ghoul);
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + setTo(var('s', 1), callToken(OpIsCombatTarget, oneArg(enemy)))
            + setTo(var('s', 2), callToken(OpIsCombatTarget, oneArg(stranger))) + end());
        builder.variable(1, integerVariable, "fought").variable(2, integerVariable, "not");

        setup.run(builder);

        EXPECT_EQ(setup.variable(1), 1);
        EXPECT_EQ(setup.variable(2), 0);
    }

    TEST(FalloutScriptCombatCommandsTest, the_alarm_ends_the_fight_for_everyone_who_went_for_the_character)
    {
        Runner setup;
        setup.mCombat.start(raider, guard);
        setup.mCombat.start(ghoul, guard);
        setup.mCombat.start(guard, raider);
        ScriptBuilder builder;
        builder.code(
            scriptName() + begin(BlockType::OnActivate) + command(OpStopCombatAlarmOnActor, arguments(0)) + end());

        setup.run(builder);

        EXPECT_FALSE(setup.mCombat.inCombat(raider));
        EXPECT_FALSE(setup.mCombat.inCombat(ghoul));
        EXPECT_FALSE(setup.mCombat.inCombat(guard));
        // the game is told, to forget the crimes of the alarm and release what they set
        EXPECT_THAT(setup.mWorld.mAlarmsStopped, ElementsAre(guard));
    }

    TEST(FalloutScriptCombatCommandsTest, a_script_tells_what_the_character_notices)
    {
        Runner setup;
        setup.mWorld.mSees.insert({ guard, raider });
        ScriptBuilder builder;
        const std::uint16_t seen = builder.form(raider);
        const std::uint16_t hidden = builder.form(ghoul);
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + setTo(var('s', 1), callToken(OpGetDetected, oneArg(seen)))
            + setTo(var('s', 2), callToken(OpGetDetected, oneArg(hidden))) + end());
        builder.variable(1, integerVariable, "seen").variable(2, integerVariable, "hidden");

        setup.run(builder);

        EXPECT_EQ(setup.variable(1), 1);
        EXPECT_EQ(setup.variable(2), 0);
    }

    TEST(FalloutScriptCombatCommandsTest, a_character_that_is_put_out_leaves_its_fights)
    {
        Runner setup;
        setup.mCombat.start(guard, raider);
        setup.mCombat.start(ghoul, guard);
        setup.mCombat.takeChanges();
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + command(OpSetUnconscious, arguments(1).add(intArg(1))) + end());

        setup.run(builder);

        EXPECT_TRUE(setup.mCombat.unconscious(guard));
        EXPECT_FALSE(setup.mCombat.inCombat(guard));
        EXPECT_FALSE(setup.mCombat.inCombat(ghoul));
        EXPECT_THAT(setup.mCombat.takeChanges(), SizeIs(2));
    }

    TEST(FalloutScriptCombatCommandsTest, putting_a_character_out_waits_for_a_death_or_revival_in_progress)
    {
        Runner setup;
        setup.mCombat.start(guard, raider);
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + command(OpSetUnconscious, arguments(1).add(intArg(1))) + end());
        std::atomic<bool> done = false;
        std::thread script;
        {
            const auto held = setup.mActors.holdTransitions();
            script = std::thread([&] {
                setup.run(builder);
                done = true;
            });
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            EXPECT_FALSE(done);
            EXPECT_FALSE(setup.mCombat.unconscious(guard));
        }
        script.join();
        EXPECT_TRUE(done);
        EXPECT_TRUE(setup.mCombat.unconscious(guard));
        EXPECT_FALSE(setup.mCombat.inCombat(guard));
    }

    TEST(FalloutScriptCombatCommandsTest, alert_unconscious_and_restrained_can_be_set_and_asked)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + setTo(var('s', 1), callToken(OpGetIsAlerted, arguments(0)))
            + command(OpSetAlert, arguments(1).add(intArg(1)))
            + setTo(var('s', 2), callToken(OpGetIsAlerted, arguments(0)))
            + command(OpSetUnconscious, arguments(1).add(intArg(1)))
            + setTo(var('s', 3), callToken(OpGetUnconscious, arguments(0)))
            + command(OpSetUnconscious, arguments(1).add(intArg(0)))
            + setTo(var('s', 4), callToken(OpGetUnconscious, arguments(0)))
            + command(OpSetRestrained, arguments(1).add(intArg(1)))
            + setTo(var('s', 5), callToken(OpGetRestrained, arguments(0))) + end());
        builder.variable(1, integerVariable, "alertBefore")
            .variable(2, integerVariable, "alert")
            .variable(3, integerVariable, "out")
            .variable(4, integerVariable, "up")
            .variable(5, integerVariable, "restrained");

        setup.run(builder);

        EXPECT_EQ(setup.variable(1), 0);
        EXPECT_EQ(setup.variable(2), 1);
        EXPECT_EQ(setup.variable(3), 1);
        EXPECT_EQ(setup.variable(4), 0);
        EXPECT_EQ(setup.variable(5), 1);
        EXPECT_TRUE(setup.mCombat.alert(guard));
        EXPECT_TRUE(setup.mCombat.restrained(guard));
    }

    TEST(FalloutScriptCombatCommandsTest, a_character_attacks_the_enemies_of_its_factions)
    {
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t enemy = builder.form(raider);
        const std::uint16_t first = builder.form(vault);
        const std::uint16_t second = builder.form(gang);
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + setTo(var('s', 1), callToken(OpGetShouldAttack, oneArg(enemy)))
            + setTo(var('s', 2), callToken(OpGetFactionCombatReaction, twoArgs(first, second)))
            + command(OpSetEnemy, twoArgs(first, second))
            + setTo(var('s', 3), callToken(OpGetShouldAttack, oneArg(enemy)))
            + setTo(var('s', 4), callToken(OpGetFactionCombatReaction, twoArgs(first, second)))
            + command(OpSetAlly, twoArgs(first, second))
            + setTo(var('s', 5), callToken(OpGetShouldAttack, oneArg(enemy)))
            + setTo(var('s', 6), callToken(OpGetFactionCombatReaction, twoArgs(second, first))) + end());
        builder.variable(1, integerVariable, "attackBefore")
            .variable(2, integerVariable, "reactionBefore")
            .variable(3, integerVariable, "attackEnemy")
            .variable(4, integerVariable, "reactionEnemy")
            .variable(5, integerVariable, "attackAlly")
            .variable(6, integerVariable, "reactionAlly");

        setup.run(builder);

        EXPECT_EQ(setup.variable(1), 0);
        EXPECT_EQ(setup.variable(2), 0);
        EXPECT_EQ(setup.variable(3), 100);
        EXPECT_EQ(setup.variable(4), 1);
        EXPECT_EQ(setup.variable(5), 0);
        EXPECT_EQ(setup.variable(6), 2);
    }

    TEST(FalloutScriptCombatCommandsTest, how_aggressive_a_character_is_decides_whom_it_should_attack)
    {
        // FalloutNV.exe 0x8B06D0: aggression 1 attacks enemies, 2 enemies and neutrals, 3 anyone, 0 no one
        Runner setup;
        setup.mWorld.mRecorded[{ vault, mutants }] = CombatState::Relation::Ally;
        ScriptBuilder builder;
        const std::uint16_t neutral = builder.form(raider);
        const std::uint16_t ally = builder.form(ghoul);
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + setTo(var('s', 1), callToken(OpGetShouldAttack, oneArg(neutral)))
            + setTo(var('s', 2), callToken(OpGetShouldAttack, oneArg(ally))) + end());
        builder.variable(1, integerVariable, "neutral").variable(2, integerVariable, "ally");
        const auto ask = [&](int aggression) {
            setup.mWorld.mAggression[guard] = aggression;
            setup.run(builder);
            return std::pair(setup.variable(1), setup.variable(2));
        };
        EXPECT_EQ(ask(0), std::pair(0.0, 0.0));
        EXPECT_EQ(ask(1), std::pair(0.0, 0.0));
        EXPECT_EQ(ask(2), std::pair(100.0, 0.0));
        EXPECT_EQ(ask(3), std::pair(100.0, 100.0));
        // A target that is not a character is never one to attack (0x59ED4D)
        setup.mWorld.mNotCharacters.insert(raider);
        EXPECT_EQ(ask(3), std::pair(0.0, 100.0));
    }

    TEST(FalloutScriptCombatCommandsTest, a_character_in_a_conversation_starts_no_fight_but_with_the_player)
    {
        Runner setup;
        setup.mWorld.mTalking.insert(guard);
        ScriptBuilder builder;
        const std::uint16_t enemy = builder.form(raider);
        builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpStartCombat, oneArg(enemy)) + end());
        setup.run(builder);
        EXPECT_FALSE(setup.mCombat.inCombat(guard));
        setup.mWorld.mTalking.clear();
        setup.run(builder);
        EXPECT_TRUE(setup.mCombat.inCombat(guard));
    }

    TEST(FalloutScriptCombatCommandsTest, the_flags_of_set_enemy_and_set_ally_say_how_each_faction_stands_to_the_other)
    {
        Runner setup;
        setup.mWorld.mRecorded[{ vault, mutants }] = CombatState::Relation::Friend;
        ScriptBuilder builder;
        const std::uint16_t first = builder.form(vault);
        const std::uint16_t second = builder.form(gang);
        const std::uint16_t third = builder.form(mutants);
        builder.code(scriptName()
            + begin(BlockType::OnActivate)
            // The first faction is neutral to the second, which stays an enemy of the first
            + command(OpSetEnemy, withFlags(first, second, 1, 0))
            + setTo(var('s', 1), callToken(OpGetFactionCombatReaction, twoArgs(first, second)))
            + setTo(var('s', 2), callToken(OpGetFactionCombatReaction, twoArgs(second, first)))
            // The first faction is an ally of the second, which is a friend of the first
            + command(OpSetAlly, withFlags(first, second, 0, 1))
            + setTo(var('s', 3), callToken(OpGetFactionCombatReaction, twoArgs(first, second)))
            + setTo(var('s', 4), callToken(OpGetFactionCombatReaction, twoArgs(second, first)))
            // A friend in the records is not an ally
            + setTo(var('s', 5), callToken(OpGetFactionCombatReaction, twoArgs(first, third))) + end());
        builder.variable(1, integerVariable, "neutral")
            .variable(2, integerVariable, "enemy")
            .variable(3, integerVariable, "ally")
            .variable(4, integerVariable, "friend")
            .variable(5, integerVariable, "recorded");

        setup.run(builder);

        EXPECT_EQ(setup.variable(1), 0);
        EXPECT_EQ(setup.variable(2), 1);
        EXPECT_EQ(setup.variable(3), 2);
        EXPECT_EQ(setup.variable(4), 3);
        EXPECT_EQ(setup.variable(5), 3);
    }

    TEST(FalloutScriptCombatCommandsTest, the_records_say_how_factions_stand_when_no_script_did)
    {
        Runner setup;
        setup.mWorld.mRecorded[{ vault, gang }] = CombatState::Relation::Enemy;
        setup.mWorld.mRecorded[{ vault, mutants }] = CombatState::Relation::Ally;
        ScriptBuilder builder;
        const std::uint16_t enemy = builder.form(raider);
        const std::uint16_t friendly = builder.form(ghoul);
        const std::uint16_t first = builder.form(vault);
        const std::uint16_t second = builder.form(gang);
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + setTo(var('s', 1), callToken(OpGetShouldAttack, oneArg(enemy)))
            + setTo(var('s', 2), callToken(OpGetShouldAttack, oneArg(friendly)))
            + setTo(var('s', 3), callToken(OpGetFactionCombatReaction, twoArgs(first, second)))
            // What a script says is stronger than the records
            + command(OpSetAlly, twoArgs(first, second))
            + setTo(var('s', 4), callToken(OpGetShouldAttack, oneArg(enemy))) + end());
        builder.variable(1, integerVariable, "enemy")
            .variable(2, integerVariable, "friend")
            .variable(3, integerVariable, "reaction")
            .variable(4, integerVariable, "afterScript");

        setup.run(builder);

        EXPECT_EQ(setup.variable(1), 100);
        EXPECT_EQ(setup.variable(2), 0);
        EXPECT_EQ(setup.variable(3), 1);
        EXPECT_EQ(setup.variable(4), 0);
    }

    TEST(FalloutScriptCombatCommandsTest, the_decision_has_no_test_of_death_or_of_the_character_itself)
    {
        // FalloutNV.exe 0x59ED30 and 0x8B06D0 ask neither (the itself case is neutral to its own faction here)
        Runner setup;
        setup.mWorld.mRecorded[{ vault, gang }] = CombatState::Relation::Enemy;
        setup.mActors.setDead(raider, true);
        ScriptBuilder builder;
        const std::uint16_t enemy = builder.form(raider);
        const std::uint16_t itself = builder.form(guard);
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + setTo(var('s', 1), callToken(OpGetShouldAttack, oneArg(enemy)))
            + setTo(var('s', 2), callToken(OpGetShouldAttack, oneArg(itself))) + end());
        builder.variable(1, integerVariable, "dead").variable(2, integerVariable, "itself");

        setup.run(builder);

        EXPECT_EQ(setup.variable(1), 100);
        EXPECT_EQ(setup.variable(2), 0);
    }

    TEST(FalloutScriptCombatCommandsTest, essential_is_what_a_script_said_for_the_character_or_its_form_or_the_record)
    {
        Runner setup;
        setup.mWorld.mBases[guard] = guardBase;
        ScriptBuilder builder;
        const std::uint16_t base = builder.form(guardBase);
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + setTo(var('s', 1), callToken(OpIsEssential, arguments(0)))
            + command(OpSetEssential, arguments(2).add(refArg(base)).add(intArg(1)))
            + setTo(var('s', 2), callToken(OpIsEssential, arguments(0)))
            + command(OpSetEssential, arguments(2).add(refArg(base)).add(intArg(0)))
            + setTo(var('s', 3), callToken(OpIsEssential, arguments(0)))
            + command(OpSetActorRefEssential, arguments(1).add(intArg(1)))
            + setTo(var('s', 4), callToken(OpIsEssential, arguments(0))) + end());
        builder.variable(1, integerVariable, "before")
            .variable(2, integerVariable, "formEssential")
            .variable(3, integerVariable, "formNot")
            .variable(4, integerVariable, "referenceEssential");

        setup.run(builder);

        EXPECT_EQ(setup.variable(1), 0);
        EXPECT_EQ(setup.variable(2), 1);
        EXPECT_EQ(setup.variable(3), 0);
        EXPECT_EQ(setup.variable(4), 1);
    }

    TEST(FalloutScriptCombatCommandsTest, the_bit_of_a_reference_only_adds_to_what_the_record_says)
    {
        // IsEssential is the base flag or the reference bit (0x8c1b30); IsActorRefEssential is the bit alone
        Runner setup;
        setup.mWorld.mEssential.insert(guard);
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + setTo(var('s', 1), callToken(OpIsEssential, arguments(0)))
            + command(OpSetActorRefEssential, arguments(1).add(intArg(0)))
            + setTo(var('s', 2), callToken(OpIsEssential, arguments(0)))
            + setTo(var('s', 3), callToken(OpIsActorRefEssential, arguments(0)))
            + command(OpSetActorRefEssential, arguments(1).add(intArg(1)))
            + setTo(var('s', 4), callToken(OpIsActorRefEssential, arguments(0))) + end());
        builder.variable(1, integerVariable, "record")
            .variable(2, integerVariable, "script")
            .variable(3, integerVariable, "bitCleared")
            .variable(4, integerVariable, "bitSet");

        setup.run(builder);

        EXPECT_EQ(setup.variable(1), 1);
        EXPECT_EQ(setup.variable(2), 1);
        EXPECT_EQ(setup.variable(3), 0);
        EXPECT_EQ(setup.variable(4), 1);
    }

    TEST(FalloutScriptCombatCommandsTest, a_companion_is_essential_as_the_mode_of_the_game_says_whatever_a_script_said)
    {
        Runner setup;
        setup.mWorld.mCompanions.insert(guard);
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + setTo(var('s', 1), callToken(OpIsEssential, arguments(0)))
            + command(OpSetActorRefEssential, arguments(1).add(intArg(0)))
            + setTo(var('s', 2), callToken(OpIsEssential, arguments(0))) + end());
        builder.variable(1, integerVariable, "companion").variable(2, integerVariable, "scriptDenied");

        setup.run(builder);

        EXPECT_EQ(setup.variable(1), 1);
        // The executable asks the mode first: the flag a script gave does not make a companion mortal
        EXPECT_EQ(setup.variable(2), 1);
        // Another character is not touched by it
        setup.mWorld.mCompanions.clear();
        EXPECT_FALSE(FalloutScript::isEssential(setup.mCombat, setup.mActors, setup.mWorld, raider));
    }

    TEST(FalloutScriptCombatCommandsTest, a_script_asks_what_the_last_blow_was_like)
    {
        Runner setup;
        CombatState::Hit hit;
        hit.mAttacker = raider;
        hit.mCritical = true;
        hit.mLimb = 2;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + setTo(var('s', 1), callToken(OpGetHitLocation, arguments(0)))
            + setTo(var('s', 2), callToken(OpGetLastHitCritical, arguments(0)))
            + setTo(var('s', 3), callToken(OpGetKillingBlowLimb, arguments(0)))
            + setTo(var('s', 4), callToken(OpGetAttacked, arguments(0))) + end());
        builder.variable(1, integerVariable, "limb")
            .variable(2, integerVariable, "critical")
            .variable(3, integerVariable, "killing")
            .variable(4, integerVariable, "attacked");

        setup.run(builder);
        // Nothing hit it yet
        EXPECT_EQ(setup.variable(1), -1);
        EXPECT_EQ(setup.variable(2), 0);
        EXPECT_EQ(setup.variable(3), -1);
        EXPECT_EQ(setup.variable(4), 0);

        setup.mCombat.noteHit(guard, hit);
        setup.mObjects.trigger(guard, BlockType::OnActivate);
        EXPECT_EQ(setup.variable(1), 2);
        EXPECT_EQ(setup.variable(2), 1);
        EXPECT_EQ(setup.variable(3), -1); // it lives
        EXPECT_EQ(setup.variable(4), 1);

        // A death that no blow brought about has no killing blow, whatever hit the character before
        setup.mActors.setDead(guard, true, raider);
        setup.mObjects.trigger(guard, BlockType::OnActivate);
        EXPECT_EQ(setup.variable(3), -1);
        setup.mActors.setDead(guard, false);
        setup.mActors.setDead(guard, true, raider, 2);
        setup.mObjects.trigger(guard, BlockType::OnActivate);
        EXPECT_EQ(setup.variable(3), 2);

        // The executables keep no time on it: it is over with the fights of the character
        setup.mCombat.advance(100.f);
        setup.mObjects.trigger(guard, BlockType::OnActivate);
        EXPECT_EQ(setup.variable(4), 1);
        setup.mCombat.withdraw(guard);
        setup.mObjects.trigger(guard, BlockType::OnActivate);
        EXPECT_EQ(setup.variable(4), 0);
        EXPECT_EQ(setup.variable(1), 2);
    }

    TEST(FalloutScriptCombatCommandsTest, a_script_asks_who_killed_the_character)
    {
        Runner setup;
        setup.mActors.setDead(guard, true, raider);
        ScriptBuilder builder;
        const std::uint16_t killer = builder.form(raider);
        const std::uint16_t other = builder.form(ghoul);
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + setTo(var('s', 1), callToken(OpIsKiller, oneArg(killer)))
            + setTo(var('s', 2), callToken(OpIsKiller, oneArg(other))) + end());
        builder.variable(1, integerVariable, "killer").variable(2, integerVariable, "other");

        setup.run(builder);

        EXPECT_EQ(setup.variable(1), 1);
        EXPECT_EQ(setup.variable(2), 0);
    }

    TEST(FalloutScriptCombatCommandsTest, the_blows_that_were_let_pass_are_counted_and_expire)
    {
        Runner setup;
        setup.mCombat.setFriendHitRules(10, 0.5);
        CombatState::Hit hit;
        hit.mAttacker = ghoul;
        // A blow is counted when the host weighs it against what the victim allows, not by being struck
        setup.mCombat.noteHit(guard, hit);
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + setTo(var('s', 1), callToken(OpGetFriendHit, arguments(0))) + end());
        builder.variable(1, integerVariable, "friend");

        setup.run(builder);
        EXPECT_EQ(setup.variable(1), 0);

        setup.mCombat.countFriendHit(guard, ghoul, 3);
        setup.mObjects.trigger(guard, BlockType::OnActivate);
        EXPECT_EQ(setup.variable(1), 1);

        // The blows add up
        setup.mCombat.advance(1.f);
        setup.mCombat.countFriendHit(guard, ghoul, 3);
        setup.mObjects.trigger(guard, BlockType::OnActivate);
        EXPECT_EQ(setup.variable(1), 2);

        // The blows expire
        setup.mCombat.advance(11.f);
        setup.mObjects.trigger(guard, BlockType::OnActivate);
        EXPECT_EQ(setup.variable(1), 0);
    }

    TEST(FalloutScriptCombatCommandsTest, a_script_can_make_a_character_ignore_friendly_hits)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + setTo(var('s', 1), callToken(OpGetIgnoreFriendlyHits, arguments(0)))
            + command(OpSetIgnoreFriendlyHits, arguments(1).add(intArg(1)))
            + command(OpSetIgnoreFriendlyHits, arguments(1).add(intArg(-1)))
            + setTo(var('s', 2), callToken(OpGetIgnoreFriendlyHits, arguments(0)))
            + command(OpSetIgnoreFriendlyHits, arguments(1).add(intArg(0)))
            + setTo(var('s', 3), callToken(OpGetIgnoreFriendlyHits, arguments(0))) + end());
        builder.variable(1, integerVariable, "before")
            .variable(2, integerVariable, "set")
            .variable(3, integerVariable, "cleared");

        setup.run(builder);

        EXPECT_EQ(setup.variable(1), 0);
        EXPECT_EQ(setup.variable(2), 1);
        EXPECT_EQ(setup.variable(3), 0);
        EXPECT_FALSE(setup.mCombat.ignoresFriendlyHits(guard));
    }

    TEST(FalloutScriptCombatCommandsTest, an_ally_wins_over_a_friend_and_both_over_an_enemy_by_the_factions)
    {
        using Relation = CombatState::Relation;
        const auto standing = [](Relation toMutants, Relation toGang) {
            // The guard is in the vault, the ghoul in the mutants and in the gang, the raider in the gang
            Runner setup;
            setup.mWorld.mFactions[ghoul] = { { mutants, 0 }, { gang, 0 } };
            setup.mWorld.mRecorded[{ vault, mutants }] = toMutants;
            setup.mWorld.mRecorded[{ vault, gang }] = toGang;
            return FalloutScript::relationOfActors(setup.mCombat, setup.mActors, setup.mWorld, guard, ghoul);
        };
        EXPECT_EQ(standing(Relation::Neutral, Relation::Enemy), Relation::Enemy);
        EXPECT_EQ(standing(Relation::Friend, Relation::Enemy), Relation::Friend);
        EXPECT_EQ(standing(Relation::Ally, Relation::Enemy), Relation::Ally);
        EXPECT_EQ(standing(Relation::Friend, Relation::Ally), Relation::Ally);
        EXPECT_EQ(standing(Relation::Neutral, Relation::Neutral), Relation::Neutral);
    }

    TEST(FalloutScriptCombatCommandsTest, a_faction_that_counts_the_player_as_an_enemy_makes_its_members_enemies_of_it)
    {
        using Relation = CombatState::Relation;
        Runner setup;
        setup.mWorld.mPlayer = ghoul;
        setup.mWorld.mRecorded[{ vault, mutants }] = Relation::Ally;
        // The ally of the player turns on it as soon as its faction does, whatever the factions say
        EXPECT_EQ(FalloutScript::relationOfActors(setup.mCombat, setup.mActors, setup.mWorld, guard, ghoul), Relation::Ally);
        EXPECT_EQ(FalloutScript::relationOfFaction(setup.mCombat, setup.mActors, setup.mWorld, vault, ghoul), Relation::Ally);
        setup.mWorld.mEnemiesOfPlayer.insert(vault);
        EXPECT_EQ(FalloutScript::relationOfActors(setup.mCombat, setup.mActors, setup.mWorld, guard, ghoul), Relation::Enemy);
        EXPECT_EQ(FalloutScript::relationOfFaction(setup.mCombat, setup.mActors, setup.mWorld, vault, ghoul), Relation::Enemy);
        // Toward anyone but the player nothing changes, and a character of another faction is not touched
        EXPECT_EQ(FalloutScript::relationOfActors(setup.mCombat, setup.mActors, setup.mWorld, guard, raider), Relation::Neutral);
        EXPECT_EQ(FalloutScript::relationOfActors(setup.mCombat, setup.mActors, setup.mWorld, raider, ghoul), Relation::Neutral);
    }

    TEST(FalloutScriptCombatCommandsTest, a_faction_stands_to_itself_by_its_own_row_alone)
    {
        // FalloutNV.exe 0x8B87A0 has no rule for two members of one faction: no row of its own is neutral
        using Relation = CombatState::Relation;
        {
            Runner setup;
            setup.mWorld.mFactions[raider] = { { vault, 0 } };
            EXPECT_EQ(FalloutScript::relationOfActors(setup.mCombat, setup.mActors, setup.mWorld, guard, raider),
                Relation::Neutral);
        }
        {
            Runner setup;
            setup.mWorld.mFactions[raider] = { { vault, 0 } };
            setup.mWorld.mRecorded[{ vault, vault }] = Relation::Ally;
            EXPECT_EQ(FalloutScript::relationOfActors(setup.mCombat, setup.mActors, setup.mWorld, guard, raider),
                Relation::Ally);
        }
    }

    TEST(FalloutScriptCombatCommandsTest, a_later_faction_that_is_an_ally_of_the_player_outweighs_one_that_hates_it)
    {
        // 0x8B8858 sets the answer to an enemy and goes on with the next faction of the character
        using Relation = CombatState::Relation;
        Runner setup;
        setup.mWorld.mPlayer = ghoul;
        setup.mWorld.mFactions[guard] = { { vault, 0 }, { gang, 0 } };
        setup.mWorld.mFactions[ghoul] = { { mutants, 0 } };
        setup.mWorld.mEnemiesOfPlayer.insert(vault);
        EXPECT_EQ(
            FalloutScript::relationOfActors(setup.mCombat, setup.mActors, setup.mWorld, guard, ghoul), Relation::Enemy);
        Runner ally;
        ally.mWorld.mPlayer = ghoul;
        ally.mWorld.mFactions[guard] = { { vault, 0 }, { gang, 0 } };
        ally.mWorld.mFactions[ghoul] = { { mutants, 0 } };
        ally.mWorld.mEnemiesOfPlayer.insert(vault);
        ally.mWorld.mRecorded[{ gang, mutants }] = Relation::Ally;
        EXPECT_EQ(
            FalloutScript::relationOfActors(ally.mCombat, ally.mActors, ally.mWorld, guard, ghoul), Relation::Ally);
    }

    TEST(FalloutScriptCombatCommandsTest, the_faction_enemy_flag_is_what_the_relation_walk_met_before_it_ended)
    {
        using Relation = CombatState::Relation;
        constexpr FormId you = FalloutScript::playerReference;
        Runner setup;
        setup.mWorld.mPlayer = you;
        setup.mWorld.mFactions[guard] = { { gang, 0 }, { vault, 0 } };
        setup.mWorld.mFactions[you] = { { mutants, 0 } };
        setup.mWorld.mEnemiesOfPlayer.insert(vault);
        const auto ask = [&setup](FormId actor) { return setup.mInterpreter.call(0x11CC, actor, true, {}); };
        EXPECT_EQ(ask(guard), 1.0);
        EXPECT_EQ(ask(0), 0.0);
        setup.mWorld.mNotCharacters.insert(raider);
        setup.mWorld.mFactions[raider] = { { vault, 0 } };
        EXPECT_EQ(ask(raider), 0.0);
        // An ally met first, in the order of the record, ends the walk before the flagged faction (0x8B88C0)
        setup.mWorld.mRecorded[{ gang, mutants }] = Relation::Ally;
        EXPECT_EQ(ask(guard), 0.0);
        setup.mWorld.mRecorded.clear();
        // Faction changes on one side keep the flag; on both, the merged walk never writes it (0x8B8B5E-0x8B8C8A)
        setup.mActors.setFactionRank(guard, vault, 0);
        EXPECT_EQ(ask(guard), 1.0);
        setup.mActors.setFactionRank(you, mutants, 0);
        EXPECT_EQ(ask(guard), 0.0);
        EXPECT_TRUE(setup.mActors.factionsChanged(you));
        EXPECT_FALSE(setup.mActors.factionsChanged(raider));
    }

    TEST(FalloutScriptCombatCommandsTest, a_faction_stands_to_a_character_by_the_factions_of_the_character)
    {
        using Relation = CombatState::Relation;
        const auto standing = [](Relation toMutants, Relation toGang) {
            Runner setup;
            setup.mWorld.mFactions[ghoul] = { { mutants, 0 }, { gang, 0 } };
            setup.mWorld.mRecorded[{ vault, mutants }] = toMutants;
            setup.mWorld.mRecorded[{ vault, gang }] = toGang;
            return FalloutScript::relationOfFaction(setup.mCombat, setup.mActors, setup.mWorld, vault, ghoul);
        };
        // The same order as for two characters: an ally, then a friend, then an enemy
        EXPECT_EQ(standing(Relation::Neutral, Relation::Enemy), Relation::Enemy);
        EXPECT_EQ(standing(Relation::Friend, Relation::Enemy), Relation::Friend);
        EXPECT_EQ(standing(Relation::Ally, Relation::Enemy), Relation::Ally);
        EXPECT_EQ(standing(Relation::Neutral, Relation::Neutral), Relation::Neutral);
        // No faction, or a character that is in none, is neutral to it, and so is a member with no row of its own
        Runner setup;
        EXPECT_EQ(FalloutScript::relationOfFaction(setup.mCombat, setup.mActors, setup.mWorld, 0, ghoul),
            Relation::Neutral);
        EXPECT_EQ(FalloutScript::relationOfFaction(setup.mCombat, setup.mActors, setup.mWorld, vault, raider),
            Relation::Neutral);
        // (the factions of a character are kept once they are asked for: another setup has the member)
        Runner member;
        member.mWorld.mFactions[raider] = { { vault, 0 } };
        EXPECT_EQ(FalloutScript::relationOfFaction(member.mCombat, member.mActors, member.mWorld, vault, raider),
            Relation::Neutral);
    }
}
