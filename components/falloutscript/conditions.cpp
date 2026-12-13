#include "conditions.hpp"

#include <cstring>
#include <optional>

#include <components/esm4/conditionparams.hpp>
#include <components/esm4/scriptargs.hpp>

namespace FalloutScript
{
    namespace
    {
        // The numbers of the condition functions that are not commands of scripts
        constexpr std::uint32_t getScriptVariable = 53;
        constexpr std::uint32_t getQuestVariable = 79;

        // The types of the parameters of a command in the order a condition has them
        double parameterValue(const CommandInfo& command, std::size_t index, std::uint32_t raw)
        {
            if (index >= command.mParameters.size())
                return 0;
            switch (ESM4::ScriptCode::classifyParameter(command.mParameters[index].mType))
            {
                case ESM4::ScriptCode::ParamClass::Form:
                    return raw;
                case ESM4::ScriptCode::ParamClass::Float:
                case ESM4::ScriptCode::ParamClass::Double:
                {
                    float value = 0;
                    std::memcpy(&value, &raw, sizeof(value));
                    return value;
                }
                case ESM4::ScriptCode::ParamClass::Integer:
                case ESM4::ScriptCode::ParamClass::Short:
                case ESM4::ScriptCode::ParamClass::Byte:
                    return static_cast<std::int32_t>(raw);
                default:
                    return 0;
            }
        }

        // FalloutNV.exe 0x681050: both sides are compared as floats (0x6817A1 stores the function's double as one), and
        // an operator above 5 holds (the jump at 0x68105E)
        bool compare(std::uint32_t type, double value, double comparison)
        {
            const float left = static_cast<float>(value);
            const float right = static_cast<float>(comparison);
            switch (type & 0xE0)
            {
                case ESM4::CTF_EqualTo:
                    return left == right;
                case ESM4::CTF_NotEqualTo:
                    return left != right;
                case ESM4::CTF_GreaterThan:
                    return left > right;
                case ESM4::CTF_GrThOrEqTo:
                    return left >= right;
                case ESM4::CTF_LessThan:
                    return left < right;
                case ESM4::CTF_LeThOrEqTo:
                    return left <= right;
                default:
                    return true;
            }
        }

        // The parameter types that a condition fills with the other object of the exchange when the record leaves the
        // parameter empty: an object reference and an actor (0x682320, used at 0x6816EB)
        constexpr std::uint32_t objectReferenceParameter = 4;
        constexpr std::uint32_t actorParameter = 6;
        // The flag of older records that says the condition runs on the reference it names; the loader makes it run on
        // 2 (0x6819B4), as it makes CTF_RunOnTarget run on 1 (0x681991)
        constexpr std::uint8_t runOnReferenceFlag = 0x08;

        constexpr std::uint16_t getCombatTarget = 0x10E8;
        constexpr std::uint16_t getLinkedRef = 0x116B;
    }

    ConditionEvaluator::ConditionEvaluator(Interpreter& interpreter)
        : mInterpreter(interpreter)
    {
    }

    void ConditionEvaluator::setFunction(std::uint32_t number, ConditionFunction function)
    {
        mFunctions[number] = std::move(function);
    }

    double ConditionEvaluator::value(const ESM4::TargetCondition& condition, const ConditionContext& context)
    {
        return evaluate(condition, context).value_or(0);
    }

