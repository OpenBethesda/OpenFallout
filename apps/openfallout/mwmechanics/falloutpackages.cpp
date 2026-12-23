#include "falloutpackages.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <initializer_list>
#include <limits>
#include <utility>

#include <osg/Math>

#include <components/misc/mathutil.hpp>

namespace OFMechanics
{
    namespace
    {
        // A number from 0 up to but not including 1 from the dice
        float unit(ESM4::LevelledRandom& random)
        {
            constexpr std::size_t steps = 1 << 24;
            return static_cast<float>(random.below(steps)) / static_cast<float>(steps);
        }
    }

    float falloutGoalRadius(std::int32_t locationRadius, ESM4::PackageBehaviour behaviour)
    {
        if (behaviour == ESM4::PackageBehaviour::Use)
            return falloutSmallestArrival;
        if (behaviour == ESM4::PackageBehaviour::Roam)
            return locationRadius <= 0
                ? falloutDefaultRoam
                : std::clamp(static_cast<float>(locationRadius), falloutSmallestRoam, falloutLargestRoam);
        return std::clamp(
            static_cast<float>(std::max(locationRadius, 0)), falloutSmallestArrival, falloutLargestArrival);
    }

    int falloutTravelRadius(
        std::int32_t locationRadius, const FalloutTravelTarget& target, std::int32_t minimum, bool& plain)
    {
        using Kind = FalloutTravelTarget::Kind;
        plain = false;
        int r = locationRadius;
        if (r == 0) // 0x676B1F
        {
            switch (target.mKind)
            {
                case Kind::Marker:
                case Kind::Furniture:
                    r = 20; // 0x676BB8
                    plain = true;
                    break;
                case Kind::Actor:
                    if (target.mAsleep)
                    {
                        r = 90; // 0x676C1A
                        plain = true;
                    }
                    else
                        r = static_cast<int>(target.mHalfSize) + 20; // 0x676C37 to 0x676C47
                    break;
                case Kind::Other:
                    r = std::max(static_cast<int>(target.mHalfSize) + (target.mNoMargin ? 0 : 20), 0); // 0x676C8C
                    break;
                case Kind::None:
                    break;
            }
        }
        // 0x676CD2 to 0x676D02: a marker with a radius of its own of up to 20 takes no slack either
        if (target.mKind == Kind::Marker && locationRadius >= 0 && locationRadius <= 20)
            plain = true;
        if (r == 0)
            r = minimum; // 0x676D06 to 0x676D18
        return r;
    }

    bool falloutTravelDone(const osg::Vec3f& feet, float height, const osg::Vec3f& place, float radius, bool plain,
        float bodyRadius, bool lying)
    {
        osg::Vec3f d = feet - place; // 0x8B2FD0
        const float h = height == 0.f ? 128.f : height; // 0x8B3001 to 0x8B3017
        if (feet.z() - 30.f < place.z() && place.z() < feet.z() + h + 30.f) // 0x8B3038 to 0x8B305B
            d.z() = 0.f;
        if (!plain)
            radius += std::max(bodyRadius * (lying ? 2.f : 1.f), 32.f); // 0x8B3086 to 0x8B30CA
        return d.length2() <= radius * radius; // 0x4B5470
    }

    int falloutChooseCandidate(
        const std::vector<FalloutCandidate>& candidates, const osg::Vec3f& center, float radius, const osg::Vec3f& from)
    {
        int chosen = -1;
        float nearest = std::numeric_limits<float>::max();
        for (std::size_t i = 0; i < candidates.size(); ++i)
        {
            const FalloutCandidate& candidate = candidates[i];
            if (candidate.mFree <= 0)
                continue;
            if (radius > 0.f
                && (osg::Vec2f(candidate.mOrigin.x(), candidate.mOrigin.y()) - osg::Vec2f(center.x(), center.y()))
                        .length()
                    > radius)
                continue;
            const float away = (candidate.mPlace - from).length();
            if (away < nearest)
            {
                nearest = away;
                chosen = static_cast<int>(i);
            }
        }
        return chosen;
    }

    float falloutEscortWait(std::int32_t packageDistance)
    {
        return std::max(2.f * falloutFollowDistance(packageDistance), falloutSmallestEscortWait);
    }

    bool falloutEscortMoves(float away, float wait, bool moving)
    {
        return moving ? away <= wait + falloutFollowSlack : away <= wait;
    }

    void PlayerMove::begin(std::vector<PlayerFollower> followers, PlayerMoveKind kind)
    {
        mArrival = { std::move(followers), kind };
        mEnded = false;
    }

    std::optional<PlayerMove::Arrival> PlayerMove::take()
    {
        if (!mEnded)
            return std::nullopt;
        mEnded = false;
        return std::exchange(mArrival, {});
    }

    osg::Vec3f falloutRoamPoint(const FalloutGoal& goal, ESM4::LevelledRandom& random)
    {
        // The square root makes the points as likely near the edge, where there is more room, as near the center
        const float distance = goal.mRadius * std::sqrt(unit(random));
        const float angle = 2.f * osg::PIf * unit(random);
        return goal.mCenter + osg::Vec3f(std::sin(angle) * distance, std::cos(angle) * distance, 0.f);
    }

    float falloutRoamPause(ESM4::LevelledRandom& random)
    {
        constexpr float shortest = 3.f;
        constexpr float longest = 12.f;
        return shortest + (longest - shortest) * unit(random);
    }

