#include <components/falloutscript/changesmap.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

namespace
{
    using FalloutScript::changesSaveOrder;
    using testing::ElementsAre;

    // NV 0x847850 over 0x845550's 5039 buckets, keys at the front of their bucket (0x844700)
    TEST(FalloutScriptChangesMapTest, theSaveWritesTheBucketsInOrderAndEachFromTheLatestFirstMark)
    {
        // 0x14 and 0x14 + 5039 share bucket 20; 0x0100000A is in bucket 2395 and 0x03 in bucket 3
        constexpr std::uint32_t sameBucket = 0x14 + 5039;
        const std::uint32_t other = 0x0100000A;
        EXPECT_EQ(other % 5039, 2395u);
        EXPECT_THAT(changesSaveOrder({ { 0x14, 1 }, { other, 2 }, { sameBucket, 3 }, { 0x03, 4 } }),
            ElementsAre(0x03u, sameBucket, 0x14u, other));
    }

    // NV 0x847DF0 pass 1 (0x8458B0 in file order) then the next save: a loaded bucket comes out reversed
    TEST(FalloutScriptChangesMapTest, aBucketRebuiltInTheOrderOfASaveIsWrittenReversed)
    {
        constexpr std::uint32_t first = 0x14;
        constexpr std::uint32_t second = 0x14 + 5039;
        const std::vector<std::uint32_t> saved = changesSaveOrder({ { first, 1 }, { second, 2 } });
        ASSERT_THAT(saved, ElementsAre(second, first));
        std::vector<std::pair<std::uint32_t, std::uint64_t>> rebuilt;
        std::uint64_t mark = 0;
        for (const std::uint32_t form : saved)
            rebuilt.emplace_back(form, ++mark);
        EXPECT_THAT(changesSaveOrder(rebuilt), ElementsAre(first, second));
    }

    // The section of version 1: a form whose plugin is gone is left out, a made object (0xFF) is kept as it is
    TEST(FalloutScriptChangesMapTest, theSavedOrderIsReadBackWithoutTheFormsOfAPluginThatIsGone)
    {
        FalloutScript::SaveWriter out;
        FalloutScript::writeChangesOrder(out, { 0x03, 0x0200000A, 0xFF000801, 0x01000014 });
        FalloutScript::SaveReader in(out.bytes(), [](std::uint32_t form) -> std::optional<std::uint32_t> {
            if ((form >> 24) == 0x02)
                return std::nullopt;
            return form;
        });
        EXPECT_THAT(FalloutScript::readChangesOrder(in), ElementsAre(0x03u, 0xFF000801u, 0x01000014u));
    }
}
