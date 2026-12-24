#include "worldmodel.hpp"

#include <algorithm>
#include <cassert>
#include <optional>
#include <stdexcept>
#include <utility>

#include <components/debug/debuglog.hpp>
#include <components/esm/defs.hpp>
#include <components/esm3/cellid.hpp>
#include <components/esm3/cellref.hpp>
#include <components/esm3/cellstate.hpp>
#include <components/esm3/esmreader.hpp>
#include <components/esm3/esmwriter.hpp>
#include <components/esm3/fogstate.hpp>
#include <components/esm3/loadregn.hpp>
#include <components/esm4/loadachr.hpp>
#include <components/esm4/loadcell.hpp>
#include <components/esm4/loadrefr.hpp>
#include <components/esm4/loadwrld.hpp>
#include <components/loadinglistener/loadinglistener.hpp>
#include <components/settings/values.hpp>

#include "cellstore.hpp"
#include "esmstore.hpp"

#include "../mwbase/environment.hpp"
#include "../mwbase/luamanager.hpp"
#include "../mwbase/world.hpp"

namespace OFWorld
{
    namespace
    {
        const ESM::RefId draftCellId = ESM::RefId::index(ESM::REC_CSTA, 0);

        template <class T>
        CellStore& emplaceCellStore(ESM::RefId id, const T& cell, ESMStore& store, ESM::ReadersCache& readers,
            std::unordered_map<ESM::RefId, CellStore>& cells)
        {
            const auto [it, inserted] = cells.emplace(
                std::piecewise_construct, std::forward_as_tuple(id), std::forward_as_tuple(Cell(cell), store, readers));
            assert(inserted);
            return it->second;
        }

        CellStore* emplaceInteriorCellStore(std::string_view name, ESMStore& store, ESM::ReadersCache& readers,
            std::unordered_map<ESM::RefId, CellStore>& cells)
        {
            if (const ESM::Cell* cell = store.get<ESM::Cell>().search(name))
                return &emplaceCellStore(cell->mId, *cell, store, readers, cells);
            if (const ESM4::Cell* cell = store.get<ESM4::Cell>().searchCellName(name);
                cell != nullptr && !cell->isExterior())
            {
                return &emplaceCellStore(cell->mId, *cell, store, readers, cells);
            }
            return nullptr;
        }

        const ESM::Cell* createEsmCell(ESM::ExteriorCellLocation location, ESMStore& store)
        {
            ESM::Cell record = {};
            record.mData.mFlags = ESM::Cell::HasWater;
            record.mData.mX = location.mX;
            record.mData.mY = location.mY;
            record.updateId();
            return store.insert(record);
        }

        const ESM4::Cell* createEsm4Cell(ESM::ExteriorCellLocation location, ESMStore& store)
        {
            ESM4::Cell record = {};
            record.mParent = location.mWorldspace;
            record.mX = location.mX;
            record.mY = location.mY;
            return store.insert(record);
        }

        std::tuple<Cell, bool> createExteriorCell(ESM::ExteriorCellLocation location, ESMStore& store)
        {
            if (ESM::isEsm4Ext(location.mWorldspace))
            {
                if (store.get<ESM4::World>().search(location.mWorldspace) == nullptr)
                    throw std::runtime_error(
                        "Exterior ESM4 world is not found: " + location.mWorldspace.toDebugString());
                const ESM4::Cell* cell = store.get<ESM4::Cell>().searchExterior(location);
                bool created = cell == nullptr;
                if (created)
                    cell = createEsm4Cell(location, store);
                assert(cell != nullptr);
                return { OFWorld::Cell(*cell), created };
            }

            const ESM::Cell* cell = store.get<ESM::Cell>().search(location.mX, location.mY);
            bool created = cell == nullptr;
            if (created)
                cell = createEsmCell(location, store);
            assert(cell != nullptr);
            return { Cell(*cell), created };
        }

        std::optional<Cell> createCell(ESM::RefId id, const ESMStore& store)
        {
            if (const ESM4::Cell* cell = store.get<ESM4::Cell>().search(id))
                return Cell(*cell);
            if (const ESM::Cell* cell = store.get<ESM::Cell>().search(id))
                return Cell(*cell);
            return std::nullopt;
        }

