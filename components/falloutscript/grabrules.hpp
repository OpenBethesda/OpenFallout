#ifndef OPENFALLOUT_COMPONENTS_FALLOUTSCRIPT_GRABRULES_H
#define OPENFALLOUT_COMPONENTS_FALLOUTSCRIPT_GRABRULES_H

#include <cstdint>

/// The rules of the executables for the player's grab of an object with the Z key (fallout-rules.md, "Grab"):
/// FalloutNV.exe 0x95F6C0 each frame, 0x95F930 to start, 0x960520 to hold, 0x961280 to let go
namespace FalloutScript::Grab
{
    /// The game settings of the grab, with the defaults of both executables (NV 0xF68620 on, FO3 0xF61BA4 on)
    struct Settings
    {
        float mMaxWeightWalking = 100.f; // fGrabMaxWeightWalking (NV 0x95F8A4)
        float mMaxWeightRunning = 50.f; // fGrabMaxWeightRunning (NV 0x941743, 0x941B31)
        bool mGrabTheLiving = false; // bAllowHavokGrabTheLiving:GamePlay (NV 0x95F972), an INI setting read as 0
        float mSpringDamping = 0.5f; // fZKeySpringDamping (0x9602C0)
        float mSpringElasticity = 0.2f; // fZKeySpringElasticity (0x9602CF)
        float mObjectDamping = 0.75f; // fZKeyObjectDamping (0x9602E4)
        float mMaxForce = 750.f; // fZKeyMaxForce (0x9602F3), Havok units
        float mMaxForceScaleHigh = 1.f; // fZKeyMaxForceScaleHigh (0x960119)
        float mMaxForceScaleLow = 0.2f; // fZKeyMaxForceScaleLow (0x96012F)
        float mMaxForceWeightHigh = 750.f; // fZKeyMaxForceWeightHigh (0x96010B)
        float mMaxForceWeightLow = 0.f; // fZKeyMaxForceWeightLow (0x9600F9)
        float mMaxContactMassRatio = 4.f; // fZKeyMaxContactMassRatio (0x960C36)
        float mMaxContactDistance = 10.f; // fZKeyMaxContactDistance (0x960C1B)
        float mHelperMinDistance = 6.f; // fZKeyComplexHelperMinDistance (0x960E0B)
        float mHelperScale = 2.f; // fZKeyComplexHelperScale (0x960E2A)
        float mHelperWeightMax = 100.f; // fZKeyComplexHelperWeightMax (0x960E68)
        float mHelperWeightMin = 0.f; // fZKeyComplexHelperWeightMin (0x960E56)
    };

    /// The distance the grab starts with: the ray from the camera is 1000 long (NV 0x95F8BC, float 0x1013974)
    constexpr float startRayLength = 1000.f;
    /// The distance the target is kept beyond the radius of the player's controller (NV 0x95FFCA, double 0x1020998)
    constexpr float controllerGap = 5.f;
    /// The longest the spring stretches before the hold breaks (NV 0x960AC2, double 0x1072F98)
    constexpr float maxStretch = 96.f;
    /// The id of the grab in the player's list of actions (IsPlayerActionActive 5), and its seconds (NV 0x95FF70,
    /// float 0x1017868; the id never runs out)
    constexpr int playerAction = 5;
    constexpr double playerActionSeconds = 20.0;
    /// The flag of a reference changed by Havok in the save (NV 0x95F8DD: vfunc 0x48 with 4)
    constexpr unsigned changedByHavok = 4;

    /// What the game knows of the reference under the crosshair when the Z key is pressed
    struct Candidate
    {
        bool mFound = false; // the crosshair names a reference (HUD+0xFC, NV 0x95F7E9)
        bool mAshPile = false; // its base is DefaultAshPile1 or 2, the forms 0x1B and 0x22 (0x95F7F1)
        bool mHas3D = false; // vfunc 0x1D0 (0x95F820)
        bool mHasBody = false; // a collision object with a rigid body under the 3D (0x95F840)
        float mMass = 0.f; // the mass of that first body, kg (0x4B5400)
        bool mActor = false; // vfunc 0x100
        int mLifeState = 0; // [ref+0x108]
        bool mHeldGrenade = false; // a grenade that the projectile rule keeps (0x95F9B8)
        bool mInCell = false; // [ref+0x40] (0x95FA26)
        bool mDynamic = false; // the body is neither keyframed nor fixed (0x95FF99)
    };