    // FalloutNV.exe 0x681600
    std::optional<double> ConditionEvaluator::evaluate(
        const ESM4::TargetCondition& condition, const ConditionContext& context)
    {
        std::uint32_t runOn = condition.runOn;
        if ((condition.condition & ESM4::CTF_RunOnTarget) != 0)
            runOn = 1;
        if ((condition.condition & runOnReferenceFlag) != 0)
            runOn = 2;
        const FormId subject = context.mSubject != 0 ? context.mSubject : mInterpreter.host().player();
        const FormId target = context.mTarget != 0 ? context.mTarget : mInterpreter.host().player();
        // What the condition runs on, and the other object of the exchange (the switch at 0x681645)
        FormId reference = subject;
        FormId other = target;
        bool onReference = false;
        switch (runOn)
        {
            case 1:
                reference = target;
                other = subject;
                break;
            case 2:
                reference = condition.reference;
                onReference = true;
                break;
            case 3: // the combat target of the subject (actor vfunc 0x42C at 0x68169F)
                reference = static_cast<FormId>(mInterpreter.call(getCombatTarget, subject, true, {}));
                other = subject;
                onReference = true;
                break;
            case 4: // the linked reference of the subject (0x569B80 at 0x6816C3)
                reference = static_cast<FormId>(mInterpreter.call(getLinkedRef, subject, true, {}));
                other = 0;
                onReference = true;
                break;
            default: // 0, and any other number (the unsigned jump at 0x68163C)
                break;
        }

        if (const auto function = mFunctions.find(condition.functionIndex); function != mFunctions.end())
        {
            ConditionCall call{ mInterpreter.host(), reference, onReference, condition.param1, condition.param2 };
            return function->second(call);
        }

        const std::uint16_t opcode
            = static_cast<std::uint16_t>(ESM4::ScriptCode::firstCommand + condition.functionIndex);
        const CommandInfo* command = mInterpreter.commands().find(opcode);
        std::vector<Value> arguments;
        if (command != nullptr)
        {
            // A command with no condition function fails (0x681710), and so does one that has to run on an object
            // when there is none (0x68172E)
            if (!command->mCondition || (command->mNeedsReference && reference == 0))
                return std::nullopt;
            const std::size_t count = std::min<std::size_t>(command->mParameters.size(), 2);
            std::uint32_t raw[2] = { condition.param1, condition.param2 };
            const std::uint32_t firstType = command->mParameters.empty() ? 0 : command->mParameters[0].mType;
            if (raw[0] == 0 && (firstType == objectReferenceParameter || firstType == actorParameter))
                raw[0] = other; // 0x6816FD
            for (std::size_t i = 0; i < count; ++i)
                arguments.push_back(Value{ parameterValue(*command, i, raw[i]), {}, false });
        }
        return mInterpreter.call(opcode, reference, onReference, std::move(arguments));
    }

    bool ConditionEvaluator::holds(const ESM4::TargetCondition& condition, const ConditionContext& context)
    {
        const std::optional<double> left = evaluate(condition, context);
        if (!left)
            return false;
        double right = condition.comparison;
        if ((condition.condition & ESM4::CTF_UseGlobal) != 0)
        {
            std::uint32_t global = 0;
            std::memcpy(&global, &condition.comparison, sizeof(global));
            right = 0;
            mInterpreter.host().getGlobal(global, right);
        }
        return compare(condition.condition, *left, right);
    }

    bool ConditionEvaluator::holds(
        const std::vector<ESM4::TargetCondition>& conditions, const ConditionContext& context)
    {
        if (conditions.empty())
            return true;
        // The conditions marked OR are joined with the one after them, and the groups that makes with AND; an OR on the
        // last condition joins nothing (FalloutNV.exe 0x680C60: the OR flag is bit 0, 0x5EC040)
        bool group = false;
        for (std::size_t i = 0; i < conditions.size(); ++i)
        {
            group = group || holds(conditions[i], context);
            const bool joinsNext = (conditions[i].condition & ESM4::CTF_Combine) != 0 && i + 1 < conditions.size();
            if (joinsNext)
                continue;
            if (!group)
                return false;
            group = false;
        }
        return true;
    }

    void addConditionFunctions(ConditionEvaluator& evaluator)
    {
        // The value of a variable of the script of an object or a quest: the second parameter is the index of the
        // variable (counted from 1)
        const ConditionFunction variableOf = [](ConditionCall& call) {
            Instance* instance = call.mHost.findInstance(call.mFirst);
            return instance != nullptr ? instance->variable(call.mSecond) : 0.0;
        };
        evaluator.setFunction(getScriptVariable, variableOf);
        evaluator.setFunction(getQuestVariable, variableOf);
    }
}
