#include <apps/openfallout/mwrender/falloutanimation.hpp>

#include <gtest/gtest.h>

#include <osg/Matrix>
#include <osg/MatrixTransform>

#include <string>
#include <vector>

namespace
{
    using namespace testing;
    using namespace OFRender;

    TEST(OpenFalloutRenderFalloutAnimationFolder, isTheFolderOfTheSkeleton)
    {
        EXPECT_EQ(falloutAnimationFolder("meshes/characters/_male/skeleton.nif"), "meshes/characters/_male/");
        EXPECT_EQ(falloutAnimationFolder("Meshes\\Characters\\_Male\\Skeleton.NIF"), "meshes/characters/_male/");
        EXPECT_EQ(falloutAnimationFolder("skeleton.nif"), "");
    }

    TEST(OpenFalloutRenderFalloutFirstPersonModel, putsTheSuffixBeforeTheExtension)
    {
        EXPECT_EQ(falloutFirstPersonModel("characters\\_Male\\LeftHand.nif"), "characters\\_Male\\LeftHand1st.nif");
        EXPECT_EQ(falloutFirstPersonModel("meshes/characters/_male/femalerighthand.NIF"),
            "meshes/characters/_male/femalerighthand1st.NIF");
        EXPECT_EQ(falloutFirstPersonModel("lefthandpipboyglove.nif"), "lefthandpipboyglove1st.nif");
    }

    TEST(OpenFalloutRenderFalloutFirstPersonModel, leavesAModelThatHasItAndAddsToOneWithNoExtension)
    {
        EXPECT_EQ(falloutFirstPersonModel("meshes/characters/_male/lefthand1st.nif"),
            "meshes/characters/_male/lefthand1st.nif");
        EXPECT_EQ(falloutFirstPersonModel("meshes/characters/_male/LeftHand1ST.nif"),
            "meshes/characters/_male/LeftHand1ST.nif");
        EXPECT_EQ(falloutFirstPersonModel("meshes/a.b/hand"), "meshes/a.b/hand1st");
        EXPECT_EQ(falloutFirstPersonModel(""), "1st");
    }

    TEST(OpenFalloutRenderFalloutFirstPersonModel, theSkeletonIsInTheFolderOfTheFirstPersonAnimations)
    {
        EXPECT_EQ(falloutAnimationFolder(sFirstPersonSkeleton), "meshes/characters/_1stperson/");
    }

    TEST(OpenFalloutRenderFalloutFirstPersonPart, isTheBodyTheHandsTheWeaponOrThePipBoy)
    {
        for (int slot = -1; slot < 20; ++slot)
            EXPECT_EQ(falloutIsFirstPersonPart(slot), slot >= 2 && slot <= 6) << slot;
    }

    TEST(OpenFalloutRenderFalloutKeepsShape, leavesTheArmsInTheFirstPersonAndOneKindOfPipBoySleeve)
    {
        EXPECT_FALSE(falloutKeepsShape("UpperBody:0", true, true));
        EXPECT_TRUE(falloutKeepsShape("UpperBody:0", false, true));
        EXPECT_TRUE(falloutKeepsShape("Arms:0", true, true));
        EXPECT_TRUE(falloutKeepsShape("Arms_PipboyOn", true, true));
        EXPECT_FALSE(falloutKeepsShape("Arms_PipboyOff", true, true));
        EXPECT_FALSE(falloutKeepsShape("Arms_PipboyOn", false, false));
        EXPECT_TRUE(falloutKeepsShape("Arms_PipboyOff", false, false));
        EXPECT_TRUE(falloutKeepsShape("", true, false));
    }

    struct OpenFalloutRenderChooseFalloutIdle : Test
    {
        const std::string mFolder = "meshes/characters/_male/";
    };

    TEST_F(OpenFalloutRenderChooseFalloutIdle, takesMtidleBeforeIdle)
    {
        const std::vector<std::string> files = { "meshes/characters/_male/idle.kf", "meshes/characters/_male/mtidle.kf",
            "meshes/characters/_male/h2hidle.kf" };
        EXPECT_EQ(chooseFalloutIdle(mFolder, files), "meshes/characters/_male/mtidle.kf");
    }

    TEST_F(OpenFalloutRenderChooseFalloutIdle, takesIdleBeforeH2hidle)
    {
        const std::vector<std::string> files
            = { "meshes/characters/_male/h2hidle.kf", "meshes/characters/_male/idle.kf" };
        EXPECT_EQ(chooseFalloutIdle(mFolder, files), "meshes/characters/_male/idle.kf");
    }

    TEST_F(
        OpenFalloutRenderChooseFalloutIdle, takesTheStandingPoseOfTheLocomotionFolderBeforeTheIdleThatMovesTheHandsOnly)
    {
        const std::vector<std::string> files = { "meshes/characters/_male/h2hidle.kf",
            "meshes/characters/_male/locomotion/hurt/mtidle.kf", "meshes/characters/_male/locomotion/mtidle.kf",
            "meshes/characters/_male/locomotion/male/mtforward.kf", "meshes/characters/_male/1hmidle.kf" };
        EXPECT_EQ(chooseFalloutIdle(mFolder, files), "meshes/characters/_male/locomotion/mtidle.kf");
    }

    TEST_F(OpenFalloutRenderChooseFalloutIdle, takesTheMtidleOfTheFolderItselfBeforeThatOfTheLocomotionFolder)
    {
        const std::vector<std::string> files
            = { "meshes/characters/_male/locomotion/mtidle.kf", "meshes/characters/_male/mtidle.kf" };
        EXPECT_EQ(chooseFalloutIdle(mFolder, files), "meshes/characters/_male/mtidle.kf");
    }

    TEST_F(OpenFalloutRenderChooseFalloutIdle, doesNotTakeTheMtidleOfAFolderOfTheLocomotionFolder)
    {
        const std::vector<std::string> files = { "meshes/characters/_male/locomotion/hurt/mtidle.kf" };
        EXPECT_EQ(chooseFalloutIdle(mFolder, files), "");
    }

    TEST_F(OpenFalloutRenderChooseFalloutIdle, takesTheFirstIdleByNameWhenNoneIsPreferred)
    {
        const std::vector<std::string> files = { "meshes/characters/_male/2hridle.kf",
            "meshes/characters/_male/1hpidle.kf", "meshes/characters/_male/forward.kf" };
        EXPECT_EQ(chooseFalloutIdle(mFolder, files), "meshes/characters/_male/1hpidle.kf");
    }

