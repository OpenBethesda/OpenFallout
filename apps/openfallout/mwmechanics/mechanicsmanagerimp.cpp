#include "mechanicsmanagerimp.hpp"

#include <osg/Stats>

#include <components/esm/defs.hpp>
#include <components/esm3/esmreader.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/world.hpp"
#include "../mwscript/falloutlaw.hpp"
#include "../mwscript/falloutscripts.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/ptr.hpp"

#include "actorutil.hpp"

namespace OFMechanics
{
    MechanicsManager::MechanicsManager() = default;

    void MechanicsManager::add(const OFWorld::Ptr& ptr)
    {
        if (ptr == getPlayer())
        {
            mUpdatePlayer = true;
            return;
        }
        if (FalloutActors::handles(ptr))
        {
            mProcessLists.add(ptr);
            mFalloutActors.add(ptr);
        }
    }

    void MechanicsManager::remove(const OFWorld::Ptr& ptr, bool keepActive)
    {
        (void)keepActive;
        mProcessLists.remove(ptr);
        mFalloutActors.remove(ptr);
    }

    ProcessLevel MechanicsManager::renewProcess(const ESM::RefNum& actor, const OFWorld::Ptr& ptr)
    {
        mFalloutActors.forgetCommand(actor);
        if (ptr.isEmpty())
            return ProcessLevel::None;
        // Out of the lists and in again: a new actor, process, mind and body, and nothing of the old ones goes over
        OFBase::Environment::get().getWorld()->rebuildObject(ptr);
        return mProcessLists.levelOf(ptr);
    }

    void MechanicsManager::updateCell(const OFWorld::Ptr& old, const OFWorld::Ptr& ptr)
    {
        mProcessLists.updatePtr(old, ptr);
        if (FalloutActors::handles(ptr))
            mFalloutActors.updatePtr(old, ptr);
    }

    void MechanicsManager::drop(const OFWorld::CellStore* cellStore)
    {
        mProcessLists.drop(cellStore);
        mFalloutActors.drop(cellStore);
    }

    void MechanicsManager::update(float duration, bool paused)
    {
        if (mUpdatePlayer)
        {
            // The player was made anew (a new game, a load): its actor is made for that reference
            mUpdatePlayer = false;
            mProcessLists.setPlayer(getPlayer());
        }
        mProcessLists.updateLevels();
        // NV 0x881D30: an actor that got a High process is placed as it gets it
        mFalloutActors.place(mProcessLists.takeToPlace());
        if (PlayerCharacter* player = mProcessLists.getPlayer())
        {
            // The player is on character physics: its physics actor takes part in each step of the simulation
            OFBase::Environment::get().getWorld()->setActorActive(player->getPtr(), true);
            player->update(duration, paused);
        }
        // The characters and creatures of the High and Middle High tiers are on it too; one that a blow throws is
        // moved by FalloutActors in the meantime
        mProcessLists.updateBodies(
            duration, paused, [this](const OFWorld::Ptr& ptr) { return mFalloutActors.isThrown(ptr); });
        if (!paused)
        {
            mFalloutActors.placeArrivedFollowers();
            mFalloutActors.playerOnElevator();
        }
        if (!paused && mAI)
            mFalloutActors.update(duration, mProcessLists);
        if (mAI)
            mFalloutActors.faceSpeaker(duration);
    }

    void MechanicsManager::playerLoaded()
    {
        mUpdatePlayer = true;
    }

    Actor* MechanicsManager::getActor(const OFWorld::Ptr& ptr)
    {
        if (mUpdatePlayer && ptr == getPlayer())
        {
            mUpdatePlayer = false;
            mProcessLists.setPlayer(ptr);
        }
        return mProcessLists.find(ptr);
    }

    PlayerCharacter* MechanicsManager::getPlayerCharacter()
    {
        if (mUpdatePlayer)
        {
            mUpdatePlayer = false;
            mProcessLists.setPlayer(getPlayer());
        }
        return mProcessLists.getPlayer();
    }

    int MechanicsManager::countHighActors() const
    {
        // The size of section 0, which has the player (0x5A5AB0; it is put there at 0x950789)
        return static_cast<int>(mProcessLists.count(ProcessLevel::High));
    }

    bool MechanicsManager::isRunning(const OFWorld::Ptr& ptr)
    {
        // The player runs when it asks to (or a script forces it) and is not over the carry weight (rule B.M5c)
        OFScript::FalloutScripts* scripts = OFBase::Environment::get().getFalloutScripts();
        const Actor* actor = getActor(ptr);
        const bool asked
            = (actor != nullptr && actor->isRunning()) || (scripts != nullptr && scripts->actorForcesRun(ptr));
        if (!asked)
            return false;
        return scripts == nullptr || !scripts->overEncumbered(ptr);
    }

    bool MechanicsManager::isSneaking(const OFWorld::Ptr& ptr)
    {
        // The stance is what a character sneaks by; a swimming one does not (rule B.M4: the sneak flag counts with the
        // swim flag clear)
        OFScript::FalloutScripts* scripts = OFBase::Environment::get().getFalloutScripts();
        const Actor* actor = getActor(ptr);
        const bool asked
            = (actor != nullptr && actor->isSneaking()) || (scripts != nullptr && scripts->actorForcesSneak(ptr));
        if (!asked)
            return false;
        OFBase::World* world = OFBase::Environment::get().getWorld();
        return !world->isSwimming(ptr) && !world->isFlying(ptr);
    }

