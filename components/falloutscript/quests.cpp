#include "quests.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

#include "arguments.hpp"
#include "commandtable.hpp"

namespace FalloutScript
{
    namespace
    {
        /// The seconds between runs of the script of a quest that has no delay of its own (the setting fQuestDelayTime
        /// of the games)
        constexpr float defaultDelay = 5.f;

        const ESM4::QuestStage* findStage(const ESM4::Quest& quest, int index)
        {
            for (const ESM4::QuestStage& stage : quest.mStages)
                if (stage.mIndex == index)
                    return &stage;
            return nullptr;
        }
    }

    QuestManager::QuestManager(Interpreter& interpreter, const QuestRecords& records)
        : mInterpreter(interpreter)
        , mRecords(records)
    {
    }

    void QuestManager::reset()
    {
        mQuests.clear();
        mPrepared.clear();
        mNesting = 0;
        mActive = 0;
        mShowQuestItems = false;
        mRecords.forEachQuest([this](const ESM4::Quest& record) {
            const FormId id = record.mId.toUint32();
            QuestState& quest = mQuests[id];
            quest = QuestState();
            quest.mRecord = &record;
            quest.mRunning = (record.mData.flags & ESM4::Quest::Flag_StartGameEnabled) != 0;
            makeInstance(id, quest);
        });
    }

    const QuestState* QuestManager::state(FormId quest) const
    {
        return find(quest);
    }

    void QuestManager::forEachState(const std::function<void(FormId, const QuestState&)>& function) const
    {
        for (const auto& [id, state] : mQuests)
            function(id, state);
    }

    Instance* QuestManager::instance(FormId quest)
    {
        QuestState* state = find(quest);
        return state != nullptr ? state->mInstance.get() : nullptr;
    }

    bool QuestManager::setStage(FormId id, int index)
    {
        QuestState* quest = find(id);
        if (quest == nullptr)
            return false;
        const ESM4::QuestStage* stage = findStage(*quest->mRecord, index);
        if (stage == nullptr)
            return false;

        // FalloutNV.exe 0x60D510: a stage that is there starts the quest unless it is over and does not repeat its
        // stages (0x60D56A-0x60D579), raises the stage (0x60D58E), and runs only when it is not done or the quest
        // repeats its stages (0x60F4B6-0x60F4CB); the call says it found the stage either way (0x5C71AC)
        const bool done = stageDone(id, index);
        const bool repeats = (quest->mRecord->mData.flags & ESM4::Quest::Flag_AllowRepeatStages) != 0;
        // Our limit, not the games': refused before anything is written, or the quest would stand at a stage that never
        // ran
        if (mNesting >= maxNesting && (!done || repeats))
        {
            log("SetStage: the stage " + std::to_string(index) + " of the quest " + hex(id)
                + " is too deep inside other stages, it is not run");
            return false;
        }
        if (!(quest->mCompleted || quest->mFailed) || repeats)
            quest->mRunning = true;
        quest->mStage = std::max(quest->mStage, index);
        if (done && !repeats)
            return true;

        // Whatever ends the stage, the depth is given back
        struct Nesting
        {
            std::size_t& mDepth;
            explicit Nesting(std::size_t& depth)
                : mDepth(depth)
            {
                ++mDepth;
            }
            ~Nesting() { --mDepth; }
            Nesting(const Nesting&) = delete;
            Nesting& operator=(const Nesting&) = delete;
        } nesting(mNesting);
        if (!done)
            quest->mStagesDone.push_back(index);

        // Every entry whose conditions are met runs, each the same way (0x60FB60): its script, the quest completed or
        // failed, and its text
        for (const ESM4::QuestLogEntry& entry : stage->mLogEntries)
        {
            if (mConditions && !mConditions(entry.mTargetConditions))
                continue;
            if (!entry.mText.empty())
            {
                quest->mJournal.push_back({ index, entry.mText });
                if (mJournalListener)
                    mJournalListener(id, quest->mJournal.back());
            }
            // A quest that is completed or failed can still be running: its scripts stop it when they should
            finish(id, *quest, (entry.mFlags & ESM4::QuestLogEntry::Flag_CompleteQuest) != 0,
                (entry.mFlags & ESM4::QuestLogEntry::Flag_FailQuest) != 0);
            runEntry(id, entry);
            if (!entry.mNextQuest.isZeroOrUnset())
                start(entry.mNextQuest.toUint32());
        }
        return true;
    }