    TEST_F(OpenFalloutRenderChooseFalloutIdle, ignoresFoldersBelowAndOtherFolders)
    {
        const std::vector<std::string> files
            = { "meshes/characters/_male/idleanims/mtidle.kf", "meshes/characters/_female/mtidle.kf",
                  "meshes/characters/_male/idle.nif", "meshes/characters/_male/forward.kf" };
        EXPECT_EQ(chooseFalloutIdle(mFolder, files), "");
    }

    TEST_F(OpenFalloutRenderChooseFalloutIdle, hasNothingWithNoFiles)
    {
        EXPECT_EQ(chooseFalloutIdle(mFolder, {}), "");
    }

    struct OpenFalloutRenderChooseFalloutLocomotion : Test
    {
        const std::string mFolder = "meshes/characters/_male/";
    };

    TEST_F(OpenFalloutRenderChooseFalloutLocomotion, takesTheWalkAndTheRunOfTheLocomotionFolder)
    {
        const std::vector<std::string> files = { "meshes/characters/_male/locomotion/mtfastforward.kf",
            "meshes/characters/_male/locomotion/mtforward.kf", "meshes/characters/_male/locomotion/mtbackward.kf",
            "meshes/characters/_male/mtidle.kf" };
        const FalloutLocomotion locomotion = chooseFalloutLocomotion(mFolder, files, false);
        EXPECT_EQ(locomotion.mWalk, "meshes/characters/_male/locomotion/mtforward.kf");
        EXPECT_EQ(locomotion.mRun, "meshes/characters/_male/locomotion/mtfastforward.kf");
    }

    TEST_F(OpenFalloutRenderChooseFalloutLocomotion, prefersTheFolderOfTheSexOfTheCharacter)
    {
        const std::vector<std::string> files = { "meshes/characters/_male/locomotion/mtforward.kf",
            "meshes/characters/_male/locomotion/female/mtforward.kf",
            "meshes/characters/_male/locomotion/male/mtforward.kf",
            "meshes/characters/_male/locomotion/male/mtfastforward.kf" };
        EXPECT_EQ(chooseFalloutLocomotion(mFolder, files, false).mWalk,
            "meshes/characters/_male/locomotion/male/mtforward.kf");
        EXPECT_EQ(chooseFalloutLocomotion(mFolder, files, true).mWalk,
            "meshes/characters/_male/locomotion/female/mtforward.kf");
        // a run is taken from where there is one, the sex of the character aside
        EXPECT_EQ(chooseFalloutLocomotion(mFolder, files, true).mRun,
            "meshes/characters/_male/locomotion/male/mtfastforward.kf");
    }

    TEST_F(OpenFalloutRenderChooseFalloutLocomotion, takesTheFolderItselfBeforeAnotherSexFolder)
    {
        const std::vector<std::string> files = { "meshes/characters/_male/locomotion/male/mtforward.kf",
            "meshes/characters/_male/locomotion/mtforward.kf" };
        EXPECT_EQ(
            chooseFalloutLocomotion(mFolder, files, true).mWalk, "meshes/characters/_male/locomotion/mtforward.kf");
    }

    TEST_F(OpenFalloutRenderChooseFalloutLocomotion, neverTakesTheMovementsOfChildrenAndTheHurt)
    {
        const std::vector<std::string> files = { "meshes/characters/_male/locomotion/child/mtforward.kf",
            "meshes/characters/_male/locomotion/hurt/mtforward.kf",
            "meshes/characters/_male/locomotion/hurt/mtfastforward.kf" };
        const FalloutLocomotion locomotion = chooseFalloutLocomotion(mFolder, files, false);
        EXPECT_EQ(locomotion.mWalk, "");
        EXPECT_EQ(locomotion.mRun, "");
    }

    TEST_F(OpenFalloutRenderChooseFalloutLocomotion, ignoresOtherFoldersAndFiles)
    {
        const std::vector<std::string> files = { "meshes/characters/_female/locomotion/mtforward.kf",
            "meshes/characters/_male/locomotion/mtforward.nif", "meshes/characters/_male/locomotion/a/b/mtforward.kf",
            "meshes/characters/_male/locomotion/mtbackward.kf" };
        const FalloutLocomotion locomotion = chooseFalloutLocomotion(mFolder, files, false);
        EXPECT_EQ(locomotion.mWalk, "");
        EXPECT_EQ(locomotion.mRun, "");
    }

    TEST_F(OpenFalloutRenderChooseFalloutLocomotion, takesTheUsualFilesBesideTheSkeleton)
    {
        // Mister Gutsy has no folder locomotion
        FalloutLocomotion locomotion = chooseFalloutLocomotion("meshes/creatures/mistergutsy/",
            { "meshes/creatures/mistergutsy/mtfastforward.kf", "meshes/creatures/mistergutsy/mtforward.kf",
                "meshes/creatures/mistergutsy/specialanims/1hpaim.kf" },
            false);
        EXPECT_EQ(locomotion.mWalk, "meshes/creatures/mistergutsy/mtforward.kf");
        EXPECT_EQ(locomotion.mRun, "meshes/creatures/mistergutsy/mtfastforward.kf");

        // the brahmin has only its run there, and an attack or a swim there is no walk
        locomotion = chooseFalloutLocomotion("meshes/creatures/brahmin/",
            { "meshes/creatures/brahmin/mtfastforward.kf", "meshes/creatures/brahmin/locomotion/mtforward.kf" }, false);
        EXPECT_EQ(locomotion.mWalk, "meshes/creatures/brahmin/locomotion/mtforward.kf");
        EXPECT_EQ(locomotion.mRun, "meshes/creatures/brahmin/mtfastforward.kf");
        EXPECT_EQ(chooseFalloutLocomotion("meshes/creatures/x/",
                      { "meshes/creatures/x/h2hattackforwardpower.kf", "meshes/creatures/x/swimmtforward.kf" }, false)
                      .mWalk,
            "");
    }

    TEST_F(OpenFalloutRenderChooseFalloutLocomotion, takesTheUsualFilesBeforeTheOtherNamesOfACreature)
    {
        const std::string folder = "meshes/creatures/dog/";
        const std::vector<std::string> files = { "meshes/creatures/dog/locomotion/forward.kf",
            "meshes/creatures/dog/locomotion/h2hforward.kf", "meshes/creatures/dog/locomotion/mtforward.kf",
            "meshes/creatures/dog/locomotion/fastforward.kf", "meshes/creatures/dog/locomotion/mtfastforward.kf" };
        const FalloutLocomotion locomotion = chooseFalloutLocomotion(folder, files, false);
        EXPECT_EQ(locomotion.mWalk, "meshes/creatures/dog/locomotion/mtforward.kf");
        EXPECT_EQ(locomotion.mRun, "meshes/creatures/dog/locomotion/mtfastforward.kf");
    }

