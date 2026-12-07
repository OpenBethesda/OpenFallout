#ifndef OPENFALLOUT_MWSCRIPT_FALLOUTDESTRUCTION_H
#define OPENFALLOUT_MWSCRIPT_FALLOUTDESTRUCTION_H

#include <cstring>
#include <optional>
#include <type_traits>
#include <vector>

#include <components/esm4/destruction.hpp>
#include <components/esm4/loadacti.hpp>
#include <components/esm4/loadalch.hpp>
#include <components/esm4/loadammo.hpp>
#include <components/esm4/loadarmo.hpp>
#include <components/esm4/loadbook.hpp>
#include <components/esm4/loadclot.hpp>
#include <components/esm4/loadcont.hpp>
#include <components/esm4/loadcrea.hpp>
#include <components/esm4/loaddoor.hpp>
#include <components/esm4/loadflor.hpp>
#include <components/esm4/loadfurn.hpp>
#include <components/esm4/loadimod.hpp>
#include <components/esm4/loadingr.hpp>
#include <components/esm4/loadkeym.hpp>
#include <components/esm4/loadligh.hpp>
#include <components/esm4/loadmisc.hpp>
#include <components/esm4/loadmstt.hpp>
#include <components/esm4/loadnpc.hpp>
#include <components/esm4/loadproj.hpp>
#include <components/esm4/loadtact.hpp>
#include <components/esm4/loadterm.hpp>
#include <components/esm4/loadtree.hpp>
#include <components/esm4/loadweap.hpp>

#include "../mwworld/esmstore.hpp"

namespace OFScript
{
    namespace DestructionLookup
    {
        /// A loader that keeps DEST has the member for it
        template <class Record>
        concept KeepsDestruction = requires(const Record& r)
        {
            requires std::is_same_v<std::remove_cvref_t<decltype(r.mDestruction)>, ESM4::Destruction>;
        };
        static_assert(
            KeepsDestruction<ESM4::
                    Activator> && KeepsDestruction<ESM4::Npc> && KeepsDestruction<ESM4::Terminal> && !KeepsDestruction<ESM4::Projectile>);

        template <class Record>
        std::optional<ESM4::Destruction> of(const OFWorld::ESMStore& store, const ESM::FormId& base)
        {
            // A type whose loader does not keep DEST yet answers none until it does
            if constexpr (KeepsDestruction<Record>)
            {
                const Record* record = store.get<Record>().search(base);
                if (record != nullptr && record->mDestruction.mPresent)
                    return record->mDestruction;
            }
            return std::nullopt;
        }

        /// The projectile keeps the same sub-records in structs of its own
        inline std::optional<ESM4::Destruction> ofProjectile(const OFWorld::ESMStore& store, const ESM::FormId& base)
        {
            const ESM4::Projectile* record = store.get<ESM4::Projectile>().search(base);
            if (record == nullptr || !record->mHasDestruction)
                return std::nullopt;
            ESM4::Destruction made;
            made.mPresent = true;
            static_assert(sizeof(ESM4::Projectile::Destruction) == sizeof(ESM4::DestructionHeader));
            static_assert(sizeof(ESM4::Projectile::DestructionStage) == sizeof(ESM4::DestructionStage));
            std::memcpy(&made.mHeader, &record->mDestruction, sizeof(made.mHeader));
            for (const ESM4::Projectile::DestructionStage& stage : record->mStages)
                std::memcpy(&made.mStages.emplace_back(), &stage, sizeof(stage));
            for (const ESM4::Projectile::StageModel& model : record->mStageModels)
                made.mStageModels.push_back({ model.mModel, model.mTextures, model.mAlternateTextures });
            return made;
        }
    }

    /// The destruction data (DEST) of a base record, none when it has none. The exe has it for 24 types (0x475400,
    /// names at 0x1187004): ACTI MSTT CONT CREA NPC_ DOOR TACT FURN TERM PROJ CLOT here, and ARMO BOOK INGR LIGH MISC
    /// TREE FLOR WEAP AMMO KEYM ALCH IMOD as soon as their loaders keep DEST (#290's files). COBJ (loader 0x4F96F0,
    /// DEST at 0x4F9833) is loaded by ESM4::ConstructibleObject, and looked up here once the store keeps it (#290's
    /// files); no master of Fallout 3, New Vegas or TTW has a COBJ.
    inline std::optional<ESM4::Destruction> destructionOfBase(const OFWorld::ESMStore& store, const ESM::FormId& base)
    {
        using namespace DestructionLookup;
        for (const auto& lookup : { of<ESM4::Activator>, of<ESM4::MovableStatic>, of<ESM4::Container>,
                 of<ESM4::Creature>, of<ESM4::Npc>, of<ESM4::Door>, of<ESM4::TalkingActivator>, of<ESM4::Furniture>,
                 of<ESM4::Terminal>, ofProjectile, of<ESM4::Armor>, of<ESM4::Book>, of<ESM4::Clothing>,
                 of<ESM4::Ingredient>, of<ESM4::Light>, of<ESM4::MiscItem>, of<ESM4::Tree>, of<ESM4::Flora>,
                 of<ESM4::Weapon>, of<ESM4::Ammunition>, of<ESM4::Key>, of<ESM4::Potion>, of<ESM4::ItemMod> })
            if (std::optional<ESM4::Destruction> found = lookup(store, base))
                return found;
        return std::nullopt;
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
