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

*/
#ifndef ESM4_READER_H
#define ESM4_READER_H

#include <cstddef>
#include <filesystem>
#include <istream>
#include <map>
#include <memory>
#include <unordered_map>
#include <vector>

#include "cellgrid.hpp"
#include "common.hpp"
#include "loadtes4.hpp"

#include <components/esm/formid.hpp>
#include <components/esm/path.hpp>
#include <components/files/istreamptr.hpp>

namespace ToUTF8
{
    class StatelessUtf8Encoder;
}

namespace VFS
{
    class Manager;
}

namespace ESM4
{
#pragma pack(push, 1)
    // NOTE: the label field of a group is not reliable (http://www.uesp.net/wiki/Tes4Mod:Mod_File_Format)
    union GroupLabel
    {
        std::uint32_t value; // formId, blockNo or raw int representation of type
        char recordType[4]; // record type in ascii
        std::int16_t grid[2]; // grid y, x (note the reverse order)
    };

    struct GroupTypeHeader
    {
        std::uint32_t typeId;
        std::uint32_t groupSize; // includes the 24 bytes (20 for TES4) of header (i.e. this struct)
        GroupLabel label; // format based on type
        std::int32_t type;
        std::uint16_t stamp; // & 0xff for day, & 0xff00 for months since Dec 2002 (i.e. 1 = Jan 2003)
        std::uint16_t unknown;
        std::uint16_t version; // not in TES4
        std::uint16_t unknown2; // not in TES4
    };

    struct RecordTypeHeader
    {
        std::uint32_t typeId;
        std::uint32_t dataSize; // does *not* include 24 bytes (20 for TES4) of header
        std::uint32_t flags;
        ESM::FormId32 id;
        std::uint32_t revision;
        std::uint16_t version; // not in TES4
        std::uint16_t unknown; // not in TES4

        ESM::FormId getFormId() const { return ESM::FormId::fromUint32(id); }
    };

    union RecordHeader
    {
        GroupTypeHeader group;
        RecordTypeHeader record;
    };

    struct SubRecordHeader
    {
        std::uint32_t typeId;
        std::uint16_t dataSize;
    };
#pragma pack(pop)

    /// A sub-record that the sub-record XXXX gave an extended size, for those that do not fit the 16 bits of a header.
    struct ExtendedSubRecord
    {
        std::uint32_t mType;
        std::uint32_t mSize;
    };

    //                                                   bytes read from group, updated by
    //                                                   getRecordHeader() in advance
    //                                                     |
    //                                                     v
    typedef std::vector<std::pair<ESM4::GroupTypeHeader, std::uint32_t>> GroupStack;

    struct ReaderContext
    {
        std::filesystem::path filename; // in case we need to reopen to restore the context
        std::uint32_t modIndex; // the sequential position of this file in the load order:
        //  0x00 reserved, 0xFF in-game (see notes below)

        // position in the vector = mod index of master files above
        // value = adjusted mod index based on all the files loaded so far
        std::vector<std::uint32_t> parentFileIndices;

        // Number of bytes read for each record/group header: 24 by default, or 20 for TES4.
        // The stream constructor probes the four bytes at offset 20: HEDR selects 20-byte headers; otherwise it uses
        // 24. Callers using another setup must select the size before reading a record header.
        std::size_t recHeaderSize;

        std::streampos filePos; // assume that the record header will be re-read once
        //  the context is restored

        // for keeping track of things
        std::size_t fileRead; // number of bytes read, incl. the current record

        GroupStack groupStack; // keep track of bytes left to find when a group is done
        RecordHeader recordHeader; // header of the current record or group being processed
        SubRecordHeader subRecordHeader; // header of the current sub record being processed
        std::uint32_t recordRead; // bytes read from the sub records, incl. the current one

        ESM::FormId currWorld; // formId of current world - for grouping CELL records
        ESM::FormId currCell; // formId of current cell
        // FIXME: try to get rid of these two members, seem like massive hacks
        CellGrid currCellGrid; // TODO: should keep a map of cell formids
        bool cellGridValid;

        ReaderContext();
    };

    enum class LocalizedStringType
    {
        Strings,
        ILStrings,
        DLStrings,
    };

    class Reader
    {
        VFS::Manager const* mVFS;
        Header mHeader; // ESM4 header
        unsigned int mFileFormVersion = 0; // the form version of the TES4 record, which is 0 where records have none

        ReaderContext mCtx;