        CellStore* getOrCreateExterior(const ESM::ExteriorCellLocation& location,
            std::map<ESM::ExteriorCellLocation, OFWorld::CellStore*>& exteriors, ESMStore& store,
            ESM::ReadersCache& readers, std::unordered_map<ESM::RefId, CellStore>& cells, bool triggerEvent)
        {
            if (const auto it = exteriors.find(location); it != exteriors.end())
            {
                assert(it->second != nullptr);
                return it->second;
            }
            auto [cell, created] = createExteriorCell(location, store);
            const ESM::RefId id = cell.getId();
            CellStore* const cellStore = &emplaceCellStore(id, std::move(cell), store, readers, cells);
            exteriors.emplace(location, cellStore);
            if (created && triggerEvent)
                OFBase::Environment::get().getLuaManager()->exteriorCreated(*cellStore);
            return cellStore;
        }

        ESM::RefId getWorldSpace(const ESM4::Cell& cell)
        {
            if (cell.mCellFlags & ESM4::CELL_Interior)
                return cell.mId;
            return cell.mParent;
        }
    }
}

OFWorld::CellStore& OFWorld::WorldModel::getOrInsertCellStore(const ESM::Cell& cell)
{
    const auto it = mCells.find(cell.mId);
    if (it != mCells.end())
        return it->second;
    return insertCellStore(cell);
}

OFWorld::CellStore& OFWorld::WorldModel::insertCellStore(const ESM::Cell& cell)
{
    CellStore& cellStore = emplaceCellStore(cell.mId, cell, mStore, mReaders, mCells);
    if (cell.mData.mFlags & ESM::Cell::Interior)
        mInteriors.emplace(cell.mName, &cellStore);
    else
        mExteriors.emplace(
            ESM::ExteriorCellLocation(cell.getGridX(), cell.getGridY(), ESM::Cell::sDefaultWorldspaceId), &cellStore);
    return cellStore;
}

OFWorld::CellStore& OFWorld::WorldModel::insertCellStore(const ESM4::Cell& cell)
{
    CellStore& cellStore = emplaceCellStore(cell.mId, cell, mStore, mReaders, mCells);
    if (cellStore.isExterior())
        mExteriors.emplace(cellStore.getCell()->getExteriorCellLocation(), &cellStore);
    else
        mInteriors.emplace(cellStore.getCell()->getNameId(), &cellStore);
    return cellStore;
}

void OFWorld::WorldModel::clear()
{
    mPtrRegistry.clear();
    mInteriors.clear();
    mExteriors.clear();
    mCells.clear();
    mPushStamps.clear();
    mLoadPushStamps.clear();
    mLastLoadPush = 0;
    {
        const std::lock_guard lock(mChangesMutex);
        mChangeMarks.clear();
        mLastMark = 0;
    }
    mPlayerPush = 0;
    mLoadedCells.clear();
    mDropped.clear();
    std::fill(mIdCache.begin(), mIdCache.end(), std::make_pair(ESM::RefId(), (OFWorld::CellStore*)nullptr));
    mIdCacheIndex = 0;
}

OFWorld::Ptr OFWorld::WorldModel::getPtrAndCache(const ESM::RefId& name, CellStore& cellStore)
{
    Ptr ptr = cellStore.getPtr(name);

    if (!ptr.isEmpty() && ptr.isInCell())
    {
        mIdCache[mIdCacheIndex].first = name;
        mIdCache[mIdCacheIndex].second = &cellStore;
        if (++mIdCacheIndex >= mIdCache.size())
            mIdCacheIndex = 0;
    }

    return ptr;
}

void OFWorld::WorldModel::writeCell(ESM::ESMWriter& writer, CellStore& cell) const
{
    if (cell.getState() != CellStore::State_Loaded)
        cell.load();

    ESM::CellState cellState;

    cell.saveState(cellState);

    writer.startRecord(ESM::REC_CSTA);

    writer.writeCellId(cellState.mId);
    cellState.save(writer);
    cell.writeReferences(writer);
    writer.endRecord(ESM::REC_CSTA);
}