    bool falloutFollowTravels(bool hasLocation2, std::int32_t kind, std::uint32_t location)
    {
        return hasLocation2 && (kind == 6 || ((kind == 0 || kind == 4 || kind == 5) && location != 0));
    }

    float falloutFollowDistance(std::int32_t packageDistance)
    {
        return falloutScriptFollowDistance(static_cast<float>(packageDistance));
    }

    float falloutScriptFollowDistance(float distance)
    {
        // The comparison is false for a number that is not one
        if (!(distance > 0.f))
            return falloutDefaultFollow;
        return std::clamp(distance, falloutSmallestFollow, falloutLargestFollow);
    }

    float falloutTalkDistance(std::int32_t packageDistance)
    {
        if (packageDistance <= 0)
            return falloutDefaultTalk;
        return std::clamp(static_cast<float>(packageDistance), falloutSmallestTalk, falloutLargestTalk);
    }

    bool falloutFollowMoves(float away, float distance, bool walking)
    {
        return away > (walking ? distance : distance + falloutFollowSlack);
    }

    bool falloutFollowRuns(float away, float distance)
    {
        return away > distance + falloutFollowRunBeyond;
    }

    int falloutFirstPlugin(const std::vector<std::string>& contentFiles)
    {
        for (std::size_t i = 0; i < contentFiles.size(); ++i)
        {
            const std::string& name = contentFiles[i];
            const std::size_t dot = name.rfind('.');
            if (dot == std::string::npos)
                continue;
            std::string extension = name.substr(dot + 1);
            std::transform(extension.begin(), extension.end(), extension.begin(),
                [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (extension == "esm" || extension == "esp" || extension == "esl")
                return static_cast<int>(i);
        }
        return -1;
    }

    ESM4::PackageClock falloutClock(float hour, int daysPassed)
    {
        ESM4::PackageClock clock;
        clock.mHour = std::clamp(hour, 0.f, 24.f);
        clock.mDayOfWeek = ((daysPassed + 1) % 7 + 7) % 7;
        return clock;
    }

    float falloutTurnToward(float angle, float target, float change)
    {
        const float difference = static_cast<float>(Misc::normalizeAngle(static_cast<double>(target) - angle));
        if (std::abs(difference) <= change)
            return static_cast<float>(Misc::normalizeAngle(target));
        return static_cast<float>(Misc::normalizeAngle(angle + std::copysign(change, difference)));
    }

    osg::Vec3f falloutControlVelocity(float heading, float forward, float side, float speed)
    {
        const osg::Vec2f input(std::clamp(side, -1.f, 1.f), std::clamp(forward, -1.f, 1.f));
        const float amount = std::min(1.f, input.length());
        if (amount < 1e-3f || speed <= 0.f)
            return osg::Vec3f();
        const osg::Vec3f ahead(std::sin(heading), std::cos(heading), 0.f);
        const osg::Vec3f right(std::cos(heading), -std::sin(heading), 0.f);
        osg::Vec3f way = ahead * input.y() + right * input.x();
        way.normalize();
        return way * (speed * amount);
    }

    bool falloutObjectTypeMatches(const FalloutObjectFacts& facts, std::uint32_t code)
    {
        // the rows of the byte table 0x67A130 by form type (asm 0x679E00..0x67A0D5)
        const auto any = [code](std::initializer_list<std::uint32_t> codes) {
            for (const std::uint32_t c : codes)
                if (c == code)
                    return true;
            return false;
        };
        if (code == 0)
            return false;
        switch (facts.mFormType)
        {
            case 0x15: // ACTI
                return code == 1;
            case 0x18: // ARMO
                return any({ 2, 0x13, 0x14 });
            case 0x19: // BOOK
                return code == 3;
            case 0x1A: // CLOT
                return any({ 4, 0x14 });
            case 0x1B: // CONT
                return code == 5;
            case 0x1C: // DOOR
                return code == 6;
            case 0x1D: // INGR
                return code == 7 || (code == 0x12 && facts.mFood);
            case 0x2F: // ALCH
                return code == 0x11 || (code == 0x12 && facts.mFood);
            case 0x1E: // LIGH
                return code == 8;
            case 0x1F: // MISC
            case 0x32:
            case 0x67:
            case 0x6C:
            case 0x73:
            case 0x74:
                return code == 9;
            case 0x26: // FLOR
                return code == 10;
            case 0x27: // FURN
                return code == 11;
            case 0x28: // WEAP: 0x6450C0 is the types 0..2, 0x4C0C30 the types 3..13
                return any({ 0xC, 0x13, 0x14 }) || (code == 0x16 && facts.mWeaponType <= 2)
                    || (code == 0x17 && facts.mWeaponType >= 3 && facts.mWeaponType <= 13);
            case 0x29: // AMMO
                return any({ 0xD, 0x13, 0x14 });
            case 0x2A: // NPC_
                return any({ 0xE, 0x1C });
            case 0x2B: // CREA
                return any({ 0xF, 0x1C });
            case 0x2E: // KEYM
                return code == 0x10;
            case 0x14: // SPEL: 0x406090 range Self, 0x405FE0 Touch, 0x405F30 Target (0x84E3A0, 0x405E40)
                return code == 0x18 || (code == 0x19 && (facts.mEffectRanges & 4) != 0)
                    || (code == 0x1A && (facts.mEffectRanges & 2) != 0)
                    || (code == 0x1B && (facts.mEffectRanges & 1) != 0);
            default:
                return false;
        }
    }
}
