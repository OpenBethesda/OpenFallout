#ifndef OPENFALLOUT_COMPONENTS_ESM4_LOADCOBJ_H
#define OPENFALLOUT_COMPONENTS_ESM4_LOADCOBJ_H

#include <cstdint>
#include <string>
#include <vector>

#include <components/esm/defs.hpp>
#include <components/esm/formid.hpp>
#include <components/esm/path.hpp>

#include "alternatetexture.hpp"
#include "destruction.hpp"
#include "objectbounds.hpp"

namespace ESM4
{
    class Reader;

    /// A constructible object of Fallout 3 and New Vegas (COBJ). FalloutNV.exe's class BGSConstructibleObject is a
    /// miscellaneous item (it derives from TESObjectMISC), and its loader 0x4F96F0 reads only the sub-records kept
    /// here; it passes over any other (0x4F9A57), and so does this loader. No master of Fallout 3, New Vegas or TTW has
    /// one, but a plugin may.
    struct ConstructibleObject
    {
#pragma pack(push, 1)
        /// DATA, read by 0x4861F0 for the value (TESValueForm) and the weight (TESWeightForm) of the record
        struct Data
        {
            std::int32_t value = 0;
            float weight = 0.f;
        };
#pragma pack(pop)

        ESM::FormId mId; // from the header
        std::uint32_t mFlags = 0; // from the header, see enum type RecordFlag for details

        std::string mEditorId; // EDID
        ObjectBounds mBounds; // OBND
        std::string mFullName; // FULL
        ESM::Path mModel; // MODL
        std::vector<std::uint8_t> mModelTextures; // MODT, texture hashes of the model, not decoded
        std::vector<AlternateTexture> mModelAlternateTextures; // MODS
        std::uint8_t mModelFlags = 0; // MODD, FaceGen model flags
        std::string mIcon; // ICON
        std::string mSmallIcon; // MICO
        ESM::FormId mScriptId; // SCRI
        Data mData; // DATA
        ESM::FormId mRandomSound; // RNAM, kept at +0xAC (0x4F9A30) as a miscellaneous item keeps it
        ESM::FormId mCnam; // CNAM, a form kept at +0xB0 (0x4F9A51)
        Destruction mDestruction; // DEST, DSTD, DMDL, DMDT, DMDS and DSTF (0x4781E0 from 0x4F99FB)

        void load(ESM4::Reader& reader);

        static constexpr ESM::RecNameInts sRecordId = ESM::REC_COBJ4;
    };
}

#endif // OPENFALLOUT_COMPONENTS_ESM4_LOADCOBJ_H
