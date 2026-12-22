#ifndef OPENFALLOUT_COMPONENTS_FALLOUTSCRIPT_TEAMMATEBARKS_H
#define OPENFALLOUT_COMPONENTS_FALLOUTSCRIPT_TEAMMATEBARKS_H

#include <array>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <string_view>
#include <utility>

#include "script.hpp"

namespace FalloutScript
{
    /// What the player's teammates call out in New Vegas and how often (FalloutNV.exe 0x8D5CB0; Fallout 3 has none).
    /// The numbers are those of the executable. It can be used from any thread.
    class TeammateBarks
    {
    public:
        enum class Kind
        {
            KnockedOut,
            KnockedBack,
            Crippled,
            Down,
            HealthHalf,
            HealthQuarter,
            CrippledAgain,
            NoAmmo,
            WeaponBroke,
            WeaponIneffective,
            UsedDoctorBag,
            Wake,
            FollowersStealthing,
            Regenerating,
        };

        struct Rule
        {
            /// The editor id of the topic that is said, empty for none (0x8D5910)
            std::string_view mTopic;
            /// 0x8D5750
            int mPriority;
            /// How long the teammate does not call it out again, in milliseconds (0x8D5830)
            std::int64_t mCooldown;
        };

        static const Rule& rule(Kind kind)
        {
            static constexpr std::array<Rule, 14> rules{ {
                { "KOed", 80, 1500 },
                { "KnockedBack", 80, 1500 },
                { "Crippled", 40, 500 },
                { "", 100, 500 },
                { "HealthHalf", 50, 180000 },
                { "HealthQuarter", 60, 120000 },
                { "Crippled", 10, 180000 },
                { "NoAmmo", 70, 1000 },
                { "WeaponBroke", 70, 1000 },
                { "WeaponIneffective", 30, 60000 },
                { "UsedDoctorBag", 20, 1000 },
                { "Wake", 90, 500 },
                { "FollowersStealthing", 15, 20000 },
                { "Regenerating", 5, 3000 },
            } };
            return rules[static_cast<std::size_t>(kind)];
        }

        /// Whether the teammate says it at that time (milliseconds of the clock). For 1.8 seconds after a call another
        /// one that matters no more is not said, but counts as made (0x8D5D1B-0x8D5E20).
        bool call(FormId actor, Kind kind, std::int64_t now)
        {
            const std::lock_guard lock(mMutex);
            std::map<Kind, std::int64_t>& calls = mCalls[actor];
            if (const auto same = calls.find(kind); same != calls.end() && same->second + rule(kind).mCooldown > now)
                return false;
            constexpr std::int64_t quiet = 1800;
            bool said = true;
            for (const auto& [earlier, time] : calls)
                if (rule(earlier).mPriority >= rule(kind).mPriority && time + quiet > now)
                    said = false;
            calls[kind] = now;
            return said;
        }

        /// What the loss of health calls for (0x898650): a quarter or less, half or less, nothing when it did not fall
        /// since the last time this was asked
        std::optional<Kind> healthCall(FormId actor, double current, double maximum)
        {
            const std::lock_guard lock(mMutex);
            const auto [last, first] = mHealth.try_emplace(actor, current);
            const bool fell = !first && current < last->second;
            last->second = current;
            const double ratio = maximum == 0 ? 1.0 : current / maximum;
            if (!fell || ratio > 0.5)
                return std::nullopt;
            return ratio <= 0.25 ? Kind::HealthQuarter : Kind::HealthHalf;
        }

        void clear()
        {
            const std::lock_guard lock(mMutex);
            mCalls.clear();
            mHealth.clear();
        }

    private:
        std::mutex mMutex;
        std::map<FormId, std::map<Kind, std::int64_t>> mCalls;
        std::map<FormId, double> mHealth;
    };
}

#endif
