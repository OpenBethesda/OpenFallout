#include <components/falloutscript/grabrules.hpp>

#include <gtest/gtest.h>

namespace
{
    using namespace FalloutScript::Grab;

    Candidate canGrab()
    {
        Candidate candidate;
        candidate.mFound = true;
        candidate.mHas3D = true;
        candidate.mHasBody = true;
        candidate.mMass = 5.f;
        candidate.mInCell = true;
        candidate.mDynamic = true;
        return candidate;
    }

    TEST(FalloutScriptGrabRulesTest, a_light_loose_object_can_be_grabbed_and_the_rest_is_refused_in_order)
    {
        const Settings settings;
        EXPECT_EQ(refusal(canGrab(), settings), Refusal::None);
        EXPECT_EQ(refusal(Candidate{}, settings), Refusal::Nothing);

        Candidate ash = canGrab();
        ash.mAshPile = true;
        EXPECT_EQ(refusal(ash, settings), Refusal::AshPile);

        Candidate noBody = canGrab();
        noBody.mHasBody = false;
        EXPECT_EQ(refusal(noBody, settings), Refusal::NoBody);

        // the mass of the body against fGrabMaxWeightWalking: equal is taken
        Candidate heavy = canGrab();
        heavy.mMass = 100.f;
        EXPECT_EQ(refusal(heavy, settings), Refusal::None);
        heavy.mMass = 100.5f;
        EXPECT_EQ(refusal(heavy, settings), Refusal::TooHeavy);

        Candidate fixed = canGrab();
        fixed.mDynamic = false;
        EXPECT_EQ(refusal(fixed, settings), Refusal::NotDynamic);

        Candidate nowhere = canGrab();
        nowhere.mInCell = false;
        EXPECT_EQ(refusal(nowhere, settings), Refusal::NoCell);
    }

    TEST(FalloutScriptGrabRulesTest, a_grenade_that_would_go_off_is_kept_from_the_grab_until_it_is_disarmed)
    {
        // NV 0x9BDF80: Detonates (0x400), or Alt. Trigger (0x4) with a proximity above 0
        EXPECT_TRUE(keepsGrenade(0x400, 0.f, false));
        EXPECT_TRUE(keepsGrenade(0x4, 50.f, false));
        EXPECT_FALSE(keepsGrenade(0x4, 0.f, false));
        EXPECT_FALSE(keepsGrenade(0, 50.f, false));
        // the reference's flag 0x200 (0x95FA0D)
        EXPECT_FALSE(keepsGrenade(0x400, 0.f, true));
    }

    TEST(FalloutScriptGrabRulesTest, only_the_dying_and_the_dead_can_be_held_unless_the_setting_allows_the_living)
    {
        Settings settings;
        Candidate actor = canGrab();
        actor.mActor = true;
        for (int state : { 0, 3, 4, 5 })
        {
            actor.mLifeState = state;
            EXPECT_EQ(refusal(actor, settings), Refusal::Living) << state;
        }
        for (int state : { 1, 2, 6 })
        {
            actor.mLifeState = state;
            EXPECT_EQ(refusal(actor, settings), Refusal::None) << state;
        }
        settings.mGrabTheLiving = true;
        actor.mLifeState = 0;
        EXPECT_EQ(refusal(actor, settings), Refusal::None);
    }

    TEST(FalloutScriptGrabRulesTest, the_spring_is_weaker_for_heavy_actors_bodies_without_joints_and_the_layer_14)
    {
        const Settings settings;
        const Spring loose = spring(settings, false, 10.f, false, 4);
        EXPECT_FLOAT_EQ(loose.mDamping, 0.5f);
        EXPECT_FLOAT_EQ(loose.mElasticity, 0.2f);
        EXPECT_FLOAT_EQ(loose.mObjectDamping, 0.75f);
        EXPECT_FLOAT_EQ(loose.mMaxForce, 750.f);

        const Spring trap = spring(settings, false, 10.f, false, 14);
        EXPECT_FLOAT_EQ(trap.mElasticity, 0.02f);
        EXPECT_FLOAT_EQ(trap.mMaxForce, 375.f);

        // an actor of no mass keeps the whole force, one of 750 kg or more a fifth of it
        EXPECT_FLOAT_EQ(spring(settings, true, 0.f, true, 8).mMaxForce, 750.f);
        EXPECT_FLOAT_EQ(spring(settings, true, 375.f, true, 8).mMaxForce, 450.f);
        EXPECT_FLOAT_EQ(spring(settings, true, 2000.f, true, 8).mMaxForce, 150.f);
        // with no joint the elasticity is a tenth and the force a fifth again
        const Spring single = spring(settings, true, 0.f, false, 8);
        EXPECT_FLOAT_EQ(single.mElasticity, 0.02f);
        EXPECT_FLOAT_EQ(single.mMaxForce, 150.f);
    }

    TEST(FalloutScriptGrabRulesTest, the_hold_distance_stays_beyond_the_controller_and_a_long_stretch_breaks_the_hold)
    {
        EXPECT_FLOAT_EQ(holdDistance(80.f, 20.f), 80.f);
        EXPECT_FLOAT_EQ(holdDistance(10.f, 20.f), 25.f);

        const Settings settings;
        EXPECT_FALSE(breaks(96.f, 0.f, 5.f, settings));
        EXPECT_TRUE(breaks(96.5f, 0.f, 5.f, settings));
        // against a body more than 4 times as heavy, a stretch above 10 breaks it
        EXPECT_FALSE(breaks(10.f, 100.f, 5.f, settings));
        EXPECT_TRUE(breaks(11.f, 100.f, 5.f, settings));
        EXPECT_FALSE(breaks(11.f, 20.f, 5.f, settings));

        // the helper pulls only past 6, less for a heavier body, and not at all for one of 100 kg
        EXPECT_FLOAT_EQ(helperFactor(6.f, 0.f, settings), 0.f);
        EXPECT_FLOAT_EQ(helperFactor(16.f, 0.f, settings), -1.25f);
        EXPECT_FLOAT_EQ(helperFactor(16.f, 50.f, settings), -0.625f);
        EXPECT_FLOAT_EQ(helperFactor(16.f, 150.f, settings), 0.f);

        EXPECT_FALSE(blocksRunning(50.f, settings));
        EXPECT_TRUE(blocksRunning(50.5f, settings));
    }

    TEST(FalloutScriptGrabRulesTest, the_z_key_starts_a_grab_and_a_second_press_lets_go)
    {
        Toggle toggle;
        EXPECT_EQ(toggle.step(false, false), Toggle::Step::None);
        EXPECT_EQ(toggle.step(true, false), Toggle::Step::Start);
        toggle.started();
        EXPECT_EQ(toggle.step(false, true), Toggle::Step::Hold);
        EXPECT_EQ(toggle.step(false, true), Toggle::Step::Hold);
        EXPECT_EQ(toggle.step(true, true), Toggle::Step::Release);
        // a hold that broke by itself: the next press starts again
        EXPECT_EQ(toggle.step(true, false), Toggle::Step::Start);

        // a grab a load brought back holds without the key until it is pressed
        Toggle loaded;
        loaded.restored();
        EXPECT_EQ(loaded.step(false, true), Toggle::Step::Hold);
        EXPECT_EQ(loaded.step(true, true), Toggle::Step::Release);
    }
}