OFWorld::WorldModel::WorldModel(OFWorld::ESMStore& store, ESM::ReadersCache& readers)
    : mStore(store)
    , mReaders(readers)
    , mIdCache(Settings::cells().mPointersCacheSize, { ESM::RefId(), nullptr })
{
    mDraftCell.mId = draftCellId;
}

namespace OFWorld
{
    CellStore& WorldModel::getExterior(ESM::ExteriorCellLocation location, bool forceLoad) const
    {
        CellStore* cellStore = getOrCreateExterior(location, mExteriors, mStore, mReaders, mCells, true);

        if (forceLoad && cellStore->getState() != CellStore::State_Loaded)
            cellStore->load();

        return *cellStore;
    }

    CellStore* WorldModel::findInterior(std::string_view name, bool forceLoad) const
    {
        const auto it = mInteriors.find(name);
        CellStore* cellStore = nullptr;

        if (it == mInteriors.end())
        {
            cellStore = emplaceInteriorCellStore(name, mStore, mReaders, mCells);
            if (cellStore == nullptr)
                return cellStore;
            mInteriors.emplace(name, cellStore);
        }
        else
        {
            assert(it->second != nullptr);
            cellStore = it->second;
        }

        if (forceLoad && cellStore->getState() != CellStore::State_Loaded)
            cellStore->load();

        return cellStore;
    }

    CellStore& WorldModel::getInterior(std::string_view name, bool forceLoad) const
    {
        CellStore* const cellStore = findInterior(name, forceLoad);
        if (cellStore == nullptr)
            throw std::runtime_error("Interior cell is not found: '" + std::string(name) + "'");
        return *cellStore;
    }

    CellStore* WorldModel::findCell(ESM::RefId id, bool forceLoad) const
    {
        auto it = mCells.find(id);
        if (it != mCells.end())
        {
            CellStore& cellStore = it->second;
            if (forceLoad && cellStore.getState() != CellStore::State_Loaded)
                cellStore.load();
            return &cellStore;
        }

        if (id == draftCellId)
        {
            CellStore& cellStore = emplaceCellStore(id, Cell(mDraftCell), mStore, mReaders, mCells);
            cellStore.load();
            return &cellStore;
        }

        if (const auto* exteriorId = id.getIf<ESM::ESM3ExteriorCellRefId>())
            return &getExterior(
                ESM::ExteriorCellLocation(exteriorId->getX(), exteriorId->getY(), ESM::Cell::sDefaultWorldspaceId),
                forceLoad);

        std::optional<Cell> cell = createCell(id, mStore);
        if (!cell.has_value())
            return nullptr;

        CellStore& cellStore = emplaceCellStore(id, std::move(*cell), mStore, mReaders, mCells);

        if (cellStore.isExterior())
            mExteriors.emplace(ESM::ExteriorCellLocation(cellStore.getCell()->getGridX(),
                                   cellStore.getCell()->getGridY(), cellStore.getCell()->getWorldSpace()),
                &cellStore);
        else
            mInteriors.emplace(cellStore.getCell()->getNameId(), &cellStore);

        if (forceLoad && cellStore.getState() != CellStore::State_Loaded)
            cellStore.load();

        return &cellStore;
    }

    CellStore& WorldModel::getCell(ESM::RefId id, bool forceLoad) const
    {
        CellStore* const result = findCell(id, forceLoad);
        if (result == nullptr)
            throw std::runtime_error("Cell does not exist: " + id.toDebugString());
        return *result;
    }

    CellStore& WorldModel::getDraftCell() const
    {
        return getCell(draftCellId);
    }