        const ToUTF8::StatelessUtf8Encoder* mEncoder;

        std::size_t mFileSize;

        Files::IStreamPtr mStream;
        Files::IStreamPtr mSavedStream; // mStream is saved here while using deflated memory stream

        Files::IStreamPtr mStrings;
        Files::IStreamPtr mILStrings;
        Files::IStreamPtr mDLStrings;

        std::unordered_map<ESM::FormId, std::string> mLStringIndex;

        std::vector<Reader*>* mGlobalReaderList = nullptr;

        bool mIgnoreMissingLocalizedStrings = false;

        // Bytes of the current record that the last getSubRecordHeader() had not read when it was called.
        std::uint32_t mUnreadRecordBytes = 0;

        // The sub-records the last getSubRecordHeader() skipped, because a XXXX sub-record gave them an extended size.
        std::vector<ExtendedSubRecord> mExtendedSubRecords;

        bool readSubRecordHeader();

        void buildLStringIndex(LocalizedStringType stringType, std::string_view prefix);

        void buildLStringIndex(LocalizedStringType stringType, std::istream& stream);

        std::string readLocalizedString(LocalizedStringType type, std::istream& stream);

        inline bool hasLocalizedStrings() const { return (mHeader.mFlags & Rec_Localized) != 0; }

        void getLocalizedStringImpl(const ESM::FormId stringId, std::string& str);

        // Attach a stream, record its filename and size, and seek to its beginning. Does not parse the TES4 header.
        void openRaw(Files::IStreamPtr&& stream, const std::filesystem::path& filename);

        // Legacy stream opener. Its current implementation probes the stream but does not finish loading it; after
        // the minimum-size check it throws "Unknown file format" even when the TES4 signature was found.
        void open(Files::IStreamPtr&& stream, const std::filesystem::path& filename);

        Reader() = default;

        bool getStringImpl(std::string& str, std::size_t size, std::istream& stream, bool hasNull = false);

    public:
        // Opens an already-created stream, selecting 20-byte record headers when the four bytes at offset 20 are
        // HEDR, and 24-byte headers otherwise. Reads the TES4 header and builds the localized-string index when
        // applicable. A non-TES4 first record or rejected TES4 header data can raise an exception.
        Reader(Files::IStreamPtr&& esmStream, const std::filesystem::path& filename, VFS::Manager const* vfs,
            const ToUTF8::StatelessUtf8Encoder* encoder, bool ignoreMissingLocalizedStrings = false);

        ~Reader();

        // Uses the legacy stream opener above; currently does not complete loading and throws.
        void open(const std::filesystem::path& filename);

        void close();

        inline bool isEsm4() const { return true; }

        const std::vector<ESM::MasterData>& getGameFiles() const { return mHeader.mMaster; }
        /// The ESM flag of the file's TES4 header (FalloutNV.exe [file+0x3E8] & 1, 0x4716B5)
        inline bool isMasterFile() const { return (mHeader.mFlags & Rec_ESM) != 0; }

        inline int getRecordCount() const { return mHeader.mData.records; }
        inline const std::string getAuthor() const { return mHeader.mAuthor; }
        inline int getFormat() const { return 0; } // prob. not relevant for ESM4
        inline const std::string getDesc() const { return mHeader.mDesc; }

        inline std::filesystem::path getFileName() const { return mCtx.filename; } // not used

        inline bool hasMoreRecs() const { return (mFileSize - mCtx.fileRead) > 0; }

        // Methods added for updating loading progress bars
        inline std::size_t getFileSize() const { return mFileSize; }
        inline std::size_t getFileOffset() const { return mSavedStream ? mSavedStream->tellg() : mStream->tellg(); }

        // Methods added for saving/restoring context
        // Capture the position/context for the current record. Call immediately after a successful getRecordHeader().
        ReaderContext getContext();

        // Restore a captured context and re-read its record header; returns whether that header was read in full.
        // The caller must have reopened the same file if needed.
        bool restoreContext(const ReaderContext& ctx);

        template <typename T>
        inline void get(T& t)
        {
            mStream->read((char*)&t, sizeof(T));
        }

        // Use getFormId instead
        void get(ESM::FormId& value) = delete;

        template <typename T>
        bool getExact(T& t)
        {
            mStream->read((char*)&t, sizeof(T));
            return mStream->gcount() == sizeof(T); // FIXME: try/catch block needed?
        }

