#include "falloutscripts.hpp"

#include <exception>

#include <components/debug/debuglog.hpp>
#include <components/esm4/loadrace.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/mechanicsmanager.hpp"
#include "../mwbase/world.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/ptr.hpp"

namespace OFScript
{
    // What the actors are doing, and what scripts told them to do (components/falloutscript/actorstatus.hpp): the
    // rules are there, this is where the world is asked and told.

    bool FalloutScripts::actorAiOff(const OFWorld::Ptr& ptr)
    {
        if (ptr.isEmpty())
            return false;
        const FalloutScript::FormId reference = scriptReferenceOf(ptr);
        return reference != 0 && mActorStatus.aiOff(reference);
    }

    bool FalloutScripts::actorForcesRun(const OFWorld::Ptr& ptr)
    {
        if (ptr.isEmpty())
            return false;
        const FalloutScript::FormId reference = scriptReferenceOf(ptr);
        return reference != 0 && mActorStatus.overrideOf(reference).mForceRun;
    }

    bool FalloutScripts::actorForcesSneak(const OFWorld::Ptr& ptr)
    {
        if (ptr.isEmpty())
            return false;
        const FalloutScript::FormId reference = scriptReferenceOf(ptr);
        return reference != 0 && mActorStatus.overrideOf(reference).mForceSneak;
    }

    FalloutScript::FormId FalloutScripts::noteActivity(
        const OFWorld::Ptr& ptr, const std::function<void(FalloutScript::ActorActivity&)>& change)
    {
        if (ptr.isEmpty())
            return 0;
        const FalloutScript::FormId reference = scriptReferenceOf(ptr);
        if (reference != 0)
            mActorStatus.update(reference, change);
        return reference;
    }

    void FalloutScripts::applyPlayerStance()
    {
        const FalloutScript::ActorOverride state = mActorStatus.overrideOf(mPlayer);
        if (state.mForceSneak == mPlayerForcesSneak && state.mForceRun == mPlayerForcesRun)
            return;
        // The player's actor reads the forced stance itself (PlayerCharacter::update, actorForcesRun and
        // actorForcesSneak): this only notes the change
        mPlayerForcesSneak = state.mForceSneak;
        mPlayerForcesRun = state.mForceRun;
        Log(Debug::Info) << "The player is forced to " << (state.mForceSneak ? "sneak" : "not sneak") << " and to "
                         << (state.mForceRun ? "run" : "not run");
    }

    int FalloutScripts::teammateCount()
    {
        return static_cast<int>(mObjectState.teammates().size());
    }

    bool FalloutScripts::isTeammate(FalloutScript::FormId actor)
    {
        return mObjectState.teammate(actor);
    }

    int FalloutScripts::furnitureMarker(FalloutScript::FormId actor)
    {
        // The kind of the entry of the marker that it uses (its place is not the executable's marker number, which is
        // the first field of the marker's record: see the notes), 0 when it uses none
        const std::lock_guard lock(mFurnitureMutex);
        const auto found = mFurniture.find(actor);
        return found != mFurniture.end() ? found->second.mKind : 0;
    }

    FalloutScript::FormId FalloutScripts::ownerOf(FalloutScript::FormId reference)
    {
        // NV 0x5DEAA0 reads the containing object of the script ([ebp+0x14]), not the reference: the holder that the
        // item's script found last, none for a script that is not an item's
        const auto found = mItemHolders.find(reference);
        return found != mItemHolders.end() ? found->second : 0;
    }

    bool FalloutScripts::fatigue(FalloutScript::FormId actor, double& current, double& permanent)
    {
        namespace AV = FalloutScript::ActorValue;
        current = mActorValues.current(actor, AV::fatigue);
        permanent = mActorValues.permanent(actor, AV::fatigue);
        return true;
    }

    int FalloutScripts::actorsInHigh()
    {
        // The actors with a High process, the player with them (rule A.T2: in a cell of the scene, with their 3D)
        return OFBase::Environment::get().getMechanicsManager()->countHighActors();
    }

    void FalloutScripts::disableAllActors(FalloutScript::FormId except)
    {
        // Every actor that is looked after, but the one the command is called on, the player and those that are
        // disabled already
        for (const FalloutScript::FormId actor : mActorStatus.active())
            if (actor != mPlayer && actor != except && !isDisabled(actor))
                setDisabled(actor, true);
    }

    bool FalloutScripts::isPlayableRace(FalloutScript::FormId race)
    {
        // The first flag of the race's record
        const ESM4::Race* record = mStore.get<ESM4::Race>().search(ESM::FormId::fromUint32(race));
        return record != nullptr && (record->mRaceFlags & 0x1) != 0;
    }

    FalloutScript::FormId FalloutScripts::raceOf(FalloutScript::FormId actor)
    {
        FalloutScript::ActorTraits traits;
        return traitsOf(actor, traits) && !traits.mCreature ? traits.mRace : 0;
    }
}