    int QuestManager::stage(FormId quest) const
    {
        const QuestState* state = find(quest);
        return state != nullptr ? state->mStage : 0;
    }

    bool QuestManager::stageDone(FormId quest, int stage) const
    {
        const QuestState* state = find(quest);
        return state != nullptr
            && std::find(state->mStagesDone.begin(), state->mStagesDone.end(), stage) != state->mStagesDone.end();
    }

    FormId QuestManager::findByEditorId(std::string_view editorId) const
    {
        if (editorId.empty())
            return 0;
        const std::string wanted = lowerCase(editorId);
        for (const auto& [id, quest] : mQuests)
            if (quest.mRecord != nullptr && lowerCase(quest.mRecord->mEditorId) == wanted)
                return id;
        return 0;
    }

    bool QuestManager::running(FormId quest) const
    {
        const QuestState* state = find(quest);
        return state != nullptr && state->mRunning;
    }

    void QuestManager::start(FormId id)
    {
        QuestState* quest = find(id);
        if (quest != nullptr)
            quest->mRunning = true;
    }

    void QuestManager::stop(FormId id)
    {
        if (QuestState* quest = find(id))
            quest->mRunning = false;
    }

    bool QuestManager::completed(FormId quest) const
    {
        const QuestState* state = find(quest);
        // A quest that failed counts as completed, GetFailed tells them apart
        return state != nullptr && (state->mCompleted || state->mFailed);
    }

    void QuestManager::complete(FormId id)
    {
        if (QuestState* quest = find(id))
            finish(id, *quest, true, false);
    }

    void QuestManager::finish(FormId id, QuestState& quest, bool completes, bool fails)
    {
        // A quest that is over (completed, or failed: the executable keeps both in one bit) is not told again
        const bool over = quest.mCompleted || quest.mFailed;
        if (completes)
            quest.mCompleted = true;
        if (fails)
            quest.mFailed = true;
        if (!over && (completes || fails))
            tell(id, fails ? QuestEvent::Kind::Failed : QuestEvent::Kind::Completed);
    }

    std::string QuestManager::objectiveText(const QuestState& quest, int objective)
    {
        if (quest.mRecord != nullptr)
            for (const ESM4::QuestObjective& candidate : quest.mRecord->mObjectives)
                if (candidate.mIndex == objective)
                    return candidate.mText;
        return {};
    }

    void QuestManager::tell(FormId quest, QuestEvent::Kind kind, std::string text)
    {
        // The player follows the quest that was added when it follows none, and stops following one that is over
        if (kind == QuestEvent::Kind::Added && mActive == 0)
            mActive = quest;
        else if ((kind == QuestEvent::Kind::Completed || kind == QuestEvent::Kind::Failed) && mActive == quest)
            mActive = 0;
        if (!mEventListener)
            return;
        QuestEvent event;
        event.mKind = kind;
        event.mQuest = quest;
        event.mText = std::move(text);
        mEventListener(event);
    }

    // The executable keeps one state for an objective: 0 nothing, 1 shown, 2 completed, 3 both (objective +0x20, set by
    // 0x5EC5D0). Shown is bit 0 (0x5A5E70), completed is a state above 1 (0x5A5DC0); here they are the two flags.
    bool QuestManager::hasObjective(const QuestState& quest, int objective)
    {
        if (quest.mRecord == nullptr)
            return false;
        for (const ESM4::QuestObjective& candidate : quest.mRecord->mObjectives)
            if (candidate.mIndex == objective)
                return true;
        return false;
    }

