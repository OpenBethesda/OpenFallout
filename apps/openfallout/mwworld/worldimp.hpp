#ifndef GAME_MWWORLD_WORLDIMP_H
#define GAME_MWWORLD_WORLDIMP_H

#include <memory>
#include <optional>

#include <osg/Timer>
#include <osg/ref_ptr>

#include <components/falloutscript/grabrules.hpp>

#include <components/debug/debuglog.hpp>
#include <components/esm3/readerscache.hpp>
#include <components/misc/rng.hpp>
#include <components/settings/settings.hpp>
#include <components/vfs/pathutil.hpp>

#include "../mwbase/world.hpp"
#include "../mwphysics/raycasting.hpp"

#include "contentloader.hpp"
#include "esmstore.hpp"
#include "globals.hpp"
#include "groundcoverstore.hpp"
#include "ptr.hpp"
#include "scene.hpp"
#include "timestamp.hpp"
#include "worldmodel.hpp"

namespace osg
{
    class Group;
    class Stats;
}

namespace osgViewer
{
    class Viewer;
}

namespace Resource
{
    class ResourceSystem;
}

namespace SceneUtil
{
    class WorkQueue;
    class UnrefQueue;
}

namespace ESM
{
    struct Position;
    class RefId;
}

namespace Files
{
    class Collections;
}

namespace OFRender
{
    class SkyManager;
    class Animation;
    class Camera;
    class PostProcessor;
}

namespace ToUTF8
{
    class Utf8Encoder;
}

namespace OFPhysics
{
    class Object;
}

namespace OFWorld
{
    class DateTimeManager;
    class WeatherManager;
    class Player;

    /// \brief The game world and its visual representation

    class World final : public OFBase::World
    {
    private:
        Resource::ResourceSystem* mResourceSystem;

        ESM::ReadersCache mReaders;
        OFWorld::ESMStore mStore;
        GroundcoverStore mGroundcoverStore;
        OFWorld::Globals mGlobalVariables;
        Misc::Rng::Generator mPrng;
        WorldModel mWorldModel;
        std::vector<int> mESMVersions; // the versions of esm files

        std::string mCurrentWorldSpace;

        std::unique_ptr<OFWorld::Player> mPlayer;
        std::unique_ptr<OFPhysics::PhysicsSystem> mPhysics;
        std::unique_ptr<DetourNavigator::Navigator> mNavigator;
        std::unique_ptr<OFRender::RenderingManager> mRendering;
        std::unique_ptr<OFWorld::Scene> mWorldScene;
        std::unique_ptr<OFWorld::WeatherStore> mWeatherStore;
        std::unique_ptr<OFWorld::WeatherManager> mWeatherManager;
        std::unique_ptr<OFWorld::DateTimeManager> mTimeManager;

        bool mSky;
        bool mGodMode;
        bool mScriptsEnabled;
        bool mDiscardMovements;
        std::vector<std::string> mContentFiles;

        std::filesystem::path mUserDataPath;

        int mActivationDistanceOverride;

        std::string mStartCell;
        /// sDefaultCellName of the game (an exe default, "Wilderness"), read once the Fallout scripts are there
        mutable std::string mDefaultCellName;

        float mDistanceToFocusObject;
        OFPhysics::RayCastingResult mFocusRay;

        bool mTeleportEnabled;
        bool mLevitationEnabled;
        bool mPlayerTraveling;

        std::map<OFWorld::Ptr, OFWorld::DoorState> mDoorStates;
        ///< only holds doors that are currently moving. 1 = opening, 2 = closing

        uint32_t mRandomSeed{};
        bool mIdsRebuilt{};

        // not implemented
        World(const World&) = delete;
        World& operator=(const World&) = delete;

        void updateWeather(float duration, bool paused = false);

        void initObjectInCell(const Ptr& ptr, CellStore& cell, bool adjustPos);
        Ptr moveObjectToCell(const Ptr& ptr, CellStore* cell, ESM::Position pos, bool adjustPos);
        Ptr copyObjectToCell(const ConstPtr& ptr, CellStore* cell, ESM::Position pos, int count, bool adjustPos);

        void updateSoundListener();

