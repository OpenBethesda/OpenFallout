#include "actorvalues.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "actors.hpp"
#include "arguments.hpp"
#include "playerprogress.hpp"

namespace FalloutScript
{
    namespace
    {
        /// Further than any actor value goes, so that arithmetic on them stays a number
        constexpr double farthest = 1e9;

        double bounded(double amount)
        {
            return std::isnan(amount) ? 0.0 : std::clamp(amount, -farthest, farthest);
        }

        /// What the games show and use of an actor value. A skill is read from 0 to 100 whatever is stored (books,
        /// bobbleheads and ModActorValue add past 100 and a penalty takes the shown value down again); the two slots
        /// that no menu shows (Big Guns in New Vegas, throwing in Fallout 3) are read the same here.
        double shown(int value, double amount)
        {
            if (value >= ActorValue::firstSkill && value <= ActorValue::lastSkill)
                return std::clamp(amount, 0.0, 100.0);
            return amount;
        }

        /// Karma and experience: flag 0x4000 of the actor value table (registered at 0x66EFE0), which the set, mod,
        /// force, damage and restore commands refuse (0x5bdd41, 0x5bdf8f, ...): only the story rewards change them
        bool scriptCannotWrite(int value)
        {
            return value == ActorValue::karma || value == ActorValue::experience;
        }

        /// The AI values with flag 0x100 and the number of their choices (the names given to 0x670120, which stores
        /// it at +0x98): Aggression 4 (0x66f2be), Confidence 5, Mood 9, Assistance 3 (0x66f30f)
        std::optional<int> aiValueChoices(int value)
        {
            switch (value)
            {
                case 0:
                    return 4;
                case 1:
                    return 5;
                case 4:
                    return 9;
                case 57:
                    return 3;
                default:
                    return std::nullopt;
            }
        }

        /// The values with flag 0x200, which go up as they are damaged: RadiationRads, Dehydration, Hunger and
        /// SleepDeprivation (registered with 0x220 and 0x221)
        bool growsWithDamage(int value)
        {
            return value == 54 || (value >= 73 && value <= 75);
        }

        int whole(double amount)
        {
            return static_cast<int>(std::clamp(std::trunc(bounded(amount)), -2147483648.0, 2147483647.0));
        }
    }

    double ActorValues::startingValue(int value)
    {
        if (value >= ActorValue::strength && value <= ActorValue::luck)
            return 5;
        if (value == ActorValue::health || value == ActorValue::fatigue || value == ActorValue::speedMult)
            return 100;
        if (value >= ActorValue::firstCondition && value <= ActorValue::lastCondition)
            return 100;
        if (value >= ActorValue::firstSkill && value <= ActorValue::lastSkill)
            return 15;
        return 0;
    }

    bool ActorValues::isDerived(int value)
    {
        switch (value)
        {
            case ActorValue::actionPoints:
            case ActorValue::carryWeight:
            case ActorValue::criticalChance:
            case ActorValue::healRate:
            case ActorValue::health:
            case ActorValue::meleeDamage:
            case ActorValue::poisonResist:
            case ActorValue::radResist:
            case ActorValue::unarmedDamage:
                return true;
            default:
                // The skills: the player's follow its SPECIAL (E.1.9)
                return value >= ActorValue::firstSkill && value <= ActorValue::lastSkill;
        }
    }

    double ActorValues::permanentOf(FormId actor, int value) const
    {
        const auto found = mEntries.find({ actor, value });
        return found == mEntries.end() ? startOf(actor, value)
                                       : baseOf(actor, found->second, value) + found->second.mModifier;
    }

    double ActorValues::currentOf(FormId actor, int value) const
    {
        const auto found = mEntries.find({ actor, value });
        if (found == mEntries.end())
            return shown(value, startOf(actor, value));
        const Entry& entry = found->second;
        return shown(value, baseOf(actor, entry, value) + entry.mModifier - entry.mDamage);
    }

