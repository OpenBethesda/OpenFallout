#ifndef OPENFALLOUT_MWSCRIPT_CHARACTERTYPE_H
#define OPENFALLOUT_MWSCRIPT_CHARACTERTYPE_H

#include <components/esm/defs.hpp>
#include <components/esm4/loadcrea.hpp>
#include <components/esm4/loadnpc.hpp>

#include "../mwworld/ptr.hpp"

namespace OFScript
{
    /// Whether the reference is a character or a creature. The player is a character, and has a type of its own.
    inline bool isCharacterOrCreature(const OFWorld::ConstPtr& ptr)
    {
        if (ptr.isEmpty())
            return false;
        const unsigned int type = ptr.getType();
        return type == ESM4::Npc::sRecordId || type == ESM4::Creature::sRecordId || type == ESM::REC_INTERNAL_PLAYER;
    }
}

#endif