    TEST_F(OpenFalloutRenderChooseFalloutLocomotion, knowsTheNamesCreaturesHaveForTheirMovements)
    {
        const std::string folder = "meshes/creatures/dog/";
        // the dog
        FalloutLocomotion locomotion = chooseFalloutLocomotion(folder,
            { "meshes/creatures/dog/locomotion/h2hforward.kf", "meshes/creatures/dog/locomotion/h2hfastforward.kf",
                "meshes/creatures/dog/locomotion/mtbackward.kf" },
            false);
        EXPECT_EQ(locomotion.mWalk, "meshes/creatures/dog/locomotion/h2hforward.kf");
        EXPECT_EQ(locomotion.mRun, "meshes/creatures/dog/locomotion/h2hfastforward.kf");

        // a creature of the downloadable content
        locomotion = chooseFalloutLocomotion(folder,
            { "meshes/creatures/dog/locomotion/forwardwalk.kf", "meshes/creatures/dog/locomotion/fastforward.kf",
                "meshes/creatures/dog/locomotion/forward.kf", "meshes/creatures/dog/locomotion/backward.kf" },
            false);
        EXPECT_EQ(locomotion.mWalk, "meshes/creatures/dog/locomotion/forwardwalk.kf");
        EXPECT_EQ(locomotion.mRun, "meshes/creatures/dog/locomotion/fastforward.kf");

        // the misspelling in the files of the deathclaw
        locomotion = chooseFalloutLocomotion(folder,
            { "meshes/creatures/dog/locomotion/mtfoward.kf", "meshes/creatures/dog/locomotion/mtfastforward.kf" },
            false);
        EXPECT_EQ(locomotion.mWalk, "meshes/creatures/dog/locomotion/mtfoward.kf");
        EXPECT_EQ(locomotion.mRun, "meshes/creatures/dog/locomotion/mtfastforward.kf");
    }

    TEST_F(OpenFalloutRenderChooseFalloutLocomotion, takesAnyFileThatGoesForwardWhenNoKnownNameIsThere)
    {
        const std::string folder = "meshes/creatures/x/";
        const FalloutLocomotion locomotion = chooseFalloutLocomotion(folder,
            { "meshes/creatures/x/locomotion/mtbackward.kf", "meshes/creatures/x/locomotion/1hmfastforward.kf",
                "meshes/creatures/x/locomotion/1hmforward.kf", "meshes/creatures/x/locomotion/mtturnleft.kf" },
            false);
        EXPECT_EQ(locomotion.mWalk, "meshes/creatures/x/locomotion/1hmforward.kf");
        EXPECT_EQ(locomotion.mRun, "meshes/creatures/x/locomotion/1hmfastforward.kf");
    }

    TEST_F(OpenFalloutRenderChooseFalloutLocomotion, doesNotWalkWithARunOrRunWithAWalk)
    {
        const std::string folder = "meshes/creatures/x/";
        const FalloutLocomotion locomotion
            = chooseFalloutLocomotion(folder, { "meshes/creatures/x/locomotion/runforward.kf" }, false);
        EXPECT_EQ(locomotion.mWalk, "");
        EXPECT_EQ(locomotion.mRun, "");
        EXPECT_EQ(chooseFalloutLocomotion(folder, { "meshes/creatures/x/locomotion/xforward.kf" }, false).mRun, "");
    }

    TEST_F(OpenFalloutRenderChooseFalloutLocomotion, hasNothingWithNoFiles)
    {
        EXPECT_EQ(chooseFalloutLocomotion(mFolder, {}, false).mWalk, "");
    }

    struct OpenFalloutRenderChooseFalloutGait : Test
    {
        // a walk of 130 units a second and a run of 330, so the two look alike at 230
        const FalloutGaits mBoth{ true, true, 130.f, 330.f };
    };

    TEST_F(OpenFalloutRenderChooseFalloutGait, standsStillBelowTheSpeedToStart)
    {
        EXPECT_EQ(chooseFalloutGait(0.f, FalloutGait::Idle, mBoth), FalloutGait::Idle);
        EXPECT_EQ(chooseFalloutGait(9.f, FalloutGait::Idle, mBoth), FalloutGait::Idle);
        EXPECT_EQ(chooseFalloutGait(11.f, FalloutGait::Idle, mBoth), FalloutGait::Walk);
    }

    TEST_F(OpenFalloutRenderChooseFalloutGait, keepsWalkingAtASpeedBelowTheOneToStart)
    {
        EXPECT_EQ(chooseFalloutGait(7.f, FalloutGait::Walk, mBoth), FalloutGait::Walk);
        EXPECT_EQ(chooseFalloutGait(4.f, FalloutGait::Walk, mBoth), FalloutGait::Idle);
    }

    TEST_F(OpenFalloutRenderChooseFalloutGait, runsAboveTheSpeedHalfWayBetweenTheAnimations)
    {
        EXPECT_EQ(chooseFalloutGait(130.f, FalloutGait::Walk, mBoth), FalloutGait::Walk);
        EXPECT_EQ(chooseFalloutGait(240.f, FalloutGait::Walk, mBoth), FalloutGait::Walk);
        EXPECT_EQ(chooseFalloutGait(260.f, FalloutGait::Walk, mBoth), FalloutGait::Run);
        EXPECT_EQ(chooseFalloutGait(330.f, FalloutGait::Idle, mBoth), FalloutGait::Run);
    }

    TEST_F(OpenFalloutRenderChooseFalloutGait, keepsRunningAtASpeedJustBelowTheOneToStart)
    {
        EXPECT_EQ(chooseFalloutGait(215.f, FalloutGait::Run, mBoth), FalloutGait::Run);
        EXPECT_EQ(chooseFalloutGait(200.f, FalloutGait::Run, mBoth), FalloutGait::Walk);
    }

