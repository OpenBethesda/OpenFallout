#include "combatcommands.hpp"

#include <vector>

#include "actors.hpp"
#include "arguments.hpp"

namespace FalloutScript
{
    namespace
    {
        /// The number that GetFactionCombatReaction gives for how a faction stands to another
        double reactionNumber(std::optional<CombatState::Relation> relation)
        {
            if (!relation)
                return 0;
            switch (*relation)
            {
                case CombatState::Relation::Enemy:
                    return 1;
                case CombatState::Relation::Ally:
                    return 2;
                case CombatState::Relation::Friend:
                    return 3;
                case CombatState::Relation::Neutral:
                    break;
            }
            return 0;
        }

        /// Whether an optional flag of SetEnemy or SetAlly is given and set (1 makes the standing milder, 0 or none
        /// keeps it)
        bool flagGiven(const CallContext& call, std::size_t index)
        {
            return index < call.mArguments.size() && intArgument(call, index) != 0;
        }

        /// What a script said about two factions, else what the records say
        std::optional<CombatState::Relation> factionRelation(
            CombatState& combat, CombatWorld& world, FormId first, FormId second)
        {
            if (const std::optional<CombatState::Relation> said = combat.relation(first, second))
                return said;
            return world.recordedRelation(first, second);
        }

        /// Folds one pair of factions into the answer so far (0x8B8740): neutral takes anything, an enemy gives way to
        /// anything but neutral, a friend only to an ally, and an ally is final. True when the answer is an ally, which
        /// ends the walk (0x8B88C0). A faction toward itself is read like any other pair (no row is neutral).
        bool combineRelation(CombatState::Relation& result, std::optional<CombatState::Relation> pair)
        {
            using Relation = CombatState::Relation;
            const Relation value = pair.value_or(Relation::Neutral);
            if (result == Relation::Neutral || (result == Relation::Enemy && value != Relation::Neutral)
                || (result == Relation::Friend && value == Relation::Ally))
                result = value;
            return result == Relation::Ally;
        }
    }

    CombatState::Relation relationOfActors(
        CombatState& combat, ActorState& actors, CombatWorld& world, FormId actor, FormId target, bool* flagged)
    {
        if (flagged != nullptr)
            *flagged = false;
        std::vector<std::pair<FormId, int>> mine;
        std::vector<std::pair<FormId, int>> theirs;
        if (!actors.orderedFactions(actor, mine) || !actors.orderedFactions(target, theirs))
            return CombatState::Relation::Neutral;
        // When both carry faction changes (extra 0x5E) the walk of 0x8B8B5E-0x8B8C8A never writes the flag
        const bool tells = flagged != nullptr && !(actors.factionsChanged(actor) && actors.factionsChanged(target));
        CombatState::Relation result = CombatState::Relation::Neutral;
        for (const auto& [first, firstRank] : mine)
        {
            // 0x8B8858: a faction that counts the player as its enemy makes the answer an enemy, which a later faction
            // can still turn into an ally or a friend
            if (world.playerEnemyOf(first, target))
            {
                result = CombatState::Relation::Enemy;
                if (tells)
                    *flagged = true;
                continue;
            }
            for (const auto& [second, secondRank] : theirs)
                if (combineRelation(result, factionRelation(combat, world, first, second)))
                    return result;
        }
        return result;
    }

    CombatState::Relation relationOfFaction(
        CombatState& combat, ActorState& actors, CombatWorld& world, FormId faction, FormId target)
    {
        std::vector<std::pair<FormId, int>> theirs;
        if (faction == 0 || !actors.factions(target, theirs))
            return CombatState::Relation::Neutral;
        if (world.playerEnemyOf(faction, target))
            return CombatState::Relation::Enemy;
        CombatState::Relation result = CombatState::Relation::Neutral;
        for (const auto& [second, secondRank] : theirs)
            if (combineRelation(result, factionRelation(combat, world, faction, second)))
                break;
        return result;
    }

