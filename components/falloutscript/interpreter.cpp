#include "interpreter.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <exception>
#include <limits>
#include <sstream>

namespace FalloutScript
{
    using ESM4::ScriptCode::Operator;
    using ESM4::ScriptCode::Statement;
    using ESM4::ScriptCode::Token;
    using ESM4::ScriptCode::VariableRef;

    namespace
    {
        // FalloutNV.exe 0x5E1B5E: a short or a long takes the number truncated to 32 bits (_ftol2, cvttsd2si: what
        // does not fit, and NaN, is -2147483648), with no 16-bit wrap for a short; a float keeps the whole double
        // (0x5E1BBF -> 0x5A92DC). A reference keeps the form it names.
        double coerce(VariableKind kind, double value)
        {
            switch (kind)
            {
                case VariableKind::Integer:
                    if (!(value > -2147483649.0 && value < 2147483648.0))
                        return -2147483648.0;
                    return std::trunc(value);
                case VariableKind::Reference:
                    if (std::isnan(value))
                        return 0;
                    return std::clamp(std::trunc(value), 0.0, 4294967295.0);
                case VariableKind::Float:
                    break;
            }
            return value;
        }

        // FalloutNV.exe 0x593DB0 keeps a type with each value: a whole-number literal is an integer (0x594937), so is
        // the 0 or 1 of a comparison, `&&` or `||` (0x594085 ...), and `+ - * / %` of two integers stay 32-bit integers
        // (0x5945F5, 0x59464C, 0x5946A3, `idiv` 0x594749); everything else is a double. The result is loaded with
        // `fild` (0x594AE0)
        struct Operand
        {
            double mValue = 0;
            bool mInteger = false;
        };

        bool isArithmetic(Operator op)
        {
            return op == Operator::Add || op == Operator::Subtract || op == Operator::Multiply || op == Operator::Divide
                || op == Operator::Modulo;
        }

        double wrap32(std::int64_t value)
        {
            return static_cast<std::int32_t>(static_cast<std::uint32_t>(value));
        }

        double applyIntegers(Operator op, std::int64_t left, std::int64_t right, bool& error)
        {
            switch (op)
            {
                case Operator::Add:
                    return wrap32(left + right);
                case Operator::Subtract:
                    return wrap32(left - right);
                case Operator::Multiply:
                    return wrap32(left * right);
                case Operator::Divide:
                case Operator::Modulo:
                    if (right == 0)
                    {
                        error = true;
                        return 0;
                    }
                    return wrap32(op == Operator::Divide ? left / right : left % right);
                default:
                    return 0;
            }
        }

        // FalloutNV.exe 0x593DB0. A division or a modulo by exactly 0 is an expression error (0x594830, code 4,
        // DIVIDEBYZERO); the modulo tests the divisor before it is truncated, then truncates both to 32 bits and keeps
        // the remainder, which has the sign of the dividend (0x594875-0x59489A).
        double apply(Operator op, double left, double right, bool& error)
        {
            switch (op)
            {
                case Operator::Add:
                    return left + right;
                case Operator::Subtract:
                    return left - right;
                case Operator::Multiply:
                    return left * right;
                case Operator::Divide:
                    if (right == 0)
                    {
                        error = true;
                        return 0;
                    }
                    return left / right;
                case Operator::Modulo:
                {
                    if (right == 0)
                    {
                        error = true;
                        return 0;
                    }
                    // shortcut: a divisor between -1 and 1 truncates to 0 and the executable's idiv faults (a crash);
                    // here it is 0
                    const double divisor = coerce(VariableKind::Integer, right);
                    return divisor == 0 ? 0 : std::fmod(coerce(VariableKind::Integer, left), divisor);
                }
                case Operator::Equal:
                    return left == right;
                case Operator::NotEqual:
                    return left != right;
                case Operator::Less:
                    return left < right;
                case Operator::LessOrEqual:
                    return left <= right;
                case Operator::Greater:
                    return left > right;
                case Operator::GreaterOrEqual:
                    return left >= right;
                case Operator::And:
                    return left != 0 && right != 0;
                case Operator::Or:
                    return left != 0 || right != 0;
                case Operator::Negate:
                    break;
            }
            return 0;
        }