        OFWorld::Ptr getFocusObject(float maxDistance, bool ignorePlayer = true);

        bool rotateDoor(const Ptr door, DoorState state, float duration);

        void processDoors(float duration);
        ///< Run physics simulation and modify \a world accordingly.

        void doPhysics(float duration, osg::Timer_t frameStart, unsigned int frameNumber, osg::Stats& stats);
        ///< Run physics simulation and modify \a world accordingly.

        void updateNavigator();

        void updateNavigatorObject(
            const OFPhysics::Object& object, const DetourNavigator::UpdateGuard* navigatorUpdateGuard = nullptr);

        void ensureNeededRecords();

        void fillGlobalVariables();

        void loadContentFiles(const Files::Collections& fileCollections, const std::vector<std::string>& content,
            ToUTF8::Utf8Encoder* encoder, Loading::Listener* listener);

        void loadGroundcoverFiles(const Files::Collections& fileCollections,
            const std::vector<std::string>& groundcoverFiles, ToUTF8::Utf8Encoder* encoder,
            Loading::Listener* listener);

    public:
        WorldModel& getWorldModel() { return mWorldModel; }
        Scene& getWorldScene() { return *mWorldScene; }

        World(Resource::ResourceSystem* resourceSystem, int activationDistanceOverride, const std::string& startCell,
            const std::filesystem::path& userDataPath);

        void loadData(const Files::Collections& fileCollections, const std::vector<std::string>& contentFiles,
            const std::vector<std::string>& groundcoverFiles, ToUTF8::Utf8Encoder* encoder,
            Loading::Listener* listener);

        // Must be called after `loadData`.
        void init(Debug::Level maxRecastLogLevel, osgViewer::Viewer* viewer, osg::ref_ptr<osg::Group> rootNode,
            const std::shared_ptr<SceneUtil::WorkQueue>& workQueue, SceneUtil::UnrefQueue& unrefQueue);

        virtual ~World();

        void setRandomSeed(uint32_t seed) override;

        void startNewGame(bool bypass, bool useStartCell) override;

        void clear() override;

        size_t countSavedGameRecords() const override;
        size_t countSavedGameCells() const override;

        void write(ESM::ESMWriter& writer, Loading::Listener& progress) const override;

        void readRecord(ESM::ESMReader& reader, uint32_t type) override;

        // switch to POV before showing player's death animation

        void setWaterHeight(const float height) override;

        void rotateWorldObject(const OFWorld::Ptr& ptr, const osg::Quat& rotate) override;

        bool toggleWater() override;
        bool toggleWorld() override;
        bool toggleBorders() override;

        void adjustSky();

        Player& getPlayer() override;
        OFWorld::Ptr getPlayerPtr() override;
        OFWorld::ConstPtr getPlayerConstPtr() const override;

        OFWorld::ESMStore& getStore() override { return mStore; }

        const OFWorld::ESMStore& getStore() const override { return mStore; }

        const std::vector<int>& getESMVersions() const override;

        bool isCellExterior() const override;

        bool isCellQuasiExterior() const override;

        const std::set<CellStore*, std::less<>>& getActiveCells() const override;
        bool isCellActive(const CellStore& cell) const override;

        ESM::RefId getCurrentWorldspace() const;

        void getDoorMarkers(OFWorld::CellStore& cell, std::vector<DoorMarker>& out) override;
        ///< get a list of teleport door markers for a given cell, to be displayed on the local map

        void setGlobalInt(GlobalVariableName name, int value) override;
        ///< Set value independently from real type.

        void setGlobalFloat(GlobalVariableName name, float value) override;
        ///< Set value independently from real type.

        int getGlobalInt(GlobalVariableName name) const override;
        ///< Get value independently from real type.

        float getGlobalFloat(GlobalVariableName name) const override;
        ///< Get value independently from real type.

        char getGlobalVariableType(GlobalVariableName name) const override;
        ///< Return ' ', if there is no global variable with this name.

        std::string_view getCellName(const OFWorld::CellStore* cell = nullptr) const override;
        ///< Return name of the cell.
        ///
        /// \note If cell==0, the cell the player is currently in will be used instead to
        /// generate a name.
        std::string_view getCellName(const OFWorld::Cell& cell) const override;

