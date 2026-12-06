#ifndef OPENFALLOUT_MWSCRIPT_FALLOUTDESTRUCTION_H
#define OPENFALLOUT_MWSCRIPT_FALLOUTDESTRUCTION_H

#include <vector>

#include <components/esm4/destruction.hpp>
#include <components/esm4/loadacti.hpp>
#include <components/esm4/loadcont.hpp>
#include <components/esm4/loadcrea.hpp>
#include <components/esm4/loaddoor.hpp>
#include <components/esm4/loadfurn.hpp>
#include <components/esm4/loadmstt.hpp>
#include <components/esm4/loadnpc.hpp>
#include <components/esm4/loadtact.hpp>
#include <components/esm4/loadterm.hpp>

#include "../mwworld/esmstore.hpp"

namespace OFScript
{
    namespace DestructionLookup
    {
        template <class Record>
        const ESM4::Destruction* of(const OFWorld::ESMStore& store, const ESM::FormId& base)
        {
            const Record* record = store.get<Record>().search(base);
            return record != nullptr && record->mDestruction.mPresent ? &record->mDestruction : nullptr;
        }
    }

    /// The destruction data (DEST) of a base record, null when it has none. Only the loaders of these types keep it;
    /// the exe has it for 24 types (0x475400), the others are a missing feature of components/esm4.
    inline const ESM4::Destruction* destructionOfBase(const OFWorld::ESMStore& store, const ESM::FormId& base)
    {
        using namespace DestructionLookup;
        const ESM4::Destruction* found = of<ESM4::Activator>(store, base);
        if (found == nullptr)
            found = of<ESM4::MovableStatic>(store, base);
        if (found == nullptr)
            found = of<ESM4::Container>(store, base);
        if (found == nullptr)
            found = of<ESM4::Creature>(store, base);
        if (found == nullptr)
            found = of<ESM4::Npc>(store, base);
        if (found == nullptr)
            found = of<ESM4::Door>(store, base);
        if (found == nullptr)
            found = of<ESM4::TalkingActivator>(store, base);
        if (found == nullptr)
            found = of<ESM4::Furniture>(store, base);
        if (found == nullptr)
            found = of<ESM4::Terminal>(store, base);
        return found;
    }

    /// Whether the destruction data has a stage that does something V.A.T.S. can show: an alternate model (DMDL), an
    /// explosion, debris or the Disable flag 2 (FalloutNV.exe 0x475A00, 0x475A90). The loader keeps a stage at its
    /// index (DSTD byte 1) only when that is below the count of DEST (0x478340-0x478351), a later one at the same index
    /// replacing it. This sets the flag 0x01000000 of a reference (0x4753D0), without which SetVATSTarget does nothing
    /// and V.A.T.S. never picks the reference by its record (0x576070).
    inline bool hasEffectStage(const ESM4::Destruction& data)
    {
        std::vector<const ESM4::DestructionStage*> slots(data.mHeader.mStageCount, nullptr);
        std::vector<bool> models(data.mHeader.mStageCount, false);
        for (std::size_t i = 0; i < data.mStages.size(); ++i)
        {
            const ESM4::DestructionStage& stage = data.mStages[i];
            if (stage.mIndex >= slots.size())
                continue;
            slots[stage.mIndex] = &stage;
            models[stage.mIndex] = i < data.mStageModels.size() && !data.mStageModels[i].mModel.empty();
        }
        for (std::size_t i = 0; i < slots.size(); ++i)
            if (slots[i] != nullptr
                && (models[i] || slots[i]->mExplosion != 0 || slots[i]->mDebris != 0 || (slots[i]->mFlags & 2) != 0))
                return true;
        return false;
    }

    /// Bit 0 of the flags of DEST: the record makes the reference a target of V.A.T.S. (0x576100)
    inline bool vatsTargetableRecord(const ESM4::Destruction& data)
    {
        return (data.mHeader.mFlags & 1) != 0;
    }
}

#endif
