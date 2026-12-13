#ifndef OPENFALLOUT_COMPONENTS_FALLOUTSCRIPT_CHANGESMAP_H
#define OPENFALLOUT_COMPONENTS_FALLOUTSCRIPT_CHANGESMAP_H

#include <cstdint>
#include <utility>
#include <vector>

#include "savestate.hpp"
#include "script.hpp"

namespace FalloutScript
{
    /// The buckets of FalloutNV.exe's map of changed forms (BGSSaveLoadChangesMap, 0x845550 passes 0x13AF)
    constexpr std::uint32_t changesMapBuckets = 5039;

    /// The order a save writes the changed forms in (0x847850): the buckets ascending by form id mod 5039 (hash
    /// 0x6C6A60), and in a bucket from its front, where the form that was first marked latest is (a new key goes to
    /// the front, 0x844700). Each form comes with the number of its first mark, a later mark a higher number.
    std::vector<FormId> changesSaveOrder(std::vector<std::pair<FormId, std::uint64_t>> marks);

    /// The section of a save that holds that order (version 1): the count, then the forms
    void writeChangesOrder(SaveWriter& out, const std::vector<FormId>& order);
    /// The order a save holds, less the forms of a plugin that is not loaded now. A save made before the section has
    /// none, and its references keep the order the engine gives them.
    std::vector<FormId> readChangesOrder(SaveReader& in);
}

#endif