        Ptr getPtr(const ESM::RefId& name, bool activeOnly) override;
        ///< Return a pointer to a liveCellRef with the given name.
        /// \param activeOnly do non search inactive cells.

        Ptr searchPtr(const ESM::RefId& name, bool activeOnly, bool searchInContainers = false) override;
        ///< Return a pointer to a liveCellRef with the given name.
        /// \param activeOnly do not search inactive cells.

        OFWorld::Ptr findContainer(const OFWorld::ConstPtr& ptr) override;
        ///< Return a pointer to a liveCellRef which contains \a ptr.
        /// \note Search is limited to the active cells.

        void adjustPosition(const Ptr& ptr, bool force) override;
        ///< Adjust position after load to be on ground. Must be called after model load.
        /// @param force do this even if the ptr is flying

        void fixPosition() override;
        ///< Attempt to fix position so that the player is not stuck inside the geometry.

        void enable(const Ptr& ptr) override;

        void disable(const Ptr& ptr) override;

        void setObjectCollision(const Ptr& ptr, bool enabled) override;

        void advanceTime(double hours, bool incremental = false) override;
        ///< Advance in-game time.

        TimeStamp getTimeStamp() const override;
        ///< Return current in-game time and number of day since new game start.

        bool toggleSky() override;
        ///< \return Resulting mode

        void changeWeather(ESM::RefId region, ESM::RefId id) override;
        void forceWeather(ESM::RefId id, bool hold) override;
        void releaseWeatherOverride() override;

        const OFWorld::WeatherStore& getAllWeather() const override;

        int getCurrentWeatherScriptId() const override;
        const OFWorld::Weather& getCurrentWeather() const override;
        int getNextWeatherScriptId() const override;
        const OFWorld::Weather* getNextWeather() const override;

        float getWeatherTransition() const override;

        unsigned int getNightDayMode() const override;

        int getMasserPhase() const override;

        int getSecundaPhase() const override;

        std::vector<OFWorld::Moon> getCurrentMoons() const override;

        void setMoonColour(bool red) override;

        void modRegion(ESM::RefId regionid, const std::map<ESM::RefId, uint8_t>& chances) override;
        const std::map<ESM::RefId, uint8_t>& getRegionWeatherChances(ESM::RefId regionid) const override;

        void changeToInteriorCell(const std::string_view cellName, const ESM::Position& position, bool adjustPlayerPos,
            bool changeEvent = true) override;
        ///< Move to interior cell.
        ///< @param changeEvent If false, do not trigger cell change flag or detect worldspace changes

        void changeToCell(const ESM::RefId& cellId, const ESM::Position& position, bool adjustPlayerPos,
            bool changeEvent = true) override;
        ///< @param changeEvent If false, do not trigger cell change flag or detect worldspace changes

        OFWorld::Ptr getFocusObject() override;
        ///< Return pointer to the object the player is looking at, if it is within activation range

        float getDistanceToFocusObject() override;

        const OFPhysics::RayCastingResult& getFocusRay() const override { return mFocusRay; }

        /// @note No-op for items in containers. Use ContainerStore::removeItem instead.
        void deleteObject(const Ptr& ptr) override;

        void undeleteObject(const Ptr& ptr) override;

        void rebuildObject(const Ptr& ptr) override;

        OFWorld::Ptr moveObject(
            const Ptr& ptr, const osg::Vec3f& position, bool movePhysics = true, bool moveToActive = false) override;
        ///< @return an updated Ptr in case the Ptr's cell changes

        OFWorld::Ptr moveObject(const Ptr& ptr, CellStore* newCell, const osg::Vec3f& position, bool movePhysics = true,
            bool keepActive = false) override;
        ///< @return an updated Ptr

        OFWorld::Ptr moveObjectBy(const Ptr& ptr, const osg::Vec3f& vec, bool moveToActive) override;
        ///< @return an updated Ptr

        void scaleObject(const Ptr& ptr, float scale, bool force = false) override;