    CellStore* WorldModel::findCell(std::string_view name, bool forceLoad) const
    {
        if (CellStore* const cellStore = findInterior(name, forceLoad))
            return cellStore;

        // try named exteriors
        const ESM::Cell* cell = nullptr;
        const Store<ESM::Cell>& cells = mStore.get<ESM::Cell>();
        const Store<ESM::Region>& regions = mStore.get<ESM::Region>();
        // The named exteriors of Morrowind cells: Fallout has none (its exteriors are ESM4 cells, found by
        // findInterior and the world spaces), and its data has no sDefaultCellname, so an unnamed one has no name.
        constexpr std::string_view defaultName;

        for (auto it = cells.extBegin(); it != cells.extEnd(); ++it)
        {
            std::string_view resolvedName = defaultName;
            if (!it->mName.empty())
                resolvedName = it->mName;
            else if (!it->mRegion.empty())
            {
                const ESM::Region* region = regions.search(it->mRegion);
                if (region != nullptr)
                    resolvedName = !region->mName.empty() ? region->mName : region->mId.getRefIdString();
            }

            if (Misc::StringUtils::ciEqual(resolvedName, name))
            {
                cell = &(*it);
                break;
            }
        }

        if (cell != nullptr)
            return &getExterior(
                ESM::ExteriorCellLocation(cell->getGridX(), cell->getGridY(), ESM::Cell::sDefaultWorldspaceId),
                forceLoad);

        if (const ESM4::Cell* cell4 = mStore.get<ESM4::Cell>().searchCellName(name);
            cell4 != nullptr && cell4->isExterior())
        {
            return &getExterior(cell4->getExteriorCellLocation(), forceLoad);
        }

        return nullptr;
    }

    CellStore& WorldModel::getCell(std::string_view name, bool forceLoad) const
    {
        CellStore* const result = findCell(name, forceLoad);
        if (result == nullptr)
            throw std::runtime_error(std::string("Can't find cell with name ") + std::string(name));
        return *result;
    }

    void WorldModel::registerPtr(const Ptr& ptr)
    {
        if (ptr.mRef == nullptr)
            throw std::logic_error("Ptr with nullptr mRef is not allowed to be registered");
        mPtrRegistry.insert(ptr);
        ptr.mRef->mWorldModel = this;
    }

    void WorldModel::deregisterLiveCellRef(LiveCellRefBase& ref) noexcept
    {
        mPtrRegistry.remove(ref);
        ref.mWorldModel = nullptr;
    }
}

OFWorld::Ptr OFWorld::WorldModel::getPtrByRefId(const ESM::RefId& name)
{
    for (const auto& [cachedId, cellStore] : mIdCache)
    {
        if (cachedId != name || cellStore == nullptr)
            continue;
        Ptr ptr = cellStore->getPtr(name);
        if (!ptr.isEmpty())
            return ptr;
    }

    // Then check cells that are already listed
    // Search in reverse, this is a workaround for an ambiguous chargen_plank reference in the vanilla game.
    // there is one at -22,16 and one at -2,-9, the latter should be used.
    for (auto iter = mExteriors.rbegin(); iter != mExteriors.rend(); ++iter)
    {
        Ptr ptr = getPtrAndCache(name, *iter->second);
        if (!ptr.isEmpty())
            return ptr;
    }

    for (auto iter = mInteriors.begin(); iter != mInteriors.end(); ++iter)
    {
        Ptr ptr = getPtrAndCache(name, *iter->second);
        if (!ptr.isEmpty())
            return ptr;
    }

    // Now try the other cells
    for (const ESM::Cell* cell : mStore.getRefCells(name))
    {
        if (mCells.contains(cell->mId))
            continue;

        Ptr ptr = getPtrAndCache(name, insertCellStore(*cell));

        if (!ptr.isEmpty())
            return ptr;
    }

    // giving up
    return Ptr();
}

void OFWorld::WorldModel::getExteriorPtrs(const ESM::RefId& name, std::vector<OFWorld::Ptr>& out)
{
    const OFWorld::Store<ESM::Cell>& cells = mStore.get<ESM::Cell>();
    for (OFWorld::Store<ESM::Cell>::iterator iter = cells.extBegin(); iter != cells.extEnd(); ++iter)
    {
        CellStore& cellStore = getOrInsertCellStore(*iter);

        Ptr ptr = getPtrAndCache(name, cellStore);

        if (!ptr.isEmpty())
            out.push_back(ptr);
    }
}

