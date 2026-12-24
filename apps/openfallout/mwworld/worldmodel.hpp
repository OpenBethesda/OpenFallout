#ifndef GAME_MWWORLD_WORLDMODEL_H
#define GAME_MWWORLD_WORLDMODEL_H

#include <list>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

#include <components/esm/exteriorcelllocation.hpp>
#include <components/misc/algorithm.hpp>

#include "cellstore.hpp"
#include "ptr.hpp"
#include "ptrregistry.hpp"

namespace ESM
{
    class ESMReader;
    class ESMWriter;
    class ReadersCache;
    struct Cell;
}

namespace ESM4
{
    struct Cell;
}

namespace Loading
{
    class Listener;
}

namespace OFWorld
{
    class ESMStore;

    /// \brief Cell container
    class WorldModel
    {
    public:
        explicit WorldModel(ESMStore& store, ESM::ReadersCache& reader);

        WorldModel(const WorldModel&) = delete;
        WorldModel& operator=(const WorldModel&) = delete;

        void clear();

        CellStore& getExterior(ESM::ExteriorCellLocation location, bool forceLoad = true) const;

        CellStore* findCell(ESM::RefId id, bool forceLoad = true) const;

        CellStore& getCell(ESM::RefId id, bool forceLoad = true) const;

        // Returns a special cell that is never active. Can be used for creating objects
        // without adding them to the scene.
        CellStore& getDraftCell() const;

        CellStore* findInterior(std::string_view name, bool forceLoad = true) const;

        CellStore& getInterior(std::string_view name, bool forceLoad = true) const;

        CellStore* findCell(std::string_view name, bool forceLoad = true) const;

        CellStore& getCell(std::string_view name, bool forceLoad = true) const;

        Ptr getPtrByRefId(const ESM::RefId& name);

        Ptr getPtr(ESM::RefNum refNum) const { return mPtrRegistry.getOrEmpty(refNum); }

        PtrRegistryView getPtrRegistryView() const { return PtrRegistryView(mPtrRegistry); }

        ESM::RefNum getLastGeneratedRefNum() const { return mPtrRegistry.getLastGenerated(); }

        void setLastGeneratedRefNum(ESM::RefNum v) { mPtrRegistry.setLastGenerated(v); }

        std::size_t getPtrRegistryRevision() const { return mPtrRegistry.getRevision(); }

        void registerPtr(const Ptr& ptr);

        void deregisterLiveCellRef(LiveCellRefBase& ref) noexcept;

        void assignSaveFileRefNum(ESM::CellRef& ref) { mPtrRegistry.assign(ref); }

        template <typename Fn>
        void forEachLoadedCellStore(Fn&& fn)
        {
            for (auto& [_, store] : mCells)
                fn(store);
        }

        /// Get all Ptrs referencing \a name in exterior cells
        /// @note Due to the current implementation of getPtr this only supports one Ptr per cell.
        /// @note name must be lower case
        void getExteriorPtrs(const ESM::RefId& name, std::vector<OFWorld::Ptr>& out);

        std::vector<OFWorld::Ptr> getAll(ESM::RefId id, ESM::RefId worldSpace = {}, bool searchUnloaded = false);

        size_t countSavedGameRecords() const;

        void write(ESM::ESMWriter& writer, Loading::Listener& progress) const;

        bool readRecord(ESM::ESMReader& reader, uint32_t type);

        /// A reference made, or moved into another cell, while the game runs goes to the front of its cell's list of
        /// references (FalloutNV.exe 0x548230: 0x4698A0 at 0x469EBA, 0x573800 at 0x5739C5 / 0x573B4A); the stamps tell
        /// in which order that happened, a later one higher; 0 for one that never was
        void notePushed(ESM::RefNum ref) { mPushStamps[ref] = ++mLastPush; }
        std::uint64_t pushStamp(ESM::RefNum ref) const
        {
            const auto it = mPushStamps.find(ref);
            return it == mPushStamps.end() ? 0 : it->second;
        }
        /// The player goes to the front of the list of each cell it comes into, once that cell has loaded (0x93C544,
        /// a border 0x86FB48)
        void notePlayerPushed() { mPlayerPush = ++mLastPush; }
        std::uint64_t playerPushStamp() const { return mPlayerPush; }

        /// What the content files say of a reference: its flags, its place in the order they are read (0 for one made
        /// while the game runs), whether its last file is a master (ESM) file and the cell they put it in
        struct FileReference
        {
            std::uint32_t mFlags = 0;
            std::uint64_t mOrder = 0;
            bool mFromMaster = false;
            ESM::RefId mCell;
        };
        FileReference fileReferenceOf(ESM::RefNum ref) const;
        /// Where a reference stands in its cell's list (NV cell+0xAC, each one pushed on at the front by 0x548230): a
        /// higher key nearer the front. One pushed while the game runs is in front of those the files put there, by the
        /// order of the pushes. Of the files' references, those of an interior's persistent group come in at the
        /// start-up load (0x467780) and its others when it loads (0x550340), in front of them; an exterior square's own
        /// come in when it loads (0x585B30) and its persistent ones are put in front of them after (0x588150); each in
        /// the order the files are read (0x550500, the first file that has it, 0x550725)
        std::uint64_t listKey(ESM::RefNum ref, bool interior) const;
        /// The last push before the cell that loads now fills its list of scripts (0x544CE0 at 0x5465DF, from the front
        /// of its list of references, each to the front: the first pushed ends up first). What it is given back after
        /// (pushDropped), and what is pushed later, goes in front (0x5483CB).
        std::uint64_t scriptListStamp() const { return mScriptListStamp; }
        /// FalloutNV.exe 0x5508B0: a cell that is let go keeps a reference that is persistent, or of a file that is no
        /// master; it drops the others (one made while the game runs has no file)
        bool keptOnUnload(ESM::RefNum ref) const;
        /// Whether the scene has loaded the cell before (its list then is what 0x5508B0 left of it)
        bool wasLoaded(const ESM::RefId& cell) const { return mLoadedCells.contains(cell); }
        /// The cells loaded now and the ones let go that kept their lists
        const std::unordered_set<ESM::RefId>& loadedCells() const { return mLoadedCells; }
        /// A cell the scene loads: the second time on, the references 0x5508B0 dropped are made again at the front in
        /// the order of the files (0x550500), and outside, the persistent references of the square after them
        /// (0x588150); an exterior square of a master file was destroyed (0x585E00) and loads as new
        void noteCellLoaded(CellStore& cell);
        /// A cell the scene lets go: an exterior square of a master file is destroyed with its list (0x585E00,
        /// 0x54CD20)
        void noteCellUnloaded(CellStore& cell);
        /// The references made or moved in that the cell dropped come back when it loads again (0x545CF0 at 0x54663E,
        /// 0x849B10), after the files' own: the made ones in the order they were kept (0x84F330, 0x4698A0), then the
        /// moved-in ones in the order of the files (0x8439E0, 0x8427F0, 0x573800), each to the front
        void pushDropped(const ESM::RefId& cell);