    enum class Refusal
    {
        None,
        Nothing,
        AshPile,
        No3D,
        NoBody,
        TooHeavy,
        Living,
        Grenade,
        NoCell,
        NotDynamic,
    };

    /// The projectile rule of the grab (0x95F9B8 to 0x95FA21): a grenade projectile (type 3, vfunc 0x304) that would go
    /// off (vfunc 0x318 = 0x9BDF80: its PROJ flag Detonates 0x400, or Alt. Trigger 0x4 with a proximity above 0, DATA
    /// +0x1C) is kept from the grab until it is disarmed (the reference's flag 0x200, 0x444D00, set at 0x9C44C3)
    bool keepsGrenade(std::uint16_t projectileFlags, float proximity, bool disarmed);

    /// Why the reference can not be grabbed, in the order the executable tests (NV 0x95F7E9 to 0x95F8BA, then
    /// 0x95F972 to 0x95FA3A, then 0x95FF99): the pick, the living (only life states 1, 2 and 6, 0x8844F0, unless
    /// bAllowHavokGrabTheLiving), the projectile rule, the cell, and a body that Havok moves
    Refusal refusal(const Candidate& candidate, const Settings& settings);

    /// The four numbers of the spring that holds the body (bhkMouseSpringAction, NV 0x9600C2 to 0x960305)
    struct Spring
    {
        float mDamping = 0.f;
        float mElasticity = 0.f;
        float mObjectDamping = 0.f;
        float mMaxForce = 0.f; // Havok units
    };

    /// 0x4B3AB0: `value` from (fromA, fromB) carried over to (toA, toB) along a straight line
    float carry(float toA, float toB, float fromA, float fromB, float value);

    /// The spring of the Z key (0x9600C2): for an actor, the force falls from 1 to 0.2 of fZKeyMaxForce as the mass of
    /// its 3D goes from 0 to 750 kg (0x9600E6 to 0x9601C0), and a body with no joint (every constraint of the body is
    /// a contact, type 0xB, 0x9601C7 to 0x960279) has a tenth of the elasticity and a fifth of that force; for anything
    /// else, a body of the layer 14 has a tenth of the elasticity and half the force (0x960281)
    Spring spring(const Settings& settings, bool actor, float mass3D, bool hasJoints, unsigned layer);

    /// The distance from the camera the body is held at: the distance of the point the ray hit, no nearer than the
    /// radius of the player's controller and 5 (0x95FD8D, 0x95FFCA to 0x96002B)
    float holdDistance(float hitDistance, float controllerRadius);

    /// Whether the hold breaks (0x960AC2 to 0x960C54): the spring is stretched more than 96, or more than
    /// fZKeyMaxContactDistance while it touches a body more than fZKeyMaxContactMassRatio times as heavy
    bool breaks(float stretch, float heaviestTouchedMass, float heldMass, const Settings& settings);

    /// The helper that pulls a held ragdoll or a held model flagged Complex (BSX flag 8, NV 0x624B70) along
    /// (0x960C70 to 0x961056): with the spring stretched more than fZKeyComplexHelperMinDistance, the speed of the
    /// body gains the stretch (from the held point to the target) times this factor, which is
    /// -(stretch - min) * fZKeyComplexHelperScale / stretch, times a share that falls from 1 to 0 as the mass of the 3D
    /// goes from fZKeyComplexHelperWeightMin to fZKeyComplexHelperWeightMax; 0 when it does not pull
    float helperFactor(float stretch, float mass3D, const Settings& settings);

    /// The player can not run while the mass held is above fGrabMaxWeightRunning (NV 0x941B31, 0x941743)
    bool blocksRunning(float heldMass, const Settings& settings);

    /// The Z key is a toggle (NV 0x95F6C0): a press starts a grab, and a second press lets the object go. The latch
    /// (byte 0x11E0D5C) says the grab was started with the key; a grab brought back by a load holds without it until
    /// the next press (the interface value 2, 0x95C875, cleared by a press at 0x95F6F5).
    class Toggle
    {
    public:
        enum class Step
        {
            None,
            Start,
            Hold,
            Release,
        };

        /// The step of this frame, from the press of the key (its edge, 0xA24660 with 1) and whether a body is held
        Step step(bool pressed, bool holding);
        /// A grab started with the key (0x95F8F9)
        void started() { mLatch = true; }
        /// A grab brought back by a load (0x95C875)
        void restored() { mRestored = true; }
        void reset() { mLatch = mRestored = false; }

    private:
        bool mLatch = false;
        bool mRestored = false;
    };
}

#endif