std::vector<OFWorld::Ptr> OFWorld::WorldModel::getAll(ESM::RefId id, ESM::RefId worldSpace, bool searchUnloaded)
{
    std::vector<Ptr> result;
    const auto addFromStore = [&](OFWorld::CellStore& cellStore) {
        if (!worldSpace.empty() && cellStore.getCell()->getWorldSpace() != worldSpace)
            return;
        if (cellStore.getState() == CellStore::State_Unloaded)
            cellStore.preload();
        if (cellStore.getState() == CellStore::State_Preloaded)
        {
            if (!cellStore.hasId(id))
                return;
            cellStore.load();
        }
        cellStore.forEach([&](const Ptr& ptr) {
            if (ptr.getCellRef().getRefId() == id)
                result.push_back(ptr);
            return true;
        });
    };
    for (auto& [cellId, cellStore] : mCells)
        addFromStore(cellStore);

    if (!searchUnloaded)
        return result;

    const OFWorld::Store<ESM::Cell>& cells = mStore.get<ESM::Cell>();
    if (worldSpace.empty() || worldSpace == ESM::Cell::sDefaultWorldspaceId)
    {
        for (auto iter = cells.extBegin(); iter != cells.extEnd(); ++iter)
        {
            if (mCells.contains(iter->mId))
                continue;
            addFromStore(insertCellStore(*iter));
        }
    }
    if (worldSpace.empty())
    {
        for (auto iter = cells.intBegin(); iter != cells.intEnd(); ++iter)
        {
            if (mCells.contains(iter->mId))
                continue;
            addFromStore(insertCellStore(*iter));
        }
    }
    else if (worldSpace.is<ESM::StringRefId>() && !mCells.contains(worldSpace))
    {
        if (const ESM::Cell* cell = cells.search(worldSpace); cell != nullptr)
            addFromStore(insertCellStore(*cell));
    }
    if (worldSpace.empty() || worldSpace.is<ESM::FormId>())
    {
        for (const ESM4::Cell& cell : mStore.get<ESM4::Cell>())
        {
            if (mCells.contains(cell.mId))
                continue;
            if (worldSpace.empty() || getWorldSpace(cell) == worldSpace)
                addFromStore(insertCellStore(cell));
        }
    }
    return result;
}

size_t OFWorld::WorldModel::countSavedGameRecords() const
{
    return std::count_if(mCells.begin(), mCells.end(), [](const auto& v) { return v.second.hasState(); });
}

void OFWorld::WorldModel::write(ESM::ESMWriter& writer, Loading::Listener& progress) const
{
    for (auto& [id, cellStore] : mCells)
        if (cellStore.hasState())
        {
            writeCell(writer, cellStore);
            progress.increaseProgress();
        }
}

struct OFWorld::WorldModel::GetCellStoreCallback : public CellStore::GetCellStoreCallback
{
public:
    GetCellStoreCallback(WorldModel& worldModel)
        : mWorldModel(worldModel)
    {
    }

    WorldModel& mWorldModel;

    CellStore* getCellStore(const ESM::RefId& cellId) override
    {
        if (const auto* exteriorId = cellId.getIf<ESM::ESM3ExteriorCellRefId>())
        {
            ESM::ExteriorCellLocation location(exteriorId->getX(), exteriorId->getY(), ESM::Cell::sDefaultWorldspaceId);
            return getOrCreateExterior(
                location, mWorldModel.mExteriors, mWorldModel.mStore, mWorldModel.mReaders, mWorldModel.mCells, false);
        }
        return mWorldModel.findCell(cellId);
    }
};

bool OFWorld::WorldModel::readRecord(ESM::ESMReader& reader, uint32_t type)
{
    if (type == ESM::REC_CSTA)
    {
        ESM::CellState state;
        state.mId = reader.getCellId();

        GetCellStoreCallback callback(*this);

        CellStore* const cellStore = callback.getCellStore(state.mId);

        if (cellStore == nullptr)
        {
            Log(Debug::Warning) << "Dropping state for cell " << state.mId << " (cell no longer exists)";
            reader.skipRecord();
            return true;
        }

        state.load(reader);
        cellStore->loadState(state);

        // The fog of war of the map of Morrowind, which every save of the engine wrote until that map was removed
        if (state.mHasFogOfWar)
            ESM::skipFogState(reader);

        if (cellStore->getState() != CellStore::State_Loaded)
            cellStore->load();

        cellStore->readReferences(reader, &callback);

        return true;
    }

    return false;
}

