#ifndef OPENFALLOUT_COMPONENTS_FALLOUTSCRIPT_QUESTS_H
#define OPENFALLOUT_COMPONENTS_FALLOUTSCRIPT_QUESTS_H

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <components/esm4/loadqust.hpp>
#include <components/esm4/loadscpt.hpp>

#include "interpreter.hpp"
#include "saveaccess.hpp"

namespace FalloutScript
{
    /// The records the quests are made from
    class QuestRecords
    {
    public:
        virtual ~QuestRecords() = default;

        virtual const ESM4::Script* findScript(FormId id) const = 0;
        /// Calls the function for every quest, in any order
        virtual void forEachQuest(const std::function<void(const ESM4::Quest&)>& function) const = 0;
    };

    /// What the player has been told about one objective of a quest
    struct ObjectiveState
    {
        bool mDisplayed = false;
        bool mCompleted = false;
    };

    /// What a quest tells the display (FalloutNV.exe 0x77A480 and 0x5EC5D0: Mac round 12AQ B2)
    struct QuestEvent
    {
        enum class Kind
        {
            /// The quest was shown for the first time: by an objective of it that was displayed
            Added,
            /// The quest was completed (a script, or a log entry of a stage)
            Completed,
            /// The quest failed (a log entry of a stage)
            Failed,
            /// An objective was displayed: its line
            ObjectiveShown,
            /// An objective that was displayed was completed: its line
            ObjectiveDone,
        };
        Kind mKind = Kind::Added;
        FormId mQuest = 0;
        /// The text of the objective, for the two kinds of lines
        std::string mText;
    };

    /// A line of the journal of a quest: the text of the log entry of the stage that was reached
    struct JournalEntry
    {
        int mStage = 0;
        std::string mText;
    };

    /// Everything that changes about a quest while the game runs
    struct QuestState
    {
        const ESM4::Quest* mRecord = nullptr;
        bool mRunning = false;
        bool mCompleted = false;
        bool mFailed = false;
        /// The stage that was set last, which is what GetStage tells
        int mStage = 0;
        std::vector<int> mStagesDone; // in the order they were reached
        std::map<int, ObjectiveState> mObjectives;
        std::vector<JournalEntry> mJournal;
        /// Whether the display told the player that the quest was added (the executable keeps it in bit 0x20 of the
        /// flags of the quest). It is not saved: a quest of a game that is loaded that has shown anything is told.
        bool mAnnounced = false;
        /// Seconds since the script of the quest last ran
        float mTimer = 0;
        /// The delay between runs of the script that SetQuestDelay gave, in place of the one the record has
        std::optional<float> mDelay;
        /// The script of the quest and its variables, for a quest that has one
        std::shared_ptr<Instance> mInstance;

        /// Whether the Pip-Boy lists the quest: while it runs, and when it is over (a script stops a quest that is
        /// completed or failed, which stays in the list as done)
        bool listed() const { return mRecord != nullptr && (mRunning || mCompleted || mFailed); }
    };

    /// The quests of the loaded plugins and how far the player is in each: which stage was reached, what the objectives
    /// show, and the script of the quest that runs while it does. SetStage runs the scripts of the log entries of the
    /// stage at once, nested inside the script that set it.
    class QuestManager
    {
        template <class T>
        friend struct SaveAccess;

    public:
        /// Tells whether the conditions of a log entry are met. Without one, every condition is met.
        using ConditionCheck = std::function<bool(const std::vector<ESM4::TargetCondition>&)>;
        using JournalListener = std::function<void(FormId quest, const JournalEntry& entry)>;
        using EventListener = std::function<void(const QuestEvent& event)>;

        /// The longest nesting of SetStage inside SetStage that is run. The games run at least 250.
        static constexpr std::size_t maxNesting = 250;

        QuestManager(Interpreter& interpreter, const QuestRecords& records);

        void setConditionCheck(ConditionCheck check) { mConditions = std::move(check); }
        void setJournalListener(JournalListener listener) { mJournalListener = std::move(listener); }
        /// What the quests tell the display: a quest that is added, completed or failed, an objective that is displayed
        /// or completed. Called while the script that did it runs.
        void setEventListener(EventListener listener) { mEventListener = std::move(listener); }
        /// What KillQuestUpdates asks of the display: to throw away the updates of quests it still holds
        void setUpdatesKiller(std::function<void()> killer) { mUpdatesKiller = std::move(killer); }

        /// Reads the quests again: every quest starts from the beginning, and those that are enabled when the game
        /// starts are running.
        void reset();

        bool known(FormId quest) const { return mQuests.count(quest) != 0; }
        const QuestState* state(FormId quest) const;
        /// Calls the function for every quest with what the player has done in it, in the order of the form ids
        void forEachState(const std::function<void(FormId, const QuestState&)>& function) const;
        /// The quest with the editor id (the case does not matter), or 0 when there is none (or the editor id is empty)
        FormId findByEditorId(std::string_view editorId) const;

        /// The script of the quest, which holds its variables (null when the quest has no script or is not known)
        Instance* instance(FormId quest);

        // The commands of scripts, which do nothing for a quest that is not known (and tell 0)

