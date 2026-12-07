#include "actortraits.hpp"

#include "arguments.hpp"
#include "interpreter.hpp"

namespace FalloutScript
{
    void addActorTraitCommands(Interpreter& interpreter, ActorTraitRecords& records)
    {
        const auto ask = [&records](FormId reference, ActorTraits& traits) {
            return reference != 0 && records.traitsOf(reference, traits);
        };

        // The sex is 0 for male and 1 for female, compared with the whole number asked for; only a character (NPC_)
        // has one, so a creature answers 0 whatever is asked (FalloutNV.exe 0x59F3C0: base type 0x2A, female bit of
        // the base at 0x5F0CC0, compare at 0x59F3EC-0x59F408; GetPCIsSex 0x59F770 asks it of the player)
        const auto isSex = [ask](FormId reference, CallContext& call) {
            ActorTraits traits;
            if (!ask(reference, traits) || traits.mCreature)
                return 0.0;
            return (traits.mFemale ? 1 : 0) == intArgument(call, 0) ? 1.0 : 0.0;
        };
        interpreter.setHandler("GetIsSex", [isSex](CallContext& call) { return isSex(call.mReference, call); });
        interpreter.setHandler("GetPCIsSex", [isSex](CallContext& call) { return isSex(call.mHost.player(), call); });
        // The race and the class of the player, whatever the command runs on
        interpreter.setHandler("GetPCIsRace", [ask](CallContext& call) {
            ActorTraits traits;
            const FormId wanted = formArgument(call, 0);
            return wanted != 0 && ask(call.mHost.player(), traits) && traits.mRace == wanted ? 1.0 : 0.0;
        });
        interpreter.setHandler("GetPCIsClass", [ask](CallContext& call) {
            ActorTraits traits;
            const FormId wanted = formArgument(call, 0);
            return wanted != 0 && ask(call.mHost.player(), traits) && traits.mClass == wanted ? 1.0 : 0.0;
        });
        // A form with no voice has the voice 0, which a 0 argument matches (0x59F450 has no guard: 0x59F467 starts the
        // voice at 0 for any other base type)
        interpreter.setHandler("GetIsVoiceType", [ask](CallContext& call) {
            if (call.mReference == 0)
                return 0.0;
            ActorTraits traits;
            const FormId voice = ask(call.mReference, traits) ? traits.mVoice : 0;
            return voice == formArgument(call, 0) ? 1.0 : 0.0;
        });
        interpreter.setHandler("GetIsRace", [ask](CallContext& call) {
            ActorTraits traits;
            const FormId wanted = formArgument(call, 0);
            return wanted != 0 && ask(call.mReference, traits) && traits.mRace == wanted ? 1.0 : 0.0;
        });
        interpreter.setHandler("GetIsClass", [ask](CallContext& call) {
            ActorTraits traits;
            const FormId wanted = formArgument(call, 0);
            return wanted != 0 && ask(call.mReference, traits) && traits.mClass == wanted ? 1.0 : 0.0;
        });
        interpreter.setHandler("IsChild", [ask](CallContext& call) {
            ActorTraits traits;
            return ask(call.mReference, traits) && traits.mChild ? 1.0 : 0.0;
        });
        interpreter.setHandler("GetIsCreature", [ask](CallContext& call) {
            ActorTraits traits;
            return ask(call.mReference, traits) && traits.mCreature ? 1.0 : 0.0;
        });
        interpreter.setHandler("GetIsCreatureType", [ask](CallContext& call) {
            ActorTraits traits;
            return ask(call.mReference, traits) && traits.mCreature && traits.mCreatureType == intArgument(call, 0)
                ? 1.0
                : 0.0;
        });
    }
}
