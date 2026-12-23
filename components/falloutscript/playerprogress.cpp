#include "playerprogress.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

#include "arguments.hpp"

namespace FalloutScript
{
    LevellingRules PlayerProgress::defaultRules()
    {
        LevellingRules rules;
        rules.mMaxLevel = 0;
        return rules;
    }

    void PlayerProgress::clear()
    {
        const std::lock_guard lock(mMutex);
        mExperience = 0;
        mKarma = 0;
        mAwardedLevel = 1;
        mLevel = 1;
        mSkillPoints = 0;
        mSpentOnScreen.clear();
        mPerkPoints = 0;
        mPerkLevels.clear();
        mMiscStats.clear();
        mPerks.clear();
        mPerkOrder.clear();
        mPerkCount = 0;
        mPerkListed.clear();
        mTeamPerks.clear();
        mTeamTable.clear();
        mNotes.clear();
    }

    void PlayerProgress::setRules(const LevellingRules& rules)
    {
        const std::lock_guard lock(mMutex);
        mRules = rules;
    }

    LevellingRules PlayerProgress::rules() const
    {
        const std::lock_guard lock(mMutex);
        return mRules;
    }

    void PlayerProgress::rewardExperience(int amount)
    {
        const std::lock_guard lock(mMutex);
        const std::int64_t sum = static_cast<std::int64_t>(mExperience) + amount;
        std::int64_t most = std::numeric_limits<int>::max();
        if (mRules.mMaxLevel > 0)
            most = Levelling::experienceForLevel(mRules, mRules.mMaxLevel);
        mExperience = static_cast<int>(std::clamp<std::int64_t>(sum, 0, most));
    }

    int PlayerProgress::experience() const
    {
        const std::lock_guard lock(mMutex);
        return mExperience;
    }

    int PlayerProgress::levelFor(int experience)
    {
        // The experience that level n needs is the sum of the steps 200, 350, 500, ...: (n - 1) * (75 * n + 50)
        const auto needed = [](std::int64_t n) { return (n - 1) * (75 * n + 50); };
        const double points = std::max(experience, 0);
        std::int64_t level = static_cast<std::int64_t>((25 + std::sqrt(625 + 300 * (50 + points))) / 150);
        while (level > 1 && needed(level) > experience)
            --level;
        while (needed(level + 1) <= experience)
            ++level;
        return static_cast<int>(std::max<std::int64_t>(level, 1));
    }

    int PlayerProgress::levelUnderLock() const
    {
        return Levelling::levelForExperience(mRules, mExperience);
    }

    int PlayerProgress::level() const
    {
        const std::lock_guard lock(mMutex);
        return mLevel;
    }

    int PlayerProgress::reachedLevel() const
    {
        const std::lock_guard lock(mMutex);
        return levelUnderLock();
    }

    namespace
    {
        // SetLevel has no limit, so the next level wraps as a 32-bit int instead of overflowing
        int nextLevel(int level)
        {
            return static_cast<int>(static_cast<std::uint32_t>(level) + 1u);
        }
    }

    void PlayerProgress::finishLevel()
    {
        const std::lock_guard lock(mMutex);
        mLevel = std::min(nextLevel(mLevel), std::max(mAwardedLevel, mLevel));
        mSpentOnScreen.clear();
    }

    bool PlayerProgress::atHighestLevel() const
    {
        const std::lock_guard lock(mMutex);
        return mRules.mMaxLevel > 0 && levelUnderLock() >= mRules.mMaxLevel;
    }

    int PlayerProgress::experienceForNextLevel() const
    {
        const std::lock_guard lock(mMutex);
        return Levelling::experienceForLevel(mRules, nextLevel(levelUnderLock()));
    }

    int PlayerProgress::experienceStillNeeded() const
    {
        // From the level the player has, none at iMaxCharacterLevel (0x5a58c0: 0x5a58eb, 0x5a593c-0x5a5951)
        const std::lock_guard lock(mMutex);
        if (mRules.mMaxLevel > 0 && mLevel >= mRules.mMaxLevel)
            return 0;
        return Levelling::experienceForLevel(mRules, nextLevel(mLevel)) - mExperience;
    }

    void PlayerProgress::advanceLevel()
    {
        // The level number goes up by one and the experience stays (0x5ce9f0: 0x5cea0a, 0x5cea1e)
        const std::lock_guard lock(mMutex);
        mLevel = nextLevel(mLevel);
        mAwardedLevel = std::max(mAwardedLevel, mLevel);
    }

