#include "apps/openfallout/mwclass/esm4npc.hpp"
#include "apps/openfallout/mwclass/falloutplayer.hpp"
#include "apps/openfallout/mwscript/charactertype.hpp"
#include "apps/openfallout/mwworld/player.hpp"

#include <components/esm4/loadnpc.hpp>

#include <gtest/gtest.h>

namespace OFScript
{
    namespace
    {
        // The viewer of GetVATSFrontTargetVisible is the player as a rule: taken for no character, it saw nothing
        TEST(FalloutCharacterTypeTest, thePlayerIsACharacter)
        {
            OFClass::ESM4Npc::registerSelf();
            OFClass::FalloutPlayer::registerSelf();
            ESM4::Npc record{};
            OFWorld::Player player(&record, ESM::RefNum{ .mIndex = 0x14, .mContentFile = 0 });
            EXPECT_TRUE(isCharacterOrCreature(player.getPlayer()));
        }

        TEST(FalloutCharacterTypeTest, nothingIsNoCharacter)
        {
            EXPECT_FALSE(isCharacterOrCreature(OFWorld::Ptr()));
        }
    }
}
