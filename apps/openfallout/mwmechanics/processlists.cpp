#include "processlists.hpp"

#include <algorithm>

#include <components/esm4/loadcrea.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/world.hpp"
#include "../mwscript/falloutscripts.hpp"
#include "../mwworld/cellstore.hpp"
#include "../mwworld/livecellref.hpp"
#include "../mwworld/refdata.hpp"
#include "../mwworld/worldmodel.hpp"

namespace OFMechanics
{
    namespace
    {
        void noteMagic(const OFWorld::Ptr& actor, bool on)
        {
            if (OFScript::FalloutScripts* scripts = OFBase::Environment::get().getFalloutScripts())
                scripts->noteMagic(actor, on);
        }
    }

    ProcessLists::ProcessLists() = default;

    ProcessLists::~ProcessLists() = default;

    void ProcessLists::setPlayer(const OFWorld::Ptr& player)
    {
        if (player.isEmpty())
        {
            mPlayer.reset();
            return;
        }
        if (mPlayer != nullptr && mPlayer->getPtr() == player)
            return;
        mPlayer = std::make_unique<PlayerCharacter>(player);
        // The player's process is kept whatever the cell (Actor::UpdateProcessLevel, NV 0x8860d0): it is High
        mPlayer->setProcessLevel(ProcessLevel::High);
    }

    void ProcessLists::add(const OFWorld::Ptr& ptr)
    {
        if (ptr.isEmpty() || (mPlayer != nullptr && mPlayer->getPtr() == ptr))
            return;
        std::unique_ptr<Actor>& actor = mActors[ptr.getBase()];
        if (ptr.getType() == ESM4::Creature::sRecordId)
            actor = std::make_unique<Creature>(ptr);
        else
            actor = std::make_unique<Character>(ptr);
        setLevel(*actor, judge(*actor));
    }

    void ProcessLists::setLevel(Actor& actor, ProcessLevel level)
    {
        const ProcessLevel old = actor.getProcessLevel();
        actor.setProcessLevel(level);
        // NV 0x8860D0, 0x882943 and 0x884084: the effects on it run at the levels 0 and 1 only
        const bool runs = level == ProcessLevel::High || level == ProcessLevel::MiddleHigh;
        if (runs != (old == ProcessLevel::High || old == ProcessLevel::MiddleHigh))
            noteMagic(actor.getPtr(), runs);
        if (old == ProcessLevel::High && level != ProcessLevel::High)
            leaveHigh(actor.getPtr().getBase());
        if (level != ProcessLevel::High || old == ProcessLevel::High)
            return;
        mHigh.push_back(actor.getPtr().getBase());
        // NV 0x8820AD to 0x882172: an actor is placed when a move into a cell that was not loaded marked it (angle X
        // FLT_MAX, 0x8820C2; the mark is taken whatever happens), when it stands at exactly 0, 0, 0 (0x88212B), or,
        // while no save is being loaded (0x42CE10), when it had a Middle Low or Low process or none (3, 0x88204E)
        const OFWorld::Ptr& ptr = actor.getPtr();
        OFScript::FalloutScripts* scripts = OFBase::Environment::get().getFalloutScripts();
        const bool marked = scripts != nullptr && scripts->takePlaceMark(ptr);
        const bool atZero = ptr.getRefData().getPosition().asVec3() == osg::Vec3f();
        const bool wasLow = old == ProcessLevel::MiddleLow || old == ProcessLevel::Low || old == ProcessLevel::None;
        if (marked || atZero || (!mGameLoading && wasLow))
            mToPlace.push_back(ptr.getBase());
    }

    std::vector<OFWorld::Ptr> ProcessLists::takeToPlace()
    {
        std::vector<OFWorld::Ptr> result;
        for (const OFWorld::LiveCellRefBase* key : mToPlace)
            if (const auto found = mActors.find(key); found != mActors.end())
                result.push_back(found->second->getPtr());
        mToPlace.clear();
        return result;
    }

    void ProcessLists::leaveHigh(const OFWorld::LiveCellRefBase* key)
    {
        // 0x96AA40: the last of the section takes the place of the one that leaves
        const auto found = std::find(mHigh.begin(), mHigh.end(), key);
        if (found == mHigh.end())
            return;
        *found = mHigh.back();
        mHigh.pop_back();
    }

    std::vector<OFWorld::Ptr> ProcessLists::highActors() const
    {
        std::vector<OFWorld::Ptr> result;
        for (const OFWorld::LiveCellRefBase* key : mHigh)
            if (const auto found = mActors.find(key); found != mActors.end())
                result.push_back(found->second->getPtr());
        return result;
    }

    void ProcessLists::remove(const OFWorld::Ptr& ptr)
    {
        leaveHigh(ptr.getBase());
        std::erase(mToPlace, ptr.getBase());
        if (mActors.erase(ptr.getBase()) != 0)
            noteMagic(ptr, false);
    }

    void ProcessLists::updatePtr(const OFWorld::Ptr& old, const OFWorld::Ptr& ptr)
    {
        if (mPlayer != nullptr && mPlayer->getPtr() == old)
        {
            mPlayer->updatePtr(ptr);
            return;
        }
        const auto found = mActors.find(old.getBase());
        if (found == mActors.end())
            return;
        std::unique_ptr<Actor> actor = std::move(found->second);
        mActors.erase(found);
        std::replace(mToPlace.begin(), mToPlace.end(), old.getBase(), ptr.getBase());
        // the same actor: it keeps its place in the section
        std::replace(mHigh.begin(), mHigh.end(), old.getBase(), ptr.getBase());
        actor->updatePtr(ptr);
        mActors[ptr.getBase()] = std::move(actor);
    }