    void PlayerProgress::setLevel(int level)
    {
        // 0x8d5300: nothing at the level the player has (0x8d531a); else the experience becomes that of the level
        // below (0x8d535c-0x8d539a) and the level the one asked for (0x8d53d3), with no limits
        const std::lock_guard lock(mMutex);
        if (level == mLevel)
            return;
        // The level below wraps as the exe's 32-bit subtraction does (no overflow for the lowest number)
        mExperience = Levelling::experienceForLevel(mRules, static_cast<int>(static_cast<std::uint32_t>(level) - 1u));
        mAwardedLevel = level;
        mLevel = level;
    }

    void PlayerProgress::resetExperience()
    {
        // Only the experience goes; the level stays (0x5dea4b-0x5dea63)
        const std::lock_guard lock(mMutex);
        mExperience = 0;
    }

    std::optional<PlayerProgress::LevelUp> PlayerProgress::awardNextLevel(double intelligence)
    {
        const std::lock_guard lock(mMutex);
        if (mAwardedLevel >= levelUnderLock())
            return std::nullopt;
        ++mAwardedLevel;
        LevelUp up;
        up.mLevel = mAwardedLevel;
        up.mSkillPoints = Levelling::skillPoints(mRules, intelligence, mAwardedLevel);
        up.mPerk = Levelling::givesPerk(mRules, mAwardedLevel);
        mSkillPoints += up.mSkillPoints;
        if (up.mPerk)
        {
            ++mPerkPoints;
            mPerkLevels.push_back(up.mLevel);
        }
        return up;
    }

    int PlayerProgress::skillPoints() const
    {
        const std::lock_guard lock(mMutex);
        return mSkillPoints;
    }

    int PlayerProgress::perkPoints() const
    {
        const std::lock_guard lock(mMutex);
        return mPerkPoints;
    }

    bool PlayerProgress::spendSkillPoints(int amount)
    {
        const std::lock_guard lock(mMutex);
        if (amount < 0 || amount > mSkillPoints)
            return false;
        mSkillPoints -= amount;
        return true;
    }

    bool PlayerProgress::spendSkillPoints(int skill, int amount)
    {
        const std::lock_guard lock(mMutex);
        if (amount < 0 || amount > mSkillPoints)
            return false;
        mSkillPoints -= amount;
        mSpentOnScreen[skill] += amount;
        return true;
    }

    int PlayerProgress::refundSkillPoints(int skill, int amount)
    {
        const std::lock_guard lock(mMutex);
        const auto found = mSpentOnScreen.find(skill);
        if (amount <= 0 || found == mSpentOnScreen.end())
            return 0;
        amount = std::min(amount, found->second);
        found->second -= amount;
        if (found->second <= 0)
            mSpentOnScreen.erase(found);
        mSkillPoints += amount;
        return amount;
    }

    bool PlayerProgress::spendPerkPoint()
    {
        const std::lock_guard lock(mMutex);
        if (mPerkPoints <= 0)
            return false;
        --mPerkPoints;
        // The points of the levels are spent in the order they were given
        if (!mPerkLevels.empty())
            mPerkLevels.erase(mPerkLevels.begin());
        return true;
    }

    int PlayerProgress::perkLevel() const
    {
        const std::lock_guard lock(mMutex);
        return mPerkLevels.empty() ? levelUnderLock() : mPerkLevels.front();
    }

    void PlayerProgress::addSkillPoints(int amount)
    {
        const std::lock_guard lock(mMutex);
        mSkillPoints = std::max(mSkillPoints + amount, 0);
    }

    void PlayerProgress::addPerkPoints(int amount)
    {
        const std::lock_guard lock(mMutex);
        mPerkPoints = std::max(mPerkPoints + amount, 0);
        // Points that a script takes away are taken from the latest levels first
        if (mPerkLevels.size() > static_cast<std::size_t>(mPerkPoints))
            mPerkLevels.resize(static_cast<std::size_t>(mPerkPoints));
    }