    double ActorValues::startOf(FormId actor, int value) const
    {
        if (mRecords != nullptr)
        {
            auto known = mFromRecords.find(actor);
            if (known == mFromRecords.end())
            {
                std::vector<std::pair<int, double>> values;
                if (mRecords->initialValues(actor, values))
                {
                    std::map<int, double>& own = mFromRecords[actor];
                    for (const auto& [number, amount] : values)
                        if (isValid(number))
                            own[number] = bounded(amount);
                    known = mFromRecords.find(actor);
                }
            }
            if (known != mFromRecords.end())
            {
                const auto found = known->second.find(value);
                if (found != known->second.end())
                    return found->second;
            }
            // What the games work out follows the values it comes from, which a script or a level may change
            if (isDerived(value))
            {
                const std::optional<double> derived = mRecords->derivedValue(
                    actor, value, [this, actor](int other) { return bounded(permanentOf(actor, other)); },
                    [this, actor](int other) { return bounded(currentOf(actor, other)); });
                if (derived)
                    return bounded(*derived);
            }
        }
        return startingValue(value);
    }

    double ActorValues::baseOf(FormId actor, const Entry& entry, int value) const
    {
        return entry.mBase ? *entry.mBase : startOf(actor, value);
    }

    void ActorValues::clear()
    {
        const std::lock_guard lock(mMutex);
        mEntries.clear();
        mFromRecords.clear();
    }

    double ActorValues::base(FormId actor, int value) const
    {
        const std::lock_guard lock(mMutex);
        const auto found = mEntries.find({ actor, value });
        return found == mEntries.end() ? startOf(actor, value) : baseOf(actor, found->second, value);
    }

    double ActorValues::permanent(FormId actor, int value) const
    {
        const std::lock_guard lock(mMutex);
        return shown(value, permanentOf(actor, value));
    }

    double ActorValues::modifier(FormId actor, int value) const
    {
        const std::lock_guard lock(mMutex);
        const auto found = mEntries.find({ actor, value });
        return found == mEntries.end() ? 0.0 : found->second.mModifier;
    }

    double ActorValues::current(FormId actor, int value) const
    {
        const std::lock_guard lock(mMutex);
        return currentOf(actor, value);
    }

    double ActorValues::unclamped(FormId actor, int value) const
    {
        const std::lock_guard lock(mMutex);
        const auto found = mEntries.find({ actor, value });
        if (found == mEntries.end())
            return startOf(actor, value);
        return baseOf(actor, found->second, value) + found->second.mModifier - found->second.mDamage;
    }

    void ActorValues::setBase(FormId actor, int value, double amount)
    {
        if (actor == 0 || !isValid(value))
            return;
        const std::lock_guard lock(mMutex);
        mEntries[{ actor, value }].mBase = bounded(amount);
        if (mChangeListener)
            mChangeListener(actor);
    }

    bool ActorValues::hasBase(FormId actor, int value) const
    {
        const std::lock_guard lock(mMutex);
        const auto found = mEntries.find({ actor, value });
        return found != mEntries.end() && found->second.mBase.has_value();
    }

    void ActorValues::resetBase(FormId actor, int value)
    {
        const std::lock_guard lock(mMutex);
        const auto found = mEntries.find({ actor, value });
        if (found != mEntries.end())
            found->second.mBase.reset();
        if (mChangeListener)
            mChangeListener(actor);
    }

    void ActorValues::addBase(FormId actor, int value, double amount, double minimum)
    {
        if (actor == 0 || !isValid(value))
            return;
        const std::lock_guard lock(mMutex);
        Entry& entry = mEntries[{ actor, value }];
        entry.mBase = bounded(std::max(baseOf(actor, entry, value) + bounded(amount), minimum));
        if (mChangeListener)
            mChangeListener(actor);
    }

    void ActorValues::modify(FormId actor, int value, double amount)
    {
        if (actor == 0 || !isValid(value))
            return;
        const std::lock_guard lock(mMutex);
        Entry& entry = mEntries[{ actor, value }];
        entry.mModifier = bounded(entry.mModifier + bounded(amount));
        if (mChangeListener)
            mChangeListener(actor);
    }

