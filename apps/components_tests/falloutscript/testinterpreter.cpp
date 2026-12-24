#include "scriptbuilder.hpp"

#include <components/falloutscript/interpreter.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <cmath>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
    using namespace testing;
    using namespace FalloutScriptTest;
    using FalloutScript::FormId;
    using FalloutScript::Instance;
    using FalloutScript::Interpreter;

    constexpr FormId owner = 0x00001000;
    constexpr std::uint16_t GameMode = 0;
    constexpr std::uint16_t OnActivate = 2;

    struct Runner
    {
        FalloutScript::CommandTable mCommands = testCommands();
        TestHost mHost;
        Interpreter mInterpreter{ mHost, mCommands };
        std::vector<std::string> mLogged; // what Log was given

        Runner()
        {
            mInterpreter.setHandler("Log", [this](FalloutScript::CallContext& call) {
                mLogged.push_back(call.mArguments.at(0).mText);
                return 0.0;
            });
            mInterpreter.setHandler(
                "Twice", [](FalloutScript::CallContext& call) { return call.mArguments.at(0).mNumber * 2; });
        }

        Instance instance(const ScriptBuilder& builder, FormId id = owner)
        {
            return Instance(prepare(builder, mCommands), id);
        }
    };

    Bytes logCall(const std::string& text)
    {
        return command(OpLog, arguments(1).text(text));
    }

    ScriptBuilder block(const Bytes& body, std::uint16_t type = GameMode)
    {
        ScriptBuilder builder;
        builder.code(scriptName() + begin(type) + body + end());
        return builder;
    }

    TEST(FalloutScriptInterpreterTest, aHandlerCanBeTakenToBeWrapped)
    {
        Runner setup;
        EXPECT_FALSE(static_cast<bool>(setup.mInterpreter.handlerOf("NoSuchCommand")));
        const FalloutScript::Handler twice = setup.mInterpreter.handlerOf("Twice");
        ASSERT_TRUE(static_cast<bool>(twice));
        setup.mInterpreter.setHandler("Twice", [twice](FalloutScript::CallContext& call) { return twice(call) + 100; });
        ScriptBuilder builder = block(setTo(var('f', 1), callToken(OpTwice, arguments(1).add(intArg(4)))));
        builder.variable(1, 0);
        Instance instance = setup.instance(builder);
        setup.mInterpreter.run(instance, GameMode);
        EXPECT_EQ(instance.variable(1), 108.0);
    }

    TEST(FalloutScriptInterpreterTest, assignsToVariablesInTheirOwnKind)
    {
        Runner setup;
        ScriptBuilder builder = block(setTo(var('s', 1), number("7") + number("2") + op("/"))
            + setTo(var('f', 2), number("1.0") + number("3") + op("/")));
        builder.variable(1, 1, "count").variable(2, 0, "ratio");
        Instance instance = setup.instance(builder);

        EXPECT_EQ(setup.mInterpreter.run(instance, GameMode).mStatus, Interpreter::Status::Done);
        EXPECT_EQ(instance.variable(1), 3);
        // a float keeps the whole double (FalloutNV.exe 0x5A92DC)
        EXPECT_EQ(instance.variable(2), 1.0 / 3.0);
        EXPECT_EQ(instance.variable(3), 0);
    }

    TEST(FalloutScriptInterpreterTest, aNegativeNumberIsDroppedTowardsZeroInAnInteger)
    {
        Runner setup;
        ScriptBuilder builder = block(setTo(var('s', 1), number("7") + number("2") + op("/") + op("~")));
        builder.variable(1, 1);
        Instance instance = setup.instance(builder);
        setup.mInterpreter.run(instance, GameMode);
        EXPECT_EQ(instance.variable(1), -3);
    }

    TEST(FalloutScriptInterpreterTest, evaluatesAnExpressionInReversePolishOrder)
    {
        Runner setup;
        // (2 + 3) * 4 - 6 / 3 % 5
        ScriptBuilder builder = block(setTo(var('f', 1),
            number("2") + number("3") + op("+") + number("4") + op("*") + number("6") + number("3") + op("/")
                + number("5") + op("%") + op("-")));
        builder.variable(1, 0);
        Instance instance = setup.instance(builder);
        setup.mInterpreter.run(instance, GameMode);
        EXPECT_EQ(instance.variable(1), 18);
    }

    TEST(FalloutScriptInterpreterTest, comparesAndCombines)
    {
        Runner setup;
        ScriptBuilder builder = block(setTo(var('s', 1), number("3") + number("3") + op("==")) // 1
            + setTo(var('s', 2), number("3") + number("4") + op("==")) // 0
            + setTo(var('s', 3), number("3") + number("4") + op("<")) // 1
            + setTo(var('s', 4), number("3") + number("4") + op(">=")) // 0
            + setTo(var('s', 5), number("1") + number("0") + op("||") + number("1") + op("&&")) // 1
            + setTo(var('s', 6), number("1") + number("0") + op("&&")) // 0
            + setTo(var('s', 7), number("3") + number("4") + op("!=")) // 1
            + setTo(var('s', 8), number("4") + number("4") + op("<=")) // 1
            + setTo(var('s', 9), number("5") + number("4") + op(">"))); // 1
        for (std::uint32_t i = 1; i <= 9; ++i)
            builder.variable(i, 1);
        Instance instance = setup.instance(builder);
        setup.mInterpreter.run(instance, GameMode);

        const std::vector<double> expected{ 1, 0, 1, 0, 1, 0, 1, 1, 1 };
        for (std::uint32_t i = 1; i <= 9; ++i)
            EXPECT_EQ(instance.variable(i), expected[i - 1]) << "variable " << i;
    }

    TEST(FalloutScriptInterpreterTest, divisionByZeroGivesZero)
    {
        Runner setup;
        ScriptBuilder builder = block(setTo(var('f', 1), number("5") + number("0") + op("/"))
            + setTo(var('f', 2), number("5") + number("0") + op("%")));
        builder.variable(1, 0).variable(2, 0);
        Instance instance = setup.instance(builder);
        setup.mInterpreter.run(instance, GameMode);
        EXPECT_EQ(instance.variable(1), 0);
        EXPECT_EQ(instance.variable(2), 0);
    }

    TEST(FalloutScriptInterpreterTest, takesTheBranchThatHolds)
    {
        const Bytes body = ifStatement(var('s', 1) + number("1") + op("==")) + logCall("one")
            + elseIfStatement(var('s', 1) + number("2") + op("==")) + logCall("two")
            + elseIfStatement(var('s', 1) + number("3") + op("==")) + logCall("three") + elseStatement()
            + logCall("other") + endIf() + logCall("after");
        ScriptBuilder builder = block(body);
        builder.variable(1, 1);

        for (const auto& [value, expected] :
            std::vector<std::pair<int, std::vector<std::string>>>{ { 1, { "one", "after" } }, { 2, { "two", "after" } },
                { 3, { "three", "after" } }, { 4, { "other", "after" } } })
        {
            Runner run;
            Instance instance = run.instance(builder);
            instance.setVariable(1, value);
            EXPECT_EQ(run.mInterpreter.run(instance, GameMode).mStatus, Interpreter::Status::Done);
            EXPECT_EQ(run.mLogged, expected) << "value " << value;
        }
    }

    TEST(FalloutScriptInterpreterTest, aConditionWithNoElseCanSkipEverything)
    {
        Runner setup;
        ScriptBuilder builder = block(ifStatement(number("0")) + logCall("no") + endIf() + logCall("yes"));
        Instance instance = setup.instance(builder);
        setup.mInterpreter.run(instance, GameMode);
        EXPECT_THAT(setup.mLogged, ElementsAre("yes"));
    }

    TEST(FalloutScriptInterpreterTest, conditionsCanBeNested)
    {
        Runner setup;
        const Bytes body = ifStatement(number("1")) + ifStatement(number("0")) + logCall("a") + elseStatement()
            + ifStatement(number("1")) + logCall("b") + endIf() + endIf() + elseStatement() + logCall("c") + endIf()
            + ifStatement(number("0")) + ifStatement(number("1")) + logCall("d") + endIf() + elseStatement()
            + logCall("e") + endIf();
        ScriptBuilder builder = block(body);
        Instance instance = setup.instance(builder);
        setup.mInterpreter.run(instance, GameMode);
        EXPECT_THAT(setup.mLogged, ElementsAre("b", "e"));
    }

    TEST(FalloutScriptInterpreterTest, runsTheBlocksOfTheTypeOnly)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(GameMode) + logCall("game") + end() + begin(OnActivate) + logCall("activate")
            + end() + begin(GameMode) + logCall("game again") + end());
        Instance instance = setup.instance(builder);

        setup.mInterpreter.run(instance, OnActivate);
        EXPECT_THAT(setup.mLogged, ElementsAre("activate"));
        setup.mLogged.clear();
        setup.mInterpreter.run(instance, GameMode);
        EXPECT_THAT(setup.mLogged, ElementsAre("game", "game again"));
        setup.mLogged.clear();
        EXPECT_EQ(setup.mInterpreter.run(instance, 7).mStatus, Interpreter::Status::Done);
        EXPECT_THAT(setup.mLogged, IsEmpty());
    }

    TEST(FalloutScriptInterpreterTest, aReturnEndsTheBlock)
    {
        Runner setup;
        ScriptBuilder builder
            = block(logCall("first") + ifStatement(number("1")) + returnStatement() + endIf() + logCall("never"));
        Instance instance = setup.instance(builder);
        EXPECT_EQ(setup.mInterpreter.run(instance, GameMode).mStatus, Interpreter::Status::Returned);
        EXPECT_THAT(setup.mLogged, ElementsAre("first"));
    }

    TEST(FalloutScriptInterpreterTest, runsAScriptWithoutBlocksFromStartToEnd)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(logCall("one") + logCall("two"));
        Instance instance = setup.instance(builder);
        ASSERT_TRUE(instance.script().isResult());
        EXPECT_EQ(setup.mInterpreter.runResult(instance).mStatus, Interpreter::Status::Done);
        EXPECT_THAT(setup.mLogged, ElementsAre("one", "two"));
        // a script that has blocks is not a result and is not run as one
        setup.mLogged.clear();
        ScriptBuilder blocks = block(logCall("block"));
        Instance other = setup.instance(blocks);
        setup.mInterpreter.runResult(other);
        EXPECT_THAT(setup.mLogged, IsEmpty());
    }

    TEST(FalloutScriptInterpreterTest, usesTheValueOfACommandInAnExpression)
    {
        Runner setup;
        ScriptBuilder builder
            = block(setTo(var('f', 1), number("1.5") + callToken(OpTwice, arguments(1).add(intArg(4))) + op("+")));
        builder.variable(1, 0);
        Instance instance = setup.instance(builder);
        setup.mInterpreter.run(instance, GameMode);
        EXPECT_EQ(instance.variable(1), 9.5);
    }

    TEST(FalloutScriptInterpreterTest, giveTheCommandItsArgumentsWorkedOut)
    {
        Runner setup;
        std::vector<double> numbers;
        setup.mInterpreter.setHandler("Touch", [&](FalloutScript::CallContext& call) {
            for (const FalloutScript::Value& value : call.mArguments)
                numbers.push_back(value.mNumber);
            return 0.0;
        });
        ScriptBuilder builder;
        const std::uint16_t crate = builder.form(0x00ABCDEF);
        builder.formVariable(2);
        builder.variable(1, 1).variable(2, 0);
        builder.code(scriptName() + begin(GameMode) + setTo(var('s', 1), number("40") + number("2") + op("+"))
            + command(OpTouch, arguments(2).add(refArg(crate)).add(Bytes().u8('s').u16(1)))
            + setTo(var('f', 2), object(crate)) + command(OpTouch, arguments(1).add(Bytes().u8('f').u16(2)))
            + command(OpTouch, arguments(0)) + end());
        Instance instance = setup.instance(builder);

        setup.mInterpreter.run(instance, GameMode);
        EXPECT_THAT(numbers, ElementsAre(static_cast<double>(0x00ABCDEF), 42, static_cast<double>(0x00ABCDEF)));
        EXPECT_THAT(setup.mHost.mLog, IsEmpty());
    }

    TEST(FalloutScriptInterpreterTest, aCommandCalledOnAReferenceKnowsIt)
    {
        Runner setup;
        std::vector<std::pair<FormId, bool>> calls;
        setup.mInterpreter.setHandler("Touch", [&](FalloutScript::CallContext& call) {
            calls.emplace_back(call.mReference, call.mOnReference);
            return 0.0;
        });
        ScriptBuilder builder;
        const std::uint16_t crate = builder.form(0x00ABCDEF);
        builder.code(scriptName() + begin(GameMode) + command(OpTouch, arguments(0))
            + command(OpTouch, arguments(0), crate) + end());
        Instance instance = setup.instance(builder, 0x00001234);

        setup.mInterpreter.run(instance, GameMode);
        ASSERT_EQ(calls.size(), 2u);
        EXPECT_EQ(calls[0], std::make_pair(FormId(0x00001234), false));
        EXPECT_EQ(calls[1], std::make_pair(FormId(0x00ABCDEF), true));
    }

    TEST(FalloutScriptInterpreterTest, readsAndSetsGlobalVariables)
    {
        Runner setup;
        setup.mHost.mGlobals[0x00000500] = 10;
        setup.mHost.mGlobals[0x00000501] = 0;
        ScriptBuilder builder;
        const std::uint16_t first = builder.form(0x00000500);
        const std::uint16_t second = builder.form(0x00000501);
        builder.variable(1, 1);
        // Set second to first + 5, and a local to the second
        const Bytes expression = global(first) + number("5") + op("+");
        builder.code(scriptName() + begin(GameMode)
            + statement(
                0x15, Bytes().u8('G').u16(second).u16(static_cast<std::uint16_t>(expression.size())).add(expression))
            + setTo(var('s', 1), global(second)) + end());
        Instance instance = setup.instance(builder);

        setup.mInterpreter.run(instance, GameMode);
        EXPECT_EQ(setup.mHost.mGlobals[0x00000501], 15);
        EXPECT_EQ(instance.variable(1), 15);
        EXPECT_THAT(setup.mHost.mLog, IsEmpty());
    }

    TEST(FalloutScriptInterpreterTest, reportsAGlobalThatDoesNotExistOnce)
    {
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t missing = builder.form(0x00000999);
        builder.variable(1, 1);
        builder.code(scriptName() + begin(GameMode) + setTo(var('s', 1), global(missing))
            + setTo(var('s', 1), global(missing)) + end());
        Instance instance = setup.instance(builder);
        setup.mInterpreter.run(instance, GameMode);
        setup.mInterpreter.run(instance, GameMode);
        EXPECT_EQ(setup.mHost.mLog.size(), 1u);
    }

    TEST(FalloutScriptInterpreterTest, readsAndSetsTheVariablesOfAnotherScript)
    {
        Runner setup;
        ScriptBuilder quest;
        quest.variable(1, 1, "stage");
        quest.code(scriptName());
        Instance questInstance = setup.instance(quest, 0x00002000);
        questInstance.setVariable(1, 5);
        setup.mHost.mInstances[0x00002000] = &questInstance;

        ScriptBuilder builder;
        const std::uint16_t questRef = builder.form(0x00002000);
        builder.variable(1, 1);
        builder.code(scriptName() + begin(GameMode)
            + setTo(var('s', 1), remoteVar(questRef, 's', 1) + number("1") + op("+"))
            + setTo(remoteVar(questRef, 's', 1), number("9")) + end());
        Instance instance = setup.instance(builder);

        setup.mInterpreter.run(instance, GameMode);
        EXPECT_EQ(instance.variable(1), 6);
        EXPECT_EQ(questInstance.variable(1), 9);
    }

    TEST(FalloutScriptInterpreterTest, reportsAScriptThatIsNotThere)
    {
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t questRef = builder.form(0x00002000);
        builder.variable(1, 1);
        builder.code(scriptName() + begin(GameMode) + setTo(var('s', 1), remoteVar(questRef, 's', 1)) + end());
        Instance instance = setup.instance(builder);
        EXPECT_EQ(setup.mInterpreter.run(instance, GameMode).mStatus, Interpreter::Status::Failed);
        EXPECT_EQ(instance.variable(1), 0);
        EXPECT_EQ(setup.mHost.mLog.size(), 2u);
    }

    TEST(FalloutScriptInterpreterTest, aCommandWithoutAHandlerIsReportedOnceAndSkipped)
    {
        Runner setup;
        ScriptBuilder builder
            = block(command(OpNothing, arguments(0)) + logCall("after") + command(OpNothing, arguments(0)));
        Instance instance = setup.instance(builder);
        EXPECT_EQ(setup.mInterpreter.run(instance, GameMode).mStatus, Interpreter::Status::Done);
        EXPECT_THAT(setup.mLogged, ElementsAre("after"));
        ASSERT_EQ(setup.mHost.mLog.size(), 1u);
        EXPECT_THAT(setup.mHost.mLog[0], HasSubstr("Nothing"));
    }

    TEST(FalloutScriptInterpreterTest, countsHowOftenACommandWithoutAHandlerIsReached)
    {
        Runner setup;
        ScriptBuilder builder
            = block(command(OpNothing, arguments(0)) + logCall("after") + command(OpNothing, arguments(0)));
        Instance instance = setup.instance(builder);
        setup.mInterpreter.run(instance, GameMode);
        setup.mInterpreter.run(instance, GameMode);
        EXPECT_EQ(setup.mHost.mLog.size(), 1u);
        EXPECT_EQ(setup.mInterpreter.takeMissingSummary(), "Nothing 4");
        // the count starts again
        EXPECT_EQ(setup.mInterpreter.takeMissingSummary(), "");
    }

    TEST(FalloutScriptInterpreterTest, countsHowOftenACodeThatIsNotInTheTableIsReached)
    {
        Runner setup;
        // 0x1545 is a code of the script extenders, 0x1FFF too; 0x13FF is below them
        ScriptBuilder builder = block(command(0x1545, arguments(0)) + command(0x1545, arguments(0))
            + command(0x13FF, arguments(0)) + command(OpNothing, arguments(0)) + command(0x1FFF, arguments(0)));
        Instance instance = setup.instance(builder);
        setup.mInterpreter.run(instance, GameMode);
        setup.mInterpreter.run(instance, GameMode);
        // each code is told once, the count goes up every time
        EXPECT_EQ(setup.mHost.mLog.size(), 4u);
        EXPECT_EQ(setup.mInterpreter.takeMissingSummary(),
            "0x1545 (script extender) 4, Nothing 2, 0x13ff 2, 0x1fff (script extender) 2");
        EXPECT_EQ(setup.mInterpreter.takeMissingSummary(), "");
    }

    TEST(FalloutScriptInterpreterTest, namesTheScriptAndTheVariableWhenAScriptIsNotThere)
    {
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t questRef = builder.form(0x00002000);
        builder.variable(1, 1);
        builder.code(scriptName() + begin(GameMode) + setTo(var('s', 1), remoteVar(questRef, 's', 1)) + end());
        Instance instance = setup.instance(builder, 0x00003000);
        setup.mInterpreter.run(instance, GameMode);
        // the second line says that the script is stopped for good
        ASSERT_EQ(setup.mHost.mLog.size(), 2u);
        EXPECT_THAT(setup.mHost.mLog[0], HasSubstr("0x2000"));
        EXPECT_THAT(setup.mHost.mLog[0], HasSubstr("variable 1"));
        EXPECT_THAT(setup.mHost.mLog[0], HasSubstr("0x3000"));
    }

    TEST(FalloutScriptInterpreterTest, aCommandThatIsNotInTheTableIsReportedAndSkipped)
    {
        Runner setup;
        ScriptBuilder builder = block(command(0x1FFF, arguments(0)) + logCall("after"));
        Instance instance = setup.instance(builder);
        EXPECT_EQ(setup.mInterpreter.run(instance, GameMode).mStatus, Interpreter::Status::Done);
        EXPECT_THAT(setup.mLogged, ElementsAre("after"));
        ASSERT_EQ(setup.mHost.mLog.size(), 1u);
        EXPECT_THAT(setup.mHost.mLog[0], HasSubstr("0x1fff"));
    }

    TEST(FalloutScriptInterpreterTest, aCommandThatThrowsIsReportedOnceAndTheScriptGoesOn)
    {
        Runner setup;
        setup.mInterpreter.setHandler(
            "Nothing", [](FalloutScript::CallContext&) -> double { throw std::runtime_error("the world said no"); });
        ScriptBuilder builder
            = block(command(OpNothing, arguments(0)) + logCall("after") + command(OpNothing, arguments(0)));
        Instance instance = setup.instance(builder);
        EXPECT_EQ(setup.mInterpreter.run(instance, GameMode).mStatus, Interpreter::Status::Done);
        EXPECT_THAT(setup.mLogged, ElementsAre("after"));
        ASSERT_EQ(setup.mHost.mLog.size(), 1u);
        EXPECT_THAT(setup.mHost.mLog[0], HasSubstr("Nothing"));
        EXPECT_THAT(setup.mHost.mLog[0], HasSubstr("failed"));
        EXPECT_THAT(setup.mHost.mLog[0], HasSubstr("the world said no"));
    }

    TEST(FalloutScriptInterpreterTest, aCallWithArgumentsThatDoNotFitIsReportedAndSkipped)
    {
        Runner setup;
        // Log takes a string, and this call has a number
        ScriptBuilder builder = block(command(OpLog, arguments(1).add(intArg(4))) + logCall("after"));
        Instance instance = setup.instance(builder);
        setup.mInterpreter.run(instance, GameMode);
        EXPECT_THAT(setup.mLogged, ElementsAre("after"));
        EXPECT_EQ(setup.mHost.mLog.size(), 1u);
    }

    TEST(FalloutScriptInterpreterTest, aScriptCanRunAnotherAndTheDepthIsLimited)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.variable(1, 1);
        builder.code(logCall("again"));
        Instance instance = setup.instance(builder);
        std::size_t depth = 0;
        setup.mInterpreter.setHandler("Log", [&](FalloutScript::CallContext& call) {
            ++depth;
            call.mInterpreter.runResult(instance);
            return 0.0;
        });
        const Interpreter::Result result = setup.mInterpreter.runResult(instance);
        EXPECT_EQ(depth, Interpreter::maxDepth);
        EXPECT_EQ(result.mStatus, Interpreter::Status::Done);
        EXPECT_EQ(setup.mHost.mLog.size(), 1u);
    }

    TEST(FalloutScriptInterpreterTest, stopsAScriptThatRunsTooLong)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.variable(1, 1);
        Bytes code;
        const Bytes increment = setTo(var('s', 1), var('s', 1) + number("1") + op("+"));
        for (std::size_t i = 0; i < Interpreter::maxStatements + 10; ++i)
            code.add(increment);
        builder.code(code);
        Instance instance = setup.instance(builder);
        const Interpreter::Result result = setup.mInterpreter.runResult(instance);
        EXPECT_EQ(result.mStatus, Interpreter::Status::Failed);
        EXPECT_EQ(instance.variable(1), static_cast<double>(Interpreter::maxStatements));
        EXPECT_EQ(setup.mHost.mLog.size(), 1u);
    }

    TEST(FalloutScriptInterpreterTest, stopsAScriptWhoseElseIfsRunOutTheBudget)
    {
        Runner setup;
        ScriptBuilder builder;
        Bytes code = ifStatement(number("0"));
        for (std::size_t i = 0; i < Interpreter::maxStatements + 10; ++i)
            code.add(elseIfStatement(number("0")));
        code.add(endIf());
        builder.code(code);
        Instance instance = setup.instance(builder);
        const Interpreter::Result result = setup.mInterpreter.runResult(instance);
        EXPECT_EQ(result.mStatus, Interpreter::Status::Failed);
        EXPECT_EQ(result.mStatements, Interpreter::maxStatements);
        EXPECT_EQ(setup.mHost.mLog.size(), 1u);
    }

    TEST(FalloutScriptInterpreterTest, aScriptThatDoesNotDecodeDoesNothing)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + statement(0x40));
        Instance instance = setup.instance(builder);
        EXPECT_FALSE(instance.script().usable());
        EXPECT_EQ(instance.script().problem(), FalloutScript::ScriptProblem::DoesNotDecode);
        EXPECT_THAT(instance.script().problemText(), HasSubstr("does not decode"));
        EXPECT_EQ(setup.mInterpreter.run(instance, GameMode).mStatus, Interpreter::Status::Failed);
        EXPECT_EQ(setup.mInterpreter.runResult(instance).mStatus, Interpreter::Status::Failed);
    }

    TEST(FalloutScriptInterpreterTest, anEndIfWithNoIfDoesNothing)
    {
        Runner setup;
        ScriptBuilder builder = block(logCall("a") + endIf() + logCall("b") + ifStatement(number("1")) + logCall("c")
            + endIf() + endIf() + logCall("d"));
        Instance instance = setup.instance(builder);
        EXPECT_EQ(setup.mInterpreter.run(instance, GameMode).mStatus, Interpreter::Status::Done);
        EXPECT_THAT(setup.mLogged, ElementsAre("a", "b", "c", "d"));
    }

    TEST(FalloutScriptInterpreterTest, theBodyOfAnElseIfAfterAClosedIfIsSkipped)
    {
        Runner setup;
        ScriptBuilder builder = block(ifStatement(number("0")) + logCall("a") + endIf() + elseIfStatement(number("1"))
            + logCall("b") + endIf() + logCall("c"));
        Instance instance = setup.instance(builder);
        setup.mInterpreter.run(instance, GameMode);
        EXPECT_THAT(setup.mLogged, ElementsAre("c"));
    }

    TEST(FalloutScriptInterpreterTest, theBodyOfASecondElseIsSkipped)
    {
        Runner setup;
        ScriptBuilder builder = block(ifStatement(number("0")) + logCall("a") + elseStatement() + logCall("b")
            + elseStatement() + logCall("c") + endIf() + logCall("d"));
        Instance instance = setup.instance(builder);
        setup.mInterpreter.run(instance, GameMode);
        EXPECT_THAT(setup.mLogged, ElementsAre("b", "d"));
    }

    TEST(FalloutScriptInterpreterTest, aScriptWithBlocksOutOfOrderSaysWhere)
    {
        Runner setup;
        ScriptBuilder builder;
        builder.code(scriptName() + begin(GameMode) + begin(OnActivate) + end());
        Instance instance = setup.instance(builder);
        EXPECT_EQ(instance.script().problem(), FalloutScript::ScriptProblem::BadStructure);
        EXPECT_THAT(instance.script().problemText(), HasSubstr("a Begin inside a block"));
        EXPECT_THAT(instance.script().problemText(), HasSubstr("statement 2"));

        ScriptBuilder unclosed;
        unclosed.code(scriptName() + begin(GameMode));
        EXPECT_THAT(setup.instance(unclosed).script().problemText(), HasSubstr("a Begin with no End"));
    }

    TEST(FalloutScriptInterpreterTest, aNameGivenToSetHandlerMustBeInTheTable)
    {
        Runner setup;
        EXPECT_TRUE(setup.mInterpreter.setHandler("getstage", [](FalloutScript::CallContext&) { return 3.0; }));
        EXPECT_TRUE(setup.mInterpreter.hasHandler(OpGetStage));
        EXPECT_FALSE(setup.mInterpreter.setHandler("NoSuchCommand", [](FalloutScript::CallContext&) { return 0.0; }));
    }

    // FalloutNV.exe 0x594830, 0x5E1A2B, 0x5AC1F9: a division by 0 stops the run, and the script never runs again
    TEST(FalloutScriptInterpreterTest, aDivisionByZeroStopsTheScriptForGood)
    {
        Runner setup;
        ScriptBuilder builder
            = block(logCall("before") + setTo(var('f', 1), number("1") + number("0") + op("/")) + logCall("after"));
        builder.variable(1, 0, "ratio");
        Instance instance = setup.instance(builder);
        EXPECT_EQ(setup.mInterpreter.run(instance, GameMode).mStatus, Interpreter::Status::Failed);
        EXPECT_THAT(setup.mLogged, ElementsAre("before"));
        setup.mInterpreter.run(instance, GameMode);
        EXPECT_THAT(setup.mLogged, ElementsAre("before"));

        // a modulo by 0 in a condition too
        Runner other;
        Instance second = other.instance(
            block(ifStatement(number("5") + number("0") + op("%")) + logCall("in") + endIf() + logCall("after")));
        EXPECT_EQ(other.mInterpreter.run(second, GameMode).mStatus, Interpreter::Status::Failed);
        EXPECT_THAT(other.mLogged, IsEmpty());
    }

    // 0x5ACBB5: a command that fails stops the run; in an expression the script never runs again
    TEST(FalloutScriptInterpreterTest, aCommandThatFailsStopsTheRun)
    {
        Runner setup;
        setup.mInterpreter.setHandler("Nothing", [](FalloutScript::CallContext& call) {
            call.mFailed = true;
            return 0.0;
        });
        Instance statement = setup.instance(block(command(OpNothing, arguments(0)) + logCall("after")));
        EXPECT_EQ(setup.mInterpreter.run(statement, GameMode).mStatus, Interpreter::Status::Failed);
        EXPECT_THAT(setup.mLogged, IsEmpty());
        // only the run: the next one gets as far again
        setup.mInterpreter.run(statement, GameMode);
        EXPECT_THAT(setup.mLogged, IsEmpty());
        EXPECT_FALSE(statement.script().disabled());

        ScriptBuilder builder = block(setTo(var('s', 1), callToken(OpNothing, arguments(0))) + logCall("after"));
        builder.variable(1, 1);
        Instance expression = setup.instance(builder);
        setup.mInterpreter.run(expression, GameMode);
        EXPECT_TRUE(expression.script().disabled());
    }

    // 0x5ADE22 -> 0x5ADE6A: an argument that is a variable of a script that is not there fails the command before it
    // acts, and only the run stops
    TEST(FalloutScriptInterpreterTest, aCommandWhoseArgumentCannotBeReadFailsBeforeItActs)
    {
        Runner setup;
        bool ran = false;
        setup.mInterpreter.setHandler("Twice", [&ran](FalloutScript::CallContext&) {
            ran = true;
            return 0.0;
        });
        ScriptBuilder builder;
        const std::uint16_t questRef = builder.form(0x00002000);
        builder.code(scriptName() + begin(GameMode) + command(OpTwice, arguments(1).add(remoteVar(questRef, 's', 1)))
            + logCall("after") + end());
        Instance instance = setup.instance(builder);
        EXPECT_EQ(setup.mInterpreter.run(instance, GameMode).mStatus, Interpreter::Status::Failed);
        EXPECT_FALSE(ran);
        EXPECT_THAT(setup.mLogged, IsEmpty());
        EXPECT_FALSE(instance.script().disabled());
    }

    // 0x5ACB6A: a command that must run on an object fails without one
    TEST(FalloutScriptInterpreterTest, aCommandThatNeedsAnObjectFailsWithoutOne)
    {
        Runner setup;
        setup.mCommands.add({ 0x13F2, "OnObject", "", {}, true });
        bool ran = false;
        setup.mInterpreter.setHandler("OnObject", [&ran](FalloutScript::CallContext&) {
            ran = true;
            return 0.0;
        });
        Instance quest(
            prepare(block(command(0x13F2, arguments(0)) + logCall("after")), setup.mCommands), 0x01005000, true);
        EXPECT_EQ(setup.mInterpreter.run(quest, GameMode).mStatus, Interpreter::Status::Failed);
        EXPECT_FALSE(ran);
        EXPECT_THAT(setup.mLogged, IsEmpty());
    }

    // 0x5E1B5E: a short or a long takes the number truncated to 32 bits, and what does not fit is -2147483648
    TEST(FalloutScriptInterpreterTest, anIntegerTakesTheNumberTruncatedTo32Bits)
    {
        Runner setup;
        ScriptBuilder builder = block(setTo(var('s', 1), number("40000")) + setTo(var('l', 2), number("3000000000.0"))
            + setTo(var('l', 3), number("2.9")));
        builder.variable(1, 1).variable(2, 1).variable(3, 1);
        Instance instance = setup.instance(builder);
        setup.mInterpreter.run(instance, GameMode);
        EXPECT_EQ(instance.variable(1), 40000);
        EXPECT_EQ(instance.variable(2), -2147483648.0);
        EXPECT_EQ(instance.variable(3), 2);
    }

    // 0x593DB0: whole-number literals and the 0 or 1 of a comparison are integers, and integers stay integers under
    // + - * / (idiv 0x594749, wrapping at 32 bits); a decimal literal or a variable makes the operation a double one
    TEST(FalloutScriptInterpreterTest, integerOperandsKeepIntegerArithmetic)
    {
        Runner setup;
        ScriptBuilder builder = block(setTo(var('f', 1), number("5") + number("2") + op("/")) // 2
            + setTo(var('f', 2), number("5.0") + number("2") + op("/")) // 2.5
            + setTo(var('f', 3), number("1") + number("2") + op("<") + number("2") + op("/")) // 1 / 2 = 0
            + setTo(var('f', 4), number("2147483647") + number("1") + op("+")) // wraps
            + setTo(var('f', 5), number("9999999999")) // strtol saturates
            + setTo(var('f', 6), var('f', 2) + number("2") + op("/")) // a variable is a double: 1.25
            + setTo(var('f', 7), number("7") + op("~") + number("2") + op("/"))); // -3
        for (std::uint32_t i = 1; i <= 7; ++i)
            builder.variable(i, 0);
        Instance instance = setup.instance(builder);
        setup.mInterpreter.run(instance, GameMode);

        const std::vector<double> expected{ 2, 2.5, 0, -2147483648.0, 2147483647, 1.25, -3 };
        for (std::uint32_t i = 1; i <= 7; ++i)
            EXPECT_EQ(instance.variable(i), expected[i - 1]) << "variable " << i;
    }

    // 0x5E1A86: a global keeps a float
    TEST(FalloutScriptInterpreterTest, aGlobalKeepsAFloat)
    {
        Runner setup;
        ScriptBuilder builder;
        const std::uint16_t slot = builder.form(0x00002100);
        builder.code(
            scriptName() + begin(GameMode) + setTo(global(slot), number("1.0") + number("3") + op("/")) + end());
        setup.mHost.mGlobals[0x00002100] = 0;
        Instance instance = setup.instance(builder);
        setup.mInterpreter.run(instance, GameMode);
        EXPECT_EQ(setup.mHost.mGlobals[0x00002100], static_cast<double>(static_cast<float>(1.0 / 3.0)));
    }
}
