#include "grabrules.hpp"

#include <algorithm>

namespace FalloutScript::Grab
{
    Refusal refusal(const Candidate& candidate, const Settings& settings)
    {
        if (!candidate.mFound)
            return Refusal::Nothing;
        if (candidate.mAshPile)
            return Refusal::AshPile;
        if (!candidate.mHas3D)
            return Refusal::No3D;
        if (!candidate.mHasBody)
            return Refusal::NoBody;
        // 0x95F8A4: `fcompp` and `jp`, so a mass equal to the setting is taken
        if (candidate.mMass > settings.mMaxWeightWalking)
            return Refusal::TooHeavy;
        // 0x8844F0 with 0: life states 1, 2 and 6 (0x884527 to 0x884544)
        if (!settings.mGrabTheLiving && candidate.mActor && candidate.mLifeState != 1 && candidate.mLifeState != 2
            && candidate.mLifeState != 6)
            return Refusal::Living;
        if (candidate.mHeldGrenade)
            return Refusal::Grenade;
        if (!candidate.mInCell)
            return Refusal::NoCell;
        if (!candidate.mDynamic)
            return Refusal::NotDynamic;
        return Refusal::None;
    }

    bool keepsGrenade(std::uint16_t projectileFlags, float proximity, bool disarmed)
    {
        constexpr std::uint16_t altTrigger = 0x4; // 0x975300
        constexpr std::uint16_t detonates = 0x400; // 0x5DE080
        // 0x9BDFC4: `test ah, 0x41` takes a proximity of exactly 0 as none
        const bool armed
            = (projectileFlags & detonates) != 0 || ((projectileFlags & altTrigger) != 0 && proximity > 0.f);
        return armed && !disarmed;
    }

    float carry(float toA, float toB, float fromA, float fromB, float value)
    {
        return (value - fromA) / (fromB - fromA) * (toB - toA) + toA;
    }

    Spring spring(const Settings& settings, bool actor, float mass3D, bool hasJoints, unsigned layer)
    {
        float elasticityScale = 1.f;
        float forceScale = 1.f;
        if (actor)
        {
            // 0x404010 then 0x40EBD0: the mass kept between the two weights, then carried from (750, 0) to (0.2, 1)
            const float weight = std::min(settings.mMaxForceWeightHigh, std::max(settings.mMaxForceWeightLow, mass3D));
            forceScale *= carry(settings.mMaxForceScaleLow, settings.mMaxForceScaleHigh, settings.mMaxForceWeightHigh,
                settings.mMaxForceWeightLow, weight);
            if (!hasJoints)
            {
                elasticityScale *= 0.1f; // double 0x101FFA0
                forceScale *= 0.2f; // double 0x1018A90
            }
        }
        else if (layer == 14)
        {
            elasticityScale *= 0.1f;
            forceScale *= 0.5f; // double 0x1011588
        }
        return { settings.mSpringDamping, settings.mSpringElasticity * elasticityScale, settings.mObjectDamping,
            settings.mMaxForce * forceScale };
    }

    float holdDistance(float hitDistance, float controllerRadius)
    {
        return std::max(hitDistance, controllerRadius + controllerGap);
    }

    bool breaks(float stretch, float heaviestTouchedMass, float heldMass, const Settings& settings)
    {
        // 0x960AD0: `test ah, 0x41` keeps the hold at exactly 96
        if (stretch > maxStretch)
            return true;
        return stretch > settings.mMaxContactDistance && heldMass > 0.f
            && heaviestTouchedMass / heldMass > settings.mMaxContactMassRatio;
    }

    float helperFactor(float stretch, float mass3D, const Settings& settings)
    {
        // 0x960E0B: strictly more than the least distance
        if (!(stretch > settings.mHelperMinDistance))
            return 0.f;
        const float weight = std::clamp(mass3D, settings.mHelperWeightMin, settings.mHelperWeightMax);
        const float share = carry(1.f, 0.f, settings.mHelperWeightMin, settings.mHelperWeightMax, weight);
        // 0x960E40 to 0x960F00: times -1 (double 0x101A6B0)
        return -(stretch - settings.mHelperMinDistance) * settings.mHelperScale / stretch * share;
    }

    bool blocksRunning(float heldMass, const Settings& settings)
    {
        return heldMass > settings.mMaxWeightRunning;
    }

    Toggle::Step Toggle::step(bool pressed, bool holding)
    {
        // 0x95F6F5: a press clears the value a load left
        if (pressed)
            mRestored = false;
        // 0x95F7C5: nothing is held, a press starts one
        if (!holding)
            return pressed ? Step::Start : Step::None;
        // 0x95F785 to 0x95F7B9: held by the key until it is pressed again, or brought back by a load
        if ((mLatch && !pressed) || mRestored)
            return Step::Hold;
        mLatch = false;
        return Step::Release;
    }
}
