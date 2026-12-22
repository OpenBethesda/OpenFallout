#ifndef OPENFALLOUT_COMPONENTS_FALLOUTSCRIPT_ITEMCOPY_H
#define OPENFALLOUT_COMPONENTS_FALLOUTSCRIPT_ITEMCOPY_H

#include <algorithm>

namespace FalloutScript
{
    /// A copy that a repair made whole keeps its health of its own (extra 0x25, NV 0x7B5F5A), so it stays a stack apart
    /// from the plain copies, which have none: its condition is this number, and counts as 1000.
    constexpr int mendedCondition = 1001;

    /// The share of its health a copy has, 0 to 1
    constexpr double conditionShare(int condition)
    {
        return std::min(condition, 1000) / 1000.0;
    }

    /// A list shows a copy of a weapon or armor by one number: its condition (tenths of a percent of its health, 0 to
    /// 1000) with the mask of the mods installed in it over the ten low bits (a copy with no mods is its condition). A
    /// negative number names no copy (the best one, or the one that is on).
    constexpr int copyOf(int condition, int mods)
    {
        return condition | (mods << 10);
    }
    constexpr int copyCondition(int copy)
    {
        return copy < 0 ? copy : copy & 1023;
    }
    constexpr int copyMods(int copy)
    {
        return copy < 0 ? 0 : copy >> 10;
    }
}

#endif