    TEST_F(OpenFalloutRenderChooseFalloutGait, usesAFixedSpeedForARunWhenTheAnimationsDoNotSayHowFastTheyTravel)
    {
        const FalloutGaits unknown{ true, true, 0.f, 0.f };
        EXPECT_EQ(chooseFalloutGait(200.f, FalloutGait::Walk, unknown), FalloutGait::Walk);
        EXPECT_EQ(chooseFalloutGait(300.f, FalloutGait::Walk, unknown), FalloutGait::Run);
    }

    TEST_F(OpenFalloutRenderChooseFalloutGait, movesWithTheOneAnimationThatThereIs)
    {
        EXPECT_EQ(
            chooseFalloutGait(500.f, FalloutGait::Idle, FalloutGaits{ true, false, 130.f, 0.f }), FalloutGait::Walk);
        EXPECT_EQ(
            chooseFalloutGait(20.f, FalloutGait::Idle, FalloutGaits{ false, true, 0.f, 330.f }), FalloutGait::Run);
    }

    TEST_F(OpenFalloutRenderChooseFalloutGait, staysIdleWithoutAnimationsToMoveWith)
    {
        EXPECT_EQ(chooseFalloutGait(500.f, FalloutGait::Idle, FalloutGaits{}), FalloutGait::Idle);
    }

    TEST(OpenFalloutRenderFalloutAnimationSpeed, isTheRatioOfTheSpeedToTheVelocityOfTheAnimation)
    {
        EXPECT_FLOAT_EQ(falloutAnimationSpeed(130.f, 130.f), 1.f);
        EXPECT_FLOAT_EQ(falloutAnimationSpeed(65.f, 130.f), 0.5f);
        EXPECT_FLOAT_EQ(falloutAnimationSpeed(195.f, 130.f), 1.5f);
    }

    TEST(OpenFalloutRenderFalloutAnimationSpeed, staysWithinWhatLooksRight)
    {
        EXPECT_FLOAT_EQ(falloutAnimationSpeed(1.f, 130.f), 0.25f);
        EXPECT_FLOAT_EQ(falloutAnimationSpeed(5000.f, 130.f), 4.f);
    }

    TEST(OpenFalloutRenderFalloutAnimationSpeed, isOneForAnAnimationThatDoesNotTravel)
    {
        EXPECT_FLOAT_EQ(falloutAnimationSpeed(130.f, 0.f), 1.f);
        EXPECT_FLOAT_EQ(falloutAnimationSpeed(130.f, 0.5f), 1.f);
    }

    TEST(OpenFalloutRenderFalloutPoseToStart, startsAPoseThatIsNotTheOneHeld)
    {
        EXPECT_TRUE(falloutPoseToStart(10, 0, false, false));
        EXPECT_TRUE(falloutPoseToStart(10, 15, true, true));
        // It gets up
        EXPECT_TRUE(falloutPoseToStart(0, 10, true, true));
    }

    TEST(OpenFalloutRenderFalloutPoseToStart, keepsAPoseThatStillPlays)
    {
        EXPECT_FALSE(falloutPoseToStart(10, 10, true, true));
        EXPECT_FALSE(falloutPoseToStart(0, 0, false, false));
    }

    TEST(OpenFalloutRenderFalloutPoseToStart, startsAPoseAgainThatSomethingTookOff)
    {
        // The walking gait played at its priority after the place of a character in a seat changed, and it took the
        // pose off the states (a game that was loaded)
        EXPECT_TRUE(falloutPoseToStart(10, 10, true, false));
    }

    TEST(OpenFalloutRenderFalloutPoseToStart, doesNotAskAgainForAKindWithoutAPose)
    {
        // The kind has no pose (or no file of it): there is no group, and nothing is to be found missing
        EXPECT_FALSE(falloutPoseToStart(19, 19, false, false));
        EXPECT_FALSE(falloutPoseToStart(-3, 0, false, false));
    }

    TEST(OpenFalloutRenderChooseFalloutPose, isTheLoopOfThePoseInTheIdleAnimationsFolder)
    {
        const std::string folder = "meshes/characters/_male/";
        const std::vector<std::string> files = { folder + "idleanims/dynamicidle_sit.kf",
            folder + "idleanims/dynamicidle_sleep.kf", folder + "idleanims/dynamicidle_sitstool.kf",
            folder + "idleanims/chair_forwardenter.kf", folder + "locomotion/mtforward.kf" };
        // A chair on any of its sides, and the other seats
        for (const int kind : { 10, 11, 12, 13, 14, 16, 17, 20 })
            EXPECT_EQ(chooseFalloutPose(folder, kind, files), folder + "idleanims/dynamicidle_sit.kf") << kind;
        EXPECT_EQ(chooseFalloutPose(folder, 15, files), folder + "idleanims/dynamicidle_sitstool.kf");
        // A bed
        EXPECT_EQ(chooseFalloutPose(folder, 1, files), folder + "idleanims/dynamicidle_sleep.kf");
        EXPECT_EQ(chooseFalloutPose(folder, 2, files), folder + "idleanims/dynamicidle_sleep.kf");
        // The files that this folder does not have, and the kinds without a pose
        EXPECT_EQ(chooseFalloutPose(folder, 3, files), "");
        EXPECT_EQ(chooseFalloutPose(folder, 19, files), "");
        EXPECT_EQ(chooseFalloutPose(folder, 22, files), "");
        EXPECT_EQ(chooseFalloutPose(folder, 0, files), "");
        EXPECT_EQ(chooseFalloutPose("", 14, files), "");
        // The files of another folder are not used
        EXPECT_EQ(chooseFalloutPose("meshes/creatures/robobrain/", 14, files), "");
    }

    struct OpenFalloutRenderChooseFalloutWeaponAnimation : Test
    {
        const std::string mFolder = "meshes/characters/_male/";
        std::vector<std::string> files(std::initializer_list<std::string> names) const
        {
            std::vector<std::string> result;
            for (const std::string& name : names)
                result.push_back(mFolder + name + ".kf");
            return result;
        }
    };

    TEST(OpenFalloutRenderFalloutWeaponPrefix, isTheLettersOfTheAnimationType)
    {
        EXPECT_EQ(falloutWeaponPrefix(0), "h2h");
        EXPECT_EQ(falloutWeaponPrefix(3), "1hp");
        EXPECT_EQ(falloutWeaponPrefix(4), "2hr");
        EXPECT_EQ(falloutWeaponPrefix(10), "1lm");
        EXPECT_EQ(falloutWeaponPrefix(-1), "h2h");
        EXPECT_EQ(falloutWeaponPrefix(11), "");
    }

