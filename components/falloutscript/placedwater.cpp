#include "placedwater.hpp"

#include <cmath>
#include <utility>

namespace FalloutScript::PlacedWater
{
    Box box(const Rotation& rotation, const Vec& centre, const Vec& halfExtents, float scale, float height)
    {
        // 0xA58550: (trace - 1) / 2, pi at or below -1, 0 at or above 1, else its arc cosine
        const double v = (static_cast<double>(rotation[0][0]) + rotation[1][1] + rotation[2][2] - 1.0) * 0.5;
        const double pi = 3.14159274; // 0x109AFC0, a float
        double angle = v <= -1.0 ? pi : v >= 1.0 ? 0.0 : std::acos(v);
        Box result;
        result.mCentre = centre; // 0x57C0AA: shape vfunc 0xB8
        result.mHalfExtents = halfExtents;
        result.mHeight = height;
        bool rotated = std::abs(angle) > 1.0e-5; // 0x1030F40
        if (rotated)
        {
            if (angle < 0.0) // 0x57BEF1 (never: the angle is 0 to pi)
                angle += 6.2831855;
            // 0x57BF2E: pi/2 (0x1030F38) or 3pi/2 (0x1030F30, never reached), within 1e-5
            if (std::abs(angle - 1.5707964) < 1.0e-5 || std::abs(angle - 4.712389) < 9.99999747e-06)
            {
                std::swap(result.mHalfExtents[0], result.mHalfExtents[1]);
                rotated = false;
            }
            if (std::abs(angle - 6.2831855) < 0.0001) // 0x1030F28 (never reached)
                rotated = false;
        }
        if (rotated)
        {
            result.mOriented = true;
            for (int i = 0; i < 3; ++i)
                result.mAxes[i] = { rotation[0][i], rotation[1][i], rotation[2][i] };
        }
        for (float& extent : result.mHalfExtents) // 0x57C0B5: times the world scale
            extent *= scale;
        return result;
    }

    bool holds(const Box& box, float x, float y)
    {
        const Vec point{ x, y, box.mCentre[2] };
        constexpr double slack = 0.01; // 0x1016408
        for (int i = 0; i < 3; ++i)
        {
            double distance = 0.0;
            if (box.mOriented)
                for (int j = 0; j < 3; ++j)
                    distance += static_cast<double>(box.mAxes[i][j]) * (point[j] - box.mCentre[j]);
            else
                distance = static_cast<double>(point[i]) - box.mCentre[i];
            if (std::abs(distance) - box.mHalfExtents[i] > slack)
                return false;
        }
        return true;
    }
}