    void PlayerProgress::modifyMiscStat(int stat, int amount)
    {
        std::function<void(int, int)> listener;
        {
            const std::lock_guard lock(mMutex);
            // 0x4d5e10: nothing for no amount or a number past the table (0x4d5e18, 0x4d5e23), and no limits on the
            // sum (0x4d5e3f, a 32-bit add)
            if (amount == 0 || stat < 0
                || stat >= (mRules.mGame == Game::Fallout3 ? fallout3MiscStatCount : miscStatCount))
                return;
            int& value = mMiscStats[stat];
            value = static_cast<int>(static_cast<std::uint32_t>(value) + static_cast<std::uint32_t>(amount));
            listener = mMiscStatListener;
        }
        if (listener)
            listener(stat, amount);
    }

    void PlayerProgress::setMiscStatListener(std::function<void(int, int)> listener)
    {
        const std::lock_guard lock(mMutex);
        mMiscStatListener = std::move(listener);
    }

    int PlayerProgress::miscStat(int stat) const
    {
        const std::lock_guard lock(mMutex);
        const auto found = mMiscStats.find(stat);
        return found != mMiscStats.end() ? found->second : 0;
    }

    void PlayerProgress::rewardKarma(int amount)
    {
        std::function<void(int)> notice;
        {
            const std::lock_guard lock(mMutex);
            const std::int64_t sum = static_cast<std::int64_t>(mKarma) + amount;
            mKarma = static_cast<int>(std::clamp<std::int64_t>(sum, -karmaLimit, karmaLimit));
            notice = mKarmaNotice;
        }
        if (notice && amount != 0)
            notice(amount);
    }

    void PlayerProgress::setKarmaNotice(std::function<void(int)> notice)
    {
        const std::lock_guard lock(mMutex);
        mKarmaNotice = std::move(notice);
    }

    int PlayerProgress::karma() const
    {
        const std::lock_guard lock(mMutex);
        return mKarma;
    }

    void PlayerProgress::addPerk(FormId character, FormId perk)
    {
        if (character == 0 || perk == 0)
            return;
        const std::lock_guard lock(mMutex);
        int& rank = mPerks[{ character, perk }];
        if (rank == 0)
            mPerkListed[{ character, perk }] = mPerkCount + 1;
        if (rank < std::numeric_limits<int>::max())
            ++rank;
        // A perk that gains a rank puts the entries of the rank in the list of the games then
        mPerkOrder[{ character, perk }] = ++mPerkCount;
    }

    void PlayerProgress::removePerk(FormId character, FormId perk)
    {
        const std::lock_guard lock(mMutex);
        mPerks.erase({ character, perk });
        mPerkOrder.erase({ character, perk });
        mPerkListed.erase({ character, perk });
    }

    void PlayerProgress::setPerkRanks(std::function<int(FormId)> ranks)
    {
        const std::lock_guard lock(mMutex);
        mPerkRanks = std::move(ranks);
    }

    std::optional<int> PlayerProgress::perkRanks(FormId perk) const
    {
        std::function<int(FormId)> ranks;
        {
            const std::lock_guard lock(mMutex);
            ranks = mPerkRanks;
        }
        return ranks ? std::optional<int>(ranks(perk)) : std::nullopt;
    }

    int PlayerProgress::perkRank(FormId character, FormId perk) const
    {
        const std::lock_guard lock(mMutex);
        const auto found = mPerks.find({ character, perk });
        return found != mPerks.end() ? found->second : 0;
    }

    std::vector<std::pair<FormId, int>> PlayerProgress::perksOf(FormId character) const
    {
        const std::lock_guard lock(mMutex);
        std::vector<std::pair<std::uint64_t, std::pair<FormId, int>>> found;
        for (auto it = mPerks.lower_bound({ character, 0 }); it != mPerks.end() && it->first.first == character; ++it)
        {
            const auto order = mPerkOrder.find(it->first);
            found.push_back({ order != mPerkOrder.end() ? order->second : 0, { it->first.second, it->second } });
        }
        std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        std::vector<std::pair<FormId, int>> perks;
        for (const auto& entry : found)
            perks.push_back(entry.second);
        return perks;
    }

    std::vector<std::pair<FormId, int>> PlayerProgress::perkList(FormId character) const
    {
        const std::lock_guard lock(mMutex);
        std::vector<std::pair<std::uint64_t, std::pair<FormId, int>>> found;
        for (auto it = mPerks.lower_bound({ character, 0 }); it != mPerks.end() && it->first.first == character; ++it)
        {
            const auto place = mPerkListed.find(it->first);
            found.push_back({ place != mPerkListed.end() ? place->second : 0, { it->first.second, it->second } });
        }
        std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        std::vector<std::pair<FormId, int>> perks;
        for (const auto& entry : found)
            perks.push_back(entry.second);
        return perks;
    }