    TEST_F(OpenFalloutRenderChooseFalloutWeaponAnimation, aGunAttacksWithAttack3AndFallsBackToTheNextOfTheNumbered)
    {
        EXPECT_EQ(chooseFalloutWeaponAnimation(
                      mFolder, 3, FalloutWeaponMove::Attack, files({ "1hpattack3", "1hpattackleft", "2hrattack3" })),
            "meshes/characters/_male/1hpattack3.kf");
        EXPECT_EQ(
            chooseFalloutWeaponAnimation(mFolder, 3, FalloutWeaponMove::Attack, files({ "1hpattack5", "1hpattack4" })),
            "meshes/characters/_male/1hpattack4.kf");
        EXPECT_EQ(chooseFalloutWeaponAnimation(mFolder, 4, FalloutWeaponMove::Attack, files({ "1hpattack3" })), "");
    }

    TEST_F(OpenFalloutRenderChooseFalloutWeaponAnimation, aMeleeBlowAlternatesBetweenLeftAndRight)
    {
        const auto known = files({ "h2hattackleft_a", "h2hattackright_a", "h2hattackleft_b", "h2hattackpower" });
        const auto blow = [&](unsigned counter) {
            return chooseFalloutWeaponAnimation(mFolder, 0, FalloutWeaponMove::Attack, known, counter);
        };
        EXPECT_EQ(blow(0), "meshes/characters/_male/h2hattackleft_a.kf");
        EXPECT_EQ(blow(1), "meshes/characters/_male/h2hattackright_a.kf");
        EXPECT_EQ(blow(2), "meshes/characters/_male/h2hattackleft_b.kf");
        EXPECT_EQ(blow(3), "meshes/characters/_male/h2hattackleft_a.kf");
        // A character with no weapon uses the hands
        EXPECT_EQ(chooseFalloutWeaponAnimation(mFolder, -1, FalloutWeaponMove::Attack, known, 1),
            "meshes/characters/_male/h2hattackright_a.kf");
        // A weapon with only the plain files
        EXPECT_EQ(chooseFalloutWeaponAnimation(
                      mFolder, 1, FalloutWeaponMove::Attack, files({ "1hmattackright", "1hmattackleft" }), 0),
            "meshes/characters/_male/1hmattackleft.kf");
    }

    TEST_F(OpenFalloutRenderChooseFalloutWeaponAnimation, theOtherMovesAreNamedForTheWeaponAndTheMove)
    {
        const auto known = files({ "1hpequip", "1hpunequip", "1hpaim", "h2hrecoil", "1hpholster" });
        const auto move = [&](int type, FalloutWeaponMove which) {
            return chooseFalloutWeaponAnimation(mFolder, type, which, known);
        };
        EXPECT_EQ(move(3, FalloutWeaponMove::Equip), "meshes/characters/_male/1hpequip.kf");
        EXPECT_EQ(move(3, FalloutWeaponMove::Unequip), "meshes/characters/_male/1hpunequip.kf");
        EXPECT_EQ(move(3, FalloutWeaponMove::Aim), "meshes/characters/_male/1hpaim.kf");
        EXPECT_EQ(move(3, FalloutWeaponMove::Recoil), "");
        EXPECT_EQ(move(0, FalloutWeaponMove::Recoil), "meshes/characters/_male/h2hrecoil.kf");
        EXPECT_EQ(move(4, FalloutWeaponMove::Equip), "");
    }

    TEST_F(OpenFalloutRenderChooseFalloutWeaponAnimation, throwingAndMinesHaveTheirOwnFiles)
    {
        const auto known = files({ "1gtattackthrow", "1gtattackthrow2", "1mdplacemine" });
        EXPECT_EQ(chooseFalloutWeaponAnimation(mFolder, 8, FalloutWeaponMove::Attack, known),
            "meshes/characters/_male/1gtattackthrow.kf");
        EXPECT_EQ(chooseFalloutWeaponAnimation(mFolder, 9, FalloutWeaponMove::Attack, known),
            "meshes/characters/_male/1mdplacemine.kf");
    }

    TEST_F(OpenFalloutRenderChooseFalloutWeaponAnimation, filesOfOtherFoldersAndNothingAreNoAnimation)
    {
        EXPECT_EQ(chooseFalloutWeaponAnimation(
                      mFolder, 3, FalloutWeaponMove::Attack, { "meshes/characters/_male/idleanims/1hpattack3.kf" }),
            "");
        EXPECT_EQ(chooseFalloutWeaponAnimation(mFolder, 3, FalloutWeaponMove::Attack, {}), "");
        EXPECT_EQ(chooseFalloutWeaponAnimation("", 3, FalloutWeaponMove::Attack, files({ "1hpattack3" })), "");
        EXPECT_EQ(chooseFalloutWeaponAnimation(mFolder, 40, FalloutWeaponMove::Attack, files({ "1hpattack3" })), "");
    }

    TEST(OpenFalloutRenderLowerToTheFloor, takesTheHeightOutOfThePlaceAndKeepsTheRest)
    {
        const osg::ref_ptr<osg::MatrixTransform> node = new osg::MatrixTransform;
        osg::Matrix matrix = osg::Matrix::rotate(osg::PI_2, osg::Vec3d(0, 1, 0));
        matrix.setTrans(osg::Vec3d(0.0, 0.657, 67.771));
        node->setMatrix(matrix);

        lowerToTheFloor(*node);

        const osg::Vec3d place = node->getMatrix().getTrans();
        EXPECT_DOUBLE_EQ(place.x(), 0.0);
        EXPECT_DOUBLE_EQ(place.y(), 0.657);
        EXPECT_DOUBLE_EQ(place.z(), 0.0);
        // The turn is the same one: x goes where it went
        const osg::Vec3d moved = osg::Matrix::transform3x3(osg::Vec3d(1, 0, 0), node->getMatrix());
        const osg::Vec3d before = osg::Matrix::transform3x3(osg::Vec3d(1, 0, 0), matrix);
        EXPECT_NEAR(moved.x(), before.x(), 1e-9);
        EXPECT_NEAR(moved.y(), before.y(), 1e-9);
        EXPECT_NEAR(moved.z(), before.z(), 1e-9);
    }