    // FalloutNV.exe 0x5D7D30: nothing changes once the quest is over (0x5D7D92) or for an objective the quest does not
    // have; showing one that is not shown makes it state 1, which also drops its completion (0x5D7DB3), and hiding one
    // makes it state 0 (0x5D7DBF)
    void QuestManager::setObjectiveDisplayed(FormId id, int objective, bool displayed)
    {
        QuestState* quest = find(id);
        if (quest == nullptr || quest->mCompleted || quest->mFailed || !hasObjective(*quest, objective))
            return;
        ObjectiveState& state = quest->mObjectives[objective];
        if (!displayed)
        {
            state = {};
            return;
        }
        if (state.mDisplayed)
            return;
        state.mDisplayed = true;
        state.mCompleted = false;
        // State 1 starts the quest, makes it the one the player follows when there is none (0x5EC61E-0x5EC641), puts
        // the line of the objective on the display, and the first of a quest tells that the quest was added
        quest->mRunning = true;
        if (mActive == 0)
            mActive = id;
        std::string text = objectiveText(*quest, objective);
        if (!text.empty())
            tell(id, QuestEvent::Kind::ObjectiveShown, std::move(text));
        if (!quest->mAnnounced)
        {
            quest->mAnnounced = true;
            tell(id, QuestEvent::Kind::Added);
        }
    }

    // FalloutNV.exe 0x5D7C20: nothing changes once the quest is over (0x5D7C86); completing one that is not completed
    // makes it state 3 when it is shown and 2 when not (0x5D7CA7-0x5D7CBF), and un-completing one makes it state 0
    // (0x5D7CC6), which hides it too
    void QuestManager::setObjectiveCompleted(FormId id, int objective, bool completed)
    {
        QuestState* quest = find(id);
        if (quest == nullptr || quest->mCompleted || quest->mFailed || !hasObjective(*quest, objective))
            return;
        ObjectiveState& state = quest->mObjectives[objective];
        if (!completed)
        {
            state = {};
            return;
        }
        if (state.mCompleted)
            return;
        const bool line = state.mDisplayed;
        state.mCompleted = true;
        // An objective that was shown and is completed puts a line of its own on the display
        if (line)
            if (std::string text = objectiveText(*quest, objective); !text.empty())
                tell(id, QuestEvent::Kind::ObjectiveDone, std::move(text));
    }

    void QuestManager::completeAllObjectives(FormId id)
    {
        QuestState* quest = find(id);
        if (quest == nullptr)
            return;
        // FalloutNV.exe 0x60C950: every objective of the quest becomes completed, shown or not as it was (0x60C98F),
        // and one that was shown and not yet completed puts its completed line on the display while the quest is not
        // over (0x5EC68F-0x5EC6BF)
        const bool over = quest->mCompleted || quest->mFailed;
        for (const ESM4::QuestObjective& objective : quest->mRecord->mObjectives)
        {
            ObjectiveState& state = quest->mObjectives[objective.mIndex];
            const bool line = state.mDisplayed && !state.mCompleted && !over;
            state.mCompleted = true;
            if (line && !objective.mText.empty())
                tell(id, QuestEvent::Kind::ObjectiveDone, objective.mText);
        }
    }

    bool QuestManager::objectiveDisplayed(FormId id, int objective) const
    {
        const QuestState* quest = find(id);
        if (quest == nullptr)
            return false;
        const auto it = quest->mObjectives.find(objective);
        return it != quest->mObjectives.end() && it->second.mDisplayed;
    }

    bool QuestManager::objectiveCompleted(FormId id, int objective) const
    {
        const QuestState* quest = find(id);
        if (quest == nullptr)
            return false;
        const auto it = quest->mObjectives.find(objective);
        return it != quest->mObjectives.end() && it->second.mCompleted;
    }

    void QuestManager::setDelay(FormId id, float seconds)
    {
        if (QuestState* quest = find(id))
            quest->mDelay = std::isnan(seconds) ? 0.f : std::max(seconds, 0.f);
    }