    bool mayStartFight(const CombatState& combat, const ActorState& actors, FormId actor, FormId target)
    {
        return actor != 0 && target != 0 && actor != target && !actors.isDead(actor) && !actors.isDead(target)
            && !combat.unconscious(actor);
    }

    bool startFight(CombatState& combat, ActorState& actors, FormId actor, FormId target)
    {
        const auto transitions = actors.holdTransitions();
        return mayStartFight(combat, actors, actor, target) && combat.startUnlessOut(actor, target);
    }

    bool isEssential(CombatState& combat, ActorState& actors, CombatWorld& world, FormId actor)
    {
        if (actor == 0)
            return false;
        // The companion rule, or the flag of the base form (which SetEssential writes over the record's), or the bit
        // of the reference that SetActorRefEssential sets: a reference bit can only add (0x8c1b30, 0x8c1ac0)
        if (world.essentialByMode(actor) || combat.essential(actor).value_or(false))
            return true;
        FormId base = 0;
        if (actors.baseOf(actor, base) && base != 0 && base != actor)
            if (const std::optional<bool> said = combat.essential(base))
                return *said;
        return world.essentialByRecord(actor);
    }

    void addCombatCommands(Interpreter& interpreter, CombatState& combat, ActorState& actors, CombatWorld& world)
    {
        interpreter.setHandler("StartCombat", [&combat, &actors, &world](CallContext& call) {
            const FormId target = formArgument(call, 0);
            const bool player = target != 0 && target == call.mHost.player();
            if (call.mReference != 0 && !player && world.inConversation(call.mReference))
                return 0.0;
            if (player && call.mReference != 0 && target != 0 && !actors.isDead(call.mReference)
                && !actors.isDead(target))
                world.endPlayerConversation();
            startFight(combat, actors, call.mReference, target);
            return 0.0;
        });
        interpreter.setHandler("StopCombat", [&combat](CallContext& call) {
            combat.stop(call.mReference);
            return 0.0;
        });
        interpreter.setHandler("StopCombatAlarmOnActor", [&combat, &world](CallContext& call) {
            // The alarm is over for the actor: it stops, and so does everyone who went for it, and what the crimes held
            combat.withdraw(call.mReference);
            if (call.mReference != 0)
                world.alarmStopped(call.mReference);
            return 0.0;
        });
        interpreter.setHandler("IsInCombat", [&combat](CallContext& call) {
            return call.mReference != 0 && combat.inCombat(call.mReference) ? 1.0 : 0.0;
        });
        interpreter.setHandler("GetCombatTarget", [&combat](CallContext& call) {
            return static_cast<double>(call.mReference != 0 ? combat.target(call.mReference) : 0);
        });
        interpreter.setHandler("IsCombatTarget", [&combat](CallContext& call) {
            // The other actor is what the reference fights (the wording of the wiki; the executable is not read)
            const FormId other = formArgument(call, 0);
            return call.mReference != 0 && other != 0 && combat.target(call.mReference) == other ? 1.0 : 0.0;
        });
        interpreter.setHandler("GetDetected", [&world](CallContext& call) {
            const FormId target = formArgument(call, 0);
            return call.mReference != 0 && target != 0 && world.detects(call.mReference, target) ? 1.0 : 0.0;
        });
        interpreter.setHandler("SetAlert", [&combat](CallContext& call) {
            if (call.mReference != 0)
                combat.setAlert(call.mReference, intArgument(call, 0) > 0); // 0x5c9670: arg > 0
            return 0.0;
        });
        interpreter.setHandler("GetIsAlerted",
            [&combat](CallContext& call) { return call.mReference != 0 && combat.alert(call.mReference) ? 1.0 : 0.0; });
        interpreter.setHandler("GetAttacked", [&combat](CallContext& call) {
            return call.mReference != 0 && combat.attacked(call.mReference) ? 1.0 : 0.0;
        });
        // 0x59ED30 -> 0x8B06D0, for a character that is no teammate or follower (0x8B06E7-0x8B07DE wait for the host)
        // of a target that is not in a fight with it (0x59EDDE-0x59EE0E and 0x8B0812-0x8B0852 need the combat groups of
        // #293): 100 by its aggression and how it stands to the target (relation 0x8B87A0), with no test of death or of
        // itself
        // GetActorFactionPlayerEnemy (eval 0x5A49F0): 0 unless an actor, else the flag of 0x8B87A0 toward the player
        interpreter.setHandler("GetActorFactionPlayerEnemy", [&combat, &actors, &world](CallContext& call) {
            const FormId player = call.mHost.player();
            if (call.mReference == 0 || player == 0 || !world.isCharacter(call.mReference))
                return 0.0;
            bool flagged = false;
            relationOfActors(combat, actors, world, call.mReference, player, &flagged);
            return flagged ? 1.0 : 0.0;
        });
        interpreter.setHandler("GetShouldAttack", [&combat, &actors, &world](CallContext& call) {
            const FormId target = formArgument(call, 0);
            if (call.mReference == 0 || target == 0 || !world.isCharacter(target))
                return 0.0;
            const int aggression = world.aggression(call.mReference);
            if (aggression == 3)
                return 100.0;
            const CombatState::Relation relation = relationOfActors(combat, actors, world, call.mReference, target);
            const bool attacks = (aggression == 1 && relation == CombatState::Relation::Enemy)
                || (aggression == 2
                    && (relation == CombatState::Relation::Enemy || relation == CombatState::Relation::Neutral));
            return attacks ? 100.0 : 0.0;
        });

        interpreter.setHandler("SetUnconscious", [&combat, &actors](CallContext& call) {
            if (call.mReference == 0)
                return 0.0;
            const bool out = intArgument(call, 0) != 0;
            // Ordered against the blows and fights that check the state
            const auto transitions = actors.holdTransitions();
            combat.setUnconscious(call.mReference, out);
            // A character that is out is out of its fights, as one that is knocked down by a blow is
            if (out)
                combat.withdraw(call.mReference);
            return 0.0;
        });
        interpreter.setHandler("GetUnconscious", [&combat](CallContext& call) {
            return call.mReference != 0 && combat.unconscious(call.mReference) ? 1.0 : 0.0;
        });
        interpreter.setHandler("SetRestrained", [&combat](CallContext& call) {
            if (call.mReference != 0)
                combat.setRestrained(call.mReference, intArgument(call, 0) != 0);
            return 0.0;
        });
        interpreter.setHandler("GetRestrained", [&combat](CallContext& call) {
            return call.mReference != 0 && combat.restrained(call.mReference) ? 1.0 : 0.0;
        });

        // SetEssential names the form that characters are made from, SetActorRefEssential the one character
        // Both set when the flag is above 0 (0x5cd8cc, 0x5dfda1); SetEssential's flag is 0 when the script leaves it
        // out (0x5cd884)
        interpreter.setHandler("SetEssential", [&combat](CallContext& call) {
            const FormId form = formArgument(call, 0);
            if (form != 0)
                combat.setEssential(form, call.mArguments.size() > 1 && intArgument(call, 1) > 0);
            return 0.0;
        });
        interpreter.setHandler("SetActorRefEssential", [&combat](CallContext& call) {
            if (call.mReference != 0)
                combat.setEssential(call.mReference, intArgument(call, 0) > 0);
            return 0.0;
        });
        interpreter.setHandler("IsEssential", [&combat, &actors, &world](CallContext& call) {
            return isEssential(combat, actors, world, call.mReference) ? 1.0 : 0.0;
        });
        // Only the bit of the reference (0x5dfcb4 -> 0x8c1b30)
        interpreter.setHandler("IsActorRefEssential", [&combat](CallContext& call) {
            return call.mReference != 0 && combat.essential(call.mReference).value_or(false) ? 1.0 : 0.0;
        });

        // The two flags that may follow the factions say how each stands to the other: the first how the first faction
        // stands to the second, the second the reverse. Enemy is 0 and neutral 1 for SetEnemy, ally is 0 and friend 1
        // for SetAlly; without flags both are 0.
        interpreter.setHandler("SetEnemy", [&combat](CallContext& call) {
            const FormId first = formArgument(call, 0);
            const FormId second = formArgument(call, 1);
            combat.setRelation(
                first, second, flagGiven(call, 2) ? CombatState::Relation::Neutral : CombatState::Relation::Enemy);
            combat.setRelation(
                second, first, flagGiven(call, 3) ? CombatState::Relation::Neutral : CombatState::Relation::Enemy);
            return 0.0;
        });
        interpreter.setHandler("SetAlly", [&combat](CallContext& call) {
            const FormId first = formArgument(call, 0);
            const FormId second = formArgument(call, 1);
            combat.setRelation(
                first, second, flagGiven(call, 2) ? CombatState::Relation::Friend : CombatState::Relation::Ally);
            combat.setRelation(
                second, first, flagGiven(call, 3) ? CombatState::Relation::Friend : CombatState::Relation::Ally);
            return 0.0;
        });
        interpreter.setHandler("GetFactionCombatReaction", [&combat, &world](CallContext& call) {
            const FormId first = formArgument(call, 0);
            const FormId second = formArgument(call, 1);
            if (first == 0 || second == 0)
                return 0.0;
            return reactionNumber(factionRelation(combat, world, first, second));
        });

        // What the last blow that the character took was like
        interpreter.setHandler("GetHitLocation", [&combat](CallContext& call) {
            CombatState::Hit hit;
            return call.mReference != 0 && combat.lastHit(call.mReference, hit) ? static_cast<double>(hit.mLimb) : -1.0;
        });
        // The part that the blow which killed the character struck: a death that a script brought about has none
        interpreter.setHandler("GetKillingBlowLimb", [&actors](CallContext& call) {
            return call.mReference != 0 ? static_cast<double>(actors.killingLimb(call.mReference)) : -1.0;
        });
        interpreter.setHandler("GetLastHitCritical", [&combat](CallContext& call) {
            CombatState::Hit hit;
            return call.mReference != 0 && combat.lastHit(call.mReference, hit) && hit.mCritical ? 1.0 : 0.0;
        });
        // The character was killed by the one that is named
        interpreter.setHandler("IsKiller", [&actors](CallContext& call) {
            const FormId killer = formArgument(call, 0);
            return call.mReference != 0 && killer != 0 && actors.killerOf(call.mReference) == killer ? 1.0 : 0.0;
        });
        // The number of blows from the player that someone on its side struck and that it let pass (the blows that
        // count are told by the host when they are struck, with the allowance of the victim)
        interpreter.setHandler("GetFriendHit", [&combat](CallContext& call) {
            if (call.mReference == 0)
                return 0.0;
            int friendly = 0;
            for (const auto& [attacker, count] : combat.hitsTaken(call.mReference))
                friendly += count;
            return static_cast<double>(friendly);
        });
        // The flag is -1 when the script leaves it out, which changes nothing (0x5d3d54, 0x5d3d8e)
        interpreter.setHandler("SetIgnoreFriendlyHits", [&combat](CallContext& call) {
            const int flag = call.mArguments.empty() ? -1 : intArgument(call, 0);
            if (flag != -1)
                combat.setIgnoreFriendlyHits(call.mReference, flag != 0);
            return 0.0;
        });
        interpreter.setHandler("GetIgnoreFriendlyHits", [&combat](CallContext& call) {
            return call.mReference != 0 && combat.ignoresFriendlyHits(call.mReference) ? 1.0 : 0.0;
        });
    }
}
