#include <gtest/gtest.h>

#include <cmath>

#include <osg/Math>

#include "apps/openfallout/mwscript/falloutscripts.hpp"

namespace
{
    void expectNear(const osg::Vec3f& actual, const osg::Vec3f& expected)
    {
        EXPECT_NEAR(actual.x(), expected.x(), 1e-3f);
        EXPECT_NEAR(actual.y(), expected.y(), 1e-3f);
        EXPECT_NEAR(actual.z(), expected.z(), 1e-3f);
    }

    // NV 0x5C4BC6..0x5C4CDC: the axis Y of the 3D for 0 and 1, the axis X for 2 and 3; 1 and 2 take it away
    TEST(FalloutPlaceAtMe, theCentreOfTheRingMovesAlongTheAxesOfTheReference)
    {
        const osg::Vec3f at(1000.f, 2000.f, 30.f);
        const osg::Quat turned(osg::PI_2f, osg::Vec3f(0.f, 0.f, 1.f)); // Y now points along -X, X along +Y
        expectNear(OFScript::placeAtMeRingCentre(at, osg::Quat(), 50, 0), at + osg::Vec3f(0.f, 50.f, 0.f));
        expectNear(OFScript::placeAtMeRingCentre(at, osg::Quat(), 50, 1), at - osg::Vec3f(0.f, 50.f, 0.f));
        expectNear(OFScript::placeAtMeRingCentre(at, osg::Quat(), 50, 2), at - osg::Vec3f(50.f, 0.f, 0.f));
        expectNear(OFScript::placeAtMeRingCentre(at, osg::Quat(), 50, 3), at + osg::Vec3f(50.f, 0.f, 0.f));
        expectNear(OFScript::placeAtMeRingCentre(at, turned, 50, 0), at + osg::Vec3f(-50.f, 0.f, 0.f));
        expectNear(OFScript::placeAtMeRingCentre(at, turned, 50, 3), at + osg::Vec3f(0.f, 50.f, 0.f));
        // any other direction is forward (0x5C4C77, 0x5C4CD5)
        expectNear(OFScript::placeAtMeRingCentre(at, osg::Quat(), 50, 7), at + osg::Vec3f(0.f, 50.f, 0.f));
        expectNear(OFScript::placeAtMeRingCentre(at, osg::Quat(), 50, -1), at + osg::Vec3f(0.f, 50.f, 0.f));
    }

    // 0x5C4D69..0x5C4E07: x the cosine, y the sine, 100 units, an eighth of a turn apart from the start angle
    TEST(FalloutPlaceAtMe, thePointsOfTheRingAre100UnitsRoundTheCentre)
    {
        const osg::Vec3f centre(10.f, 20.f, 5.f);
        expectNear(OFScript::placeAtMeRingPoint(centre, 1, 0.f), centre + osg::Vec3f(100.f, 0.f, 0.f));
        expectNear(OFScript::placeAtMeRingPoint(centre, 3, 0.f), centre + osg::Vec3f(0.f, 100.f, 0.f));
        expectNear(OFScript::placeAtMeRingPoint(centre, 5, 0.f), centre + osg::Vec3f(-100.f, 0.f, 0.f));
        const float start = 0.3f;
        expectNear(OFScript::placeAtMeRingPoint(centre, 2, start),
            centre + osg::Vec3f(std::cos(start + osg::PI_4f), std::sin(start + osg::PI_4f), 0.f) * 100.f);
    }

    // 0x5C51E5..0x5C524B: back towards the reference by half the size of the object
    TEST(FalloutPlaceAtMe, aBlockedPointComesBackTowardsTheReference)
    {
        expectNear(
            OFScript::placeAtMePullBack(osg::Vec3f(100.f, 0.f, 0.f), osg::Vec3f(), 30.f), osg::Vec3f(70.f, 0.f, 0.f));
        expectNear(OFScript::placeAtMePullBack(osg::Vec3f(0.f, -40.f, 0.f), osg::Vec3f(0.f, 60.f, 0.f), 10.f),
            osg::Vec3f(0.f, -30.f, 0.f));
    }
}