    float QuestManager::delay(FormId id) const
    {
        const QuestState* quest = find(id);
        if (quest == nullptr)
            return 0;
        if (quest->mDelay)
            return *quest->mDelay;
        // A quest that stores no delay takes the one the games' settings give
        return quest->mRecord->mData.questDelay > 0 ? quest->mRecord->mData.questDelay : defaultDelay;
    }

    void QuestManager::update(float seconds)
    {
        advance(seconds, BlockType::GameMode);
    }

    void QuestManager::updateMenu(float seconds, const BlockFilter& filter)
    {
        advance(seconds, BlockType::MenuMode, filter);
    }

    void QuestManager::runBlock(FormId id, std::uint16_t blockType, const BlockFilter& filter)
    {
        QuestState* quest = find(id);
        if (quest == nullptr || !quest->mRunning || !quest->mInstance)
            return;
        quest->mTimer = 0;
        mInterpreter.run(*quest->mInstance, blockType, filter);
    }

    void QuestManager::advance(float seconds, std::uint16_t blockType, const BlockFilter& filter)
    {
        for (auto& [id, quest] : mQuests)
        {
            if (!quest.mRunning || !quest.mInstance)
                continue;
            quest.mTimer += seconds;
            if (quest.mTimer < delay(id))
                continue;
            quest.mTimer = 0;
            mInterpreter.run(*quest.mInstance, blockType, filter);
        }
    }

    QuestState* QuestManager::find(FormId quest)
    {
        const auto it = mQuests.find(quest);
        return it != mQuests.end() ? &it->second : nullptr;
    }

    const QuestState* QuestManager::find(FormId quest) const
    {
        const auto it = mQuests.find(quest);
        return it != mQuests.end() ? &it->second : nullptr;
    }

    std::shared_ptr<const Script> QuestManager::prepared(const ESM4::ScriptDefinition& definition, FormId form)
    {
        auto& script = mPrepared[&definition];
        if (!script)
            script = std::make_shared<const Script>(Script::prepare(definition, mInterpreter.commands(), form));
        return script;
    }

    void QuestManager::makeInstance(FormId id, QuestState& quest)
    {
        if (quest.mRecord->mQuestScript.isZeroOrUnset())
            return;
        const ESM4::Script* record = mRecords.findScript(quest.mRecord->mQuestScript.toUint32());
        if (record == nullptr)
            return;
        std::shared_ptr<const Script> script = prepared(record->mScript, record->mId.toUint32());
        if (!script->usable())
        {
            log("The script " + hex(record->mId.toUint32()) + " of the quest " + hex(id)
                + " cannot be run: " + script->problemText());
            return;
        }
        quest.mInstance = std::make_shared<Instance>(std::move(script), id, true);
    }

    void QuestManager::runEntry(FormId quest, const ESM4::QuestLogEntry& entry)
    {
        if (entry.mScript.compiledScript.empty())
            return;
        std::shared_ptr<const Script> script = prepared(entry.mScript);
        if (!script->usable())
        {
            log("A script of the quest " + hex(quest) + " cannot be run: " + script->problemText());
            return;
        }
        Instance instance(std::move(script), quest, true);
        mInterpreter.runResult(instance);
    }

    void QuestManager::setActiveQuest(FormId quest)
    {
        if (find(quest) != nullptr)
            mActive = quest;
    }

    void QuestManager::resetQuest(FormId id)
    {
        QuestState* quest = find(id);
        if (quest == nullptr)
            return;
        QuestState fresh;
        fresh.mRecord = quest->mRecord;
        fresh.mRunning = (quest->mRecord->mData.flags & ESM4::Quest::Flag_StartGameEnabled) != 0;
        fresh.mTimer = quest->mTimer;
        fresh.mDelay = quest->mDelay;
        fresh.mInstance = std::move(quest->mInstance);
        *quest = std::move(fresh);
        if (mActive == id && !quest->listed())
            mActive = 0;
    }