        /// World rotates object, uses radians
        /// @note Rotations via this method use a different rotation order than the initial rotations in the CS. This
        /// could be considered a bug, but is needed for MW compatibility.
        /// \param adjust indicates rotation should be set or adjusted
        void rotateObject(const Ptr& ptr, const osg::Vec3f& rot,
            OFBase::RotationFlags flags = OFBase::RotationFlag_inverseOrder) override;

        OFWorld::Ptr placeObject(
            const OFWorld::ConstPtr& ptr, OFWorld::CellStore* cell, const ESM::Position& pos) override;
        ///< Place an object. Makes a copy of the Ptr.

        OFWorld::Ptr safePlaceObject(const OFWorld::ConstPtr& ptr, const OFWorld::ConstPtr& referenceObject,
            OFWorld::CellStore* referenceCell, int direction, float distance) override;
        ///< Place an object in a safe place next to \a referenceObject. \a direction and \a distance specify the wanted
        ///< placement
        /// relative to \a referenceObject (but the object may be placed somewhere else if the wanted location is
        /// obstructed).

        float getMaxActivationDistance() const override;

        void queueMovement(const Ptr& ptr, const osg::Vec3f& velocity) override;
        ///< Queues movement for \a ptr (in local space), to be applied in the next call to
        /// doPhysics.

        void updateAnimatedCollisionShape(const Ptr& ptr) override;

        const OFPhysics::RayCastingInterface* getRayCasting() const override;

        bool castRenderingRay(OFPhysics::RayCastingResult& res, const osg::Vec3f& from, const osg::Vec3f& to,
            bool ignorePlayer, bool ignoreActors, bool ignoreTerrain,
            std::span<const OFWorld::Ptr> ignoreList) override;

        void setActorCollisionMode(const Ptr& ptr, bool internal, bool external) override;
        bool isActorCollisionEnabled(const Ptr& ptr) override;

        bool toggleCollisionMode() override;
        ///< Toggle collision mode for player. If disabled player object should ignore
        /// collisions and gravity.
        ///< \return Resulting mode

        bool toggleRenderMode(OFRender::RenderMode mode) override;
        ///< Toggle a render mode.
        ///< \return Resulting mode

        void update(float duration, bool paused);
        void updatePhysics(
            float duration, bool paused, osg::Timer_t frameStart, unsigned int frameNumber, osg::Stats& stats);

        void updateFocusObject();

        OFWorld::Ptr placeObject(
            const OFWorld::Ptr& object, float cursorX, float cursorY, int amount, bool copy = true) override;
        ///< copy and place an object into the gameworld at the specified cursor position
        /// @param object
        /// @param cursor X (relative 0-1)
        /// @param cursor Y (relative 0-1)
        /// @param number of objects to place

        OFWorld::Ptr dropObjectOnGround(
            const OFWorld::Ptr& actor, const OFWorld::Ptr& object, int amount, bool copy = true) override;
        ///< copy and place an object into the gameworld at the given actor's position
        /// @param actor giving the dropped object position
        /// @param object
        /// @param number of objects to place

        bool canPlaceObject(float cursorX, float cursorY) override;
        ///< @return true if it is possible to place on object at specified cursor location

        void processChangedSettings(const Settings::CategorySettingVector& settings) override;

        bool isFlying(const OFWorld::Ptr& ptr) const override;
        bool isSubmerged(const OFWorld::ConstPtr& object) const override;
        bool isSwimming(const OFWorld::ConstPtr& object) const override;
        bool isUnderwater(const OFWorld::CellStore* cell, const osg::Vec3f& pos) const override;
        bool isUnderwater(const OFWorld::ConstPtr& object, const float heightRatio) const override;
        bool isWading(const OFWorld::ConstPtr& object) const override;
        bool isOnGround(const OFWorld::Ptr& ptr) const override;
        std::optional<bool> touchesElevator(const OFWorld::Ptr& ptr) const override;
        bool touchedActor(const OFWorld::Ptr& ptr) const override;
        int getFloorMaterial(const OFWorld::ConstPtr& actor, bool& stairs) const override;

        osg::Matrixf getActorHeadTransform(const OFWorld::ConstPtr& actor) const override;

        void togglePOV(bool force = false) override;

        bool isFirstPerson() const override;
        bool isPreviewModeEnabled() const override;