    class OpenFalloutRenderChooseFalloutMove : public Test
    {
    protected:
        const std::string mFolder = "meshes/characters/_male/";
        // what the folders of the games have: the movements of a weapon in locomotion, those of sneaking beside the skeleton
        const std::vector<std::string> mFiles = { "meshes/characters/_male/locomotion/mtforward.kf",
            "meshes/characters/_male/locomotion/mtfastforward.kf", "meshes/characters/_male/locomotion/mtbackward.kf",
            "meshes/characters/_male/locomotion/mtleft.kf", "meshes/characters/_male/locomotion/mtfastleft.kf",
            "meshes/characters/_male/locomotion/1hpforward.kf", "meshes/characters/_male/locomotion/1hpfastforward.kf",
            "meshes/characters/_male/locomotion/1hpbackward.kf", "meshes/characters/_male/locomotion/2haforward.kf",
            "meshes/characters/_male/locomotion/2hafastbackward.kf", "meshes/characters/_male/sneakmtforward.kf",
            "meshes/characters/_male/sneakmtfastforward.kf", "meshes/characters/_male/sneakmtbackward.kf",
            "meshes/characters/_male/sneakmtidle.kf", "meshes/characters/_male/sneak2hhforward.kf",
            "meshes/characters/_male/sneak1hmidle.kf" };
    };

    TEST_F(OpenFalloutRenderChooseFalloutMove, walksAndRunsWithTheHandsFreeByTheMovementFiles)
    {
        EXPECT_EQ(chooseFalloutMove(mFolder, "", false, FalloutDirection::Forward, false, false, mFiles),
            "meshes/characters/_male/locomotion/mtforward.kf");
        EXPECT_EQ(chooseFalloutMove(mFolder, "", false, FalloutDirection::Forward, true, false, mFiles),
            "meshes/characters/_male/locomotion/mtfastforward.kf");
        EXPECT_EQ(chooseFalloutMove(mFolder, "", false, FalloutDirection::Left, false, false, mFiles),
            "meshes/characters/_male/locomotion/mtleft.kf");
    }

    TEST_F(OpenFalloutRenderChooseFalloutMove, takesTheMovementOfTheWeaponThatIsHeld)
    {
        EXPECT_EQ(chooseFalloutMove(mFolder, "1hp", false, FalloutDirection::Forward, false, false, mFiles),
            "meshes/characters/_male/locomotion/1hpforward.kf");
        EXPECT_EQ(chooseFalloutMove(mFolder, "1hp", false, FalloutDirection::Backward, false, false, mFiles),
            "meshes/characters/_male/locomotion/1hpbackward.kf");
        EXPECT_EQ(chooseFalloutMove(mFolder, "2ha", false, FalloutDirection::Backward, true, false, mFiles),
            "meshes/characters/_male/locomotion/2hafastbackward.kf");
    }

    TEST_F(OpenFalloutRenderChooseFalloutMove, fallsBackToTheMovementOfTheHandsFreeWhenTheWeaponHasNoSuchFile)
    {
        // 2ha has no slow walk to the left and no run to the left: mt has them
        EXPECT_EQ(chooseFalloutMove(mFolder, "2ha", false, FalloutDirection::Left, false, false, mFiles),
            "meshes/characters/_male/locomotion/mtleft.kf");
        EXPECT_EQ(chooseFalloutMove(mFolder, "2ha", false, FalloutDirection::Left, true, false, mFiles),
            "meshes/characters/_male/locomotion/mtfastleft.kf");
        // a direction that nothing has is the forward one
        EXPECT_EQ(chooseFalloutMove(mFolder, "1hp", false, FalloutDirection::Right, false, false, mFiles),
            "meshes/characters/_male/locomotion/1hpforward.kf");
    }

    TEST_F(OpenFalloutRenderChooseFalloutMove, sneaksWithTheSneakingFilesWhateverIsHeld)
    {
        EXPECT_EQ(chooseFalloutMove(mFolder, "", true, FalloutDirection::Forward, false, false, mFiles),
            "meshes/characters/_male/sneakmtforward.kf");
        EXPECT_EQ(chooseFalloutMove(mFolder, "1hp", true, FalloutDirection::Forward, true, false, mFiles),
            "meshes/characters/_male/sneakmtfastforward.kf");
        EXPECT_EQ(chooseFalloutMove(mFolder, "1hp", true, FalloutDirection::Backward, false, false, mFiles),
            "meshes/characters/_male/sneakmtbackward.kf");
        // a type with sneaking files of its own takes them
        EXPECT_EQ(chooseFalloutMove(mFolder, "2hh", true, FalloutDirection::Forward, false, false, mFiles),
            "meshes/characters/_male/sneak2hhforward.kf");
        // a sneak that has no file for the way it goes walks the way it can
        EXPECT_EQ(chooseFalloutMove(mFolder, "", true, FalloutDirection::Left, false, false, mFiles),
            "meshes/characters/_male/sneakmtforward.kf");
    }

    TEST_F(OpenFalloutRenderChooseFalloutMove, walksWhenThereAreNoSneakingFiles)
    {
        const std::vector<std::string> files = { "meshes/creatures/dog/locomotion/mtforward.kf" };
        EXPECT_EQ(chooseFalloutMove("meshes/creatures/dog/", "", true, FalloutDirection::Forward, false, false, files),
            "meshes/creatures/dog/locomotion/mtforward.kf");
        EXPECT_EQ(chooseFalloutMove("meshes/creatures/dog/", "", false, FalloutDirection::Forward, false, false, {}), "");
        EXPECT_EQ(chooseFalloutMove("", "", false, FalloutDirection::Forward, false, false, files), "");
    }

    TEST_F(OpenFalloutRenderChooseFalloutMove, takesTheFolderOfTheSexFirstAndNeverThoseOfChildrenAndTheHurt)
    {
        const std::vector<std::string> files = { "meshes/characters/_male/locomotion/mtforward.kf",
            "meshes/characters/_male/locomotion/female/mtforward.kf",
            "meshes/characters/_male/locomotion/male/mtforward.kf", "meshes/characters/_male/locomotion/hurt/mtleft.kf",
            "meshes/characters/_male/locomotion/child/mtleft.kf" };
        EXPECT_EQ(chooseFalloutMove(mFolder, "", false, FalloutDirection::Forward, false, true, files),
            "meshes/characters/_male/locomotion/female/mtforward.kf");
        EXPECT_EQ(chooseFalloutMove(mFolder, "", false, FalloutDirection::Forward, false, false, files),
            "meshes/characters/_male/locomotion/male/mtforward.kf");
        EXPECT_EQ(chooseFalloutMove(mFolder, "", false, FalloutDirection::Left, false, false, files),
            "meshes/characters/_male/locomotion/male/mtforward.kf");
    }