        // The first code of a script extender (xNVSE, FOSE); the commands of the games stop below it
        constexpr std::uint16_t firstExtenderOpcode = 0x1400;

        // The commands whose table entry has the byte +0x25 (NV 0x1190910, FO3 0xF54B78 the same without the last):
        // Activate, MoveToMarker, ForceFlee, ForceTakeCover, ExitGame and MoveToMarkerWithFade (and two of the console,
        // DeleteReference and ToggleMultiboundCheck, which our table has not)
        bool stirs(std::uint16_t opcode)
        {
            constexpr std::array<std::uint16_t, 6> codes{ 0x100D, 0x109E, 0x10F5, 0x1105, 0x11B5, 0x124F };
            return std::find(codes.begin(), codes.end(), opcode) != codes.end();
        }

        std::string hex(std::uint32_t value)
        {
            std::ostringstream stream;
            stream << "0x" << std::hex << value;
            return stream.str();
        }

        // Which problem a message about a command is about, in the bits above the code of the command
        enum ReportKind : std::uint32_t
        {
            Report_UnknownCommand = 0x10000,
            Report_NoHandler = 0x20000,
            Report_BadArguments = 0x30000,
            Report_NoGlobal = 0x40000,
            Report_NoInstance = 0x50000,
            Report_BadScript = 0x60000,
            Report_TooDeep = 0x70000,
            Report_TooLong = 0x80000,
            Report_Failed = 0x90000,
            Report_Disabled = 0xA0000,
        };
    }

    Instance::Instance(std::shared_ptr<const Script> script, FormId owner, bool forQuest)
        : mScript(std::move(script))
        , mOwner(owner)
        , mForQuest(forQuest)
        , mVariables(mScript->variables().size(), 0.0)
    {
    }

    double Instance::variable(std::uint32_t index) const
    {
        return index >= 1 && index < mVariables.size() ? mVariables[index] : 0.0;
    }

    bool Instance::setVariable(std::uint32_t index, double value)
    {
        if (index < 1 || index >= mVariables.size())
            return false;
        mVariables[index] = coerce(mScript->variables()[index].mKind, value);
        return true;
    }

    struct Interpreter::Frame
    {
        Instance& mInstance;
        const Script& mScript;
        std::vector<double> mStack;
        bool& mStirred;
        /// An expression error (FalloutNV.exe 0x5934D0): the statement that holds it stops the run and the script
        /// never runs again
        bool mError = false;
        /// The last command failed (its execute returned false, or it needs an object and has none)
        bool mCommandFailed = false;
        /// A statement stopped the run without an error (a failed command, a variable of a script that is not there)
        bool mStop = false;
    };

    Interpreter::Interpreter(Host& host, const CommandTable& commands)
        : mHost(host)
        , mCommands(commands)
    {
    }

    bool Interpreter::setHandler(std::string_view name, Handler handler)
    {
        const CommandInfo* command = mCommands.find(name);
        if (command == nullptr)
            return false;
        mHandlers[command->mOpcode] = std::move(handler);
        return true;
    }

    Handler Interpreter::handlerOf(std::string_view name) const
    {
        const CommandInfo* command = mCommands.find(name);
        if (command == nullptr)
            return {};
        const auto found = mHandlers.find(command->mOpcode);
        return found != mHandlers.end() ? found->second : Handler();
    }

    void Interpreter::setHandler(std::uint16_t opcode, Handler handler)
    {
        mHandlers[opcode] = std::move(handler);
    }

    std::string Interpreter::takeMissingSummary()
    {
        std::vector<std::pair<std::uint64_t, std::uint16_t>> hits;
        hits.reserve(mMissingHits.size());
        for (const auto& [opcode, count] : mMissingHits)
            hits.emplace_back(count, opcode);
        mMissingHits.clear();
        std::sort(hits.begin(), hits.end(), [](const auto& left, const auto& right) {
            return left.first != right.first ? left.first > right.first : left.second < right.second;
        });
        std::string summary;
        for (const auto& [count, opcode] : hits)
        {
            const CommandInfo* command = mCommands.find(opcode);
            if (!summary.empty())
                summary += ", ";
            if (command != nullptr)
                summary += command->mName;
            else
            {
                // The codes the table lacks: from 0x1400 on they belong to a script extender (NVSE, FOSE)
                summary += hex(opcode);
                if (opcode >= firstExtenderOpcode)
                    summary += " (script extender)";
            }
            summary += " " + std::to_string(count);
        }
        return summary;
    }

