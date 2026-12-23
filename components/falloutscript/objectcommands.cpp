#include "objectcommands.hpp"

#include <cctype>
#include <cmath>
#include <limits>

#include "arguments.hpp"

namespace FalloutScript
{
    namespace
    {
        /// What GetDistance tells for two objects that can not be measured, so that a script that asks whether
        /// something is near does not find it near
        constexpr double unmeasurable = std::numeric_limits<float>::max();
    }

    bool cellNameBegins(std::string_view name, std::string_view prefix)
    {
        // An empty name begins every name (0x59F027: a compare of length 0)
        if (name.size() < prefix.size())
            return false;
        for (std::size_t i = 0; i < prefix.size(); ++i)
        {
            const unsigned char a = static_cast<unsigned char>(name[i]);
            const unsigned char b = static_cast<unsigned char>(prefix[i]);
            if (std::tolower(a) != std::tolower(b))
                return false;
        }
        return true;
    }

    void addObjectCommands(
        Interpreter& interpreter, ObjectScripts& objects, ObjectWorld& world, std::function<int()> random)
    {
        // The activator is the one the call names, else the one that caused the event that runs now: the OnActivate
        // block of an object calls Activate with none to let the object do what it would have done without the block
        // FalloutNV.exe 0x5B59F0: an activator that is disabled does nothing (0x5B5AD0), and an Activate run from the
        // blocks of one already running stops at six deep (the counter tested at 0x5B5A75)
        interpreter.setHandler("Activate", [&objects, &world, depth = 0](CallContext& call) mutable {
            constexpr int deepest = 5;
            const FormId named = formArgument(call, 0);
            // (0x5B5AB8: the action reference the object keeps)
            const FormId activator = named != 0 ? named : objects.actionRefOf(call.mReference);
            if (call.mReference == 0 || activator == 0 || depth > deepest || world.isDisabled(activator))
                return 0.0;
            ++depth;
            try
            {
                world.activate(call.mReference, activator, intArgument(call, 1) != 0);
            }
            catch (...)
            {
                --depth;
                throw;
            }
            --depth;
            return 0.0;
        });
        // A reference with an enable parent is left as it is, with a line in the log (FalloutNV.exe 0x5C4430, 0x5C4656)
        interpreter.setHandler("Enable", [&world](CallContext& call) {
            if (call.mReference == 0)
                return 0.0;
            if (world.hasEnableParent(call.mReference))
                call.mHost.log("Enable is called on a reference with an enable parent, which is ignored");
            else
                world.setDisabled(call.mReference, false);
            return 0.0;
        });
        // One that is disabled already is skipped first (0x5C4630). Open: the form flag 0x4000 that skips it too
        // (0x5C4643, 0x4077C0)
        interpreter.setHandler("Disable", [&world](CallContext& call) {
            if (call.mReference == 0 || world.isDisabled(call.mReference))
                return 0.0;
            if (world.hasEnableParent(call.mReference))
                call.mHost.log("Disable is called on a reference with an enable parent, which is ignored");
            else
                world.setDisabled(call.mReference, true);
            return 0.0;
        });
        // A reference that a script marks for deletion is gone for the game: nothing here deletes a reference, so it
        // is disabled
        interpreter.setHandler("MarkForDelete", [&world](CallContext& call) {
            if (call.mReference != 0)
                world.setDisabled(call.mReference, true);
            return 0.0;
        });
        interpreter.setHandler("GetDisabled", [&world](CallContext& call) {
            return call.mReference != 0 && world.isDisabled(call.mReference) ? 1.0 : 0.0;
        });
        // 0x59BFA0: no answer is written without both objects, so the call tells 0; two objects in different spaces
        // are as far apart as a float goes (0x5723B9)
        interpreter.setHandler("GetDistance", [&world](CallContext& call) {
            const FormId other = formArgument(call, 0);
            double result = 0;
            if (call.mReference == 0 || other == 0)
                return 0.0;
            if (!world.distance(call.mReference, other, result))
                return unmeasurable;
            return result;
        });
        interpreter.setHandler("GetInCell", [&world](CallContext& call) {
            const FormId cell = formArgument(call, 0);
            return call.mReference != 0 && cell != 0 && world.inCell(call.mReference, cell) ? 1.0 : 0.0;
        });
        interpreter.setHandler("GetInSameCell", [&world](CallContext& call) {
            const FormId other = formArgument(call, 0);
            if (call.mReference == 0 || other == 0)
                return 0.0;
            const FormId cell = world.cellOf(call.mReference);
            return cell != 0 && world.cellOf(other) == cell ? 1.0 : 0.0;
        });
        interpreter.setHandler("GetInWorldspace", [&world](CallContext& call) {
            const FormId worldspace = formArgument(call, 0);
            return call.mReference != 0 && worldspace != 0 && world.worldspaceOf(call.mReference) == worldspace ? 1.0
                                                                                                                : 0.0;
        });
        // The links of the games name a reference alone; Skyrim's keywords are what the argument would be, which the
        // command of the games does not have
        interpreter.setHandler("GetLinkedRef", [&world](CallContext& call) {
            return call.mReference != 0 ? static_cast<double>(world.linkedRef(call.mReference, formArgument(call, 0)))
                                        : 0.0;
        });
        // The games make the objects at once, as many as asked; none for a count of 0 or less (0x5C5087)
        interpreter.setHandler("PlaceAtMe", [&world](CallContext& call) {
            const FormId base = formArgument(call, 0);
            const int count = call.mArguments.size() > 1 ? intArgument(call, 1) : 1;
            if (call.mReference == 0 || base == 0 || count <= 0)
                return 0.0;
            // The distance is a whole number (0x5C4AC5); the result is what the placing gives
            const int distance = intArgument(call, 2);
            const int direction = intArgument(call, 3);
            return static_cast<double>(world.placeAtMe(call.mReference, base, count, distance, direction));
        });
        interpreter.setHandler("GetSelf", [&objects](CallContext& call) {
            const FormId owner = call.mInstance.owner();
            return objects.has(owner) ? static_cast<double>(owner) : 0.0;
        });
        // The action reference the object keeps (0x5CE372, 0x5B5995): only activation and triggers write it, so
        // OnHit, OnDeath and the other blocks see what an earlier activation or trigger left
        interpreter.setHandler("GetActionRef",
            [&objects](CallContext& call) { return static_cast<double>(objects.actionRefOf(call.mReference)); });
        interpreter.setHandler("IsActionRef", [&objects](CallContext& call) {
            const FormId other = formArgument(call, 0);
            return call.mReference != 0 && other != 0 && objects.actionRefOf(call.mReference) == other ? 1.0 : 0.0;
        });
        interpreter.setHandler("GetIsReference", [](CallContext& call) {
            const FormId other = formArgument(call, 0);
            return other != 0 && call.mReference == other ? 1.0 : 0.0;
        });
        interpreter.setHandler("GetIsID", [&world](CallContext& call) {
            const FormId wanted = formArgument(call, 0);
            FormId base = 0;
            return wanted != 0 && call.mReference != 0 && world.baseFormOf(call.mReference, base) && base == wanted
                ? 1.0
                : 0.0;
        });
        interpreter.setHandler("IsCurrentFurnitureRef", [&world](CallContext& call) {
            const FormId wanted = formArgument(call, 0);
            return wanted != 0 && call.mReference != 0 && world.currentFurniture(call.mReference) == wanted ? 1.0 : 0.0;
        });
        // 0x59DFE0: the furniture object, or a form list that holds it (0x59E085)
        interpreter.setHandler("IsCurrentFurnitureObj", [&world](CallContext& call) {
            constexpr std::uint16_t isInList = 0x1174;
            const FormId wanted = formArgument(call, 0);
            const FormId furniture = call.mReference != 0 ? world.currentFurniture(call.mReference) : 0;
            if (wanted == 0 || furniture == 0)
                return 0.0;
            FormId base = 0;
            if (world.baseFormOf(furniture, base) && base == wanted)
                return 1.0;
            return call.mInterpreter.call(
                isInList, furniture, true, { Value{ static_cast<double>(wanted), {}, false } });
        });
        // The games count a character that is getting into the furniture, in it, and getting out of it (1, 2, 3, 4 for
        // sitting, 2 while it sits down, 3 once it has, 4 while it gets up); there is no animation here, so the
        // character is settled (3) all the time it uses a piece of furniture
        interpreter.setHandler("GetSitting", [&world](CallContext& call) {
            const int kind = call.mReference != 0 ? world.currentFurnitureKind(call.mReference) : 0;
            return kind >= 10 && kind <= 20 ? 3.0 : 0.0;
        });
        interpreter.setHandler("GetSleeping", [&world](CallContext& call) {
            const int kind = call.mReference != 0 ? world.currentFurnitureKind(call.mReference) : 0;
            return kind >= 1 && kind <= 9 ? 3.0 : 0.0;
        });
        // 0x59FD30: -1 when the parameter is not a global (0x59FD37)
        interpreter.setHandler("GetGlobalValue", [](CallContext& call) {
            double value = 0;
            const FormId global = formArgument(call, 0);
            return global != 0 && call.mHost.getGlobal(global, value) ? value : -1.0;
        });
        interpreter.setHandler("GetCurrentTime", [&world](CallContext&) { return world.gameHour(); });
        // 0x867EF0: the whole days passed (truncated, 0x867E11), taken as unsigned, modulo 7 (0x867F06)
        interpreter.setHandler("GetDayOfWeek", [&world](CallContext&) {
            const double days = std::trunc(world.gameDaysPassed());
            if (!std::isfinite(days))
                return 0.0;
            return static_cast<double>(static_cast<std::uint32_t>(static_cast<std::int64_t>(days)) % 7);
        });
        interpreter.setHandler(
            "GetSecondsPassed", [&objects](CallContext&) { return static_cast<double>(objects.secondsPassed()); });
        interpreter.setHandler(
            "ScriptEffectElapsedSeconds", [&objects](CallContext&) { return objects.effectSeconds(); });
        interpreter.setHandler("GetRandomPercent",
            [random = std::move(random)](CallContext&) { return random ? static_cast<double>(random()) : 0.0; });
    }
}
