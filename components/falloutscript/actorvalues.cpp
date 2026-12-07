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
        const std::optional<double> floor = value == ActorValue::fatigue && amount > 0 && mRecords != nullptr
            ? mRecords->fatigueFloor()
            : std::nullopt;
        const std::lock_guard lock(mMutex);
        if (floor)
        {
            const double current = currentOf(actor, value);
            if (current <= *floor)
                return;
            amount = std::min(amount, current - *floor);
        }
        Entry& entry = mEntries[{ actor, value }];
        // Damage is never below nothing: a negative amount takes damage back, up to what there is
        entry.mDamage = std::max(bounded(entry.mDamage + bounded(amount)), 0.0);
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
        const auto rewardProgress = [&progress](int value, int amount) {
            if (value == ActorValue::karma)
                progress.rewardKarma(amount);
            else
                progress.rewardExperience(amount);
        };
        // What the actor value is now, for a character that is dead its health is none
        const auto currentOf = [&values, &actors, isPlayersProgress, progressValue](
                                   const CallContext& call, int value) {
            if (isPlayersProgress(call, value))
                return static_cast<double>(progressValue(value));
            const double current = values.current(call.mReference, value);
            return value == ActorValue::health && actors.isDead(call.mReference) ? std::min(current, 0.0) : current;
        };

        // A change to the health is ordered against the blows, deaths and revivals that check it
        const auto healthGuard = [&actors](int value) {
            return value == ActorValue::health ? actors.holdTransitions() : std::unique_lock<std::recursive_mutex>();
        };
        // A health that a command sets below a point kills as damage does (rule D1: the executables kill below 1.0,
        // whatever lowered it), unless the character is one that falls (an essential one)
        const auto healthChanged = [&values, &actors](CallContext& call, int value) {
            if (value == ActorValue::health && !actors.isDead(call.mReference)
                && outOfHealth(values.current(call.mReference, value)) && !actors.falls(call.mReference))
                actors.setDead(call.mReference, true);
        };

        interpreter.setHandler("GetActorValue", [currentOf](CallContext& call) {
            const int value = intArgument(call, 0);
            return call.mReference != 0 && ActorValues::isValid(value) ? currentOf(call, value) : 0.0;
        });
        interpreter.setHandler("GetBaseActorValue", [&values, isPlayersProgress, progressValue](CallContext& call) {
            const int value = intArgument(call, 0);
            if (call.mReference == 0 || !ActorValues::isValid(value))
                return 0.0;
            return isPlayersProgress(call, value) ? static_cast<double>(progressValue(value))
                                                  : values.base(call.mReference, value);
        });
        interpreter.setHandler(
            "GetPermanentActorValue", [&values, isPlayersProgress, progressValue](CallContext& call) {
                const int value = intArgument(call, 0);
                if (call.mReference == 0 || !ActorValues::isValid(value))
                    return 0.0;
                return isPlayersProgress(call, value) ? static_cast<double>(progressValue(value))
                                                      : values.permanent(call.mReference, value);
            });
        interpreter.setHandler("SetActorValue",
            [&values, isPlayersProgress, progressValue, rewardProgress, healthGuard, healthChanged](CallContext& call) {
                const int value = intArgument(call, 0);
                if (call.mReference == 0 || !ActorValues::isValid(value))
                    return 0.0;
                const auto guard = healthGuard(value);
                if (isPlayersProgress(call, value))
                    rewardProgress(value, whole(argument(call, 1) - progressValue(value)));
                else
                    values.setBase(call.mReference, value, argument(call, 1));
                healthChanged(call, value);
                return 0.0;
            });
        interpreter.setHandler("ModActorValue",
            [&values, isPlayersProgress, rewardProgress, healthGuard, healthChanged](CallContext& call) {
                const int value = intArgument(call, 0);
                if (call.mReference == 0 || !ActorValues::isValid(value))
                    return 0.0;
                const auto guard = healthGuard(value);
                if (isPlayersProgress(call, value))
                    rewardProgress(value, whole(argument(call, 1)));
                else
                    values.modify(call.mReference, value, argument(call, 1));
                healthChanged(call, value);
                return 0.0;
            });
        interpreter.setHandler("ForceActorValue",
            [&values, isPlayersProgress, progressValue, rewardProgress, healthGuard, healthChanged](CallContext& call) {
                const int value = intArgument(call, 0);
                if (call.mReference == 0 || !ActorValues::isValid(value))
                    return 0.0;
                const auto guard = healthGuard(value);
                if (isPlayersProgress(call, value))
                    rewardProgress(value, whole(argument(call, 1) - progressValue(value)));
                else
                    values.setCurrent(call.mReference, value, argument(call, 1));
                healthChanged(call, value);
                return 0.0;
            });
        interpreter.setHandler(
            "DamageActorValue", [&values, &actors, isPlayersProgress, rewardProgress](CallContext& call) {
                const int value = intArgument(call, 0);
                if (call.mReference == 0 || !ActorValues::isValid(value))
                    return 0.0;
                if (isPlayersProgress(call, value))
                {
                    rewardProgress(value, -whole(argument(call, 1)));
                    return 0.0;
                }
                if (value != ActorValue::health)
                {
                    values.damage(call.mReference, value, argument(call, 1));
                    return 0.0;
                }
                // No blow comes between the damage to the health and the death or fall that follows
                const auto transitions = actors.holdTransitions();
                values.damage(call.mReference, value, argument(call, 1));
                // A character with no health left is dead, unless it is one that falls (an essential one)
                if (outOfHealth(values.current(call.mReference, value)) && !actors.falls(call.mReference))
                    actors.setDead(call.mReference, true);
                return 0.0;
            });
        interpreter.setHandler("RestoreActorValue", [&values, isPlayersProgress, healthGuard](CallContext& call) {
            const int value = intArgument(call, 0);
            // Nothing is damaged in what the story rewards, so there is nothing to take back
            if (call.mReference != 0 && ActorValues::isValid(value) && !isPlayersProgress(call, value))
            {
                const auto guard = healthGuard(value);
                values.restore(call.mReference, value, argument(call, 1));
            }
            return 0.0;
        });

        // The share of its health that a character that lives has left: damage lowers it, and a character with
        // no health at all (or none to begin with) has none
        interpreter.setHandler("GetHealthPercentage", [&values, &actors](CallContext& call) {
            if (call.mReference == 0 || actors.isDead(call.mReference))
                return 0.0;
            const double most = values.permanent(call.mReference, ActorValue::health);
            if (most <= 0)
                return 0.0;
            return std::clamp(values.current(call.mReference, ActorValue::health) / most, 0.0, 1.0);
        });
        // The health of the character is all there is again; a character that is dead stays so (ResurrectActor)
        interpreter.setHandler("ResetHealth", [&values, &actors](CallContext& call) {
            if (call.mReference != 0)
            {
                const auto transitions = actors.holdTransitions();
                values.heal(call.mReference, ActorValue::health);
            }
            return 0.0;
        });
        interpreter.setHandler("ResurrectActor", [&values, &actors](CallContext& call) {
            // Alive again and with its health back in one step: no blow comes in between
            const auto transitions = actors.holdTransitions();
            actors.revive(call.mReference);
            values.heal(call.mReference, ActorValue::health);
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
