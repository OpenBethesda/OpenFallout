#include "scriptbuilder.hpp"

#include <components/falloutscript/conditions.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace
{
    using namespace testing;
    using namespace FalloutScriptTest;
    using FalloutScript::ConditionContext;
    using FalloutScript::ConditionEvaluator;
    using FalloutScript::FormId;
    using FalloutScript::Interpreter;

    constexpr FormId quest = 0x00001000;
    constexpr std::uint32_t functionGetStage = OpGetStage - 0x1000;
    constexpr std::uint32_t functionTwice = OpTwice - 0x1000;
    constexpr std::uint32_t functionTouch = OpTouch - 0x1000;
    constexpr std::uint32_t functionNothing = OpNothing - 0x1000;
    constexpr std::uint32_t functionGetQuestVariable = 79;

    ESM4::TargetCondition condition(std::uint32_t function, std::uint32_t type, float comparison,
        std::uint32_t param1 = 0, std::uint32_t param2 = 0)
    {
        ESM4::TargetCondition result{};
        result.condition = type;
        result.comparison = comparison;
        result.functionIndex = function;
        result.param1 = param1;
        result.param2 = param2;
        return result;
    }

    struct Evaluator
    {
        FalloutScript::CommandTable mCommands = testCommands();
        TestHost mHost;
        Interpreter mInterpreter{ mHost, mCommands };
        ConditionEvaluator mEvaluator{ mInterpreter };
        std::map<FormId, double> mStages;
        // what the last command was called on, and its first argument
        FormId mReference = 0;
        bool mOnReference = false;
        double mFirstArgument = -1;

        Evaluator()
        {
            mInterpreter.setHandler("GetStage", [this](FalloutScript::CallContext& call) {
                mReference = call.mReference;
                mOnReference = call.mOnReference;
                return mStages[static_cast<FormId>(call.mArguments.at(0).mNumber)];
            });
            mInterpreter.setHandler(
                "Twice", [](FalloutScript::CallContext& call) { return call.mArguments.at(0).mNumber * 2; });
            mInterpreter.setHandler("Touch", [this](FalloutScript::CallContext& call) {
                mReference = call.mReference;
                mOnReference = call.mOnReference;
                mFirstArgument = call.mArguments.empty() ? -1 : call.mArguments[0].mNumber;
                return static_cast<double>(call.mArguments.size());
            });
            FalloutScript::addConditionFunctions(mEvaluator);
        }

        bool holds(const ESM4::TargetCondition& one, const ConditionContext& context = {})
        {
            return mEvaluator.holds(one, context);
        }
    };

    TEST(FalloutScriptConditionsTest, comparesTheValueOfAFunctionWithANumber)
    {
        Evaluator test;
        test.mStages[quest] = 10;
        const std::uint32_t equal = ESM4::CTF_EqualTo;
        EXPECT_TRUE(test.holds(condition(functionGetStage, equal, 10, quest)));
        EXPECT_FALSE(test.holds(condition(functionGetStage, equal, 11, quest)));
        EXPECT_TRUE(test.holds(condition(functionGetStage, ESM4::CTF_NotEqualTo, 11, quest)));
        EXPECT_TRUE(test.holds(condition(functionGetStage, ESM4::CTF_GreaterThan, 9, quest)));
        EXPECT_FALSE(test.holds(condition(functionGetStage, ESM4::CTF_GreaterThan, 10, quest)));
        EXPECT_TRUE(test.holds(condition(functionGetStage, ESM4::CTF_GrThOrEqTo, 10, quest)));
        EXPECT_TRUE(test.holds(condition(functionGetStage, ESM4::CTF_LessThan, 11, quest)));
        EXPECT_FALSE(test.holds(condition(functionGetStage, ESM4::CTF_LessThan, 10, quest)));
        EXPECT_TRUE(test.holds(condition(functionGetStage, ESM4::CTF_LeThOrEqTo, 10, quest)));
    }

    TEST(FalloutScriptConditionsTest, comparesWithAGlobalVariableWhenTheFlagSaysSo)
    {
        Evaluator test;
        test.mStages[quest] = 10;
        test.mHost.mGlobals[0x00002000] = 10;
        test.mHost.mGlobals[0x00002001] = 11;
        float global = 0;
        const std::uint32_t id = 0x00002000;
        std::memcpy(&global, &id, sizeof(global));
        EXPECT_TRUE(test.holds(condition(functionGetStage, ESM4::CTF_EqualTo | ESM4::CTF_UseGlobal, global, quest)));
        const std::uint32_t other = 0x00002001;
        std::memcpy(&global, &other, sizeof(global));
        EXPECT_FALSE(test.holds(condition(functionGetStage, ESM4::CTF_EqualTo | ESM4::CTF_UseGlobal, global, quest)));
    }

    TEST(FalloutScriptConditionsTest, joinsTheConditionsThatAreMarkedOrWithTheOneAfterThem)
    {
        Evaluator test;
        test.mStages[quest] = 10;
        const auto yes = condition(functionGetStage, ESM4::CTF_EqualTo, 10, quest);
        const auto no = condition(functionGetStage, ESM4::CTF_EqualTo, 99, quest);
        auto orWithNext = [](ESM4::TargetCondition value) {
            value.condition |= ESM4::CTF_Combine;
            return value;
        };
        const ConditionContext context;

        // all of them: AND
        EXPECT_TRUE(test.mEvaluator.holds({ yes, yes }, context));
        EXPECT_FALSE(test.mEvaluator.holds({ yes, no }, context));
        // a OR b
        EXPECT_TRUE(test.mEvaluator.holds({ orWithNext(no), yes }, context));
        EXPECT_FALSE(test.mEvaluator.holds({ orWithNext(no), no }, context));
        // (no OR yes) AND no is false, (no OR yes) AND yes true: the OR is tighter than the AND
        EXPECT_FALSE(test.mEvaluator.holds({ orWithNext(no), yes, no }, context));
        EXPECT_TRUE(test.mEvaluator.holds({ orWithNext(no), yes, yes }, context));
        // no AND (yes OR yes) is false, even though yes OR yes is true
        EXPECT_FALSE(test.mEvaluator.holds({ no, orWithNext(yes), yes }, context));
        // a chain of ORs, and an OR on the last condition, which has nothing to join
        EXPECT_TRUE(test.mEvaluator.holds({ orWithNext(no), orWithNext(no), yes }, context));
        EXPECT_FALSE(test.mEvaluator.holds({ yes, orWithNext(no) }, context));
        // no conditions at all hold
        EXPECT_TRUE(test.mEvaluator.holds(std::vector<ESM4::TargetCondition>(), context));
    }

    TEST(FalloutScriptConditionsTest, runsAConditionOnTheObjectItSaysItRunsOn)
    {
        Evaluator test;
        ConditionContext context;
        context.mSubject = 0x00003000;
        context.mTarget = 0x00003001;

        auto touch = condition(functionTouch, ESM4::CTF_EqualTo, 0);
        test.holds(touch, context);
        EXPECT_EQ(test.mReference, 0x00003000u);
        EXPECT_FALSE(test.mOnReference);

        touch.runOn = 1;
        test.holds(touch, context);
        EXPECT_EQ(test.mReference, 0x00003001u);

        // the older flag that says the same
        touch.runOn = 0;
        touch.condition |= ESM4::CTF_RunOnTarget;
        test.holds(touch, context);
        EXPECT_EQ(test.mReference, 0x00003001u);

        touch.condition = ESM4::CTF_EqualTo;
        touch.runOn = 2;
        touch.reference = 0x00003002;
        test.holds(touch, context);
        EXPECT_EQ(test.mReference, 0x00003002u);
        EXPECT_TRUE(test.mOnReference);

        // without a subject or a target the condition is about the player
        touch.runOn = 0;
        test.holds(touch, {});
        EXPECT_EQ(test.mReference, FalloutScript::playerReference);
        touch.runOn = 1;
        test.holds(touch, {});
        EXPECT_EQ(test.mReference, FalloutScript::playerReference);
    }

    TEST(FalloutScriptConditionsTest, givesTheParametersTheTypesTheCommandHasThem)
    {
        Evaluator test;
        // Twice takes a float, which a record writes as the bytes of a float
        float parameter = 2.25f;
        std::uint32_t raw = 0;
        std::memcpy(&raw, &parameter, sizeof(raw));
        EXPECT_TRUE(test.holds(condition(functionTwice, ESM4::CTF_EqualTo, 4.5f, raw)));

        // Touch has an object and an integer: both parameters are passed, and the integer is signed
        auto touch = condition(functionTouch, ESM4::CTF_EqualTo, 2, 0x00003000, 0xFFFFFFFF);
        EXPECT_TRUE(test.holds(touch));
        // a command with one parameter is given one
        EXPECT_TRUE(test.holds(condition(functionGetStage, ESM4::CTF_EqualTo, 0, quest, 123)));
    }

    TEST(FalloutScriptConditionsTest, aFunctionWithNoHandlerOrNoCommandTellsZeroAndSaysSoOnce)
    {
        Evaluator test;
        const auto nothing = condition(functionNothing, ESM4::CTF_EqualTo, 0);
        EXPECT_TRUE(test.holds(nothing));
        EXPECT_TRUE(test.holds(nothing));
        const auto unknown = condition(900, ESM4::CTF_EqualTo, 0);
        EXPECT_TRUE(test.holds(unknown));
        EXPECT_TRUE(test.holds(unknown));
        EXPECT_THAT(test.mHost.mLog, SizeIs(2));
        EXPECT_THAT(test.mHost.mLog[0], HasSubstr("Nothing"));
        EXPECT_THAT(test.mHost.mLog[1], HasSubstr("not in the table"));
        // both count, the one the table lacks too (function 900 is the code 0x1384)
        EXPECT_EQ(test.mInterpreter.takeMissingSummary(), "Nothing 2, 0x1384 2");
    }

    TEST(FalloutScriptConditionsTest, readsAVariableOfTheScriptOfAQuest)
    {
        Evaluator test;
        ScriptBuilder builder;
        builder.variable(1, 1, "iCount").variable(2, 1, "iOther").code(scriptName());
        auto script = prepare(builder, test.mCommands);
        FalloutScript::Instance instance(script, quest);
        instance.setVariable(2, 7);
        test.mHost.mInstances[quest] = &instance;

        EXPECT_TRUE(test.holds(condition(functionGetQuestVariable, ESM4::CTF_EqualTo, 7, quest, 2)));
        EXPECT_TRUE(test.holds(condition(functionGetQuestVariable, ESM4::CTF_EqualTo, 0, quest, 1)));
        // a quest with no script has no variables, and tells 0
        EXPECT_TRUE(test.holds(condition(functionGetQuestVariable, ESM4::CTF_EqualTo, 0, 0x00001777, 1)));
    }

    // FalloutNV.exe 0x681050: the value is made a float before it is compared, and an operator past the six holds
    TEST(FalloutScriptConditionsTest, comparesAsFloatsAndAnUnknownOperatorHolds)
    {
        Evaluator test;
        test.mInterpreter.setHandler("Nothing", [](FalloutScript::CallContext&) { return 0.1; });
        EXPECT_TRUE(test.holds(condition(functionNothing, ESM4::CTF_EqualTo, 0.1f)));
        EXPECT_FALSE(test.holds(condition(functionNothing, ESM4::CTF_GreaterThan, 0.1f)));
        EXPECT_TRUE(test.holds(condition(functionNothing, 0xC0, 99)));
        EXPECT_TRUE(test.holds(condition(functionNothing, 0xE0, 99)));
    }

    // 0x6816EB: a parameter for an object or an actor that the record leaves empty is the other object of the exchange
    TEST(FalloutScriptConditionsTest, anEmptyObjectParameterIsTheOtherObject)
    {
        Evaluator test;
        ConditionContext context;
        context.mSubject = 0x00003000;
        context.mTarget = 0x00003001;
        auto touch = condition(functionTouch, ESM4::CTF_EqualTo, 0);
        test.holds(touch, context);
        EXPECT_EQ(test.mFirstArgument, 0x00003001);
        touch.runOn = 1;
        test.holds(touch, context);
        EXPECT_EQ(test.mFirstArgument, 0x00003000);
        // one the record names is kept
        touch.param1 = 0x00003005;
        test.holds(touch, context);
        EXPECT_EQ(test.mFirstArgument, 0x00003005);
    }

    // 0x681991, 0x6819B4, 0x68165C, 0x681667, 0x6816AC
    TEST(FalloutScriptConditionsTest, runsOnTheReferenceTheCombatTargetAndTheLinkedReference)
    {
        Evaluator test;
        test.mCommands.add({ 0x10E8, "GetCombatTarget", "", {}, true });
        test.mCommands.add({ 0x116B, "GetLinkedRef", "", {}, true });
        test.mInterpreter.setHandler("GetCombatTarget",
            [](FalloutScript::CallContext& call) { return call.mReference == 0x00003000 ? 0x00003010 : 0; });
        test.mInterpreter.setHandler("GetLinkedRef",
            [](FalloutScript::CallContext& call) { return call.mReference == 0x00003000 ? 0x00003020 : 0; });
        ConditionContext context;
        context.mSubject = 0x00003000;
        context.mTarget = 0x00003001;

        // the flag 0x08 of older records is the same as running on the reference the condition names
        auto touch = condition(functionTouch, ESM4::CTF_EqualTo | 0x08, 0);
        touch.reference = 0x00003002;
        test.holds(touch, context);
        EXPECT_EQ(test.mReference, 0x00003002u);
        EXPECT_EQ(test.mFirstArgument, 0x00003001);

        touch.condition = ESM4::CTF_EqualTo;
        touch.runOn = 3;
        test.holds(touch, context);
        EXPECT_EQ(test.mReference, 0x00003010u);
        EXPECT_EQ(test.mFirstArgument, 0x00003000);

        touch.runOn = 4;
        test.holds(touch, context);
        EXPECT_EQ(test.mReference, 0x00003020u);
        EXPECT_EQ(test.mFirstArgument, 0);
    }

    // 0x68172E: a function that has to run on an object fails when there is none, whatever it is compared with
    TEST(FalloutScriptConditionsTest, aFunctionThatNeedsAnObjectFailsWithoutOne)
    {
        Evaluator test;
        constexpr std::uint16_t opcode = 0x13F0;
        test.mCommands.add({ opcode, "OnObject", "", {}, true });
        test.mInterpreter.setHandler("OnObject", [](FalloutScript::CallContext&) { return 0.0; });
        auto onObject = condition(opcode - 0x1000, ESM4::CTF_EqualTo, 0);
        onObject.runOn = 2;
        EXPECT_FALSE(test.holds(onObject));
        onObject.condition = ESM4::CTF_NotEqualTo;
        EXPECT_FALSE(test.holds(onObject));
        EXPECT_FALSE(test.mEvaluator.evaluate(onObject, {}).has_value());
        onObject.reference = 0x00003002;
        EXPECT_TRUE(test.holds(onObject) == false && test.mEvaluator.evaluate(onObject, {}).has_value());
    }

    // 0x681710: a command that the executable's table gives no condition function fails as a condition
    TEST(FalloutScriptConditionsTest, aCommandWithNoConditionFunctionFails)
    {
        Evaluator test;
        constexpr std::uint16_t opcode = 0x13F1;
        FalloutScript::CommandInfo info{ opcode, "ScriptOnly", "", {}, false };
        info.mCondition = false;
        test.mCommands.add(info);
        test.mInterpreter.setHandler("ScriptOnly", [](FalloutScript::CallContext&) { return 0.0; });
        EXPECT_FALSE(test.holds(condition(opcode - 0x1000, ESM4::CTF_EqualTo, 0)));
        EXPECT_FALSE(test.holds(condition(opcode - 0x1000, ESM4::CTF_NotEqualTo, 0)));
    }
}
