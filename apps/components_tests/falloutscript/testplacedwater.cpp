#include <components/falloutscript/placedwater.hpp>

#include <gtest/gtest.h>

#include <cmath>

namespace
{
    using namespace FalloutScript::PlacedWater;

    Rotation turnedAboutZ(float degrees)
    {
        const float t = degrees * 3.14159265f / 180.f;
        return Rotation{ Vec{ std::cos(t), -std::sin(t), 0.f }, Vec{ std::sin(t), std::cos(t), 0.f },
            Vec{ 0.f, 0.f, 1.f } };
    }

    TEST(FalloutScriptPlacedWaterTest, an_unturned_box_is_axis_aligned_and_scaled)
    {
        const Box water = box(turnedAboutZ(0.f), { 1000.f, 2000.f, 50.f }, { 256.f, 512.f, 0.f }, 2.f, 50.f);
        EXPECT_FALSE(water.mOriented);
        EXPECT_FLOAT_EQ(water.mHalfExtents[0], 512.f);
        EXPECT_FLOAT_EQ(water.mHalfExtents[1], 1024.f);
        EXPECT_TRUE(holds(water, 1000.f + 512.f, 2000.f));
        EXPECT_TRUE(holds(water, 1000.f + 512.009f, 2000.f)); // 0.01 of slack
        EXPECT_FALSE(holds(water, 1000.f + 512.1f, 2000.f));
        EXPECT_TRUE(holds(water, 1000.f, 2000.f - 1024.f));
    }

    TEST(FalloutScriptPlacedWaterTest, a_quarter_turn_either_way_swaps_x_and_y)
    {
        for (const float degrees : { 90.f, 270.f, -90.f })
        {
            const Box water = box(turnedAboutZ(degrees), { 0.f, 0.f, 0.f }, { 256.f, 512.f, 0.f }, 1.f, 0.f);
            EXPECT_FALSE(water.mOriented) << degrees;
            EXPECT_FLOAT_EQ(water.mHalfExtents[0], 512.f) << degrees;
            EXPECT_FLOAT_EQ(water.mHalfExtents[1], 256.f) << degrees;
        }
    }

    TEST(FalloutScriptPlacedWaterTest, any_other_turn_makes_an_oriented_box_even_a_half_turn)
    {
        const Box half = box(turnedAboutZ(180.f), { 0.f, 0.f, 0.f }, { 256.f, 512.f, 0.f }, 1.f, 0.f);
        EXPECT_TRUE(half.mOriented);
        EXPECT_TRUE(holds(half, 250.f, -500.f));
        const Box turned = box(turnedAboutZ(45.f), { 0.f, 0.f, 0.f }, { 100.f, 10.f, 0.f }, 1.f, 0.f);
        ASSERT_TRUE(turned.mOriented);
        // the long side runs along the model's x, turned 45 degrees toward +y
        EXPECT_TRUE(holds(turned, 60.f, 60.f));
        EXPECT_FALSE(holds(turned, 60.f, -60.f));
    }
}