    void Interpreter::reportOnce(std::uint32_t key, std::string_view message)
    {
        if (mReported.insert(key).second)
            mHost.log(message);
    }

    Interpreter::Result Interpreter::run(Instance& instance, std::uint16_t blockType, const BlockFilter& filter)
    {
        if (mDepth == 0)
            mBudget = maxStatements;
        Result total;
        const Script& script = instance.script();
        if (script.disabled())
            return total;
        if (!script.usable() || script.isResult())
        {
            if (!script.usable())
                total.mStatus = Status::Failed;
            return total;
        }
        for (const Block& block : script.blocks())
        {
            if (block.mType != blockType || (filter && !filter(block)))
                continue;
            const Result result = runBlock(instance, block);
            total.mStatements += result.mStatements;
            total.mStirred |= result.mStirred;
            // A Return ends the script, not only its block
            if (result.mStatus != Status::Done)
            {
                total.mStatus = result.mStatus;
                break;
            }
        }
        return total;
    }

    Interpreter::Result Interpreter::runResult(Instance& instance)
    {
        if (mDepth == 0)
            mBudget = maxStatements;
        const Script& script = instance.script();
        if (!script.usable())
        {
            reportOnce(Report_BadScript | static_cast<std::uint32_t>(instance.owner() & 0xffff),
                "A script that can not be run was given to the interpreter");
            return Result{ Status::Failed, 0 };
        }
        if (!script.isResult() || script.disabled())
            return Result{ Status::Done, 0 };
        return runBlock(instance, script.blocks().front());
    }

    Interpreter::Result Interpreter::runBlock(Instance& instance, const Block& block)
    {
        const Script& script = instance.script();
        const auto& statements = script.program().mStatements;
        const auto& branches = script.branches();

        Result result;
        if (mDepth >= maxDepth)
        {
            reportOnce(Report_TooDeep, "Scripts are running inside each other too deeply, so one was not run");
            result.mStatus = Status::Failed;
            return result;
        }
        ++mDepth;
        struct Leave
        {
            std::size_t& mDepth;
            ~Leave() { --mDepth; }
        } leave{ mDepth };

        // Each statement that is looked at costs one, the conditions of the ElseIf that are passed over included
        const auto spend = [&]() {
            if (mBudget == 0)
            {
                reportOnce(Report_TooLong, "A script ran for too many statements, so it was stopped");
                result.mStatus = Status::Failed;
                return false;
            }
            --mBudget;
            ++result.mStatements;
            return true;
        };

        Frame frame{ instance, script, {}, result.mStirred };
        // An expression error stops the run and the script never runs again (FalloutNV.exe: the Set 0x5E1A2B and
        // the If 0x5E1F0E zero the size of the script's data, and 0x5AC1F9 runs no script that has none); a statement
        // that fails stops the run alone
        const auto stopped = [&]() {
            if (frame.mError)
            {
                script.disable();
                reportOnce(Report_Disabled | static_cast<std::uint32_t>(instance.owner() & 0xffff),
                    "A script of " + hex(instance.owner())
                        + " had an expression error (a division by 0, a failed command or a variable of a script "
                          "that is not there) and is stopped for the rest of the game, as the games stop it");
            }
            if (frame.mError || frame.mStop)
            {
                result.mStatus = Status::Failed;
                return true;
            }
            return false;
        };
        std::size_t pc = script.isResult() ? block.mBegin : block.mBegin + 1;
        const std::size_t end = block.mEnd;
        while (pc < end)
        {
            if (!spend())
                return result;
            const Statement& statement = statements[pc];
            switch (statement.mKind)
            {
                case Statement::Kind::SetTo:
                {
                    const double value = evaluate(frame, statement);
                    if (stopped())
                        return result;
                    if (statement.mGlobal != 0)
                    {
                        // A global keeps a float (0x5E1A86 -> 0x46DCE0)
                        const FormId global = resolveReference(frame, statement.mGlobal);
                        if (!mHost.setGlobal(global, static_cast<double>(static_cast<float>(value))))
                            reportOnce(Report_NoGlobal | (global & 0xffff),
                                "A script sets a global variable that does not exist");
                    }
                    else
                        writeVariable(frame, statement.mTarget, value);
                    if (stopped())
                        return result;
                    ++pc;
                    break;
                }
                case Statement::Kind::Call:
                    callCommand(frame, statement.mCall);
                    frame.mStop = frame.mCommandFailed;
                    if (stopped())
                        return result;
                    ++pc;
                    break;
                case Statement::Kind::Return:
                    result.mStatus = Status::Returned;
                    return result;
                case Statement::Kind::If:
                {
                    const bool holds = evaluate(frame, statement) != 0;
                    if (stopped())
                        return result;
                    if (holds)
                    {
                        ++pc;
                        break;
                    }
                    // Look for the first branch that holds: an ElseIf whose condition is true, the Else, or the EndIf
                    std::size_t target = branches[pc].mNext;
                    while (true)
                    {
                        const Statement& next = statements[target];
                        if (next.mKind == Statement::Kind::ElseIf)
                        {
                            if (!spend())
                                return result;
                            const bool elseHolds = evaluate(frame, next) != 0;
                            if (stopped())
                                return result;
                            if (elseHolds)
                                break;
                            target = branches[target].mNext;
                            continue;
                        }
                        break;
                    }
                    pc = target + 1;
                    break;
                }
                case Statement::Kind::ElseIf:
                case Statement::Kind::Else:
                    // The body of a branch that was taken has ended: leave the condition
                    pc = branches[pc].mEndIf + 1;
                    break;
                default:
                    ++pc;
                    break;
            }
        }
        return result;
    }