    TEST_F(OpenFalloutRenderChooseFalloutMove, aCharacterWithACrippledLegLimpsByTheFilesOfTheFolderOfTheHurt)
    {
        const std::vector<std::string> files = { "meshes/characters/_male/locomotion/mtforward.kf",
            "meshes/characters/_male/locomotion/mtfastforward.kf", "meshes/characters/_male/locomotion/1hpforward.kf",
            "meshes/characters/_male/locomotion/hurt/mtforward_hurt.kf",
            "meshes/characters/_male/locomotion/hurt/mtfastforward_hurt.kf",
            "meshes/characters/_male/locomotion/hurt/mtleft_hurt.kf",
            "meshes/characters/_male/locomotion/hurt/1hpforward_hurt.kf",
            "meshes/characters/_male/locomotion/child/mtforward_hurt.kf" };
        // the limp of the hands free, and of the one-handed pistol before it
        EXPECT_EQ(chooseFalloutMove(mFolder, "", false, FalloutDirection::Forward, false, false, files, true),
            "meshes/characters/_male/locomotion/hurt/mtforward_hurt.kf");
        EXPECT_EQ(chooseFalloutMove(mFolder, "", false, FalloutDirection::Forward, true, false, files, true),
            "meshes/characters/_male/locomotion/hurt/mtfastforward_hurt.kf");
        EXPECT_EQ(chooseFalloutMove(mFolder, "1hp", false, FalloutDirection::Forward, false, false, files, true),
            "meshes/characters/_male/locomotion/hurt/1hpforward_hurt.kf");
        EXPECT_EQ(chooseFalloutMove(mFolder, "", false, FalloutDirection::Left, false, false, files, true),
            "meshes/characters/_male/locomotion/hurt/mtleft_hurt.kf");
        // a weapon type with no limp of its own limps by the free hands
        EXPECT_EQ(chooseFalloutMove(mFolder, "2ha", false, FalloutDirection::Forward, false, false, files, true),
            "meshes/characters/_male/locomotion/hurt/mtforward_hurt.kf");
        // a way the files have no limp for goes forward, limping
        EXPECT_EQ(chooseFalloutMove(mFolder, "", false, FalloutDirection::Backward, false, false, files, true),
            "meshes/characters/_male/locomotion/hurt/mtforward_hurt.kf");
        // not limping: the ordinary files, as before
        EXPECT_EQ(chooseFalloutMove(mFolder, "", false, FalloutDirection::Forward, false, false, files, false),
            "meshes/characters/_male/locomotion/mtforward.kf");
        // the games have no limp for sneaking: it sneaks as usual
        const std::vector<std::string> sneaking = { "meshes/characters/_male/sneakmtforward.kf",
            "meshes/characters/_male/locomotion/hurt/mtforward_hurt.kf" };
        EXPECT_EQ(chooseFalloutMove(mFolder, "", true, FalloutDirection::Forward, false, false, sneaking, true),
            "meshes/characters/_male/sneakmtforward.kf");
        // no limp files at all: the ordinary movement
        EXPECT_EQ(chooseFalloutMove(
                      mFolder, "", false, FalloutDirection::Forward, false, false, { files[0], files[1] }, true),
            "meshes/characters/_male/locomotion/mtforward.kf");
    }

    TEST_F(OpenFalloutRenderChooseFalloutMove, doesNotTakeAFileThatOnlyEndsLikeTheName)
    {
        // "mtforward" is not the end of the name of "sneakmtforward"
        const std::vector<std::string> files = { "meshes/characters/_male/sneakmtforward.kf" };
        EXPECT_EQ(chooseFalloutMove(mFolder, "", false, FalloutDirection::Forward, false, false, files), "");
    }

    TEST_F(OpenFalloutRenderChooseFalloutMove, aJumpTakesTheFileOfItsDirectionAndOfTheWeapon)
    {
        const std::vector<std::string> files = { "meshes/characters/_male/mtjumploop.kf",
            "meshes/characters/_male/mtjumploopforward.kf", "meshes/characters/_male/mtjumploopleft.kf",
            "meshes/characters/_male/1hpjumploop.kf", "meshes/characters/_male/mtjumpland.kf",
            "meshes/characters/_male/sneakmtjumploopforward.kf", "meshes/characters/_male/2hajumploopforward.kf" };
        using Action = FalloutAction;
        // standing still: the file with no direction in its name
        EXPECT_EQ(chooseFalloutAction(mFolder, "", false, Action::JumpLoop, FalloutDirection::Forward, true, false, false, files),
            "meshes/characters/_male/mtjumploop.kf");
        // going: the file of the direction, and the forward one for a direction it has none for... which here is the bare one
        EXPECT_EQ(chooseFalloutAction(mFolder, "", false, Action::JumpLoop, FalloutDirection::Left, false, false, false, files),
            "meshes/characters/_male/mtjumploopleft.kf");
        EXPECT_EQ(chooseFalloutAction(mFolder, "", false, Action::JumpLoop, FalloutDirection::Backward, false, false, false, files),
            "meshes/characters/_male/mtjumploop.kf");
        // the weapon's own file first, then the hands free
        EXPECT_EQ(chooseFalloutAction(mFolder, "1hp", false, Action::JumpLoop, FalloutDirection::Forward, true, false, false, files),
            "meshes/characters/_male/1hpjumploop.kf");
        EXPECT_EQ(chooseFalloutAction(mFolder, "2ha", false, Action::JumpLoop, FalloutDirection::Forward, false, false, false, files),
            "meshes/characters/_male/2hajumploopforward.kf");
        // sneaking has its own
        EXPECT_EQ(chooseFalloutAction(mFolder, "", true, Action::JumpLoop, FalloutDirection::Forward, false, false, false, files),
            "meshes/characters/_male/sneakmtjumploopforward.kf");
        // landing
        EXPECT_EQ(chooseFalloutAction(mFolder, "", false, Action::JumpLand, FalloutDirection::Forward, false, false, false, files),
            "meshes/characters/_male/mtjumpland.kf");
        // nothing at all: empty, and the movement goes on with its gaits
        EXPECT_EQ(chooseFalloutAction(mFolder, "", false, Action::JumpLoop, FalloutDirection::Forward, true, false, false, {}), "");
        EXPECT_EQ(chooseFalloutAction("", "", false, Action::JumpLoop, FalloutDirection::Forward, true, false, false, files), "");
    }