    void ActorValues::setCurrent(FormId actor, int value, double amount)
    {
        if (actor == 0 || !isValid(value))
            return;
        const std::lock_guard lock(mMutex);
        Entry& entry = mEntries[{ actor, value }];
        // The base stays: the permanent modifier moves by what the current value is short of the amount
        entry.mModifier = bounded(bounded(amount) - baseOf(actor, entry, value) + entry.mDamage);
        if (mChangeListener)
            mChangeListener(actor);
    }

    void ActorValues::damage(FormId actor, int value, double amount)
    {
        if (actor == 0 || !isValid(value))
            return;
        // NV 0x8811E0 to 0x881243: damage to the fatigue stops at the floor, and does nothing to fatigue at it or below
        const std::optional<double> floor
            = value == ActorValue::fatigue && amount > 0 && mRecords != nullptr ? mRecords->minFatigue() : std::nullopt;
        const std::lock_guard lock(mMutex);
        if (floor)
        {
            const double current = currentOf(actor, value);
            if (current <= *floor)
                return;
            amount = std::min(amount, current - *floor);
        }
        Entry& entry = mEntries[{ actor, value }];
        // Damage is never below nothing: a negative amount takes damage back, up to what there is. The values that grow
        // with damage keep it the other way round (FalloutNV.exe 0x92CF88: mode 1 of 0x937810, a sum of at least 0
        // added to the value), so their mDamage is never above nothing
        if (growsWithDamage(value))
            entry.mDamage = std::min(bounded(entry.mDamage - bounded(amount)), 0.0);
        else
        {
            // The conditions of the head and limbs (flag 0x20) lose no more than their base less the damage they hold
            // (0x66EEA0: the base, slot 1, plus the damage list of the process, 0x8B0D70)
            const double left = baseOf(actor, entry, value) - entry.mDamage;
            if (value >= ActorValue::firstCondition && value <= ActorValue::lastCondition && amount > 0
                && left < amount)
                amount = left;
            entry.mDamage = std::max(bounded(entry.mDamage + bounded(amount)), 0.0);
        }
        if (mChangeListener)
            mChangeListener(actor);
    }

    void ActorValues::restore(FormId actor, int value, double amount)
    {
        if (actor == 0 || !isValid(value))
            return;
        const std::lock_guard lock(mMutex);
        const auto found = mEntries.find({ actor, value });
        if (found == mEntries.end())
            return;
        Entry& entry = found->second;
        // 0x88B740: a value that grows with damage loses a positive amount down to no damage; a negative one does
        // nothing, as for the others
        if (growsWithDamage(value))
            entry.mDamage = amount > 0 ? std::min(entry.mDamage + bounded(amount), 0.0) : entry.mDamage;
        else
            entry.mDamage = std::max(entry.mDamage - bounded(amount), 0.0);
        if (mChangeListener)
            mChangeListener(actor);
    }

    void ActorValues::heal(FormId actor, int value)
    {
        if (actor == 0 || !isValid(value))
            return;
        const std::lock_guard lock(mMutex);
        const auto found = mEntries.find({ actor, value });
        if (found == mEntries.end())
            return;
        Entry& entry = found->second;
        entry.mDamage = 0;
        // A value that a script took away altogether (forced to nothing, or a modifier as large as the base) comes
        // back to the base
        if (baseOf(actor, entry, value) + entry.mModifier <= 0)
            entry.mModifier = 0;
        if (mChangeListener)
            mChangeListener(actor);
    }

    double ActorValues::initial(FormId actor, int value) const
    {
        const std::lock_guard lock(mMutex);
        return startOf(actor, value);
    }