        // for arrays
        inline bool get(void* p, std::size_t size)
        {
            mStream->read((char*)p, size);
            return mStream->gcount() == (std::streamsize)size; // FIXME: try/catch block needed?
        }

        // Select the number of bytes getRecordHeader() reads. Set before that call.
        void setRecHeaderSize(const std::size_t size);

        inline unsigned int esmVersion() const { return mHeader.mData.version.ui; }
        inline float esmVersionF() const { return mHeader.mData.version.f; }
        inline unsigned int numRecords() const { return mHeader.mData.records; }

        inline bool hasFormVersion() const { return mCtx.recHeaderSize == sizeof(RecordHeader); }
        inline unsigned int formVersion() const { return mCtx.recordHeader.record.version; }

        // Whether the file is one of Fallout 3 or New Vegas, as opposed to Oblivion, Skyrim or Fallout 4, which have
        // records of the same types with other sub-records. It does not depend on the record that was read last.
        bool isFalloutFile() const;

        void buildLStringIndex();
        void getLocalizedString(std::string& str);

        // Read the selected record/group header (20 bytes for TES4, 24 bytes otherwise). Returns true only when the
        // full selected size was read; check the result before using hdr(). After a record header, read or skip its
        // data before requesting the next header. After a group header, enter or skip the group.
        // A short read still mutates the header and byte counters; false is not a rollback or a clean-EOF guarantee.
        bool getRecordHeader();

        inline const RecordHeader& hdr() const { return mCtx.recordHeader; }

        const GroupTypeHeader& grp(std::size_t pos = 0) const;

        // Supply this file's load-order index before reading/adjusting form IDs. updateModIndices() also needs to be
        // called first when references to the file's masters must be remapped.
        void setModIndex(std::uint32_t index) { mCtx.modIndex = index; }
        std::uint32_t modIndex() const { return mCtx.modIndex; }

        // Map each TES4 master to its already-loaded file index. Throws std::runtime_error if any listed master is
        // absent from fileToModIndex.
        void updateModIndices(const std::map<std::string, int>& fileToModIndex);

        // Throws std::runtime_error until a valid cell grid has been set.
        const CellGrid& currCellGrid() const;

        inline bool hasCellGrid() const { return mCtx.cellGridValid; }

        // This is set while loading a CELL record (XCLC sub record) and invalidated
        // each time loading a CELL (see clearCellGrid())
        inline void setCurrCellGrid(const CellGrid& currCell)
        {
            mCtx.cellGridValid = true;
            mCtx.currCellGrid = currCell;
        }

        // FIXME: This is called each time a new CELL record is read.  Rather than calling this
        // methos explicitly, mCellGridValid should be set automatically somehow.
        //
        // Cell 2c143 is loaded immedicatly after 1bdb1 and can mistakely appear to have grid 0, 1.
        inline void clearCellGrid() { mCtx.cellGridValid = false; }

        // Should be set at the beginning of a CELL load
        inline void setCurrCell(ESM::FormId formId) { mCtx.currCell = formId; }

        inline ESM::FormId currCell() const { return mCtx.currCell; }

        // Should be set at the beginning of a WRLD load
        inline void setCurrWorld(ESM::FormId formId) { mCtx.currWorld = formId; }

        inline ESM::FormId currWorld() const { return mCtx.currWorld; }

        // Prepare the record payload for reading. Call after a successful getRecordHeader() and before reading any
        // payload bytes. Compressed payloads are inflated here; decompression failures can throw.
        void getRecordData(bool dump = false);

        // Skip the unread part of the current record. Call after its header; a partial skip is allowed. Throws if
        // sub-record accounting says more bytes have been consumed than the record contains.
        void skipRecordData();

        // Skip to the end of a record after a loader gave up part-way through (for example, by throwing). Use this
        // instead of skipRecordData(): sub-record accounting includes a whole payload when its header is read, even
        // if the loader did not consume that payload. recordStart must have been captured immediately after the
        // record header; the operation positions the file stream after the record and marks its data consumed.
        void skipFailedRecord(const ReaderContext& recordStart);

        // Return to the first sub-record to read the current record again. recordStart must have been captured
        // immediately after its header, and the record data must not have been given up with skipFailedRecord() or
        // by requesting the next header. A compressed record is inflated again when needed.
        void rewindRecordData(const ReaderContext& recordStart);

        // Skip the remaining part of the group
        // Note: assumes the header was read correctly and group was pushed onto the stack
        void skipGroupData();

