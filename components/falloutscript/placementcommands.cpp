#include "placementcommands.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "arguments.hpp"

namespace FalloutScript
{
    namespace
    {
        constexpr double pi = 3.14159265358979323846;

        /// The axis a script names: the byte X, Y or Z, upper case only (FalloutNV.exe 0x59C0FD-0x59C10D for GetPos,
        /// 0x5C0777-0x5C0787 for SetPos); -1 for anything else
        int axisOf(const CallContext& call, std::size_t index)
        {
            switch (intArgument(call, index))
            {
                case 'X':
                    return 0;
                case 'Y':
                    return 1;
                case 'Z':
                    return 2;
                default:
                    return -1;
            }
        }

        /// The angle stored (a float), times the exe's 57.2957763671875 (0x102f248), with no wrap (0x59c1b9-0x59c1d9)
        double toDegrees(double radians)
        {
            return static_cast<float>(radians) * 57.2957763671875;
        }

        /// Degrees times the exe's 0.01745329238474369 (0x1023128), stored as a float
        double toRadians(double degrees)
        {
            return static_cast<float>(degrees * 0.01745329238474369);
        }

        /// The heading of a character as 0x4b1480 does it: fmod by the float 2 pi (0x101ff50, through the C fmod
        /// 0xEC9130 at 0x4B1536), after adding it once to a negative angle. fmod keeps the sign, so an angle below
        /// -2 pi stays negative (SetAngle Z -450 reads back -90); the rest lands in [0, 2 pi).
        double wrappedHeading(double radians)
        {
            constexpr float turn = 6.2831854820251465f;
            float angle = static_cast<float>(radians);
            if (angle < 0)
                angle = std::fmod(static_cast<float>(angle + 6.2831854820251465), turn);
            else if (angle >= turn)
                angle = std::fmod(angle, turn);
            return angle;
        }

        /// The largest coordinate or angle (units, degrees) that a script can give: a unit is about a centimetre and a
        /// half, so this is a world of ten thousand kilometres, far outside any map, and still a number that a float
        /// holds with room for the sum of two of them and for the index of an exterior cell that fits an int
        constexpr double largest = 1.0e9;

        /// A number that a script computed can be anything; a place is not
        double finite(double value)
        {
            return std::isfinite(value) ? std::clamp(value, -largest, largest) : 0.0;
        }

        /// The angle in degrees from where the reference faces to the direction of the target, from -180 to 180 and
        /// positive when the target is to the right (clockwise seen from above). The heights do not count. Two
        /// references on one place give the direction of 270 degrees, which is what the games do.
        double headingAngle(const Placement& self, const Placement& target)
        {
            const double dx = target.mPosition[0] - self.mPosition[0];
            const double dy = target.mPosition[1] - self.mPosition[1];
            // The bearing runs from the y axis towards the x axis
            double bearing;
            if (dy == 0)
                bearing = dx > 0 ? pi / 2 : 3 * pi / 2;
            else
                bearing = std::atan(dx / dy) + (dy < 0 ? pi : 0.0);
            return std::remainder(bearing - self.mAngle[2], 2 * pi) * 180.0 / pi;
        }

        void moveToMarker(PlacementWorld& world, CallContext& call, bool withFade)
        {
            const FormId target = formArgument(call, 0);
            if (call.mReference == 0 || target == 0)
                return;
            const std::array<double, 3> offset{ finite(argument(call, 1)), finite(argument(call, 2)),
                finite(argument(call, 3)) };
            if (withFade)
                world.moveToWithFade(call.mReference, target, offset);
            else
                world.moveTo(call.mReference, target, offset);
        }
    }

    void addPlacementCommands(Interpreter& interpreter, PlacementWorld& world)
    {
        interpreter.setHandler("MoveToMarker", [&world](CallContext& call) {
            moveToMarker(world, call, false);
            return 0.0;
        });
        interpreter.setHandler("MoveToMarkerWithFade", [&world](CallContext& call) {
            moveToMarker(world, call, true);
            return 0.0;
        });
        interpreter.setHandler("GetPos", [&world](CallContext& call) {
            const int axis = axisOf(call, 0);
            Placement where;
            if (call.mReference == 0 || axis < 0 || !world.placement(call.mReference, where))
                return 0.0;
            return where.mPosition[axis];
        });
        interpreter.setHandler("GetAngle", [&world](CallContext& call) {
            const int axis = axisOf(call, 0);
            Placement where;
            if (call.mReference == 0 || axis < 0 || !world.placement(call.mReference, where))
                return 0.0;
            return toDegrees(where.mAngle[axis]);
        });
        // The executables answer for characters and creatures only
        interpreter.setHandler("GetHeadingAngle", [&world](CallContext& call) {
            Placement self;
            Placement target;
            const FormId other = formArgument(call, 0);
            if (call.mReference == 0 || other == 0 || !world.isActor(call.mReference)
                || !world.placement(call.mReference, self) || !world.placement(other, target))
                return 0.0;
            return headingAngle(self, target);
        });
        interpreter.setHandler("GetScale", [&world](CallContext& call) {
            Placement where;
            if (call.mReference == 0 || !world.placement(call.mReference, where))
                return 0.0;
            return where.mScale;
        });
        // The scale is written with two decimals and read back (sprintf "%.2f" and atof, 0x5674f4-0x56751f), then held
        // between the float 0.01 and 10 (0x567525-0x56754b)
        interpreter.setHandler("SetScale", [&world](CallContext& call) {
            if (call.mReference == 0)
                return 0.0;
            char text[64];
            std::snprintf(
                text, sizeof(text), "%.2f", static_cast<double>(static_cast<float>(finite(argument(call, 0)))));
            float scale = static_cast<float>(std::atof(text));
            if (scale < 0.01f)
                scale = 0.01f;
            else if (scale > 10.0f)
                scale = 10.0f;
            world.setScale(call.mReference, scale);
            return 0.0;
        });
        interpreter.setHandler("SetPos", [&world](CallContext& call) {
            const int axis = axisOf(call, 0);
            if (call.mReference != 0 && axis >= 0)
                world.setPosition(call.mReference, axis, finite(argument(call, 1)));
            return 0.0;
        });
        interpreter.setHandler("SetAngle", [&world](CallContext& call) {
            const int axis = axisOf(call, 0);
            if (call.mReference == 0 || axis < 0)
                return 0.0;
            const double radians = toRadians(finite(argument(call, 1)));
            // A character's heading is wrapped (0x5757e8-0x57580c)
            world.setAngle(
                call.mReference, axis, axis == 2 && world.isActor(call.mReference) ? wrappedHeading(radians) : radians);
            return 0.0;
        });
    }
}