    void ActorValues::clearActor(FormId actor, bool keepDamage)
    {
        const std::lock_guard lock(mMutex);
        for (auto it = mEntries.lower_bound({ actor, std::numeric_limits<int>::min() });
             it != mEntries.end() && it->first.first == actor; ++it)
        {
            it->second.mBase.reset();
            it->second.mModifier = 0;
            if (!keepDamage)
                it->second.mDamage = 0;
        }
    }

    std::optional<int> ActorValues::levelOf(FormId actor, int playerLevel) const
    {
        int level = 0;
        if (mRecords != nullptr && actor != 0 && mRecords->levelOf(actor, playerLevel, level))
            return level;
        return std::nullopt;
    }

    void addActorValueCommands(
        Interpreter& interpreter, ActorValues& values, ActorState& actors, PlayerProgress& progress)
    {
        // The karma and the experience of the player are the ones the story rewards, which PlayerProgress keeps
        const auto isPlayersProgress = [](const CallContext& call, int value) {
            return call.mReference == call.mHost.player()
                && (value == ActorValue::karma || value == ActorValue::experience);
        };
        const auto progressValue
            = [&progress](int value) { return value == ActorValue::karma ? progress.karma() : progress.experience(); };
        // What the actor value is now. A death does not touch the health: the current value has no test of life
        // (0x8805F0), and the death routine 0x89D900 and KillActor write no health: a full health stays full
        const auto currentOf = [&values, isPlayersProgress, progressValue](const CallContext& call, int value) {
            if (isPlayersProgress(call, value))
                return static_cast<double>(progressValue(value));
            return values.current(call.mReference, value);
        };

        // A change to the health is ordered against the blows, deaths and revivals that check it
        const auto healthGuard = [&actors](int value) {
            return value == ActorValue::health ? actors.holdTransitions() : std::unique_lock<std::recursive_mutex>();
        };
        // A health that a command sets below a point kills as damage does (rule D1: the executables kill below 1.0,
        // whatever lowered it), unless the character is one that falls (an essential one)
        // The death routine 0x89D900 leaves alone a child that is not the player (0x89D961-0x89D985)
        const auto healthChanged = [&values, &actors](CallContext& call, int value) {
            if (value == ActorValue::health && !actors.isDead(call.mReference)
                && outOfHealth(values.current(call.mReference, value)) && !actors.falls(call.mReference)
                && !(values.isChild(call.mReference) && call.mReference != call.mHost.player()))
                actors.setDead(call.mReference, true);
        };

        interpreter.setHandler("GetActorValue", [&values, isPlayersProgress, progressValue](CallContext& call) {
            const int value = intArgument(call, 0);
            if (call.mReference == 0 || !ActorValues::isValid(value))
                return 0.0;
            // A disabled actor reads the integer of its record (0x59C533-0x59C582), one with no process its base as a
            // whole number (0x8805FC, 0x880644-0x880657); the value of the process is a float (0x59C55D)
            if (values.isDisabled(call.mReference))
                return std::trunc(values.initial(call.mReference, value));
            if (!values.hasProcess(call.mReference))
                return std::floor(values.base(call.mReference, value));
            if (isPlayersProgress(call, value))
                return static_cast<double>(progressValue(value));
            return static_cast<double>(static_cast<float>(values.unclamped(call.mReference, value)));
        });
        interpreter.setHandler("GetBaseActorValue", [&values, isPlayersProgress, progressValue](CallContext& call) {
            const int value = intArgument(call, 0);
            if (call.mReference == 0 || !ActorValues::isValid(value))
                return 0.0;
            // The base as a whole number (0x59c619-0x59c62f)
            return isPlayersProgress(call, value) ? static_cast<double>(progressValue(value))
                                                  : std::floor(values.base(call.mReference, value));
        });
        interpreter.setHandler(
            "GetPermanentActorValue", [&values, isPlayersProgress, progressValue](CallContext& call) {
                const int value = intArgument(call, 0);
                if (call.mReference == 0 || !ActorValues::isValid(value))
                    return 0.0;
                return isPlayersProgress(call, value) ? static_cast<double>(progressValue(value))
                                                      : values.permanent(call.mReference, value);
            });
        interpreter.setHandler("SetActorValue", [&values, healthGuard, healthChanged](CallContext& call) {
            const int value = intArgument(call, 0);
            if (call.mReference == 0 || !ActorValues::isValid(value) || scriptCannotWrite(value))
                return 0.0;
            const auto guard = healthGuard(value);
            // The value is an Integer parameter (truncated, 0x5bdcd0); 0x880700 clamps the AI values to their choices
            double amount = whole(argument(call, 1));
            if (const std::optional<int> choices = aiValueChoices(value))
                amount = amount < 0 ? 0.0 : std::min(amount, *choices - 1.0);
            values.setBase(call.mReference, value, amount);
            healthChanged(call, value);
            return 0.0;
        });
        // ModActorValue 0x880c60 and ForceActorValue 0x880e00 leave the AI values alone (0x880ca1, 0x880e51)
        interpreter.setHandler("ModActorValue", [&values, healthGuard, healthChanged](CallContext& call) {
            const int value = intArgument(call, 0);
            if (call.mReference == 0 || !ActorValues::isValid(value) || scriptCannotWrite(value)
                || aiValueChoices(value))
                return 0.0;
            const int amount = whole(argument(call, 1));
            // A creature without a collision object on its model takes no loss of fatigue (0x880C79-0x880C9C)
            if (value == ActorValue::fatigue && amount < 0 && !values.takesFatigueLoss(call.mReference))
                return 0.0;
            const auto guard = healthGuard(value);
            values.modify(call.mReference, value, amount);
            // Only a loss of health asks whether the actor dies (0x880D2F)
            if (amount < 0)
                healthChanged(call, value);
            return 0.0;
        });
        interpreter.setHandler("ForceActorValue", [&values, healthGuard, healthChanged](CallContext& call) {
            const int value = intArgument(call, 0);
            if (call.mReference == 0 || !ActorValues::isValid(value) || scriptCannotWrite(value)
                || aiValueChoices(value))
                return 0.0;
            const double target = whole(argument(call, 1));
            // The change goes on (0x5BE23E: new minus current), and a fall of fatigue stops as in ModActorValue
            // (0x880E09-0x880E36)
            if (value == ActorValue::fatigue && target - values.current(call.mReference, value) < 0
                && !values.takesFatigueLoss(call.mReference))
                return 0.0;
            const auto guard = healthGuard(value);
            values.setCurrent(call.mReference, value, target);
            healthChanged(call, value);
            return 0.0;
        });
        // A negative amount damages as much as a positive one (0x5be015 fabs, 0x5be01d fchs); the AI values take
        // no damage (0x88117f)
        interpreter.setHandler("DamageActorValue", [&values, &actors, healthChanged](CallContext& call) {
            const int value = intArgument(call, 0);
            if (call.mReference == 0 || !ActorValues::isValid(value) || scriptCannotWrite(value)
                || aiValueChoices(value))
                return 0.0;
            // The values with flag 0x200 (RadiationRads, the needs) take the amount with its sign (0x5be00c), which
            // raises them (ActorValues::damage)
            double amount
                = growsWithDamage(value) ? argument(call, 1) : std::fabs(static_cast<float>(argument(call, 1)));
            // The damage goes on as a negative change, which a creature without a collision object does not take
            // (0x881139-0x881166)
            if (value == ActorValue::fatigue && amount > 0 && !values.takesFatigueLoss(call.mReference))
                return 0.0;
            if (value != ActorValue::health)
            {
                values.damage(call.mReference, value, amount);
                return 0.0;
            }
            // No blow comes between the damage to the health and the death or fall that follows
            const auto transitions = actors.holdTransitions();
            // The health of a child takes no damage: only the reaction 0x898650 runs (0x5BDFAF-0x5BDFE9), whose death
            // routine passes over any child but the player
            if (!values.isChild(call.mReference))
                values.damage(call.mReference, value, amount);
            healthChanged(call, value);
            return 0.0;
        });
        // A negative amount restores as much as a positive one (0x5be121-0x5be13c); restoring stops at no damage
        // (the damage list 0x937810, mode 0)
        interpreter.setHandler("RestoreActorValue", [&values, healthGuard](CallContext& call) {
            const int value = intArgument(call, 0);
            if (call.mReference != 0 && ActorValues::isValid(value) && !scriptCannotWrite(value))
            {
                const auto guard = healthGuard(value);
                values.restore(call.mReference, value,
                    growsWithDamage(value) ? argument(call, 1) : std::fabs(static_cast<float>(argument(call, 1))));
            }
            return 0.0;
        });

        // The current health over the base health taken as a whole number, 1 when that is 0 (0x893590); the exe
        // neither clamps it nor looks at death
        interpreter.setHandler("GetHealthPercentage", [&values, currentOf](CallContext& call) {
            if (call.mReference == 0)
                return 0.0;
            const double base = std::floor(values.base(call.mReference, ActorValue::health));
            const double share = base == 0 ? 1.0 : currentOf(call, ActorValue::health) / base;
            return static_cast<double>(static_cast<float>(share));
        });
        // The health is restored by what it lacks of the permanent value, and each of the seven conditions of the head
        // and limbs by 999 (0x5c6b60: 0x5c6be3, then 0x19-0x1F at 0x5c6bf7-0x5c6c6f with 999.0 at 0x103b2d0)
        interpreter.setHandler("ResetHealth", [&values, &actors](CallContext& call) {
            if (call.mReference == 0)
                return 0.0;
            const auto transitions = actors.holdTransitions();
            values.restore(call.mReference, ActorValue::health,
                values.permanent(call.mReference, ActorValue::health)
                    - values.current(call.mReference, ActorValue::health));
            for (int condition = ActorValue::firstCondition; condition <= ActorValue::lastCondition; ++condition)
                values.restore(call.mReference, condition, 999);
            return 0.0;
        });
        // 0x89F780 with the argument 1 (0x5BE660 `cmp [arg], 1; sete`) and the 3D loaded: the health goes to the base
        // as a whole number through the damage path (0x89F861-0x89F8C5). Otherwise every value set, every modifier and,
        // but for the player, the damage of the actor are forgotten (0x89F944-0x89FA2A).
        interpreter.setHandler("ResurrectActor", [&values, &actors, healthChanged](CallContext& call) {
            if (call.mReference == 0)
                return 0.0;
            // Alive again and with its health back in one step: no blow comes in between
            const auto transitions = actors.holdTransitions();
            values.resurrectBody(call.mReference);
            actors.revive(call.mReference);
            if (intArgument(call, 0) == 1 && values.has3D(call.mReference))
            {
                const double change = std::floor(values.base(call.mReference, ActorValue::health))
                    - values.current(call.mReference, ActorValue::health);
                if (change >= 0)
                    values.restore(call.mReference, ActorValue::health, change);
                else
                {
                    values.damage(call.mReference, ActorValue::health, -change);
                    healthChanged(call, ActorValue::health);
                }
            }
            else
            {
                const bool player = call.mReference == call.mHost.player();
                values.clearActor(call.mReference, player);
                // 0x89FA54: the player keeps its process
                if (!player)
                    values.resurrectProcess(call.mReference, values.has3D(call.mReference));
            }
            return 0.0;
        });
        // The level of the player follows its experience; that of anyone else is the one its record gives (the level of
        // the player times a share of it, for most of the characters that scale)
        interpreter.setHandler("GetLevel", [&values, &progress](CallContext& call) {
            if (call.mReference == 0)
                return 0.0;
            if (call.mReference == call.mHost.player())
                return static_cast<double>(progress.level());
            const std::optional<int> level = values.levelOf(call.mReference, progress.level());
            return level ? static_cast<double>(*level) : 0.0;
        });
    }
}