    std::vector<FormId> PlayerProgress::perkOwners() const
    {
        const std::lock_guard lock(mMutex);
        std::vector<FormId> owners;
        for (const auto& [key, rank] : mPerks)
            if (owners.empty() || owners.back() != key.first)
                owners.push_back(key.first);
        return owners;
    }

    int PlayerProgress::teamPerkRank(FormId perk) const
    {
        const std::lock_guard lock(mMutex);
        for (const auto& [form, rank] : mTeamPerks)
            if (form == perk)
                return rank;
        return 0;
    }

    void PlayerProgress::setTeamPerkRank(FormId perk, int rank)
    {
        if (perk == 0)
            return;
        const std::vector<FormId> mates = teammates();
        std::function<void(FormId, const std::vector<FormId>&, bool)> told;
        {
            const std::lock_guard lock(mMutex);
            const auto found = std::find_if(
                mTeamPerks.begin(), mTeamPerks.end(), [perk](const auto& entry) { return entry.first == perk; });
            if (found != mTeamPerks.end())
            {
                // The same rank again does nothing (0x9637E9-0x9637F3)
                if (found->second == rank)
                    return;
                found->second = rank;
            }
            else
                mTeamPerks.emplace(mTeamPerks.begin(), perk, rank); // pushed to the front (0x963894-0x9638BA)
            mTeamTable.insert(mTeamTable.end(), mates.size(), perk);
            told = mTeamEntries;
        }
        if (told && !mates.empty())
            told(perk, mates, true);
    }

    bool PlayerProgress::removeTeamPerk(FormId perk)
    {
        const std::vector<FormId> mates = teammates();
        std::function<void(FormId, const std::vector<FormId>&, bool)> told;
        {
            const std::lock_guard lock(mMutex);
            const auto found = std::find_if(
                mTeamPerks.begin(), mTeamPerks.end(), [perk](const auto& entry) { return entry.first == perk; });
            if (found == mTeamPerks.end())
                return false;
            mTeamPerks.erase(found);
            // Copies the table no longer has stay out, and copies of teammates that left stay in (0x5EB856-0x5EB8CC)
            for (std::size_t i = 0; i < mates.size(); ++i)
                if (const auto copy = std::find(mTeamTable.begin(), mTeamTable.end(), perk); copy != mTeamTable.end())
                    mTeamTable.erase(copy);
            told = mTeamEntries;
        }
        if (told && !mates.empty())
            told(perk, mates, false);
        return true;
    }

    void PlayerProgress::setTeamEntries(std::function<void(FormId, const std::vector<FormId>&, bool)> told)
    {
        const std::lock_guard lock(mMutex);
        mTeamEntries = std::move(told);
    }

    void PlayerProgress::setTeammates(std::function<std::vector<FormId>()> teammates)
    {
        const std::lock_guard lock(mMutex);
        mTeammates = std::move(teammates);
    }

    std::vector<FormId> PlayerProgress::teammates() const
    {
        std::function<std::vector<FormId>()> teammates;
        {
            const std::lock_guard lock(mMutex);
            teammates = mTeammates;
        }
        return teammates ? teammates() : std::vector<FormId>{};
    }

    std::vector<FormId> PlayerProgress::teamTable() const
    {
        const std::lock_guard lock(mMutex);
        return mTeamTable;
    }

    std::vector<std::pair<FormId, int>> PlayerProgress::teamPerks() const
    {
        const std::lock_guard lock(mMutex);
        return mTeamPerks;
    }

    void PlayerProgress::addNote(FormId note)
    {
        if (note == 0)
            return;
        std::function<void(FormId)> notice;
        {
            const std::lock_guard lock(mMutex);
            if (!mNotes.insert(note).second)
                return;
            notice = mNoteNotice;
        }
        if (notice)
            notice(note);
    }

    void PlayerProgress::setNoteNotice(std::function<void(FormId)> notice)
    {
        const std::lock_guard lock(mMutex);
        mNoteNotice = std::move(notice);
    }

    void PlayerProgress::removeNote(FormId note)
    {
        const std::lock_guard lock(mMutex);
        mNotes.erase(note);
    }

