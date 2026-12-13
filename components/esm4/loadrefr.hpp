/*
  Copyright (C) 2015-2016, 2018, 2020-2021 cc9cii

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
#ifndef ESM4_REFR_H
#define ESM4_REFR_H

#include <cstdint>
#include <optional>
#include <vector>

#include "reference.hpp" // EnableParent

#include <components/esm/defs.hpp>
#include <components/esm/position.hpp>
#include <components/esm/refid.hpp>

namespace ESM4
{
    class Reader;
    class Writer;

    enum MapMarkerType
    {
        Map_None = 0x00, // ?
        Map_Camp = 0x01,
        Map_Cave = 0x02,
        Map_City = 0x03,
        Map_ElvenRuin = 0x04,
        Map_FortRuin = 0x05,
        Map_Mine = 0x06,
        Map_Landmark = 0x07,
        Map_Tavern = 0x08,
        Map_Settlement = 0x09,
        Map_DaedricShrine = 0x0A,
        Map_OblivionGate = 0x0B,
        Map_Unknown = 0x0C // ? (door icon)
    };

    struct TeleportDest
    {
        ESM::FormId destDoor;
        ESM::Position destPos;
        std::uint32_t flags = 0; // 0x01 no alarm (only in TES5)
        ESM::FormId transitionInterior;
    };

    struct RadioStationData
    {
        /// Whether the reference has the subrecord (XRDO) at all: a radio station placed in the world has it
        bool present = false;
        float rangeRadius = 0.f;
        // 0 radius, 1 everywhere, 2 worldspace and linked int, 3 linked int, 4 current cell only
        std::uint32_t broadcastRange = 0;
        float staticPercentage = 0.f;
        ESM::FormId posReference; // only used if broadcastRange == 0
    };

    /// The volume of a trigger, a marker or a portal (XPRM, 32 bytes in Fallout 3 and New Vegas): the half extents of a
    /// box (the reference is at the centre, so a box on the floor has its z one half height above it), the radius of
    /// a sphere (the same number three times) or the sides of a plane (the y is its thickness, 1 at most)
    struct Primitive
    {
        enum Type : std::uint32_t
        {
            None = 0,
            Box = 1,
            Sphere = 2,
            Plane = 3,
        };

        float mBounds[3] = { 0, 0, 0 };
        float mColor[3] = { 0, 0, 0 };
        float mAlpha = 0; // how the editor draws it
        std::uint32_t mType = None;
    };

    struct Reference
    {
        ESM::FormId mId; // from the header

        ESM::RefId mParent; // cell FormId, from the loading sequence
                            // NOTE: for exterior cells it will be the dummy cell FormId

        std::uint32_t mFlags; // from the header, see enum type RecordFlag for details

        std::string mEditorId;
        std::string mFullName;
        ESM::FormId mBaseObj;

        ESM::Position mPos;
        float mScale = 1.0f;
        ESM::FormId mOwner;
        ESM::FormId mGlobal;
        /// Fallout, XEZN: its own encounter zone (NV extra data 0x74, 0x567D20), none when it takes its cell's
        ESM::FormId mEncounterZone;
        std::int32_t mFactionRank = -1;
        bool mPlacedMissile = false; // read from a PMIS (a placed missile), not a REFR or a PGRE
        /// XACT: the bit 1 (use the default activation), 4 (open) and 8 (open by default) of ExtraAction (NV 0x414923)
        bool mHasActionFlags = false;
        std::uint32_t mActionFlags = 0;
        /// XAPD (or the low byte of XACR's flags): bit 1, only the parents of XAPR may activate it (FalloutNV.exe
        /// 0x41EB60, ExtraActivateRef +0x14)
        std::uint8_t mActivateParentFlags = 0;
        /// XAPR and XACR: the references that may activate it, each with the delay of the activation that it passes on
        /// (ExtraActivateRef +0xC, 0x415966, 0x415AF0)
        struct ActivateParent
        {
            ESM::FormId mRef;
            float mDelay = 0.f;
        };
        std::vector<ActivateParent> mActivateParents;

        bool mIsMapMarker = false;
        std::uint16_t mMapMarker{ 0 };
        // FNAM of a map marker (Fallout 3 and New Vegas): 0x01 visible, 0x02 can be travelled to
        std::uint8_t mMapMarkerFlags = 0;

        EnableParent mEsp;

        std::int32_t mCount = 1; // only if > 1

        ESM::FormId mAudioLocation;

        /// An audio marker of New Vegas (MMRK): the place that its media location controller (CNAM, above) plays
        /// music at, out to a radius (XRDS). The two trigger shares (MNAM, NNAM: 0.33 and 0.67 in the game's files)
        /// say how far in the middle and inner layers come in, BNAM is a flag of the marker.
        struct AudioMarker
        {
            bool mIsMarker = false;
            float mRadius = 0.f;
            float mLayer2Trigger = 0.f;
            float mLayer3Trigger = 0.f;
            std::uint32_t mFlags = 0;
        };
        AudioMarker mAudioMarker;

        RadioStationData mRadio;

        TeleportDest mDoor;
        /// Fallout, XNDP: the navigation mesh at the door and its triangle there (NV 0x4148B9 stores the 8 bytes as the
        /// extra data of type 0x5A, 0x42E2C0); the search over meshes goes to the mesh at the linked door (0x6B89D7)
        ESM::FormId mNavMeshDoorMesh;
        std::uint16_t mNavMeshDoorTriangle = 0;
        bool mIsLocked = false;
        std::int8_t mLockLevel = 0;
        /// The flags of the lock (XLOC, 4 bytes after the key): 0x04 is a leveled lock
        std::uint32_t mLockFlags = 0;
        /// Fallout: a door that is open until something closes it (the empty subrecord ONAM)
        bool mOpenByDefault = false;
        ESM::FormId mKey;

        ESM::FormId mTargetRef;

        std::vector<LinkedReference> mLinkedRefs;

        std::optional<Primitive> mPrimitive;

        void load(ESM4::Reader& reader);
        // void save(ESM4::Writer& writer) const;

        void blank();

        static constexpr ESM::RecNameInts sRecordId = ESM::REC_REFR4;
    };
}

#endif // ESM4_REFR_H