    bool MechanicsManager::toggleAI()
    {
        mAI = !mAI;
        return mAI;
    }

    bool MechanicsManager::isAIActive()
    {
        return mAI;
    }

    void MechanicsManager::startFalloutFollowing(const OFWorld::Ptr& actor, const OFWorld::Ptr& target, float distance)
    {
        mFalloutActors.follow(actor, target, distance);
    }

    void MechanicsManager::startFalloutConversation(
        const OFWorld::Ptr& speaker, const OFWorld::Ptr& target, std::uint32_t topic, bool headTrack)
    {
        mFalloutActors.startConversation(speaker, target, topic, headTrack);
    }

    void MechanicsManager::playerMoves(PlayerMoveKind kind)
    {
        mFalloutActors.playerMoves(getPlayer(), kind);
    }

    void MechanicsManager::playerMoved()
    {
        mFalloutActors.playerMoved();
    }

    void MechanicsManager::playerLoadEnded()
    {
        // 0x4541D8, 0x454889: not while a save is being loaded (0x42CE10)
        if (!mProcessLists.isGameLoading())
            mFalloutActors.playerLoadEnded();
    }

    void MechanicsManager::finishFollowerArrivals()
    {
        mFalloutActors.placeArrivedFollowers();
    }

    void MechanicsManager::stopFalloutFollowing(const OFWorld::Ptr& actor)
    {
        mFalloutActors.stopFollowing(actor);
    }

    void MechanicsManager::evaluateFalloutPackages(const OFWorld::Ptr& actor)
    {
        mFalloutActors.evaluate(actor);
    }

    void MechanicsManager::restartFalloutPackages(const OFWorld::Ptr& actor, bool tell)
    {
        mFalloutActors.restart(actor, tell);
    }

    void MechanicsManager::knockFallout(const OFWorld::Ptr& actor, const osg::Vec3f& velocity, float seconds)
    {
        mFalloutActors.knock(actor, velocity, seconds);
    }

    void MechanicsManager::fadeInFallout(const OFWorld::Ptr& actor)
    {
        mFalloutActors.fadeIn(actor, mProcessLists);
    }

    bool MechanicsManager::fadeOutFallout(const OFWorld::Ptr& actor, std::function<void()> move)
    {
        return mFalloutActors.moveAfterFade(actor, mProcessLists, std::move(move));
    }

    ESM::FormId MechanicsManager::falloutPackageOf(const OFWorld::Ptr& actor) const
    {
        return mFalloutActors.currentPackage(actor);
    }

    void MechanicsManager::setFalloutPackageDuration(const OFWorld::Ptr& actor, double hundredths)
    {
        mFalloutActors.setPackageDuration(actor, hundredths);
    }

    void MechanicsManager::itemTaken(
        const OFWorld::Ptr& ptr, const OFWorld::Ptr& item, const OFWorld::Ptr& container, int count, bool alarm)
    {
        // The games of Fallout judge what is taken by their own rules (the crime of the Fallout scripts); a take that
        // raises no alarm (a pocket that was picked) is not one of theirs
        if (ptr != getPlayer() || !alarm)
            return;
        OFScript::noteTaking(ptr, item, container, count);
    }

    void MechanicsManager::getObjectsInRange(
        const osg::Vec3f& position, float radius, std::vector<OFWorld::Ptr>& objects)
    {
        mProcessLists.getActorsInRange(position, radius, objects);
    }

    void MechanicsManager::getFalloutActorsInRange(
        const osg::Vec3f& position, float radius, std::vector<OFWorld::Ptr>& objects)
    {
        mFalloutActors.getObjectsInRange(position, radius, objects);
    }

    bool MechanicsManager::isAnyActorInRange(const osg::Vec3f& position, float radius)
    {
        return mProcessLists.isAnyActorInRange(position, radius);
    }

    size_t MechanicsManager::countSavedGameRecords() const
    {
        // What the actors keep is in the record of the Fallout scripts (FOSV)
        return 0;
    }

    void MechanicsManager::write(ESM::ESMWriter& writer, Loading::Listener& listener) const
    {
        (void)writer;
        (void)listener;
    }

    void MechanicsManager::readRecord(ESM::ESMReader& reader, uint32_t type)
    {
        // The deaths of Morrowind characters (DCOU) and the Morrowind items the player had stolen (STLN), which every
        // save of the engine wrote until the Morrowind mechanics were removed: Fallout counts its deaths and judges its
        // thefts in the record of its scripts
        (void)type;
        reader.skipRecord();
    }

    void MechanicsManager::clear()
    {
        mProcessLists.clear();
        mFalloutActors.clear();
        mUpdatePlayer = true;
    }

    void MechanicsManager::processChangedSettings(const std::set<std::pair<std::string, std::string>>& settings)
    {
        // The tiers are about cells, not a distance (rule A.T2): no setting of the engine changes them
        (void)settings;
    }

    void MechanicsManager::reportStats(unsigned int frameNumber, osg::Stats& stats) const
    {
        stats.setAttribute(frameNumber, "Mechanics Actors", static_cast<double>(mProcessLists.size() + 1));
        stats.setAttribute(frameNumber, "Mechanics Objects", 0.0);
    }
}