    double Interpreter::evaluate(Frame& frame, const Statement& statement)
    {
        const auto& tokens = frame.mScript.program().mTokens;
        std::vector<Operand> stack;
        stack.reserve(8);
        const std::size_t last = static_cast<std::size_t>(statement.mFirstToken) + statement.mTokenCount;
        for (std::size_t i = statement.mFirstToken; i < last; ++i)
        {
            const Token& token = tokens[i];
            switch (token.mKind)
            {
                case Token::Kind::Number:
                    stack.push_back({ token.mNumber, token.mInteger });
                    break;
                case Token::Kind::Variable:
                    stack.push_back({ readVariable(frame, token.mVariable) });
                    if (frame.mError)
                        return 0;
                    break;
                case Token::Kind::Global:
                {
                    const FormId global = resolveReference(frame, token.mIndex);
                    double value = 0;
                    if (!mHost.getGlobal(global, value))
                        reportOnce(Report_NoGlobal | (global & 0xffff),
                            "A script reads a global variable that does not exist");
                    stack.push_back({ value });
                    break;
                }
                case Token::Kind::Reference:
                    stack.push_back({ static_cast<double>(resolveReference(frame, token.mIndex)) });
                    break;
                case Token::Kind::Call:
                    stack.push_back({ callCommand(frame, token.mCall) });
                    // A command that fails in an expression is an expression error (0x5ACBB5 -> 0x5949E3)
                    if (frame.mCommandFailed)
                    {
                        frame.mError = true;
                        return 0;
                    }
                    break;
                case Token::Kind::String:
                    stack.push_back({});
                    break;
                case Token::Kind::Operator:
                {
                    const std::size_t operands = token.mOperator == Operator::Negate ? 1 : 2;
                    if (stack.size() < operands)
                        return 0;
                    if (operands == 1)
                    {
                        Operand& value = stack.back();
                        value.mValue
                            = value.mInteger ? wrap32(-static_cast<std::int64_t>(value.mValue)) : -value.mValue;
                    }
                    else
                    {
                        const Operand right = stack.back();
                        stack.pop_back();
                        Operand& left = stack.back();
                        const bool integers = left.mInteger && right.mInteger;
                        if (integers && isArithmetic(token.mOperator))
                            left.mValue = applyIntegers(token.mOperator, static_cast<std::int64_t>(left.mValue),
                                static_cast<std::int64_t>(right.mValue), frame.mError);
                        else
                            left.mValue = apply(token.mOperator, left.mValue, right.mValue, frame.mError);
                        left.mInteger = integers || !isArithmetic(token.mOperator);
                        if (frame.mError)
                            return 0;
                    }
                    break;
                }
            }
        }
        return stack.empty() ? 0 : stack.back().mValue;
    }