        /// Sets the stage (FalloutNV.exe 0x60D510): starts the quest unless it is over and does not repeat its stages,
        /// raises the stage, and marks the stage done and runs its log entries when it was not done or the quest
        /// repeats its stages. Returns false only when the quest has no such stage.
        bool setStage(FormId quest, int stage);
        int stage(FormId quest) const;
        bool stageDone(FormId quest, int stage) const;

        /// Whether the quest runs, which is not the same as being completed: a quest that is completed or failed runs
        /// until a script stops it
        bool running(FormId quest) const;
        void start(FormId quest);
        void stop(FormId quest);
        /// Whether the quest is completed or has failed (a failed quest counts as completed)
        bool completed(FormId quest) const;
        void complete(FormId quest);

        void setObjectiveDisplayed(FormId quest, int objective, bool displayed);
        void setObjectiveCompleted(FormId quest, int objective, bool completed);
        /// Completes every objective the quest has by its record, and those a script named
        void completeAllObjectives(FormId quest);
        bool objectiveDisplayed(FormId quest, int objective) const;
        bool objectiveCompleted(FormId quest, int objective) const;

        /// Sets the seconds between runs of the script of the quest, in place of the delay its record has. Nothing
        /// happens for a quest that is not known; the delay is never less than 0.
        void setDelay(FormId quest, float seconds);
        /// The seconds between runs of the script of the quest, 0 for a quest that is not known
        float delay(FormId quest) const;

        /// Lets time pass for the scripts of the quests that are running: each runs its GameMode block once every
        /// delay of the quest (every time when the quest has none).
        void update(float seconds);
        /// The same while a menu is open, when the MenuMode block of the script runs in place of the GameMode block
        /// (the scripts of the games use it to go on with a quest that waits for a menu to open or to close). The
        /// filter picks the blocks that run: one that names a menu (Begin MenuMode 1001) is for that menu.
        void updateMenu(float seconds, const BlockFilter& filter = {});
        /// Runs the block of the script of the quest at once, without waiting for its delay (the next run comes one
        /// delay later). Nothing happens for a quest that does not run or has no script.
        void runBlock(FormId quest, std::uint16_t blockType, const BlockFilter& filter = {});

        /// The quest the HUD and the Pip-Boy follow, which the player keeps (the setter is at 0x9529D0 in New Vegas):
        /// 0 for none. The first quest that is shown while there is none becomes the active one, and the one that is
        /// completed or fails stops being it (what the display does when it tells the player: 0x77A480).
        FormId activeQuest() const { return mActive; }
        /// ForceActiveQuest (0x5D9AC0): makes the quest the active one, whether it runs or not. Nothing happens for a
        /// quest that is not known.
        void setActiveQuest(FormId quest);
        /// ResetQuest (0x60D720, the function of the quest that the command calls): the quest is as it was when the
        /// game started: its stages are not done, its objectives are not shown or done, it is not completed or failed
        /// and it runs when its record says it starts enabled. It is not the active quest any more when it does not
        /// run then. The variables and the delay of its script are not touched (the function does not say they are).
        void resetQuest(FormId quest);
        /// SetShowQuestItems (0x5C6AD0): the flag of the player that the commands set (1 for a number above 0). The
        /// state is kept; nothing in the port reads it.
        bool showQuestItems() const { return mShowQuestItems; }
        void setShowQuestItems(bool show) { mShowQuestItems = show; }
        /// KillQuestUpdates (0x5DE350): the display throws away the quest updates it holds
        void killUpdates();

    private:
        QuestState* find(FormId quest);
        const QuestState* find(FormId quest) const;

        std::shared_ptr<const Script> prepared(const ESM4::ScriptDefinition& definition, FormId form = 0);
        void makeInstance(FormId id, QuestState& quest);
        void advance(float seconds, std::uint16_t blockType, const BlockFilter& filter = {});
        void runEntry(FormId quest, const ESM4::QuestLogEntry& entry);
        void log(const std::string& message);
        /// The text of the objective by the record (empty when it has none)
        static std::string objectiveText(const QuestState& quest, int objective);
        static bool hasObjective(const QuestState& quest, int objective);
        void tell(FormId quest, QuestEvent::Kind kind, std::string text = {});
        /// A quest that was not over is, and tells the player so
        void finish(FormId id, QuestState& quest, bool completes, bool fails);

        Interpreter& mInterpreter;
        const QuestRecords& mRecords;
        ConditionCheck mConditions;
        JournalListener mJournalListener;
        EventListener mEventListener;
        std::function<void()> mUpdatesKiller;
        FormId mActive = 0;
        bool mShowQuestItems = false;
        std::map<FormId, QuestState> mQuests;
        /// The scripts that were made ready, by the definition they were made from
        std::map<const ESM4::ScriptDefinition*, std::shared_ptr<const Script>> mPrepared;
        std::size_t mNesting = 0;
    };

    /// Gives the commands of quests to the interpreter: GetStage, GetStageDone, SetStage, GetQuestRunning,
    /// StartQuest, StopQuest, GetQuestCompleted, CompleteQuest, SetQuestDelay, CompleteAllObjectives, the commands of
    /// objectives, ForceActiveQuest, ResetQuest, SetShowQuestItems and KillQuestUpdates. Those that the command table
    /// does not have are left out.
    void addQuestCommands(Interpreter& interpreter, QuestManager& quests);
}

#endif