    bool PlayerProgress::hasNote(FormId note) const
    {
        const std::lock_guard lock(mMutex);
        return mNotes.count(note) != 0;
    }

    void addPlayerProgressCommands(Interpreter& interpreter, PlayerProgress& progress)
    {
        interpreter.setHandler("RewardXP", [&progress](CallContext& call) {
            progress.rewardExperience(intArgument(call, 0));
            return 0.0;
        });
        interpreter.setHandler("RewardKarma", [&progress](CallContext& call) {
            progress.rewardKarma(intArgument(call, 0));
            return 0.0;
        });
        // Only the player has perks: the Character vtable 0x1086A6C has stubs for the rank (0x8D0300, 0), the add
        // (0x8D05E0) and the remove (0x8D0600). A second argument that is not 0 picks the player's team list (+0xAD4,
        // 0x9397B0) instead of its own (+0x87C).
        const auto isPlayer
            = [](const CallContext& call) { return call.mReference != 0 && call.mReference == call.mHost.player(); };
        const auto team
            = [](const CallContext& call) { return call.mArguments.size() >= 2 && intArgument(call, 1) != 0; };
        const auto rankOf = [&progress](const CallContext& call, FormId perk, bool inTeam) {
            return inTeam ? progress.teamPerkRank(perk) : progress.perkRank(call.mReference, perk);
        };
        // One rank more while that is below the perk's number of ranks (0x5D4E3E-0x5D4E61)
        interpreter.setHandler("AddPerk", [&progress, isPlayer, team, rankOf](CallContext& call) {
            const FormId perk = formArgument(call, 0);
            if (!isPlayer(call) || perk == 0)
                return 0.0;
            const bool inTeam = team(call);
            const int rank = rankOf(call, perk, inTeam);
            const std::optional<int> ranks = progress.perkRanks(perk);
            if (ranks && *ranks <= rank)
                return 0.0;
            if (inTeam)
                progress.setTeamPerkRank(perk, rank + 1);
            else
                progress.addPerk(call.mReference, perk);
            return 0.0;
        });
        // The perk goes whatever its rank (0x963900)
        interpreter.setHandler("RemovePerk", [&progress, isPlayer, team](CallContext& call) {
            if (!isPlayer(call))
                return 0.0;
            if (team(call))
                progress.removeTeamPerk(formArgument(call, 0));
            else
                progress.removePerk(call.mReference, formArgument(call, 0));
            return 0.0;
        });
        // A rank that is not 0 (0x5A4630; the team list only with the argument, 0x9639FC-0x963A05)
        interpreter.setHandler("HasPerk", [isPlayer, team, rankOf](CallContext& call) {
            return isPlayer(call) && rankOf(call, formArgument(call, 0), team(call)) != 0 ? 1.0 : 0.0;
        });
        interpreter.setHandler("AddNote", [&progress](CallContext& call) {
            progress.addNote(formArgument(call, 0));
            return 0.0;
        });
        interpreter.setHandler("RemoveNote", [&progress](CallContext& call) {
            progress.removeNote(formArgument(call, 0));
            return 0.0;
        });
        interpreter.setHandler("GetXPForNextLevel",
            [&progress](CallContext&) { return static_cast<double>(progress.experienceStillNeeded()); });
        // SetLevel is called on a character; the level and the experience kept here are the player's. On anyone else
        // the exe changes the level of its base form (missing feature, see docs/openfallout/exe-ledger)
        interpreter.setHandler("SetLevel", [&progress](CallContext& call) {
            if (call.mReference == call.mHost.player())
                progress.setLevel(intArgument(call, 0));
            return 0.0;
        });
        // ResetXP takes the player's experience whatever it is called on (0x5de9f0)
        interpreter.setHandler("ResetXP", [&progress](CallContext&) {
            progress.resetExperience();
            return 0.0;
        });
        interpreter.setHandler("ModPCMiscStat", [&progress](CallContext& call) {
            progress.modifyMiscStat(intArgument(call, 0), intArgument(call, 1));
            return 0.0;
        });
        interpreter.setHandler(
            "GetPCMiscStat", [&progress](CallContext& call) { return progress.miscStat(intArgument(call, 0)); });
        interpreter.setHandler("GetHasNote",
            [&progress](CallContext& call) { return progress.hasNote(formArgument(call, 0)) ? 1.0 : 0.0; });
    }
}