    bool Interpreter::isVariableSlot(Frame& frame, std::uint16_t slot)
    {
        const auto& references = frame.mScript.references();
        return slot >= 1 && slot <= references.size() && references[slot - 1].mIsVariable;
    }

    FormId Interpreter::resolveReference(Frame& frame, std::uint16_t slot)
    {
        const auto& references = frame.mScript.references();
        if (slot < 1 || slot > references.size())
            return 0;
        const ReferenceSlot& entry = references[slot - 1];
        if (entry.mIsVariable)
            return static_cast<FormId>(frame.mInstance.variable(entry.mVariable));
        return entry.mForm;
    }

    double Interpreter::readVariable(Frame& frame, const VariableRef& ref)
    {
        if (ref.mRemote == 0)
            return frame.mInstance.variable(ref.mIndex);
        const FormId owner = resolveReference(frame, ref.mRemote);
        // A reference variable that holds nothing reads 0 (0x5ACA0C); an object without a script is an expression
        // error (0x5AC9FD)
        if (owner == 0 && isVariableSlot(frame, ref.mRemote))
            return 0;
        Instance* target = mHost.findInstance(owner);
        if (target == nullptr)
        {
            reportOnce(Report_NoInstance | (owner & 0xffff),
                "A script reads a variable of a script that is not there: " + hex(owner) + ", variable "
                    + std::to_string(ref.mIndex) + ", read by the script of " + hex(frame.mInstance.owner()));
            frame.mError = true;
            return 0;
        }
        return target->variable(ref.mIndex);
    }

    bool Interpreter::writeVariable(Frame& frame, const VariableRef& ref, double value)
    {
        if (ref.mRemote == 0)
            return frame.mInstance.setVariable(ref.mIndex, value);
        const FormId owner = resolveReference(frame, ref.mRemote);
        Instance* target = mHost.findInstance(owner);
        if (target == nullptr)
        {
            // The run stops, and the script is not stopped for good (0x103D7B8, 0x103D7F8)
            reportOnce(Report_NoInstance | (owner & 0xffff),
                "A script sets a variable of a script that is not there: " + hex(owner) + ", variable "
                    + std::to_string(ref.mIndex) + ", set by the script of " + hex(frame.mInstance.owner()));
            frame.mStop = true;
            return false;
        }
        return target->setVariable(ref.mIndex, value);
    }

    double Interpreter::call(std::uint16_t opcode, FormId reference, bool onReference, std::vector<Value> arguments)
    {
        const CommandInfo* command = mCommands.find(opcode);
        if (command == nullptr)
        {
            ++mMissingHits[opcode];
            reportOnce(Report_UnknownCommand | opcode,
                "A condition names the function " + hex(opcode) + ", which is not in the table");
            return 0;
        }
        const auto handler = mHandlers.find(opcode);
        if (handler == mHandlers.end())
        {
            ++mMissingHits[opcode];
            reportOnce(Report_NoHandler | opcode,
                "The script command " + command->mName + " (" + hex(opcode) + ") is not implemented");
            return 0;
        }
        if (!mOutside)
            mOutside = std::make_unique<Instance>(std::make_shared<const Script>(), 0);
        CallContext context{ *this, mHost, *mOutside, *command, reference, onReference, std::move(arguments) };
        return invoke(handler->second, context);
    }