        // Skip the group without pushing onto the stack
        // Note: assumes the header was read correctly and group was not pushed onto the stack
        // (expected to be used during development only while some groups are not yet supported)
        void skipGroup();

        // Advance to the next sub-record header. Call after the record payload is ready and after the preceding
        // sub-record's data has been read or skipped. Returns true for a readable header and false when no complete
        // header is available (including end of record or a truncated file); do not use subRecordHeader() on false.
        // A sub-record whose size was extended by XXXX is skipped with its XXXX header, and the following header is
        // returned; see skippedExtendedSubRecords().
        bool getSubRecordHeader();

        // The type and the extended size of each sub-record that the last getSubRecordHeader() skipped. They come
        // before the sub-record that it returned, if it returned one.
        inline const std::vector<ExtendedSubRecord>& skippedExtendedSubRecords() const { return mExtendedSubRecords; }

        // Manally update (i.e. increase) the bytes read after SUB_XXXX
        inline void updateRecordRead(std::uint32_t subSize) { mCtx.recordRead += subSize; }

        inline const SubRecordHeader& subRecordHeader() const { return mCtx.subRecordHeader; }

        // Whether the data size of the current subrecord ends inside the current record.
        // Note: only meaningful after getSubRecordHeader(), before the next one is read
        // Note: getRecordData() sets the size of a compressed record 4 bytes below the inflated size
        inline bool subRecordFitsRecord() const
        {
            const std::uint32_t slack = (mCtx.recordHeader.record.flags & Rec_Compressed) != 0 ? 4 : 0;
            return mCtx.recordRead <= mCtx.recordHeader.record.dataSize + slack;
        }

        // Bytes remaining in the record payload when the last sub-record header read was attempted. This can be
        // nonzero when getSubRecordHeader() returns false because fewer than 6 bytes remain, and can help distinguish
        // that case from a clean end of record. It does not guarantee that a partial header or payload was read.
        inline std::uint32_t unreadRecordBytes() const { return mUnreadRecordBytes; }

        // Skip the data part of a subrecord
        // Note: assumes the header was read correctly and nothing else was read
        void skipSubRecordData();

        // Special for a subrecord following a XXXX subrecord
        void skipSubRecordData(std::uint32_t size);

        // Get a subrecord of a particular type and data type
        template <typename T>
        bool getSubRecord(const std::uint32_t type, T& t)
        {
            ESM4::SubRecordHeader hdr;
            if (!getExact(hdr) || (hdr.typeId != type) || (hdr.dataSize != sizeof(T)))
                return false;

            return get(t);
        }

        // Remap a raw form ID using the master-file index map and this file's mod index. Set the load-order index
        // and, when needed, the master map before adjusting IDs.
        void adjustFormId(ESM::FormId& id) const;

        // Temporary. Doesn't support mod index > 255
        void adjustFormId(ESM::FormId32& id) const;

        // Read a 32-bit form ID at the current payload position and adjust it. Returns false if all four bytes could
        // not be read; in that case id is unchanged.
        bool getFormId(ESM::FormId& id);

        // Return the current record header's form ID after load-order adjustment. Requires a successfully read record
        // header and is for record headers, not group headers.
        ESM::FormId getFormIdFromHeader() const;

        void adjustGRUPFormId();

        // Note: uses the string size from the subrecord header rather than checking null termination
        bool getZString(std::string& str) { return getStringImpl(str, mCtx.subRecordHeader.dataSize, *mStream, true); }
        bool getString(std::string& str) { return getStringImpl(str, mCtx.subRecordHeader.dataSize, *mStream); }

        bool getZString(ESM::Path& path)
        {
            std::string value;
            const bool result = getZString(value);
            path = std::move(value);
            return result;
        }

        bool getZeroTerminatedStringArray(std::vector<std::string>& values);

        void enterGroup();
        void exitGroupCheck();

        // for debugging only
        size_t stackSize() const { return mCtx.groupStack.size(); }

        // Throw std::runtime_error with file/record/sub-record context; does not return.
        [[noreturn]] void fail(const std::string& msg);

        void setGlobalReaderList(std::vector<Reader*>* list) { mGlobalReaderList = list; }

        std::vector<Reader*>* getGlobalReaderList() { return mGlobalReaderList; }
    };

    // For pretty printing GroupHeader labels
    std::string printLabel(const GroupLabel& label, const std::uint32_t type);
}

#endif // ESM4_READER_H
