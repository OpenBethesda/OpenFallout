#include "scriptbuilder.hpp"

#include <components/falloutscript/objectcommands.hpp>
#include <components/falloutscript/objects.hpp>
#include <components/falloutscript/savescripts.hpp>
#include <components/falloutscript/savestate.hpp>
#include <components/falloutscript/vanillacommands.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <limits>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace
{
    using namespace testing;
    using namespace FalloutScriptTest;
    using FalloutScript::FormId;
    using FalloutScript::Instance;
    using FalloutScript::ObjectScripts;
    namespace BlockType = FalloutScript::BlockType;

    constexpr FormId crate = 0x01000100;
    constexpr FormId otherCrate = 0x01000101;
    constexpr FormId crateBase = 0x01000200;
    constexpr FormId worldspace = 0x01004000;
    constexpr FormId otherWorldspace = 0x01004001;
    constexpr FormId player = 0x01000014;
    constexpr FormId scriptOfCrates = 0x01002000;
    constexpr FormId cell = 0x01003000;

    // The types of variables of the SLSD of a script
    constexpr std::uint32_t floatVariable = 0;
    constexpr std::uint32_t integerVariable = 1;

    // The codes of the commands in the table of the games
    constexpr std::uint16_t OpGetDistance = 0x1001;
    constexpr std::uint16_t OpActivate = 0x100D;
    constexpr std::uint16_t OpGetSecondsPassed = 0x100C;
    constexpr std::uint16_t OpEnable = 0x1021;
    constexpr std::uint16_t OpDisable = 0x1022;
    constexpr std::uint16_t OpGetDisabled = 0x1023;
    constexpr std::uint16_t OpMarkForDelete = 0x11BB;
    constexpr std::uint16_t OpGetInCell = 0x1043;
    constexpr std::uint16_t OpGetIsID = 0x1048;
    constexpr std::uint16_t OpIsCurrentFurnitureRef = 0x10A2;
    constexpr std::uint16_t OpIsCurrentFurnitureObj = 0x10A3;
    constexpr std::uint16_t OpGetSitting = 0x109F;
    constexpr std::uint16_t OpGetSleeping = 0x1031;
    constexpr std::uint16_t OpGetInSameCell = 0x1020;
    constexpr std::uint16_t OpPlaceAtMe = 0x1025;
    constexpr std::uint16_t OpGetCurrentTime = 0x1012;
    constexpr std::uint16_t OpGetDayOfWeek = 0x10AA;
    constexpr std::uint16_t OpGetGlobalValue = 0x104A;
    constexpr std::uint16_t OpGetInWorldspace = 0x1136;
    constexpr std::uint16_t OpGetLinkedRef = 0x116B;
    constexpr std::uint16_t OpGetRandomPercent = 0x104D;
    constexpr std::uint16_t OpIsActionRef = 0x1069;
    constexpr std::uint16_t OpGetIsReference = 0x1088;
    constexpr std::uint16_t OpGetActionRef = 0x10CD;
    constexpr std::uint16_t OpGetSelf = 0x10CE;
    constexpr std::uint16_t OpScriptEffectElapsedSeconds = 0x10BA;

    class FakeWorld : public FalloutScript::ObjectWorld
    {
    public:
        std::set<FormId> mDisabled;
        std::set<FormId> mMarkedForDelete;
        std::map<FormId, FormId> mCells;
        std::map<FormId, int> mFurnitureKinds;
        std::map<std::pair<FormId, FormId>, double> mDistances;
        std::map<FormId, FormId> mBases;
        std::map<FormId, FormId> mWorldspaces;
        std::map<FormId, FormId> mFurniture; // by the actor
        std::map<std::pair<FormId, FormId>, FormId> mLinks; // by the reference and the keyword

        struct Placement
        {
            FormId mReference;
            FormId mBase;
            int mCount;
            double mDistance;
            int mDirection;
        };
        std::vector<Placement> mPlacements;
        FormId mMade = 0;
        double mHour = 0;
        double mDays = 0;

        struct Activation
        {
            FormId mTarget;
            FormId mActivator;
            bool mRunOnActivate;
            bool operator==(const Activation& other) const
            {
                return mTarget == other.mTarget && mActivator == other.mActivator
                    && mRunOnActivate == other.mRunOnActivate;
            }
        };
        std::vector<Activation> mActivations;

        void activate(FormId target, FormId activator, bool runOnActivate) override
        {
            mActivations.push_back({ target, activator, runOnActivate });
        }
        bool isDisabled(FormId reference) override { return mDisabled.count(reference) != 0; }
        std::set<FormId> mChildren;
        bool hasEnableParent(FormId reference) override { return mChildren.count(reference) != 0; }
        void setDisabled(FormId reference, bool disabled) override
        {
            if (disabled)
                mDisabled.insert(reference);
            else
                mDisabled.erase(reference);
        }
        void markForDelete(FormId reference) override { mMarkedForDelete.insert(reference); }
        bool distance(FormId first, FormId second, double& result) override
        {
            auto found = mDistances.find({ first, second });
            if (found == mDistances.end())
                found = mDistances.find({ second, first });
            if (found == mDistances.end())
                return false;
            result = found->second;
            return true;
        }
        FormId cellOf(FormId reference) override
        {
            const auto found = mCells.find(reference);
            return found != mCells.end() ? found->second : 0;
        }
        bool baseFormOf(FormId reference, FormId& base) override
        {
            const auto found = mBases.find(reference);
            if (found == mBases.end())
                return false;
            base = found->second;
            return true;
        }
        FormId currentFurniture(FormId actor) override
        {
            const auto found = mFurniture.find(actor);
            return found != mFurniture.end() ? found->second : 0;
        }
        int currentFurnitureKind(FormId actor) override
        {
            const auto found = mFurnitureKinds.find(actor);
            return found != mFurnitureKinds.end() ? found->second : 0;
        }
        FormId worldspaceOf(FormId reference) override
        {
            const auto found = mWorldspaces.find(reference);
            return found != mWorldspaces.end() ? found->second : 0;
        }
        FormId linkedRef(FormId reference, FormId keyword) override
        {
            const auto found = mLinks.find({ reference, keyword });
            return found != mLinks.end() ? found->second : 0;
        }
        double gameHour() override { return mHour; }
        double gameDaysPassed() override { return mDays; }
        FormId placeAtMe(FormId reference, FormId base, int count, double distance, int direction) override
        {
            mPlacements.push_back({ reference, base, count, distance, direction });
            return mMade;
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
        int mRandom = 42;

        Runner()
        {
            FalloutScript::addObjectCommands(mInterpreter, mObjects, mWorld, [this] { return mRandom; });
        }

        void addScript(FormId id, const ScriptBuilder& builder)
        {
            ESM4::Script& record = mScripts[id];
            record.mId = ESM::FormId::fromUint32(id);
            record.mScript = builder.definition();
        }

        /// A script with two counters: the first counts the frames, the second the times the object was loaded
        void addCountingScript(FormId id = scriptOfCrates)
        {
            ScriptBuilder builder;
            builder.code(scriptName() + begin(BlockType::GameMode)
                + setTo(var('s', 1), var('s', 1) + number("1") + op("+")) + end() + begin(BlockType::OnLoad)
                + setTo(var('s', 2), var('s', 2) + number("1") + op("+")) + end());
            builder.variable(1, integerVariable, "frames").variable(2, integerVariable, "loads");
            addScript(id, builder);
        }

        double variable(FormId reference, std::uint32_t index)
        {
            Instance* instance = mObjects.instance(reference);
            return instance != nullptr ? instance->variable(index) : -1;
        }
    };

    /// A script with a block of one event, which sets the first variable to the value of an expression
    ScriptBuilder assigns(std::uint16_t blockType, const Bytes& expression)
    {
        ScriptBuilder builder;
        builder.code(scriptName() + begin(blockType) + setTo(var('f', 1), expression) + end());
        builder.variable(1, floatVariable, "result");
        return builder;
    }

    TEST(FalloutScriptObjectsTest, a_say_to_done_block_that_names_a_topic_runs_for_that_topic_only)
    {
        constexpr FormId topic = 0x01000800;
        constexpr FormId otherTopic = 0x01000801;
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t first = builder.form(topic);
        const std::uint16_t second = builder.form(otherTopic);
        const auto count = [](std::uint16_t variable) {
            return setTo(var('s', variable), var('s', variable) + number("1") + op("+"));
        };
        builder.code(scriptName() + beginNaming(BlockType::SayToDone, refArg(first)) + count(1) + end()
            + beginNaming(BlockType::SayToDone, refArg(second)) + count(2) + end()
            + beginNamingNothing(BlockType::SayToDone) + count(3) + end());
        builder.variable(1, integerVariable, "first")
            .variable(2, integerVariable, "second")
            .variable(3, integerVariable, "any");
        setup.addScript(scriptOfCrates, builder);
        setup.mObjects.add(crate, scriptOfCrates);

        const auto saidTopic = [&setup](FormId said) {
            return setup.mObjects.trigger(crate, BlockType::SayToDone, 0,
                [said](const FalloutScript::Block& block) { return FalloutScript::blockIsForForm(block, said); });
        };
        EXPECT_TRUE(saidTopic(topic));
        EXPECT_EQ(setup.variable(crate, 1), 1);
        EXPECT_EQ(setup.variable(crate, 2), 0);
        EXPECT_EQ(setup.variable(crate, 3), 1);

        EXPECT_TRUE(saidTopic(otherTopic));
        EXPECT_EQ(setup.variable(crate, 1), 1);
        EXPECT_EQ(setup.variable(crate, 2), 1);
        EXPECT_EQ(setup.variable(crate, 3), 2);

        // A topic that no block names leaves the block that names none
        EXPECT_TRUE(saidTopic(0x01000802));
        EXPECT_EQ(setup.variable(crate, 1), 1);
        EXPECT_EQ(setup.variable(crate, 3), 3);
    }

    TEST(FalloutScriptObjectsTest, an_event_whose_blocks_the_filter_refuses_is_not_an_event_of_the_script)
    {
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t topic = builder.form(0x01000800);
        builder.code(scriptName() + beginNaming(BlockType::SayToDone, refArg(topic))
            + setTo(var('s', 1), var('s', 1) + number("1") + op("+")) + end());
        builder.variable(1, integerVariable, "count");
        setup.addScript(scriptOfCrates, builder);
        setup.mObjects.add(crate, scriptOfCrates);

        const FalloutScript::BlockFilter refuses
            = [](const FalloutScript::Block& block) { return FalloutScript::blockIsForForm(block, 0x01000801); };
        EXPECT_FALSE(setup.mObjects.hasBlock(crate, BlockType::SayToDone, refuses));
        EXPECT_FALSE(setup.mObjects.trigger(crate, BlockType::SayToDone, 0, refuses));
        EXPECT_EQ(setup.variable(crate, 1), 0);
        EXPECT_TRUE(setup.mObjects.hasBlock(crate, BlockType::SayToDone));
    }

    TEST(FalloutScriptObjectsTest, a_list_of_statements_runs_on_the_reference_it_is_given)
    {
        constexpr FormId counter = 0x01000900;
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t global = builder.form(counter);
        builder.code(setTo(Bytes().u8('G').u16(global), Bytes().u8('G').u16(global) + number("1") + op("+")));
        const ESM4::ScriptDefinition list = builder.definition();
        setup.mHost.mGlobals[counter] = 0;

        EXPECT_TRUE(setup.mObjects.runResult(list, crate));
        EXPECT_TRUE(setup.mObjects.runResult(list, crate));
        EXPECT_EQ(setup.mHost.mGlobals[counter], 2);

        // Nothing to run for a script with no code, on no reference, or with blocks (which are not a list)
        EXPECT_FALSE(setup.mObjects.runResult(ESM4::ScriptDefinition(), crate));
        EXPECT_FALSE(setup.mObjects.runResult(list, 0));
        ScriptBuilder blocks;
        const std::uint16_t blockGlobal = blocks.form(counter);
        blocks.code(
            scriptName() + begin(BlockType::GameMode) + setTo(Bytes().u8('G').u16(blockGlobal), number("7")) + end());
        const ESM4::ScriptDefinition withBlocks = blocks.definition();
        EXPECT_FALSE(setup.mObjects.runResult(withBlocks, crate));
        EXPECT_EQ(setup.mHost.mGlobals[counter], 2);
    }

    TEST(
        FalloutScriptObjectsTest, a_command_in_a_list_of_statements_that_names_no_reference_acts_on_the_one_it_runs_for)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(command(OpDisable, arguments(0)));
        const ESM4::ScriptDefinition list = builder.definition();

        EXPECT_TRUE(setup.mObjects.runResult(list, crate));
        EXPECT_EQ(setup.mWorld.mDisabled, std::set<FormId>{ crate });
    }

    TEST(FalloutScriptObjectsTest, the_blocks_of_the_events_of_packages_run_for_the_package_they_name)
    {
        constexpr FormId package = 0x01000A00;
        constexpr FormId otherPackage = 0x01000A01;
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t named = builder.form(package);
        const auto count = [](std::uint16_t variable) {
            return setTo(var('s', variable), var('s', variable) + number("1") + op("+"));
        };
        builder.code(scriptName() + beginNaming(BlockType::OnPackageStart, refArg(named)) + count(1) + end()
            + beginNaming(BlockType::OnPackageDone, refArg(named)) + count(2) + end()
            + beginNamingNothing(BlockType::OnPackageDone) + count(3) + end()
            + beginNaming(BlockType::OnPackageChange, refArg(named)) + count(4) + end());
        builder.variable(1, integerVariable, "start")
            .variable(2, integerVariable, "done")
            .variable(3, integerVariable, "any")
            .variable(4, integerVariable, "change");
        setup.addScript(scriptOfCrates, builder);
        setup.mObjects.add(crate, scriptOfCrates);

        const auto happens = [&setup](std::uint16_t blockType, FormId form) {
            return setup.mObjects.trigger(crate, blockType, 0,
                [form](const FalloutScript::Block& block) { return FalloutScript::blockIsForForm(block, form); });
        };
        EXPECT_TRUE(happens(BlockType::OnPackageStart, package));
        EXPECT_FALSE(happens(BlockType::OnPackageStart, otherPackage));
        EXPECT_TRUE(happens(BlockType::OnPackageDone, package));
        // Another package is done: only the block that names none runs
        EXPECT_TRUE(happens(BlockType::OnPackageDone, otherPackage));
        EXPECT_FALSE(happens(BlockType::OnPackageChange, otherPackage));
        EXPECT_TRUE(happens(BlockType::OnPackageChange, package));
        EXPECT_EQ(setup.variable(crate, 1), 1);
        EXPECT_EQ(setup.variable(crate, 2), 1);
        EXPECT_EQ(setup.variable(crate, 3), 2);
        EXPECT_EQ(setup.variable(crate, 4), 1);
    }

    TEST(FalloutScriptObjectsTest, the_script_of_a_magic_effect_runs_its_blocks_for_the_character_it_works_on)
    {
        constexpr FormId effectScript = 0x01002100;
        constexpr FormId updates = 0x01000901;
        constexpr FormId finished = 0x01000902;
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t updatesGlobal = builder.form(updates);
        const std::uint16_t finishedGlobal = builder.form(finished);
        // The start gives a variable a value, which the update and the finish tell: the script is the one that began
        builder.code(scriptName() + begin(BlockType::ScriptEffectStart) + setTo(var('s', 1), number("5"))
            + command(OpDisable, arguments(0)) + end() + begin(BlockType::ScriptEffectUpdate)
            + setTo(Bytes().u8('G').u16(updatesGlobal), var('s', 1)) + end() + begin(BlockType::ScriptEffectFinish)
            + setTo(Bytes().u8('G').u16(finishedGlobal), var('s', 1)) + end());
        builder.variable(1, integerVariable, "remembered");
        setup.addScript(effectScript, builder);
        setup.mHost.mGlobals[updates] = -1;
        setup.mHost.mGlobals[finished] = -1;

        EXPECT_TRUE(setup.mObjects.runEffect(player, effectScript, BlockType::ScriptEffectStart));
        // The command that names no object acts on the character the effect works on
        EXPECT_EQ(setup.mWorld.mDisabled, std::set<FormId>{ player });
        EXPECT_TRUE(setup.mObjects.runEffect(player, effectScript, BlockType::ScriptEffectUpdate));
        EXPECT_EQ(setup.mHost.mGlobals[updates], 5);
        EXPECT_TRUE(setup.mObjects.runEffect(player, effectScript, BlockType::ScriptEffectFinish));
        EXPECT_EQ(setup.mHost.mGlobals[finished], 5);

        // It is forgotten when it ends: the next one starts with fresh variables
        EXPECT_TRUE(setup.mObjects.runEffect(player, effectScript, BlockType::ScriptEffectUpdate));
        EXPECT_EQ(setup.mHost.mGlobals[updates], 0);
        // The effect is not an object of the game: it has no instance of its own among them
        EXPECT_FALSE(setup.mObjects.has(player));
    }

    TEST(FalloutScriptObjectsTest, a_second_start_of_an_effect_begins_its_script_over_for_each_character)
    {
        constexpr FormId effectScript = 0x01002100;
        constexpr FormId seen = 0x01000901;
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t seenGlobal = builder.form(seen);
        builder.code(scriptName() + begin(BlockType::ScriptEffectStart)
            + setTo(var('s', 1), var('s', 1) + number("1") + op("+")) + end() + begin(BlockType::ScriptEffectUpdate)
            + setTo(Bytes().u8('G').u16(seenGlobal), var('s', 1)) + end());
        builder.variable(1, integerVariable, "starts");
        setup.addScript(effectScript, builder);
        setup.mHost.mGlobals[seen] = -1;

        setup.mObjects.runEffect(player, effectScript, BlockType::ScriptEffectStart);
        setup.mObjects.runEffect(player, effectScript, BlockType::ScriptEffectStart);
        setup.mObjects.runEffect(player, effectScript, BlockType::ScriptEffectUpdate);
        EXPECT_EQ(setup.mHost.mGlobals[seen], 1);

        // Another character has the effect with variables of its own
        setup.mObjects.runEffect(crate, effectScript, BlockType::ScriptEffectUpdate);
        EXPECT_EQ(setup.mHost.mGlobals[seen], 0);
        setup.mObjects.runEffect(player, effectScript, BlockType::ScriptEffectUpdate);
        EXPECT_EQ(setup.mHost.mGlobals[seen], 1);

        setup.mObjects.clear();
        setup.mObjects.runEffect(player, effectScript, BlockType::ScriptEffectUpdate);
        EXPECT_EQ(setup.mHost.mGlobals[seen], 0);
    }

    TEST(FalloutScriptObjectsTest, effects_of_one_script_on_one_character_keep_their_variables_apart_by_number)
    {
        constexpr FormId effectScript = 0x01002100;
        constexpr FormId seen = 0x01000901;
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t seenGlobal = builder.form(seen);
        builder.code(scriptName() + begin(BlockType::ScriptEffectStart)
            + setTo(var('s', 1), var('s', 1) + number("1") + op("+")) + end() + begin(BlockType::ScriptEffectUpdate)
            + setTo(var('s', 1), var('s', 1) + number("10") + op("+"))
            + setTo(Bytes().u8('G').u16(seenGlobal), var('s', 1)) + end());
        builder.variable(1, integerVariable, "count");
        setup.addScript(effectScript, builder);
        setup.mHost.mGlobals[seen] = -1;

        setup.mObjects.runEffect(player, effectScript, BlockType::ScriptEffectStart, 1);
        setup.mObjects.runEffect(player, effectScript, BlockType::ScriptEffectUpdate, 1);
        EXPECT_EQ(setup.mHost.mGlobals[seen], 11);
        // A second effect of the same script has variables of its own
        setup.mObjects.runEffect(player, effectScript, BlockType::ScriptEffectStart, 2);
        setup.mObjects.runEffect(player, effectScript, BlockType::ScriptEffectUpdate, 2);
        EXPECT_EQ(setup.mHost.mGlobals[seen], 11);

        // The end of the first does not forget the second
        setup.mObjects.runEffect(player, effectScript, BlockType::ScriptEffectFinish, 1);
        setup.mObjects.runEffect(player, effectScript, BlockType::ScriptEffectUpdate, 2);
        EXPECT_EQ(setup.mHost.mGlobals[seen], 21);
    }

    TEST(FalloutScriptObjectsTest, a_saved_game_gives_a_running_effect_the_variables_of_its_script_back)
    {
        constexpr FormId effectScript = 0x01002100;
        constexpr FormId seen = 0x01000901;
        ScriptBuilder builder;
        const std::uint16_t seenGlobal = builder.form(seen);
        builder.code(scriptName() + begin(BlockType::ScriptEffectUpdate)
            + setTo(var('s', 1), var('s', 1) + number("10") + op("+"))
            + setTo(Bytes().u8('G').u16(seenGlobal), var('s', 1)) + end());
        builder.variable(1, integerVariable, "count");

        Runner before;
        before.addScript(effectScript, builder);
        before.mHost.mGlobals[seen] = -1;
        // Two effects of the script run on the character, one of them for two frames
        before.mObjects.runEffect(player, effectScript, BlockType::ScriptEffectUpdate, 4);
        before.mObjects.runEffect(player, effectScript, BlockType::ScriptEffectUpdate, 4);
        EXPECT_EQ(before.mHost.mGlobals[seen], 20);
        before.mObjects.runEffect(player, effectScript, BlockType::ScriptEffectUpdate, 5);
        EXPECT_EQ(before.mHost.mGlobals[seen], 10);
        FalloutScript::SaveWriter out;
        FalloutScript::writeObjectScripts(before.mObjects, out);
        const std::string bytes = out.take();

        // A new game is loaded: each effect goes on from where it was, the one the save does not hold starts over
        Runner after;
        after.addScript(effectScript, builder);
        after.mHost.mGlobals[seen] = -1;
        FalloutScript::SaveReader in(bytes);
        FalloutScript::readObjectScripts(after.mObjects, in, FalloutScript::objectScriptsSectionVersion);
        EXPECT_TRUE(in.atEnd());
        after.mObjects.runEffect(player, effectScript, BlockType::ScriptEffectUpdate, 4);
        EXPECT_EQ(after.mHost.mGlobals[seen], 30);
        after.mObjects.runEffect(player, effectScript, BlockType::ScriptEffectUpdate, 6);
        EXPECT_EQ(after.mHost.mGlobals[seen], 10);

        // The effect that has not run since the load is saved again as it was, and goes on after the next load
        FalloutScript::SaveWriter again;
        FalloutScript::writeObjectScripts(after.mObjects, again);
        Runner third;
        third.addScript(effectScript, builder);
        third.mHost.mGlobals[seen] = -1;
        const std::string second = again.take();
        FalloutScript::SaveReader reading(second);
        FalloutScript::readObjectScripts(third.mObjects, reading, FalloutScript::objectScriptsSectionVersion);
        third.mObjects.runEffect(player, effectScript, BlockType::ScriptEffectUpdate, 5);
        EXPECT_EQ(third.mHost.mGlobals[seen], 20);

        // The end of the effect forgets what the save held, and a save of an earlier version holds no effects
        after.mObjects.runEffect(player, effectScript, BlockType::ScriptEffectFinish, 5);
        after.mObjects.runEffect(player, effectScript, BlockType::ScriptEffectUpdate, 5);
        EXPECT_EQ(after.mHost.mGlobals[seen], 10);
        Runner old;
        old.addScript(effectScript, builder);
        old.mHost.mGlobals[seen] = -1;
        FalloutScript::SaveWriter nothing;
        nothing.count(0);
        const std::string earlier = nothing.take();
        FalloutScript::SaveReader version1(earlier);
        FalloutScript::readObjectScripts(old.mObjects, version1, 1);
        EXPECT_TRUE(version1.atEnd());
        old.mObjects.runEffect(player, effectScript, BlockType::ScriptEffectUpdate, 4);
        EXPECT_EQ(old.mHost.mGlobals[seen], 10);
    }

    TEST(FalloutScriptObjectsTest, a_script_of_an_effect_that_is_unknown_or_has_no_such_block_runs_nothing)
    {
        constexpr FormId effectScript = 0x01002100;
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::ScriptEffectStart) + command(OpDisable, arguments(0)) + end());
        setup.addScript(effectScript, builder);

        EXPECT_FALSE(setup.mObjects.runEffect(player, 0x01002101, BlockType::ScriptEffectStart));
        EXPECT_FALSE(setup.mObjects.runEffect(0, effectScript, BlockType::ScriptEffectStart));
        EXPECT_FALSE(setup.mObjects.runEffect(player, 0, BlockType::ScriptEffectStart));
        EXPECT_TRUE(setup.mWorld.mDisabled.empty());
        // It has a start and nothing else: the other blocks are not there to run
        EXPECT_FALSE(setup.mObjects.runEffect(player, effectScript, BlockType::ScriptEffectUpdate));
        EXPECT_FALSE(setup.mObjects.runEffect(player, effectScript, BlockType::ScriptEffectFinish));
        EXPECT_TRUE(setup.mWorld.mDisabled.empty());
        EXPECT_TRUE(setup.mObjects.runEffect(player, effectScript, BlockType::ScriptEffectStart));
        EXPECT_EQ(setup.mWorld.mDisabled, std::set<FormId>{ player });
    }

    TEST(FalloutScriptObjectsTest, a_reference_that_is_loaded_runs_its_menu_mode_while_a_menu_is_open)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::GameMode) + setTo(var('s', 1), var('s', 1) + number("1") + op("+"))
            + end() + begin(BlockType::MenuMode) + setTo(var('s', 2), var('s', 2) + number("1") + op("+")) + end());
        builder.variable(1, integerVariable, "game").variable(2, integerVariable, "menu");
        setup.addScript(scriptOfCrates, builder);
        ASSERT_NE(setup.mObjects.add(crate, scriptOfCrates), nullptr);

        setup.mObjects.updateMenu(setup.mObjects.menuUpdating());
        EXPECT_EQ(setup.variable(crate, 2), 0);

        setup.mObjects.setLoaded(crate, true);
        setup.mObjects.update(setup.mObjects.updating());
        setup.mObjects.updateMenu(setup.mObjects.menuUpdating());
        setup.mObjects.updateMenu(setup.mObjects.menuUpdating());
        EXPECT_EQ(setup.variable(crate, 1), 1);
        EXPECT_EQ(setup.variable(crate, 2), 2);

        setup.mObjects.setLoaded(crate, false);
        setup.mObjects.updateMenu(setup.mObjects.menuUpdating());
        EXPECT_EQ(setup.variable(crate, 2), 2);
    }

    TEST(FalloutScriptObjectsTest, a_menu_mode_block_that_names_a_menu_runs_when_the_filter_accepts_it)
    {
        Runner setup;
        ScriptBuilder builder;
        const auto count = [](std::uint16_t variable) {
            return setTo(var('s', variable), var('s', variable) + number("1") + op("+"));
        };
        builder.code(scriptName() + beginNaming(BlockType::MenuMode, intArg(1001)) + count(1) + end()
            + beginNaming(BlockType::MenuMode, intArg(1009)) + count(2) + end() + begin(BlockType::MenuMode) + count(3)
            + end());
        builder.variable(1, integerVariable, "box")
            .variable(2, integerVariable, "talk")
            .variable(3, integerVariable, "any");
        setup.addScript(scriptOfCrates, builder);
        setup.mObjects.add(crate, scriptOfCrates);
        setup.mObjects.setLoaded(crate, true);

        setup.mObjects.updateMenu(setup.mObjects.menuUpdating());
        EXPECT_EQ(setup.variable(crate, 1), 1);
        EXPECT_EQ(setup.variable(crate, 2), 1);
        EXPECT_EQ(setup.variable(crate, 3), 1);

        // The message box is open: the block of the conversation does not run
        setup.mObjects.updateMenu(setup.mObjects.menuUpdating(), [](const FalloutScript::Block& block) {
            return block.mNames != FalloutScript::BlockNames::Number || block.mNumber == 1001;
        });
        EXPECT_EQ(setup.variable(crate, 1), 2);
        EXPECT_EQ(setup.variable(crate, 2), 1);
        EXPECT_EQ(setup.variable(crate, 3), 2);
    }

    TEST(FalloutScriptObjectsTest, a_reference_that_is_loaded_runs_its_game_mode_every_frame)
    {
        Runner setup;
        setup.addCountingScript();
        ASSERT_NE(setup.mObjects.add(crate, scriptOfCrates), nullptr);

        setup.mObjects.update(setup.mObjects.updating());
        EXPECT_EQ(setup.variable(crate, 1), 0);

        setup.mObjects.setLoaded(crate, true);
        setup.mObjects.update(setup.mObjects.updating());
        setup.mObjects.update(setup.mObjects.updating());
        EXPECT_EQ(setup.variable(crate, 1), 2);

        setup.mObjects.setLoaded(crate, false);
        setup.mObjects.update(setup.mObjects.updating());
        EXPECT_EQ(setup.variable(crate, 1), 2);
        EXPECT_THAT(setup.mHost.mLog, IsEmpty());
    }

    TEST(FalloutScriptObjectsTest, on_load_runs_each_time_the_reference_becomes_loaded)
    {
        Runner setup;
        setup.addCountingScript();
        setup.mObjects.add(crate, scriptOfCrates);

        setup.mObjects.setLoaded(crate, true);
        EXPECT_EQ(setup.variable(crate, 2), 1);
        setup.mObjects.setLoaded(crate, true); // already loaded
        EXPECT_EQ(setup.variable(crate, 2), 1);
        setup.mObjects.setLoaded(crate, false);
        setup.mObjects.setLoaded(crate, true);
        EXPECT_EQ(setup.variable(crate, 2), 2);
        EXPECT_TRUE(setup.mObjects.loaded(crate));
    }

    TEST(FalloutScriptObjectsTest, a_reference_loaded_without_on_load_runs_game_mode_and_on_load_waits_for_the_caller)
    {
        Runner setup;
        setup.addCountingScript();
        setup.mObjects.add(crate, scriptOfCrates);

        setup.mObjects.setLoaded(crate, true, false);
        setup.mObjects.update(setup.mObjects.updating());
        EXPECT_TRUE(setup.mObjects.loaded(crate));
        EXPECT_EQ(setup.variable(crate, 1), 1);
        EXPECT_EQ(setup.variable(crate, 2), 0);

        EXPECT_TRUE(setup.mObjects.trigger(crate, BlockType::OnLoad));
        EXPECT_EQ(setup.variable(crate, 2), 1);
        setup.mObjects.setLoaded(crate, true); // already loaded: nothing runs again
        EXPECT_EQ(setup.variable(crate, 2), 1);
    }

    TEST(FalloutScriptObjectsTest, a_reference_keeps_its_variables_when_it_is_unloaded)
    {
        Runner setup;
        setup.addCountingScript();
        setup.mObjects.add(crate, scriptOfCrates);
        setup.mObjects.setLoaded(crate, true);
        setup.mObjects.update(setup.mObjects.updating());
        setup.mObjects.setLoaded(crate, false);

        // given the script again, as when the cell is loaded again
        Instance* again = setup.mObjects.add(crate, scriptOfCrates);

        ASSERT_NE(again, nullptr);
        EXPECT_EQ(again->variable(1), 1);
        EXPECT_EQ(setup.mObjects.size(), 1u);
    }

    TEST(FalloutScriptObjectsTest, references_of_one_script_have_variables_of_their_own)
    {
        Runner setup;
        setup.addCountingScript();
        setup.mObjects.add(crate, scriptOfCrates);
        setup.mObjects.add(otherCrate, scriptOfCrates);
        setup.mObjects.setLoaded(crate, true);

        setup.mObjects.update(setup.mObjects.updating());
        setup.mObjects.update(setup.mObjects.updating());

        EXPECT_EQ(setup.variable(crate, 1), 2);
        EXPECT_EQ(setup.variable(otherCrate, 1), 0);
        EXPECT_EQ(setup.mObjects.instance(crate)->owner(), crate);
        EXPECT_EQ(setup.mObjects.instance(otherCrate)->owner(), otherCrate);
    }

    TEST(FalloutScriptObjectsTest, a_script_that_is_not_known_or_cannot_run_is_reported_once)
    {
        Runner setup;
        ScriptBuilder broken;
        broken.code(Bytes().u16(0x10).u16(100)); // a statement that runs past the end of the code
        setup.addScript(scriptOfCrates, broken);

        EXPECT_EQ(setup.mObjects.add(crate, scriptOfCrates), nullptr);
        EXPECT_EQ(setup.mObjects.add(otherCrate, scriptOfCrates), nullptr);
        EXPECT_EQ(setup.mObjects.add(crate, 0x01009999), nullptr);
        EXPECT_EQ(setup.mObjects.add(crate, 0x01009999), nullptr);
        EXPECT_EQ(setup.mObjects.add(0, scriptOfCrates), nullptr);

        EXPECT_THAT(setup.mHost.mLog, SizeIs(2));
        EXPECT_FALSE(setup.mObjects.has(crate));
        EXPECT_EQ(setup.mObjects.size(), 0u);
    }

    TEST(FalloutScriptObjectsTest, an_event_runs_the_blocks_of_that_type_with_the_action_reference)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + setTo(var('s', 1), callToken(OpGetActionRef, Bytes())) + end());
        builder.variable(1, integerVariable, "activator");
        setup.addScript(scriptOfCrates, builder);
        setup.mObjects.add(crate, scriptOfCrates);

        EXPECT_TRUE(setup.mObjects.hasBlock(crate, BlockType::OnActivate));
        EXPECT_FALSE(setup.mObjects.hasBlock(crate, BlockType::OnLoad));
        EXPECT_FALSE(setup.mObjects.trigger(crate, BlockType::OnLoad));
        EXPECT_FALSE(setup.mObjects.trigger(otherCrate, BlockType::OnActivate));
        EXPECT_EQ(setup.mObjects.actionReference(), 0u);

        EXPECT_TRUE(setup.mObjects.trigger(crate, BlockType::OnActivate, player));

        EXPECT_EQ(setup.variable(crate, 1), static_cast<double>(player));
        EXPECT_EQ(setup.mObjects.actionReference(), 0u);
        EXPECT_THAT(setup.mHost.mLog, IsEmpty());
    }

    TEST(FalloutScriptObjectsTest, is_action_ref_tells_whether_the_activator_is_that_reference)
    {
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t playerSlot = builder.form(player);
        const std::uint16_t crateSlot = builder.form(otherCrate);
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + setTo(var('s', 1), callToken(OpIsActionRef, arguments(1).add(refArg(playerSlot))))
            + setTo(var('s', 2), callToken(OpIsActionRef, arguments(1).add(refArg(crateSlot)))) + end());
        builder.variable(1, integerVariable, "player").variable(2, integerVariable, "crate");
        setup.addScript(scriptOfCrates, builder);
        setup.mObjects.add(crate, scriptOfCrates);

        setup.mObjects.trigger(crate, BlockType::OnActivate, player);

        EXPECT_EQ(setup.variable(crate, 1), 1);
        EXPECT_EQ(setup.variable(crate, 2), 0);
    }

    TEST(FalloutScriptObjectsTest, a_script_disables_and_enables_itself_and_other_references)
    {
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t other = builder.form(otherCrate);
        builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpDisable, arguments(0))
            + command(OpDisable, arguments(0), other) + end() + begin(BlockType::OnLoad)
            + command(OpEnable, arguments(0), other) + end());
        setup.addScript(scriptOfCrates, builder);
        setup.mObjects.add(crate, scriptOfCrates);

        setup.mObjects.trigger(crate, BlockType::OnActivate);
        EXPECT_THAT(setup.mWorld.mDisabled, UnorderedElementsAre(crate, otherCrate));

        setup.mObjects.setLoaded(crate, true);
        EXPECT_THAT(setup.mWorld.mDisabled, UnorderedElementsAre(crate));
        EXPECT_THAT(setup.mHost.mLog, IsEmpty());
    }

    TEST(FalloutScriptObjectsTest, mark_for_delete_deletes_the_reference_and_does_not_disable_it)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpMarkForDelete, Bytes())
            + setTo(var('s', 1), callToken(OpGetDisabled, Bytes())) + end());
        builder.variable(1, integerVariable, "disabled");
        setup.addScript(scriptOfCrates, builder);
        setup.mObjects.add(crate, scriptOfCrates);

        setup.mObjects.trigger(crate, BlockType::OnActivate);

        // 0x5D8E20 sets the deleted flag and never the disabled one
        EXPECT_THAT(setup.mWorld.mMarkedForDelete, UnorderedElementsAre(crate));
        EXPECT_THAT(setup.mWorld.mDisabled, IsEmpty());
        EXPECT_EQ(setup.variable(crate, 1), 0);
    }

    // FalloutNV.exe 0x5C4430, 0x5C4656: a reference with an enable parent is not enabled or disabled by a script
    TEST(FalloutScriptObjectsTest, a_script_leaves_a_reference_with_an_enable_parent_as_it_is)
    {
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t other = builder.form(otherCrate);
        builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpDisable, arguments(0), other) + end()
            + begin(BlockType::OnLoad) + command(OpEnable, arguments(0), other) + end());
        setup.addScript(scriptOfCrates, builder);
        setup.mObjects.add(crate, scriptOfCrates);
        setup.mWorld.mChildren.insert(otherCrate);

        setup.mObjects.trigger(crate, BlockType::OnActivate);
        EXPECT_THAT(setup.mWorld.mDisabled, IsEmpty());
        setup.mWorld.mDisabled.insert(otherCrate);
        setup.mObjects.setLoaded(crate, true);
        EXPECT_THAT(setup.mWorld.mDisabled, UnorderedElementsAre(otherCrate));
        EXPECT_EQ(setup.mHost.mLog.size(), 2u);
    }

    // The action reference stays on the object after the event, only activation and triggers write it, and a save
    // keeps it (0x572E30, 0x573541)
    TEST(FalloutScriptObjectsTest, the_action_reference_is_kept_by_the_object)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(
            scriptName() + begin(BlockType::OnLoad) + setTo(var('s', 1), callToken(OpGetActionRef, Bytes())) + end());
        builder.variable(1, integerVariable, "activator");
        setup.addScript(scriptOfCrates, builder);
        setup.mObjects.add(crate, scriptOfCrates);

        // An object without a block for it keeps one too
        setup.mObjects.trigger(otherCrate, BlockType::OnActivate, player);
        EXPECT_EQ(setup.mObjects.actionRefOf(otherCrate), player);
        // A trigger's leave writes it (0x62C955, 0x62D2C8) and its ongoing event does not (0x62CFB4)
        setup.mObjects.trigger(otherCrate, BlockType::OnTriggerLeave, crate);
        EXPECT_EQ(setup.mObjects.actionRefOf(otherCrate), crate);
        setup.mObjects.trigger(otherCrate, BlockType::OnTrigger, player);
        EXPECT_EQ(setup.mObjects.actionRefOf(otherCrate), crate);
        setup.mObjects.trigger(otherCrate, BlockType::OnActivate, player);
        setup.mObjects.trigger(crate, BlockType::OnActivate, player);
        setup.mObjects.trigger(crate, BlockType::OnHit, otherCrate);
        setup.mObjects.setLoaded(crate, true);
        EXPECT_EQ(setup.variable(crate, 1), static_cast<double>(player));

        FalloutScript::SaveWriter out;
        FalloutScript::writeObjectScripts(setup.mObjects, out);
        Runner after;
        const std::string bytes = out.take();
        FalloutScript::SaveReader in(bytes);
        FalloutScript::readObjectScripts(after.mObjects, in, FalloutScript::objectScriptsSectionVersion);
        EXPECT_TRUE(in.atEnd());
        EXPECT_EQ(after.mObjects.actionRefOf(crate), player);
        EXPECT_EQ(after.mObjects.actionRefOf(otherCrate), player);
        setup.mObjects.clear();
        EXPECT_EQ(setup.mObjects.actionRefOf(crate), 0u);
    }

    TEST(FalloutScriptObjectsTest, get_disabled_tells_the_state_of_the_reference)
    {
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t other = builder.form(otherCrate);
        builder.code(scriptName() + begin(BlockType::OnActivate) + setTo(var('s', 1), callToken(OpGetDisabled, Bytes()))
            + setTo(var('s', 2), callToken(OpGetDisabled, Bytes(), other)) + end());
        builder.variable(1, integerVariable, "self").variable(2, integerVariable, "other");
        setup.addScript(scriptOfCrates, builder);
        setup.mObjects.add(crate, scriptOfCrates);
        setup.mWorld.mDisabled.insert(otherCrate);

        setup.mObjects.trigger(crate, BlockType::OnActivate);

        EXPECT_EQ(setup.variable(crate, 1), 0);
        EXPECT_EQ(setup.variable(crate, 2), 1);
    }

    TEST(FalloutScriptObjectsTest, get_distance_measures_between_the_script_and_a_reference)
    {
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t playerSlot = builder.form(player);
        const std::uint16_t other = builder.form(otherCrate);
        builder.code(scriptName() + begin(BlockType::OnActivate)
            + setTo(var('f', 1), callToken(OpGetDistance, arguments(1).add(refArg(playerSlot))))
            + setTo(var('f', 2), callToken(OpGetDistance, arguments(1).add(refArg(other)))) + end());
        builder.variable(1, floatVariable, "near").variable(2, floatVariable, "far");
        setup.addScript(scriptOfCrates, builder);
        setup.mObjects.add(crate, scriptOfCrates);
        setup.mWorld.mDistances[{ crate, player }] = 125.5;

        setup.mObjects.trigger(crate, BlockType::OnActivate);

        EXPECT_EQ(setup.variable(crate, 1), 125.5);
        // a distance that can not be told is a far one, so that "is it near" says no
        EXPECT_EQ(setup.variable(crate, 2), static_cast<double>(std::numeric_limits<float>::max()));
    }

    TEST(FalloutScriptObjectsTest, get_in_cell_and_get_is_reference_ask_about_the_object_the_script_belongs_to)
    {
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t cellSlot = builder.form(cell);
        const std::uint16_t crateSlot = builder.form(crate);
        const std::uint16_t otherSlot = builder.form(otherCrate);
        builder.code(scriptName() + begin(BlockType::OnLoad)
            + setTo(var('s', 1), callToken(OpGetInCell, arguments(1).add(refArg(cellSlot))))
            + setTo(var('s', 2), callToken(OpGetIsReference, arguments(1).add(refArg(crateSlot))))
            + setTo(var('s', 3), callToken(OpGetIsReference, arguments(1).add(refArg(otherSlot)))) + end());
        builder.variable(1, integerVariable, "inCell")
            .variable(2, integerVariable, "isSelf")
            .variable(3, integerVariable, "isOther");
        setup.addScript(scriptOfCrates, builder);
        setup.mObjects.add(crate, scriptOfCrates);
        setup.mWorld.mCells[crate] = cell;

        setup.mObjects.setLoaded(crate, true);

        EXPECT_EQ(setup.variable(crate, 1), 1);
        EXPECT_EQ(setup.variable(crate, 2), 1);
        EXPECT_EQ(setup.variable(crate, 3), 0);
    }

    TEST(FalloutScriptObjectsTest, cell_names_begin_with_the_name_of_the_cell_asked_for)
    {
        // GetInCell of the games: the name of the asked cell is the beginning of the name of the cell it is in
        EXPECT_TRUE(FalloutScript::cellNameBegins("Vault101d", "Vault101"));
        EXPECT_TRUE(FalloutScript::cellNameBegins("VAULT101B", "vault101"));
        EXPECT_TRUE(FalloutScript::cellNameBegins("Vault101", "Vault101"));
        EXPECT_FALSE(FalloutScript::cellNameBegins("Vault102", "Vault101"));
        EXPECT_FALSE(FalloutScript::cellNameBegins("Vault", "Vault101"));
        // An empty name begins every name (FalloutNV.exe 0x59F027 compares a length of 0)
        EXPECT_TRUE(FalloutScript::cellNameBegins("Vault101", ""));
        EXPECT_FALSE(FalloutScript::cellNameBegins("", "Vault101"));
    }

    TEST(FalloutScriptObjectsTest, get_is_id_compares_the_form_the_object_stands_for)
    {
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t baseSlot = builder.form(crateBase);
        const std::uint16_t otherSlot = builder.form(otherCrate);
        builder.code(scriptName() + begin(BlockType::OnLoad)
            + setTo(var('s', 1), callToken(OpGetIsID, arguments(1).add(refArg(baseSlot))))
            + setTo(var('s', 2), callToken(OpGetIsID, arguments(1).add(refArg(otherSlot)))) + end());
        builder.variable(1, integerVariable, "isBase").variable(2, integerVariable, "isOther");
        setup.addScript(scriptOfCrates, builder);
        setup.mObjects.add(crate, scriptOfCrates);
        setup.mWorld.mBases[crate] = crateBase;

        setup.mObjects.setLoaded(crate, true);

        EXPECT_EQ(setup.variable(crate, 1), 1);
        EXPECT_EQ(setup.variable(crate, 2), 0);
    }

    TEST(FalloutScriptObjectsTest, is_current_furniture_ref_is_yes_for_the_furniture_the_actor_uses_only)
    {
        constexpr FormId couch = 0x01000300;
        constexpr FormId chair = 0x01000301;
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t couchSlot = builder.form(couch);
        const std::uint16_t chairSlot = builder.form(chair);
        builder.code(scriptName() + begin(BlockType::OnLoad)
            + setTo(var('s', 1), callToken(OpIsCurrentFurnitureRef, arguments(1).add(refArg(couchSlot))))
            + setTo(var('s', 2), callToken(OpIsCurrentFurnitureRef, arguments(1).add(refArg(chairSlot)))) + end());
        builder.variable(1, integerVariable, "isCouch").variable(2, integerVariable, "isChair");
        setup.addScript(scriptOfCrates, builder);
        setup.mObjects.add(crate, scriptOfCrates);
        setup.mWorld.mFurniture[crate] = couch;

        setup.mObjects.setLoaded(crate, true);

        EXPECT_EQ(setup.variable(crate, 1), 1);
        EXPECT_EQ(setup.variable(crate, 2), 0);
    }

    TEST(FalloutScriptObjectsTest, is_current_furniture_ref_is_no_for_an_actor_that_uses_none)
    {
        constexpr FormId couch = 0x01000300;
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t couchSlot = builder.form(couch);
        builder.code(scriptName() + begin(BlockType::OnLoad)
            + setTo(var('s', 1), callToken(OpIsCurrentFurnitureRef, arguments(1).add(refArg(couchSlot)))) + end());
        builder.variable(1, integerVariable, "isCouch");
        setup.addScript(scriptOfCrates, builder);
        setup.mObjects.add(crate, scriptOfCrates);

        setup.mObjects.setLoaded(crate, true);

        EXPECT_EQ(setup.variable(crate, 1), 0);
    }

    TEST(FalloutScriptObjectsTest, get_sitting_and_get_sleeping_tell_the_kind_of_use_as_settled)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnLoad) + setTo(var('s', 1), callToken(OpGetSitting, arguments(0)))
            + setTo(var('s', 2), callToken(OpGetSleeping, arguments(0))) + end());
        builder.variable(1, integerVariable, "sitting").variable(2, integerVariable, "sleeping");
        setup.addScript(scriptOfCrates, builder);
        setup.mObjects.add(crate, scriptOfCrates);

        // Sitting down on a chair (entry kind 14 is what the couch and chair of the New Vegas intro have)
        setup.mWorld.mFurnitureKinds[crate] = 14;
        setup.mObjects.setLoaded(crate, true);
        EXPECT_EQ(setup.variable(crate, 1), 3);
        EXPECT_EQ(setup.variable(crate, 2), 0);
    }

    TEST(FalloutScriptObjectsTest, get_sitting_is_no_for_an_actor_that_lies_or_uses_nothing)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnLoad) + setTo(var('s', 1), callToken(OpGetSitting, arguments(0)))
            + setTo(var('s', 2), callToken(OpGetSleeping, arguments(0))) + end());
        builder.variable(1, integerVariable, "sitting").variable(2, integerVariable, "sleeping");
        setup.addScript(scriptOfCrates, builder);
        setup.mObjects.add(crate, scriptOfCrates);

        // Lying in a bed
        setup.mWorld.mFurnitureKinds[crate] = 3;
        setup.mObjects.setLoaded(crate, true);
        EXPECT_EQ(setup.variable(crate, 1), 0);
        EXPECT_EQ(setup.variable(crate, 2), 3);
    }

    TEST(FalloutScriptObjectsTest, is_current_furniture_obj_compares_the_form_of_the_furniture_the_actor_uses)
    {
        constexpr FormId couch = 0x01000300;
        constexpr FormId couchBase = 0x01000400;
        constexpr FormId otherBase = 0x01000401;
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t baseSlot = builder.form(couchBase);
        const std::uint16_t otherSlot = builder.form(otherBase);
        builder.code(scriptName() + begin(BlockType::OnLoad)
            + setTo(var('s', 1), callToken(OpIsCurrentFurnitureObj, arguments(1).add(refArg(baseSlot))))
            + setTo(var('s', 2), callToken(OpIsCurrentFurnitureObj, arguments(1).add(refArg(otherSlot)))) + end());
        builder.variable(1, integerVariable, "isBase").variable(2, integerVariable, "isOther");
        setup.addScript(scriptOfCrates, builder);
        setup.mObjects.add(crate, scriptOfCrates);
        setup.mWorld.mFurniture[crate] = couch;
        setup.mWorld.mBases[couch] = couchBase;

        setup.mObjects.setLoaded(crate, true);

        EXPECT_EQ(setup.variable(crate, 1), 1);
        EXPECT_EQ(setup.variable(crate, 2), 0);
    }

    TEST(FalloutScriptObjectsTest, get_is_id_is_no_for_an_object_the_world_has_no_form_for)
    {
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t baseSlot = builder.form(crateBase);
        builder.code(scriptName() + begin(BlockType::OnLoad)
            + setTo(var('s', 1), callToken(OpGetIsID, arguments(1).add(refArg(baseSlot)))) + end());
        builder.variable(1, integerVariable, "isBase");
        setup.addScript(scriptOfCrates, builder);
        setup.mObjects.add(crate, scriptOfCrates);

        setup.mObjects.setLoaded(crate, true);

        EXPECT_EQ(setup.variable(crate, 1), 0);
    }

    TEST(FalloutScriptObjectsTest, get_in_same_cell_compares_the_cells_of_two_objects)
    {
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t otherSlot = builder.form(otherCrate);
        const std::uint16_t playerSlot = builder.form(player);
        builder.code(scriptName() + begin(BlockType::OnLoad)
            + setTo(var('s', 1), callToken(OpGetInSameCell, arguments(1).add(refArg(otherSlot))))
            + setTo(var('s', 2), callToken(OpGetInSameCell, arguments(1).add(refArg(playerSlot)))) + end());
        builder.variable(1, integerVariable, "sameCell").variable(2, integerVariable, "otherCell");
        setup.addScript(scriptOfCrates, builder);
        setup.mObjects.add(crate, scriptOfCrates);
        setup.mWorld.mCells[crate] = cell;
        setup.mWorld.mCells[otherCrate] = cell;
        setup.mWorld.mCells[player] = cell + 1;

        setup.mObjects.setLoaded(crate, true);

        EXPECT_EQ(setup.variable(crate, 1), 1);
        EXPECT_EQ(setup.variable(crate, 2), 0);
    }

    TEST(FalloutScriptObjectsTest, get_in_same_cell_is_no_when_the_cell_of_the_object_is_not_known)
    {
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t otherSlot = builder.form(otherCrate);
        builder.code(scriptName() + begin(BlockType::OnLoad)
            + setTo(var('s', 1), callToken(OpGetInSameCell, arguments(1).add(refArg(otherSlot)))) + end());
        builder.variable(1, integerVariable, "sameCell");
        setup.addScript(scriptOfCrates, builder);
        setup.mObjects.add(crate, scriptOfCrates);

        setup.mObjects.setLoaded(crate, true);

        // Two objects that are in no known cell are not in the same one
        EXPECT_EQ(setup.variable(crate, 1), 0);
    }

    TEST(FalloutScriptObjectsTest, get_in_worldspace_compares_the_worldspace_of_the_object)
    {
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t wasteland = builder.form(worldspace);
        const std::uint16_t other = builder.form(otherWorldspace);
        builder.code(scriptName() + begin(BlockType::OnLoad)
            + setTo(var('s', 1), callToken(OpGetInWorldspace, arguments(1).add(refArg(wasteland))))
            + setTo(var('s', 2), callToken(OpGetInWorldspace, arguments(1).add(refArg(other)))) + end());
        builder.variable(1, integerVariable, "inWasteland").variable(2, integerVariable, "inOther");
        setup.addScript(scriptOfCrates, builder);
        setup.mObjects.add(crate, scriptOfCrates);
        setup.mWorld.mWorldspaces[crate] = worldspace;

        setup.mObjects.setLoaded(crate, true);

        EXPECT_EQ(setup.variable(crate, 1), 1);
        EXPECT_EQ(setup.variable(crate, 2), 0);
    }

    TEST(FalloutScriptObjectsTest, get_linked_ref_tells_the_reference_the_object_is_linked_to)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnLoad)
            + setTo(var('s', 1), callToken(OpGetLinkedRef, arguments(0))) + end());
        builder.variable(1, integerVariable, "link");
        setup.addScript(scriptOfCrates, builder);
        setup.mObjects.add(crate, scriptOfCrates);
        setup.mWorld.mLinks[{ crate, 0 }] = otherCrate;

        setup.mObjects.setLoaded(crate, true);

        EXPECT_EQ(setup.variable(crate, 1), static_cast<double>(otherCrate));
    }

    TEST(FalloutScriptObjectsTest, get_linked_ref_is_0_for_an_object_with_no_link)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnLoad)
            + setTo(var('s', 1), callToken(OpGetLinkedRef, arguments(0))) + end());
        builder.variable(1, integerVariable, "link");
        setup.addScript(scriptOfCrates, builder);
        setup.mObjects.add(crate, scriptOfCrates);

        setup.mObjects.setLoaded(crate, true);

        EXPECT_EQ(setup.variable(crate, 1), 0);
    }

    TEST(FalloutScriptObjectsTest, place_at_me_asks_for_the_objects_next_to_the_reference_and_tells_what_the_world_made)
    {
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t base = builder.form(otherCrate);
        builder.code(scriptName() + begin(BlockType::OnLoad)
            + setTo(var('f', 1),
                callToken(
                    OpPlaceAtMe, arguments(4).add(refArg(base)).add(intArg(3)).add(floatArg(120.5)).add(intArg(2))))
            + end());
        builder.variable(1, floatVariable, "made");
        setup.addScript(scriptOfCrates, builder);
        setup.mObjects.add(crate, scriptOfCrates);
        setup.mWorld.mMade = 0xFF000100; // a float variable keeps 24 bits of it, which this one fits in

        setup.mObjects.setLoaded(crate, true);

        ASSERT_EQ(setup.mWorld.mPlacements.size(), 1u);
        const auto& placement = setup.mWorld.mPlacements.front();
        EXPECT_EQ(placement.mReference, crate);
        EXPECT_EQ(placement.mBase, otherCrate);
        EXPECT_EQ(placement.mCount, 3);
        EXPECT_EQ(placement.mDistance, 120.0); // an integer in the exe (0x5C4A70)
        EXPECT_EQ(placement.mDirection, 2);
        EXPECT_EQ(setup.variable(crate, 1), static_cast<double>(0xFF000100));
    }

    TEST(FalloutScriptObjectsTest, place_at_me_makes_one_object_in_front_without_the_optional_arguments)
    {
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t base = builder.form(otherCrate);
        builder.code(
            scriptName() + begin(BlockType::OnLoad) + command(OpPlaceAtMe, arguments(1).add(refArg(base))) + end());
        setup.addScript(scriptOfCrates, builder);
        setup.mObjects.add(crate, scriptOfCrates);

        setup.mObjects.setLoaded(crate, true);

        ASSERT_EQ(setup.mWorld.mPlacements.size(), 1u);
        const auto& placement = setup.mWorld.mPlacements.front();
        EXPECT_EQ(placement.mCount, 1);
        EXPECT_EQ(placement.mDistance, 0.0);
        EXPECT_EQ(placement.mDirection, 0);
    }

    TEST(FalloutScriptObjectsTest, place_at_me_passes_any_count_to_the_placer)
    {
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t base = builder.form(otherCrate);
        builder.code(scriptName() + begin(BlockType::OnLoad)
            + command(OpPlaceAtMe, arguments(2).add(refArg(base)).add(intArg(100000)))
            + command(OpPlaceAtMe, arguments(2).add(refArg(base)).add(intArg(0)))
            + command(OpPlaceAtMe, arguments(2).add(refArg(base)).add(intArg(-4))) + end());
        setup.addScript(scriptOfCrates, builder);
        setup.mObjects.add(crate, scriptOfCrates);

        setup.mObjects.setLoaded(crate, true);

        // (the placer makes nothing for a count below 1 unless the base is a leveled list, 0x5C4E0F)
        ASSERT_EQ(setup.mWorld.mPlacements.size(), 3u);
        EXPECT_EQ(setup.mWorld.mPlacements[0].mCount, 100000);
        EXPECT_EQ(setup.mWorld.mPlacements[1].mCount, 0);
        EXPECT_EQ(setup.mWorld.mPlacements[2].mCount, -4);
    }

    TEST(FalloutScriptObjectsTest, get_current_time_tells_the_hour_of_the_clock_of_the_game)
    {
        Runner setup;
        setup.addScript(scriptOfCrates, assigns(BlockType::OnLoad, callToken(OpGetCurrentTime, Bytes())));
        setup.mObjects.add(crate, scriptOfCrates);
        setup.mWorld.mHour = 13.5;

        setup.mObjects.setLoaded(crate, true);

        EXPECT_EQ(setup.variable(crate, 1), 13.5);
    }

    // FalloutNV.exe 0x867EF0: the whole days passed, as an unsigned number, modulo 7
    TEST(FalloutScriptObjectsTest, get_day_of_week_is_the_whole_days_passed_modulo_7)
    {
        Runner setup;
        setup.addScript(scriptOfCrates, assigns(BlockType::OnLoad, callToken(OpGetDayOfWeek, Bytes())));
        setup.mObjects.add(crate, scriptOfCrates);
        const std::vector<std::pair<double, double>> daysAndWeekdays
            = { { 0, 0 }, { 0.9, 0 }, { 1, 1 }, { 5, 5 }, { 6, 6 }, { 7, 0 }, { 13.5, 6 }, { -1, 3 } };

        for (const auto& [days, weekday] : daysAndWeekdays)
        {
            setup.mWorld.mDays = days;
            setup.mObjects.setLoaded(crate, false);
            setup.mObjects.setLoaded(crate, true);
            EXPECT_EQ(setup.variable(crate, 1), weekday) << days << " days";
        }
    }

    // FalloutNV.exe 0x59FD30: -1 for a global that is not there
    TEST(FalloutScriptObjectsTest, get_global_value_tells_the_value_of_a_global_and_minus_1_for_one_that_is_not_there)
    {
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t known = builder.form(0x00000500);
        const std::uint16_t unknown = builder.form(0x00000501);
        builder.code(scriptName() + begin(BlockType::OnLoad)
            + setTo(var('f', 1), callToken(OpGetGlobalValue, arguments(1).add(refArg(known))))
            + setTo(var('f', 2), callToken(OpGetGlobalValue, arguments(1).add(refArg(unknown)))) + end());
        builder.variable(1, floatVariable, "known").variable(2, floatVariable, "unknown");
        setup.addScript(scriptOfCrates, builder);
        setup.mObjects.add(crate, scriptOfCrates);
        setup.mHost.mGlobals[0x00000500] = 2.5;

        setup.mObjects.setLoaded(crate, true);

        EXPECT_EQ(setup.variable(crate, 1), 2.5);
        EXPECT_EQ(setup.variable(crate, 2), -1);
    }

    TEST(FalloutScriptObjectsTest, get_self_tells_the_reference_and_nothing_for_the_script_of_a_quest)
    {
        Runner setup;
        setup.addScript(scriptOfCrates, assigns(BlockType::OnLoad, callToken(OpGetSelf, Bytes())));
        setup.mObjects.add(crate, scriptOfCrates);
        setup.mObjects.setLoaded(crate, true);
        EXPECT_EQ(setup.variable(crate, 1), static_cast<double>(crate));

        // an instance that is not the script of an object, such as that of a quest
        Instance quest(
            prepare(assigns(BlockType::GameMode, callToken(OpGetSelf, Bytes())), setup.mCommands), 0x01005000);
        setup.mInterpreter.run(quest, BlockType::GameMode);
        EXPECT_EQ(quest.variable(1), 0);
    }

    TEST(FalloutScriptObjectsTest, seconds_passed_and_random_percent_come_from_the_frame_and_the_generator)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::GameMode)
            + setTo(var('f', 1), callToken(OpGetSecondsPassed, Bytes()))
            + setTo(var('s', 2), callToken(OpGetRandomPercent, Bytes())) + end());
        builder.variable(1, floatVariable, "seconds").variable(2, integerVariable, "random");
        setup.addScript(scriptOfCrates, builder);
        setup.mObjects.add(crate, scriptOfCrates);
        setup.mObjects.setLoaded(crate, true);
        setup.mRandom = 17;

        setup.mObjects.setSecondsPassed(0.25f);
        setup.mObjects.update(setup.mObjects.updating());

        EXPECT_EQ(setup.variable(crate, 1), 0.25);
        EXPECT_EQ(setup.variable(crate, 2), 17);
        EXPECT_EQ(setup.mObjects.secondsPassed(), 0.25f);
    }

    TEST(FalloutScriptObjectsTest, a_script_that_unloads_another_reference_does_not_upset_the_frame)
    {
        Runner setup;
        // the first reference (the lower form id) runs, and its script unloads the second through the world
        class Unloader : public FalloutScript::ObjectWorld
        {
        public:
            ObjectScripts* mObjects = nullptr;
            bool isDisabled(FormId) override { return false; }
            void setDisabled(FormId, bool) override { mObjects->setLoaded(otherCrate, false); }
            void markForDelete(FormId) override {}
            bool distance(FormId, FormId, double&) override { return false; }
            FormId cellOf(FormId) override { return 0; }
            void activate(FormId, FormId, bool) override {}
        } unloader;
        unloader.mObjects = &setup.mObjects;
        FalloutScript::addObjectCommands(setup.mInterpreter, setup.mObjects, unloader, [] { return 0; });

        ScriptBuilder first;
        first.code(scriptName() + begin(BlockType::GameMode) + command(OpDisable, arguments(0)) + end());
        setup.addScript(scriptOfCrates, first);
        setup.addCountingScript(scriptOfCrates + 1);
        setup.mObjects.add(crate, scriptOfCrates);
        setup.mObjects.add(otherCrate, scriptOfCrates + 1);
        setup.mObjects.setLoaded(crate, true);
        setup.mObjects.setLoaded(otherCrate, true);

        setup.mObjects.update(setup.mObjects.updating());

        EXPECT_FALSE(setup.mObjects.loaded(otherCrate));
        EXPECT_EQ(setup.variable(otherCrate, 1), 0);
    }

    TEST(FalloutScriptObjectsTest, activate_names_the_activator_and_whether_the_block_runs)
    {
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t who = builder.form(player);
        builder.code(scriptName() + begin(BlockType::OnLoad)
            + command(OpActivate, arguments(2).add(refArg(who)).add(intArg(1))) + end());
        setup.addScript(scriptOfCrates, builder);
        setup.mObjects.add(crate, scriptOfCrates);

        setup.mObjects.setLoaded(crate, true);

        EXPECT_THAT(setup.mWorld.mActivations, ElementsAre(FakeWorld::Activation{ crate, player, true }));
    }

    // NV 0x54C740
    TEST(FalloutScriptObjectsTest, a_script_that_activates_ends_the_walk_through_the_cell)
    {
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t who = builder.form(player);
        builder.code(
            scriptName() + begin(BlockType::GameMode) + command(OpActivate, arguments(1).add(refArg(who))) + end());
        setup.addScript(scriptOfCrates, builder);
        setup.mObjects.add(crate, scriptOfCrates);
        setup.mObjects.add(otherCrate, scriptOfCrates);
        setup.mObjects.setLoaded(crate, true);
        setup.mObjects.setLoaded(otherCrate, true);

        EXPECT_TRUE(setup.mObjects.update({ otherCrate, crate }, true));
        EXPECT_THAT(setup.mWorld.mActivations, ElementsAre(FakeWorld::Activation{ otherCrate, player, false }));

        // the scripts of characters are not stopped (0x978550)
        setup.mWorld.mActivations.clear();
        EXPECT_FALSE(setup.mObjects.update({ otherCrate, crate }));
        EXPECT_EQ(setup.mWorld.mActivations.size(), 2u);
    }

    TEST(FalloutScriptObjectsTest, activate_without_an_activator_takes_the_one_of_the_event)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnActivate) + command(OpActivate, arguments(0)) + end());
        setup.addScript(scriptOfCrates, builder);
        setup.mObjects.add(crate, scriptOfCrates);

        EXPECT_TRUE(setup.mObjects.trigger(crate, BlockType::OnActivate, otherCrate));

        EXPECT_THAT(setup.mWorld.mActivations, ElementsAre(FakeWorld::Activation{ crate, otherCrate, false }));
    }

    TEST(FalloutScriptObjectsTest, activate_without_an_activator_and_outside_of_an_event_does_nothing)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(BlockType::OnLoad) + command(OpActivate, arguments(0)) + end());
        setup.addScript(scriptOfCrates, builder);
        setup.mObjects.add(crate, scriptOfCrates);

        setup.mObjects.setLoaded(crate, true);

        EXPECT_THAT(setup.mWorld.mActivations, IsEmpty());
    }

    TEST(FalloutScriptObjectsTest, every_loaded_reference_is_listed_whatever_blocks_its_script_has)
    {
        Runner setup;
        ScriptBuilder onLoadOnly;
        onLoadOnly.code(scriptName() + begin(BlockType::OnLoad) + end());
        setup.addScript(scriptOfCrates + 1, onLoadOnly);
        setup.addCountingScript();
        setup.mObjects.add(crate, scriptOfCrates);
        setup.mObjects.add(otherCrate, scriptOfCrates + 1);

        setup.mObjects.setLoaded(crate, true);
        setup.mObjects.setLoaded(otherCrate, true);

        EXPECT_THAT(setup.mObjects.loadedReferences(), UnorderedElementsAre(crate, otherCrate));
        EXPECT_THAT(setup.mObjects.updating(), ElementsAre(crate));

        setup.mObjects.setLoaded(otherCrate, false);
        EXPECT_THAT(setup.mObjects.loadedReferences(), ElementsAre(crate));
        setup.mObjects.clear();
        EXPECT_THAT(setup.mObjects.loadedReferences(), IsEmpty());
    }

    TEST(FalloutScriptObjectsTest, clear_forgets_every_reference)
    {
        Runner setup;
        setup.addCountingScript();
        setup.mObjects.add(crate, scriptOfCrates);
        setup.mObjects.setLoaded(crate, true);

        setup.mObjects.clear();
        setup.mObjects.update(setup.mObjects.updating());

        EXPECT_FALSE(setup.mObjects.has(crate));
        EXPECT_EQ(setup.mObjects.size(), 0u);
        EXPECT_EQ(setup.mObjects.instance(crate), nullptr);
    }

    TEST(FalloutScriptObjectsTest, a_script_effect_is_told_the_seconds_its_update_covers)
    {
        constexpr FormId effectScript = 0x01002100;
        constexpr FormId seconds = 0x01000901;
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t secondsGlobal = builder.form(seconds);
        builder.code(scriptName() + begin(BlockType::ScriptEffectUpdate)
            + setTo(var('f', 1), callToken(OpScriptEffectElapsedSeconds, Bytes()))
            + setTo(Bytes().u8('G').u16(secondsGlobal), var('f', 1)) + end());
        builder.variable(1, floatVariable, "elapsed");
        setup.addScript(effectScript, builder);
        setup.mHost.mGlobals[seconds] = -1;

        // Nothing is told for a script that runs for no effect
        EXPECT_EQ(setup.mObjects.effectSeconds(), 0.0);
        setup.mObjects.setEffectSeconds(2.5);
        EXPECT_TRUE(setup.mObjects.runEffect(player, effectScript, BlockType::ScriptEffectUpdate, 1));
        EXPECT_EQ(setup.mHost.mGlobals[seconds], 2.5);
        setup.mObjects.setEffectSeconds(0.0);
        EXPECT_TRUE(setup.mObjects.runEffect(player, effectScript, BlockType::ScriptEffectUpdate, 1));
        EXPECT_EQ(setup.mHost.mGlobals[seconds], 0.0);
    }

    TEST(FalloutScriptObjectsTest, a_script_effect_that_starts_ends_or_runs_for_no_effect_is_told_no_seconds)
    {
        constexpr FormId effectScript = 0x01002100;
        constexpr FormId started = 0x01000901;
        constexpr FormId finished = 0x01000902;
        constexpr FormId updated = 0x01000903;
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t startedGlobal = builder.form(started);
        const std::uint16_t finishedGlobal = builder.form(finished);
        const std::uint16_t updatedGlobal = builder.form(updated);
        builder.code(scriptName() + begin(BlockType::ScriptEffectStart)
            + setTo(var('f', 1), callToken(OpScriptEffectElapsedSeconds, Bytes()))
            + setTo(Bytes().u8('G').u16(startedGlobal), var('f', 1)) + end() + begin(BlockType::ScriptEffectUpdate)
            + setTo(var('f', 1), callToken(OpScriptEffectElapsedSeconds, Bytes()))
            + setTo(Bytes().u8('G').u16(updatedGlobal), var('f', 1)) + end() + begin(BlockType::ScriptEffectFinish)
            + setTo(var('f', 1), callToken(OpScriptEffectElapsedSeconds, Bytes()))
            + setTo(Bytes().u8('G').u16(finishedGlobal), var('f', 1)) + end());
        builder.variable(1, floatVariable, "elapsed");
        setup.addScript(effectScript, builder);
        setup.mHost.mGlobals[started] = -1;
        setup.mHost.mGlobals[finished] = -1;
        setup.mHost.mGlobals[updated] = -1;

        // The seconds of an update that is running (an outer one) are not told to the start and the end of another
        // effect that runs inside it, and are there again after them
        setup.mObjects.setEffectSeconds(2.5);
        EXPECT_TRUE(setup.mObjects.runEffect(player, effectScript, BlockType::ScriptEffectStart, 1));
        EXPECT_EQ(setup.mHost.mGlobals[started], 0.0);
        EXPECT_EQ(setup.mObjects.effectSeconds(), 2.5);
        EXPECT_TRUE(setup.mObjects.runEffect(player, effectScript, BlockType::ScriptEffectFinish, 1));
        EXPECT_EQ(setup.mHost.mGlobals[finished], 0.0);
        EXPECT_EQ(setup.mObjects.effectSeconds(), 2.5);
        // A script that runs for no effect (number 0) has none to ask, and the once-run one is such a script
        EXPECT_TRUE(setup.mObjects.runEffect(player, effectScript, BlockType::ScriptEffectUpdate));
        EXPECT_EQ(setup.mHost.mGlobals[updated], 0.0);
        setup.mHost.mGlobals[started] = -1;
        EXPECT_TRUE(setup.mObjects.runEffectOnce(player, effectScript));
        EXPECT_EQ(setup.mHost.mGlobals[started], 0.0);
        EXPECT_EQ(setup.mObjects.effectSeconds(), 2.5);
    }

    TEST(FalloutScriptObjectsTest, a_script_run_once_starts_and_is_forgotten_without_upsetting_a_running_effect)
    {
        constexpr FormId effectScript = 0x01002100;
        constexpr FormId updates = 0x01000901;
        constexpr FormId otherScript = 0x01002101;
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t updatesGlobal = builder.form(updates);
        builder.code(scriptName() + begin(BlockType::ScriptEffectStart)
            + setTo(var('s', 1), var('s', 1) + number("1") + op("+")) + end() + begin(BlockType::ScriptEffectUpdate)
            + setTo(Bytes().u8('G').u16(updatesGlobal), var('s', 1)) + end());
        builder.variable(1, integerVariable, "count");
        setup.addScript(effectScript, builder);
        // A script with no start block has nothing to run
        ScriptBuilder noStart;
        noStart.code(scriptName() + begin(BlockType::ScriptEffectUpdate) + end());
        setup.addScript(otherScript, noStart);
        setup.mHost.mGlobals[updates] = -1;

        setup.mObjects.runEffect(player, effectScript, BlockType::ScriptEffectStart, 1);
        EXPECT_TRUE(setup.mObjects.runEffectOnce(player, effectScript));
        EXPECT_TRUE(setup.mObjects.runEffectOnce(player, effectScript));
        EXPECT_FALSE(setup.mObjects.runEffectOnce(player, otherScript));
        // The effect that was running kept its own variables: the starts of the others did not count in them
        setup.mObjects.runEffect(player, effectScript, BlockType::ScriptEffectUpdate, 1);
        EXPECT_EQ(setup.mHost.mGlobals[updates], 1);
        EXPECT_FALSE(setup.mObjects.has(player));
    }
}