    void ProcessLists::drop(const OFWorld::CellStore* cell)
    {
        // The unload walks the cell's list from the front (0x5508B0) and puts each actor at the front of a queue
        // (0x96E990), which is worked off from its front (0x96EB40): the first pushed leaves its section first
        const OFWorld::WorldModel& model = *OFBase::Environment::get().getWorldModel();
        std::vector<std::pair<std::uint64_t, const OFWorld::LiveCellRefBase*>> leaving;
        for (const auto& [key, actor] : mActors)
            if (const OFWorld::Ptr& ptr = actor->getPtr(); ptr.getCell() == cell)
            {
                const ESM::RefNum ref = ptr.getCellRef().getRefNum();
                leaving.emplace_back(ref.isSet() ? model.listKey(ref, !cell->isExterior()) : ~std::uint64_t(0), key);
            }
        std::sort(leaving.begin(), leaving.end());
        for (const auto& [order, key] : leaving)
        {
            leaveHigh(key);
            std::erase(mToPlace, key);
            noteMagic(mActors.at(key)->getPtr(), false);
            mActors.erase(key);
        }
    }

    void ProcessLists::clear()
    {
        mActors.clear();
        mToPlace.clear();
        mHigh.clear();
        // The player's actor too: a load or a new game keeps the same reference of the player (OFWorld::Player reuses
        // it), so setPlayer would keep the old actor and with it a fall, a jump or a stance of the game before
        mPlayer.reset();
    }

    Actor* ProcessLists::find(const OFWorld::Ptr& ptr)
    {
        if (ptr.isEmpty())
            return nullptr;
        if (mPlayer != nullptr && mPlayer->getPtr() == ptr)
            return mPlayer.get();
        const auto found = mActors.find(ptr.getBase());
        return found == mActors.end() ? nullptr : found->second.get();
    }

    ProcessLevel ProcessLists::levelOf(const OFWorld::Ptr& ptr) const
    {
        if (ptr.isEmpty())
            return ProcessLevel::None;
        if (mPlayer != nullptr && mPlayer->getPtr() == ptr)
            return mPlayer->getProcessLevel();
        const auto found = mActors.find(ptr.getBase());
        return found == mActors.end() ? ProcessLevel::None : found->second->getProcessLevel();
    }

    ProcessLevel ProcessLists::judge(const Actor& actor) const
    {
        const OFWorld::Ptr& ptr = actor.getPtr();
        FalloutScript::ProcessInputs inputs;
        // The state of the cell (cell+0x26): a cell of the scene is attached, one that is loaded but not in the scene
        // is loaded; an actor with no cell is in none (FalloutNV.exe 0x4511e0 says no for a null cell: Low)
        if (ptr.isInCell())
        {
            OFWorld::CellStore* cell = ptr.getCell();
            if (cell->getState() == OFWorld::CellStore::State_Loaded)
                inputs.mCell = OFBase::Environment::get().getWorld()->isCellActive(*cell)
                    ? FalloutScript::CellLoad::Attached
                    : FalloutScript::CellLoad::Loaded;
        }
        inputs.mHas3D = ptr.getRefData().getBaseNode() != nullptr;
        // The 3D of an actor is made when its cell comes into the scene, at once: none waits in a background queue
        inputs.mQueued3D = false;
        inputs.mSaveLoading = mGameLoading;
        // [player+0x654] > 0 keeps every level (0x9334D1): it counts down the wait and travel loop (0x93D1A3 to
        // 0x93D311), which judges levels while it runs. Here a wait or a journey passes in one step, with no judging.
        return FalloutScript::desiredProcessLevel(inputs);
    }

    void ProcessLists::updateLevels()
    {
        for (auto& [key, actor] : mActors)
        {
            // A dead actor keeps its process (Actor::UpdateProcessLevel keeps it when desired != current, A.T3)
            const ProcessLevel desired = judge(*actor);
            if (desired == actor->getProcessLevel())
                continue;
            if (OFScript::FalloutScripts* scripts = OFBase::Environment::get().getFalloutScripts())
                if (scripts->isDead(actor->getPtr()))
                    continue;
            setLevel(*actor, desired);
        }
    }

    void ProcessLists::updateBodies(float duration, bool paused, const std::function<bool(const OFWorld::Ptr&)>& held)
    {
        for (auto& [key, actor] : mActors)
            actor->updateBody(duration, paused, held(actor->getPtr()));
    }

    std::size_t ProcessLists::count(ProcessLevel level) const
    {
        std::size_t result = (mPlayer != nullptr && mPlayer->getProcessLevel() == level) ? 1 : 0;
        for (const auto& [key, actor] : mActors)
            if (actor->getProcessLevel() == level)
                ++result;
        return result;
    }

    void ProcessLists::getActorsInRange(
        const osg::Vec3f& position, float radius, std::vector<OFWorld::Ptr>& actors) const
    {
        const float radius2 = radius * radius;
        const auto consider = [&](const Actor& actor) {
            const OFWorld::Ptr& ptr = actor.getPtr();
            if ((ptr.getRefData().getPosition().asVec3() - position).length2() <= radius2)
                actors.push_back(ptr);
        };
        if (mPlayer != nullptr)
            consider(*mPlayer);
        for (const auto& [key, actor] : mActors)
            consider(*actor);
    }

    bool ProcessLists::isAnyActorInRange(const osg::Vec3f& position, float radius) const
    {
        std::vector<OFWorld::Ptr> actors;
        getActorsInRange(position, radius, actors);
        return !actors.empty();
    }
}