    TEST_F(OpenFalloutRenderChooseFalloutMove, aTurnTakesTheFileOfTheWeaponTheSneakOrTheWaterAndFallsBackToTheHandsFree)
    {
        const std::vector<std::string> files = { "meshes/characters/_male/locomotion/mtturnleft.kf",
            "meshes/characters/_male/locomotion/mtturnright.kf", "meshes/characters/_male/1hpturnleft.kf",
            "meshes/characters/_male/sneakmtturnleft.kf", "meshes/characters/_male/swimmtturnleft.kf" };
        using Action = FalloutAction;
        const auto turn = [&](std::string_view prefix, bool sneak, Action action, bool swimming) {
            return chooseFalloutAction(mFolder, prefix, sneak, action, FalloutDirection::Forward, true, false, false, files,
                swimming);
        };
        EXPECT_EQ(turn("", false, Action::TurnLeft, false), "meshes/characters/_male/locomotion/mtturnleft.kf");
        EXPECT_EQ(turn("", false, Action::TurnRight, false), "meshes/characters/_male/locomotion/mtturnright.kf");
        // the weapon's own file first, and a weapon with none turns by the hands free
        EXPECT_EQ(turn("1hp", false, Action::TurnLeft, false), "meshes/characters/_male/1hpturnleft.kf");
        EXPECT_EQ(turn("2ha", false, Action::TurnLeft, false), "meshes/characters/_male/locomotion/mtturnleft.kf");
        EXPECT_EQ(turn("1hp", false, Action::TurnRight, false), "meshes/characters/_male/locomotion/mtturnright.kf");
        // sneaking has its own, and the water
        EXPECT_EQ(turn("", true, Action::TurnLeft, false), "meshes/characters/_male/sneakmtturnleft.kf");
        EXPECT_EQ(turn("", false, Action::TurnLeft, true), "meshes/characters/_male/swimmtturnleft.kf");
        // there is no file for swimming to the right: the character does not turn there by another
        EXPECT_EQ(turn("", false, Action::TurnRight, true), "");
    }

    TEST_F(OpenFalloutRenderChooseFalloutMove, swimmingTakesTheFilesOfSwimmingByTheGaitAndTheDirection)
    {
        const std::vector<std::string> files = { "meshes/characters/_male/swimmtidle.kf",
            "meshes/characters/_male/swimmtforward.kf", "meshes/characters/_male/swimmtfastforward.kf",
            "meshes/characters/_male/swimmtleft.kf" };
        using Action = FalloutAction;
        EXPECT_EQ(chooseFalloutAction(mFolder, "1hp", false, Action::Swim, FalloutDirection::Forward, true, false, false, files),
            "meshes/characters/_male/swimmtidle.kf");
        EXPECT_EQ(chooseFalloutAction(mFolder, "1hp", false, Action::Swim, FalloutDirection::Forward, false, false, false, files),
            "meshes/characters/_male/swimmtforward.kf");
        EXPECT_EQ(chooseFalloutAction(mFolder, "", false, Action::Swim, FalloutDirection::Forward, false, true, false, files),
            "meshes/characters/_male/swimmtfastforward.kf");
        // a way that has no fast file swims at the pace of the walk, and one that has no file at all swims forward
        EXPECT_EQ(chooseFalloutAction(mFolder, "", false, Action::Swim, FalloutDirection::Left, false, true, false, files),
            "meshes/characters/_male/swimmtleft.kf");
        EXPECT_EQ(chooseFalloutAction(mFolder, "", false, Action::Swim, FalloutDirection::Backward, false, false, false, files),
            "meshes/characters/_male/swimmtforward.kf");
        // a character with only the plain forward file swims backward running by it too (no fast file of any way)
        const std::vector<std::string> onlyForward = { "meshes/characters/_male/swimmtforward.kf" };
        EXPECT_EQ(
            chooseFalloutAction(mFolder, "", false, Action::Swim, FalloutDirection::Backward, false, true, false, onlyForward),
            "meshes/characters/_male/swimmtforward.kf");
    }

    TEST_F(OpenFalloutRenderChooseFalloutMove, sneakIdleIsThatOfTheWeaponOrTheHandsFree)
    {
        EXPECT_EQ(chooseFalloutSneakIdle(mFolder, "", false, mFiles), "meshes/characters/_male/sneakmtidle.kf");
        EXPECT_EQ(chooseFalloutSneakIdle(mFolder, "1hm", false, mFiles), "meshes/characters/_male/sneak1hmidle.kf");
        EXPECT_EQ(chooseFalloutSneakIdle(mFolder, "1hp", false, mFiles), "meshes/characters/_male/sneakmtidle.kf");
        EXPECT_EQ(chooseFalloutSneakIdle(mFolder, "", false, {}), "");
    }

    TEST(OpenFalloutRenderChooseFalloutDirection, isTheAxisWithTheLargerShare)
    {
        EXPECT_EQ(chooseFalloutDirection(100.f, 10.f, FalloutDirection::Forward), FalloutDirection::Forward);
        EXPECT_EQ(chooseFalloutDirection(-100.f, 10.f, FalloutDirection::Forward), FalloutDirection::Backward);
        EXPECT_EQ(chooseFalloutDirection(5.f, 100.f, FalloutDirection::Forward), FalloutDirection::Right);
        EXPECT_EQ(chooseFalloutDirection(5.f, -100.f, FalloutDirection::Forward), FalloutDirection::Left);
    }

    TEST(OpenFalloutRenderChooseFalloutDirection, keepsTheAxisItWasOnUntilTheOtherHasClearlyMore)
    {
        // on the diagonal it stays where it was
        EXPECT_EQ(chooseFalloutDirection(100.f, 110.f, FalloutDirection::Forward), FalloutDirection::Forward);
        EXPECT_EQ(chooseFalloutDirection(100.f, 110.f, FalloutDirection::Right), FalloutDirection::Right);
        EXPECT_EQ(chooseFalloutDirection(-100.f, 110.f, FalloutDirection::Backward), FalloutDirection::Backward);
        EXPECT_EQ(chooseFalloutDirection(100.f, -110.f, FalloutDirection::Left), FalloutDirection::Left);
        // and leaves when the other has clearly more
        EXPECT_EQ(chooseFalloutDirection(100.f, 200.f, FalloutDirection::Forward), FalloutDirection::Right);
        EXPECT_EQ(chooseFalloutDirection(200.f, 100.f, FalloutDirection::Right), FalloutDirection::Forward);
    }
}