        /// FalloutNV.exe's map of changed forms (BGSSaveLoadChangesMap, 0x845550): 5039 buckets by form id (hash
        /// 0x6C6A60), a reference entered the first time it is marked changed, at the front of its bucket (0x8457B0,
        /// 0x844700); a later mark changes nothing of the order. Marks count only while the tracking is on (0x570F00):
        /// not while a cell loads or is let go (0x550500, 0x5508B0, 0x545CF0), nor while a game loads (0x8482B7).
        void markChanged(ESM::RefNum ref);
        /// A made reference that is deleted leaves the map (0x564930 at 0x564997, 0x84A7C0)
        void forgetChanged(ESM::RefNum ref);
        /// The references of the map with the number of their first mark, a later mark higher (FalloutScript::
        /// changesSaveOrder gives the order a save writes them in)
        std::vector<std::pair<ESM::RefNum, std::uint64_t>> changeMarks() const;
        /// Switches the tracking, and says what it was
        bool setChangeTracking(bool on);
        /// A game is loaded: its references in the order of its save. Each made reference, and each one in another
        /// cell than its file's, goes to the front of its cell's list in that order (pass 2 of 0x847DF0, 0x84F330:
        /// 0x4698A0, 0x573800), so behind the files' references that the cell gets when it loads after (0x550500); one
        /// moved into an exterior square that is not persistent is kept as a cell keeps what it drops (0x84F880,
        /// 0x8492B0 at 0x84945E). The map is rebuilt in the same order, which leaves each bucket reversed (0x8458B0).
        void loadChanges(const std::vector<ESM::RefNum>& order);

        /// No change marks while it lives (the exe's `old = 0x4623F0(0) ... 0x4623F0(old)`)
        class ChangeTrackingPause
        {
        public:
            explicit ChangeTrackingPause(WorldModel& model)
                : mModel(model)
                , mWas(model.setChangeTracking(false))
            {
            }
            ~ChangeTrackingPause() { mModel.setChangeTracking(mWas); }
            ChangeTrackingPause(const ChangeTrackingPause&) = delete;
            ChangeTrackingPause& operator=(const ChangeTrackingPause&) = delete;

        private:
            WorldModel& mModel;
            bool mWas;
        };

    private:
        struct GetCellStoreCallback;

        std::unordered_map<ESM::RefNum, std::uint64_t> mPushStamps;
        std::uint64_t mLastPush = 0;
        std::uint64_t mScriptListStamp = 0;
        /// The pushes of a game load (loadChanges), in their order
        std::unordered_map<ESM::RefNum, std::uint64_t> mLoadPushStamps;
        std::uint64_t mLastLoadPush = 0;
        /// When each reference of the map was first marked: a later one nearer the front of its bucket
        std::unordered_map<ESM::RefNum, std::uint64_t> mChangeMarks;
        std::uint64_t mLastMark = 0;
        bool mChangeTracking = true;
        mutable std::mutex mChangesMutex;
        std::uint64_t mPlayerPush = 0;
        std::unordered_set<ESM::RefId> mLoadedCells;
        /// What 0x849730 keeps of the references a cell dropped when it was let go: those made while the game runs
        /// (kind 5) in the order the list was walked, front first, and the files' references moved in from another
        /// cell (kind 6)
        struct Dropped
        {
            std::vector<ESM::RefNum> mMade;
            std::vector<ESM::RefNum> mMovedIn;
        };
        std::unordered_map<ESM::RefId, Dropped> mDropped;

        PtrRegistry mPtrRegistry; // defined before mCells because during destruction it should be the last

        OFWorld::ESMStore& mStore;
        ESM::ReadersCache& mReaders;
        mutable std::unordered_map<ESM::RefId, CellStore> mCells;
        mutable std::map<std::string, CellStore*, Misc::StringUtils::CiComp> mInteriors;
        mutable std::map<ESM::ExteriorCellLocation, CellStore*> mExteriors;
        ESM::Cell mDraftCell;
        std::vector<std::pair<ESM::RefId, CellStore*>> mIdCache;
        std::size_t mIdCacheIndex = 0;

        CellStore& getOrInsertCellStore(const ESM::Cell& cell);

        CellStore& insertCellStore(const ESM::Cell& cell);
        CellStore& insertCellStore(const ESM4::Cell& cell);

        Ptr getPtrAndCache(const ESM::RefId& name, CellStore& cellStore);

        void writeCell(ESM::ESMWriter& writer, CellStore& cell) const;
    };
}

#endif