    void QuestManager::killUpdates()
    {
        if (mUpdatesKiller)
            mUpdatesKiller();
    }

    void QuestManager::log(const std::string& message)
    {
        mInterpreter.host().log(message);
    }

    void addQuestCommands(Interpreter& interpreter, QuestManager& quests)
    {
        interpreter.setHandler("GetStage",
            [&quests](CallContext& call) { return static_cast<double>(quests.stage(formArgument(call, 0))); });
        interpreter.setHandler("GetStageDone", [&quests](CallContext& call) {
            return quests.stageDone(formArgument(call, 0), intArgument(call, 1)) ? 1.0 : 0.0;
        });
        // FalloutNV.exe 0x5C7140: 1 when the quest has the stage (0x5C71AC)
        interpreter.setHandler("SetStage", [&quests](CallContext& call) {
            return quests.setStage(formArgument(call, 0), intArgument(call, 1)) ? 1.0 : 0.0;
        });
        interpreter.setHandler("GetQuestRunning",
            [&quests](CallContext& call) { return quests.running(formArgument(call, 0)) ? 1.0 : 0.0; });
        interpreter.setHandler("StartQuest", [&quests](CallContext& call) {
            quests.start(formArgument(call, 0));
            return 0.0;
        });
        interpreter.setHandler("StopQuest", [&quests](CallContext& call) {
            quests.stop(formArgument(call, 0));
            return 0.0;
        });
        interpreter.setHandler("GetQuestCompleted",
            [&quests](CallContext& call) { return quests.completed(formArgument(call, 0)) ? 1.0 : 0.0; });
        interpreter.setHandler("CompleteQuest", [&quests](CallContext& call) {
            quests.complete(formArgument(call, 0));
            return 0.0;
        });
        interpreter.setHandler("SetQuestDelay", [&quests](CallContext& call) {
            // A number from a script can be far outside what a float holds
            quests.setDelay(formArgument(call, 0), static_cast<float>(std::clamp(argument(call, 1), 0.0, 1.0e9)));
            return 0.0;
        });
        interpreter.setHandler("SetObjectiveDisplayed", [&quests](CallContext& call) {
            quests.setObjectiveDisplayed(formArgument(call, 0), intArgument(call, 1), argument(call, 2) != 0);
            return 0.0;
        });
        interpreter.setHandler("SetObjectiveCompleted", [&quests](CallContext& call) {
            quests.setObjectiveCompleted(formArgument(call, 0), intArgument(call, 1), argument(call, 2) != 0);
            return 0.0;
        });
        interpreter.setHandler("CompleteAllObjectives", [&quests](CallContext& call) {
            quests.completeAllObjectives(formArgument(call, 0));
            return 0.0;
        });
        interpreter.setHandler("GetObjectiveDisplayed", [&quests](CallContext& call) {
            return quests.objectiveDisplayed(formArgument(call, 0), intArgument(call, 1)) ? 1.0 : 0.0;
        });
        interpreter.setHandler("GetObjectiveCompleted", [&quests](CallContext& call) {
            return quests.objectiveCompleted(formArgument(call, 0), intArgument(call, 1)) ? 1.0 : 0.0;
        });
        interpreter.setHandler("ForceActiveQuest", [&quests](CallContext& call) {
            quests.setActiveQuest(formArgument(call, 0));
            return 1.0;
        });
        interpreter.setHandler("ResetQuest", [&quests](CallContext& call) {
            quests.resetQuest(formArgument(call, 0));
            return 1.0;
        });
        // A number above 0 turns it on (0x5C6B12: the test is "greater than")
        interpreter.setHandler("SetShowQuestItems", [&quests](CallContext& call) {
            quests.setShowQuestItems(argument(call, 0) > 0);
            return 1.0;
        });
        interpreter.setHandler("KillQuestUpdates", [&quests](CallContext&) {
            quests.killUpdates();
            return 1.0;
        });
    }
}