        bool toggleVanityMode(bool enable) override;

        OFRender::Camera* getCamera() override;
        bool vanityRotateCamera(const float* rot) override;

        void applyDeferredPreviewRotationToPlayer(float dt) override;
        void disableDeferredPreviewRotation() override;

        void saveLoaded(const ESM::ESMReader& reader) override;

        /// NPC_ 0x7 and PlayerRef (0x14) of the first Fallout plugin
        std::pair<const ESM4::Npc*, ESM::RefNum> findPlayerRecord() const;

        void setupPlayer() override;
        void renderPlayer() override;

        /// open or close a non-teleport door (depending on current state)
        void activateDoor(const OFWorld::Ptr& door) override;

        /// update movement state of a non-teleport door as specified
        /// @param state see OFClass::setDoorState
        /// @note throws an exception when invoked on a teleport door
        void activateDoor(const OFWorld::Ptr& door, OFWorld::DoorState state) override;

        void getActorsStandingOn(const OFWorld::ConstPtr& object,
            std::vector<OFWorld::Ptr>& actors) override; ///< get a list of actors standing on \a object
        bool getPlayerStandingOn(
            const OFWorld::ConstPtr& object) override; ///< @return true if the player is standing on \a object
        bool getActorStandingOn(
            const OFWorld::ConstPtr& object) override; ///< @return true if any actor is standing on \a object
        bool getPlayerCollidingWith(
            const OFWorld::ConstPtr& object) override; ///< @return true if the player is colliding with \a object
        bool getActorCollidingWith(
            const OFWorld::ConstPtr& object) override; ///< @return true if any actor is colliding with \a object

        float getWindSpeed() const override;

        bool getLOS(const OFWorld::ConstPtr& actor, const OFWorld::ConstPtr& targetActor) override;
        ///< get Line of Sight (morrowind stupid implementation)

        float getDistToNearestRayHit(
            const osg::Vec3f& from, const osg::Vec3f& dir, float maxDist, bool includeWater = false) override;

        void enableActorCollision(const OFWorld::Ptr& actor, bool enable) override;

        int canRest() const override;
        ///< check if the player is allowed to rest

        /// \todo Probably shouldn't be here
        OFRender::Animation* getAnimation(const OFWorld::Ptr& ptr) override;
        const OFRender::Animation* getAnimation(const OFWorld::ConstPtr& ptr) const override;
        void reattachPlayerCamera() override;

        /// \todo this does not belong here
        void screenshot(osg::Image* image, int w, int h) override;

        /// Find center of exterior cell above land surface
        /// \return false if exterior with given name not exists, true otherwise
        ESM::RefId findExteriorPosition(std::string_view nameId, ESM::Position& pos) override;

        /// Find position in interior cell near door entrance
        /// \return false if interior with given name not exists, true otherwise
        ESM::RefId findInteriorPosition(std::string_view name, ESM::Position& pos) override;

        /// Enables or disables use of teleport spell effects (recall, intervention, etc).
        void enableTeleporting(bool enable) override;

        /// Returns true if teleport spell effects are allowed.
        bool isTeleportingEnabled() const override;

        /// Enables or disables use of levitation spell effect.
        void enableLevitation(bool enable) override;

        /// Returns true if levitation spell effect is allowed.
        bool isLevitationEnabled() const override;

        bool getGodModeState() const override;

        bool toggleGodMode() override;

        bool toggleScripts() override;
        bool getScriptsEnabled() const override;

        /**
         * @brief startSpellCast attempt to start casting a spell. Might fail immediately if conditions are not met.
         * @param actor
         * @return Success or the failure condition.
         */

        /**
         * @brief Cast the actual spell, should be called mid-animation
         * @param actor
         */

        const std::vector<std::string>& getContentFiles() const override;

        // Allow NPCs to use torches?
        bool useTorches() const override;

        const osg::Vec4f& getSunLightPosition() const override;
        float getSunVisibility() const override;
        float getSunPercentage() const override;

        float getPhysicsFrameRateDt() const override;

        bool findInteriorPositionInWorldSpace(const OFWorld::CellStore* cell, osg::Vec3f& result) override;