    double Interpreter::invoke(const Handler& handler, CallContext& context)
    {
        try
        {
            return handler(context);
        }
        catch (const std::exception& error)
        {
            reportOnce(Report_Failed | context.mCommand.mOpcode,
                "The script command " + context.mCommand.mName + " (" + hex(context.mCommand.mOpcode)
                    + ") failed: " + error.what());
            return 0;
        }
    }

    double Interpreter::callCommand(Frame& frame, std::size_t callIndex)
    {
        const Script& script = frame.mScript;
        const PreparedCall& prepared = script.calls()[callIndex];
        const ESM4::ScriptCode::Call& call = script.program().mCalls[callIndex];
        frame.mCommandFailed = false;

        if (prepared.mProblem == CallProblem::UnknownCommand)
        {
            ++mMissingHits[call.mOpcode];
            reportOnce(Report_UnknownCommand | call.mOpcode,
                "A script calls the command " + hex(call.mOpcode) + ", which is not in the table");
            return 0;
        }
        if (prepared.mProblem == CallProblem::BadArguments)
        {
            reportOnce(Report_BadArguments | call.mOpcode,
                "A script calls " + prepared.mCommand->mName + " with arguments that do not fit it");
            return 0;
        }
        frame.mStirred |= stirs(call.mOpcode);
        const auto handler = mHandlers.find(call.mOpcode);
        if (handler == mHandlers.end())
        {
            ++mMissingHits[call.mOpcode];
            reportOnce(Report_NoHandler | call.mOpcode,
                "The script command " + prepared.mCommand->mName + " (" + hex(call.mOpcode) + ") is not implemented");
            return 0;
        }

        CallContext context{ *this, mHost, frame.mInstance, *prepared.mCommand, 0, false, {} };
        context.mOnReference = call.mReference != 0;
        if (context.mOnReference)
            context.mReference = resolveReference(frame, call.mReference);
        else
            context.mReference = frame.mInstance.forQuest() ? 0 : frame.mInstance.owner();
        // A command that must run on an object fails without one (0x5ACB6A-0x5ACB84)
        if (prepared.mCommand->mNeedsReference && context.mReference == 0)
        {
            frame.mCommandFailed = true;
            return 0;
        }
        const auto evaluate = [&](const ESM4::ScriptCode::Argument& argument) {
            Value value;
            switch (argument.mKind)
            {
                case ESM4::ScriptCode::Argument::Kind::Number:
                    value.mNumber = argument.mNumber;
                    break;
                case ESM4::ScriptCode::Argument::Kind::String:
                    value.mText = argument.mText;
                    value.mIsText = true;
                    break;
                case ESM4::ScriptCode::Argument::Kind::Variable:
                    value.mNumber = readVariable(frame, argument.mVariable);
                    break;
                case ESM4::ScriptCode::Argument::Kind::Global:
                {
                    const FormId global = resolveReference(frame, argument.mIndex);
                    if (!mHost.getGlobal(global, value.mNumber))
                    {
                        value.mNumber = 0;
                        reportOnce(Report_NoGlobal | (global & 0xffff),
                            "A script reads a global variable that does not exist");
                    }
                    break;
                }
                case ESM4::ScriptCode::Argument::Kind::Reference:
                    value.mNumber = resolveReference(frame, argument.mIndex);
                    break;
            }
            return value;
        };
        const bool errorBefore = frame.mError;
        context.mArguments.reserve(prepared.mArguments.mValues.size());
        for (const ESM4::ScriptCode::Argument& argument : prepared.mArguments.mValues)
            context.mArguments.push_back(evaluate(argument));
        context.mValues.reserve(prepared.mValues.mValues.size());
        for (const ESM4::ScriptCode::Argument& argument : prepared.mValues.mValues)
            context.mValues.push_back(evaluate(argument));
        // A variable that cannot be read makes the parser fail (0x5AC7A0 at 0x5ADE22 -> 0x5ADE6A), so the command fails
        // before it acts
        if (frame.mError && !errorBefore)
        {
            frame.mError = false;
            frame.mCommandFailed = true;
            return 0;
        }
        const double value = invoke(handler->second, context);
        frame.mCommandFailed = context.mFailed;
        return value;
    }
}
