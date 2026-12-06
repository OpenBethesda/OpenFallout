/*
  Copyright (C) 2020-2021 cc9cii

  This software is provided 'as-is', without any express or implied
  warranty.  In no event will the authors be held liable for any damages
  arising from the use of this software.

  Permission is granted to anyone to use this software for any purpose,
  including commercial applications, and to alter it and redistribute it
  freely, subject to the following restrictions:

  1. The origin of this software must not be misrepresented; you must not
     claim that you wrote the original software. If you use this software
     in a product, an acknowledgment in the product documentation would be
     appreciated but is not required.
  2. Altered source versions must be plainly marked as such, and must not be
     misrepresented as being the original software.
  3. This notice may not be removed or altered from any source distribution.

  cc9cii cc9c@iinet.net.au

  Much of the information on the data structures are based on the information
  from Tes4Mod:Mod_File_Format and Tes5Mod:File_Formats but also refined by
  trial & error.  See http://en.uesp.net/wiki for details.

*/
#ifndef ESM4_PACK_H
#define ESM4_PACK_H

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <components/esm/defs.hpp>
#include <components/esm/formid.hpp>

#include "script.hpp"

namespace ESM4
{
    class Reader;
    class Writer;

    struct AIPackage
    {
#pragma pack(push, 1)
        struct PKDT // data
        {
            std::uint32_t flags = 0;
            std::int32_t type = 0;
        };

        struct PSDT // schedule
        {
            std::uint8_t month = 0xff; // Any = 0xff
            std::uint8_t dayOfWeek = 0xff; // Any = 0xff
            std::uint8_t date = 0; // Any = 0
            std::uint8_t time = 0xff; // Any = 0xff
            std::uint32_t duration = 0;
        };

        struct PLDT // location
        {
            std::int32_t type = 0xff; // 0 = near ref, 1 = in cell, 2 = current loc, 3 = editor loc, 4 = obj id, 5 = obj
                                      // type, 0xff = no location data
            ESM::FormId32 location = 0; // uint32_t if type = 5
            std::int32_t radius = 0;
        };

        struct PTDT // target
        {
            std::int32_t type = 0xff; // 0 = specific ref, 1 = obj id, 2 = obj type, 0xff = no target data
            ESM::FormId32 target = 0; // uint32_t if type = 2
            std::int32_t distance = 0;
        };

        // NOTE: param1/param2 can be FormId or number, but assume FormId so that adjustFormId
        // can be called
        struct CTDA
        {
            std::uint8_t condition;
            std::uint8_t unknown1; // probably padding
            std::uint8_t unknown2; // probably padding
            std::uint8_t unknown3; // probably padding
            float compValue;
            std::int32_t fnIndex;
            ESM::FormId32 param1;
            ESM::FormId32 param2;
            std::uint32_t unknown4; // probably padding
        };
#pragma pack(pop)

        /// The dialogue data of a Dialogue package of Fallout 3 and New Vegas (PKDD)
        struct DialogueData
        {
            enum Type : std::int32_t
            {
                Conversation = 0,
                SayTo = 1,
            };

            float mFov = 0; // of the camera
            ESM::FormId32 mTopic = 0; // a DIAL, 0 for none (the greeting)
            std::uint32_t mFlags = 0;
            std::int32_t mType = Conversation; // a record too short to have it is a conversation
        };

        /// What a package of Fallout 3 and New Vegas does when it begins, ends or is changed.
        struct Event
        {
            bool mPresent = false; // the marker POBA, POEA or POCA, which has no data, was read
            ESM::FormId mIdle; // INAM, an IDLE
            ScriptDefinition mScript; // SCHR, SCDA, SCTX, SLSD, SCVR, SCRO and SCRV
            ESM::FormId mTopic; // TNAM, a DIAL
        };

        ESM::FormId mId; // from the header
        std::uint32_t mFlags; // from the header, see enum type RecordFlag for details

        std::string mEditorId;

        PKDT mData;
        PSDT mSchedule;
        PLDT mLocation;
        /// PLD2, the second location (Fallout 3 and New Vegas): for a Follow package the place of its row of steps
        /// (FalloutNV.exe stores it at +4 of the Follow data, 0x671E10, which the row chooser reads, 0x6777B0)
        std::optional<PLDT> mLocation2;
        PTDT mTarget;
        /// The float after the PTDT of Fallout 3 and New Vegas ([block+0xC], NV 0x84D030): the search radius of a place
        /// of kind 4 or 5 when it is above 0 (0x6728A0)
        float mTargetRadius = 0.f;
        DialogueData mDialogue;
        std::vector<CTDA> mConditions;
        std::vector<TargetCondition> mTargetConditions; // CTDA of 28 bytes, and of 20 bytes in Fallout 3

        Event mBegin; // POBA
        Event mEnd; // POEA
        Event mChange; // POCA

        void load(ESM4::Reader& reader);
        // void save(ESM4::Writer& writer) const;

        // void blank();
        static constexpr ESM::RecNameInts sRecordId = ESM::RecNameInts::REC_PACK4;
    };
}

#endif // ESM4_PACK_H