        void spawnEffect(VFS::Path::NormalizedView model, const std::string& textureOverride,
            const osg::Vec3f& worldPos, float scale = 1.f, bool isMagicVFX = true, bool useAmbientLight = true,
            std::string_view effectId = {}, bool loop = false) override;

        void removeEffect(std::string_view effectId) override;

        /// @see OFWorld::WeatherManager::isInStorm
        bool isInStorm() const override;

        /// @see OFWorld::WeatherManager::getStormDirection
        osg::Vec3f getStormDirection() const override;

        bool isWalkingOnWater(const OFWorld::ConstPtr& actor) const override;

        void setPlayerTraveling(bool traveling) override;
        bool isPlayerTraveling() const override;

        /// Return terrain height at \a worldPos position.
        float getTerrainHeightAt(const osg::Vec3f& worldPos, ESM::RefId worldspace) const override;

        /// Return physical or rendering half extents of the given actor.
        osg::Vec3f getHalfExtents(const OFWorld::ConstPtr& actor, bool rendering = false) const override;
        bool getBodyRadius(const OFWorld::ConstPtr& actor, float& radius, bool& lying) const override;
        bool getDoorProbe(const OFWorld::ConstPtr& actor, osg::Vec3f& halfExtents) const override;
        std::vector<OFWorld::Ptr> getObjectsInBox(const osg::Vec3f& centre, const osg::Quat& rotation,
            const osg::Vec3f& halfExtents, int mask) const override;

        /// Export scene graph to a file and return the filename.
        /// \param ptr object to export scene graph for (if empty, export entire scene graph)
        std::filesystem::path exportSceneGraph(const OFWorld::Ptr& ptr) override;

        DetourNavigator::Navigator* getNavigator() const override;

        void updateActorPath(const OFWorld::ConstPtr& actor, const std::deque<osg::Vec3f>& path,
            const DetourNavigator::AgentBounds& agentBounds, const osg::Vec3f& start,
            const osg::Vec3f& end) const override;

        void removeActorPath(const OFWorld::ConstPtr& actor) const override;

        void setNavMeshNumberToRender(const std::size_t value) override;

        DetourNavigator::AgentBounds getPathfindingAgentBounds(const OFWorld::ConstPtr& actor) const override;

        bool isAreaOccupiedByOtherActor(const OFWorld::ConstPtr& actor, const osg::Vec3f& position) const override;

        void reportStats(unsigned int frameNumber, osg::Stats& stats) const override;

        std::vector<OFWorld::Ptr> getAll(const ESM::RefId& id) override;

        Misc::Rng::Generator& getPrng() override;

        OFRender::RenderingManager* getRenderingManager() override { return mRendering.get(); }

        OFRender::PostProcessor* getPostProcessor() override;

        DateTimeManager* getTimeManager() override { return mTimeManager.get(); }

        void setActorActive(const OFWorld::Ptr& ptr, bool value) override;

        bool startRagdoll(const OFWorld::Ptr& ptr, const OFRender::Animation* bones = nullptr) override;
        void stopRagdoll(const OFWorld::Ptr& ptr) override;
        bool hasRagdoll(const OFWorld::ConstPtr& ptr) const override;
        std::vector<std::pair<OFWorld::Ptr, std::vector<FalloutScript::Ragdoll::BodyPose>>>
        ragdollPoses() const override;

        void pressGrab() override { mGrabPressed = true; }
        void updatePlayerGrab() override;
        void releasePlayerGrab() override;
        void playerJumpPressed() override;
        bool playerGrabBlocksRunning() override;

    private:
        /// Starts a hold on `ref` (playergrab.cpp): at the point the crosshair hit, or for a hold a load brought back
        /// at the body, `distance` from the camera
        bool startPlayerGrab(const OFWorld::Ptr& ref, std::optional<osg::Vec3f> anchor, float distance);
        void holdPlayerGrab(const OFWorld::Ptr& ref);
        /// The references that follow the bodies Havok moves stand where the bodies are (after a step)
        void placeObjectBodies();
        FalloutScript::Grab::Toggle mGrabToggle;
        bool mGrabPressed = false;
        float mGrabDistance = 0.f;
        float mGrabMass = 0.f;
    };
}

#endif