OFWorld::WorldModel::FileReference OFWorld::WorldModel::fileReferenceOf(ESM::RefNum ref) const
{
    FileReference result;
    const auto take = [&](const auto& refs) {
        if (const auto* record = refs.search(ref))
        {
            result = { record->mFlags, refs.fileOrder(ref), refs.fromMasterFile(ref), record->mParent };
            return true;
        }
        return false;
    };
    take(mStore.get<ESM4::Reference>()) || take(mStore.get<ESM4::ActorCharacter>())
        || take(mStore.get<ESM4::ActorCreature>());
    return result;
}

bool OFWorld::WorldModel::keptOnUnload(ESM::RefNum ref) const
{
    const FileReference file = fileReferenceOf(ref);
    return (file.mFlags & ESM4::Rec_Persistent) != 0 || (file.mOrder != 0 && !file.mFromMaster);
}

void OFWorld::WorldModel::noteCellLoaded(CellStore& cell)
{
    const auto* record = cell.getCell()->isEsm4() ? &cell.getCell()->getEsm4() : nullptr;
    if (record == nullptr)
        return;
    const ESM::RefId id = record->mId;
    if (!mLoadedCells.insert(id).second)
    {
        const bool exterior = cell.isExterior();
        if (exterior && mStore.get<ESM4::Cell>().fromMasterFile(id))
            return; // destroyed when let go, so loaded as new (never here: noteCellUnloaded forgot it)
        std::vector<std::pair<std::uint64_t, ESM::RefNum>> dropped;
        std::vector<std::pair<std::uint64_t, ESM::RefNum>> persistent;
        cell.forEach([&](const Ptr& ptr) {
            const ESM::RefNum ref = ptr.getCellRef().getRefNum();
            if (!ref.isSet())
                return true;
            const FileReference file = fileReferenceOf(ref);
            if (file.mOrder == 0)
                return true; // made while the game runs: kept, or brought back by pushDropped
            if ((file.mFlags & ESM4::Rec_Persistent) != 0)
                persistent.emplace_back(file.mOrder, ref);
            else if (file.mFromMaster && file.mCell == id)
                dropped.emplace_back(file.mOrder, ref);
            return true;
        });
        std::sort(dropped.begin(), dropped.end());
        for (const auto& [order, ref] : dropped)
            notePushed(ref);
        if (exterior)
        {
            std::sort(persistent.begin(), persistent.end());
            for (const auto& [order, ref] : persistent)
                notePushed(ref);
        }
    }
    mScriptListStamp = mLastPush;
    pushDropped(id);
}

void OFWorld::WorldModel::noteCellUnloaded(CellStore& cell)
{
    const auto* record = cell.getCell()->isEsm4() ? &cell.getCell()->getEsm4() : nullptr;
    if (record == nullptr)
        return;
    const ESM::RefId id = record->mId;
    // 0x5508B0 walks the list from its front and 0x849730 keeps what it drops that was made or moved in
    std::vector<std::pair<std::uint64_t, ESM::RefNum>> list;
    cell.forEach([&](const Ptr& ptr) {
        const ESM::RefNum ref = ptr.getCellRef().getRefNum();
        if (ref.isSet())
            list.emplace_back(listKey(ref, !cell.isExterior()), ref);
        return true;
    });
    std::stable_sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    Dropped& dropped = mDropped[id];
    for (const auto& [key, ref] : list)
    {
        if (keptOnUnload(ref))
            continue;
        const FileReference file = fileReferenceOf(ref);
        if (file.mOrder == 0)
            dropped.mMade.push_back(ref);
        else if (file.mCell != id)
            dropped.mMovedIn.push_back(ref);
    }
    if (!cell.isExterior() || !mStore.get<ESM4::Cell>().fromMasterFile(id))
        return;
    // the square and its list are gone; it loads as the first time
    mLoadedCells.erase(id);
    for (const auto& [key, ref] : list)
    {
        mPushStamps.erase(ref);
        mLoadPushStamps.erase(ref);
    }
}

void OFWorld::WorldModel::pushDropped(const ESM::RefId& cell)
{
    const auto found = mDropped.find(cell);
    if (found == mDropped.end())
        return;
    Dropped dropped = std::move(found->second);
    mDropped.erase(found);
    for (const ESM::RefNum ref : dropped.mMade)
        notePushed(ref);
    std::stable_sort(dropped.mMovedIn.begin(), dropped.mMovedIn.end(),
        [&](ESM::RefNum a, ESM::RefNum b) { return fileReferenceOf(a).mOrder < fileReferenceOf(b).mOrder; });
    for (const ESM::RefNum ref : dropped.mMovedIn)
        notePushed(ref);
}

std::uint64_t OFWorld::WorldModel::listKey(ESM::RefNum ref, bool interior) const
{
    if (const std::uint64_t stamp = pushStamp(ref))
        return (std::uint64_t(3) << 60) + stamp;
    const FileReference file = fileReferenceOf(ref);
    const bool persistent = (file.mFlags & ESM4::Rec_Persistent) != 0;
    // A push of a game load is in front of the persistent references an interior has from the start (0x467780) and
    // behind what any cell gets when it loads after (0x550500, 0x588150)
    const auto loaded = mLoadPushStamps.find(ref);
    if (loaded != mLoadPushStamps.end())
        return (std::uint64_t(interior ? 1 : 0) << 58) + loaded->second;
    const std::uint64_t tier = interior ? (persistent ? 0 : 2) : (persistent ? 2 : 1);
    return (tier << 58) + file.mOrder;
}

void OFWorld::WorldModel::markChanged(ESM::RefNum ref)
{
    if (!ref.isSet())
        return;
    const std::lock_guard lock(mChangesMutex);
    if (mChangeTracking)
        mChangeMarks.try_emplace(ref, ++mLastMark);
}

void OFWorld::WorldModel::forgetChanged(ESM::RefNum ref)
{
    const std::lock_guard lock(mChangesMutex);
    mChangeMarks.erase(ref);
}

std::vector<std::pair<ESM::RefNum, std::uint64_t>> OFWorld::WorldModel::changeMarks() const
{
    const std::lock_guard lock(mChangesMutex);
    return { mChangeMarks.begin(), mChangeMarks.end() };
}

bool OFWorld::WorldModel::setChangeTracking(bool on)
{
    const std::lock_guard lock(mChangesMutex);
    return std::exchange(mChangeTracking, on);
}

void OFWorld::WorldModel::loadChanges(const std::vector<ESM::RefNum>& order)
{
    // What the load made or moved itself was pushed in its own order: the save's order is the one
    mPushStamps.clear();
    mLoadPushStamps.clear();
    const Ptr player = OFBase::Environment::get().getWorld()->getPlayerPtr();
    for (const ESM::RefNum ref : order)
    {
        const Ptr ptr = getPtr(ref);
        if (ptr.isEmpty() || !ptr.isInCell() || ptr == player)
            continue;
        const CellStore& cell = *ptr.getCell();
        const auto* record = cell.getCell()->isEsm4() ? &cell.getCell()->getEsm4() : nullptr;
        if (record == nullptr)
            continue;
        const FileReference file = fileReferenceOf(ref);
        if (file.mOrder == 0)
            mLoadPushStamps[ref] = ++mLastLoadPush; // 0x4698A0 at 0x469EBA
        else if (file.mCell != record->mId)
        {
            // 0x84F64F, 0x5653D0: a reference that is not persistent goes into no exterior square that is not loaded;
            // 0x8492B0 keeps it as the square keeps what it drops, and it comes back when the square loads
            if (cell.isExterior() && !wasLoaded(record->mId) && (file.mFlags & ESM4::Rec_Persistent) == 0)
                mDropped[record->mId].mMovedIn.push_back(ref);
            else
                mLoadPushStamps[ref] = ++mLastLoadPush; // 0x573800
        }
    }
    const std::lock_guard lock(mChangesMutex);
    mChangeMarks.clear();
    for (const ESM::RefNum ref : order)
        mChangeMarks[ref] = ++mLastMark;
}
