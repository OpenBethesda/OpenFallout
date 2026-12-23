#ifndef OPENFALLOUT_COMPONENTS_FALLOUTSCRIPT_PLAYERPROGRESS_H
#define OPENFALLOUT_COMPONENTS_FALLOUTSCRIPT_PLAYERPROGRESS_H

#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <utility>
#include <vector>

#include "levelling.hpp"
#include "saveaccess.hpp"
#include "script.hpp"

namespace FalloutScript
{
    class Interpreter;

    /// The number of the counters of the Pip-Boy the games have (0x2B in FalloutNV.exe 0x4D5E1F, 0x1A in Fallout3.exe
    /// 0x48C3AD): a change of one that does not exist counts for nothing
    constexpr int miscStatCount = 43;
    constexpr int fallout3MiscStatCount = 26;

    /// What the story gives the player and the characters that nothing else in the game keeps yet: experience and
    /// karma, the perks of each character and the notes of the Pip-Boy, and what levelling up gives (skill points
    /// and perks to choose, as LevellingRules says). It can be used from any thread. The experience tells the level
    /// the player has reached; the points of a new level are handed out by awardNextLevel, and the level the player
    /// is at goes up when the screen of that level up is done (finishLevel).
    class PlayerProgress
    {
        template <class T>
        friend struct SaveAccess;

    public:
        /// Karma stays between minus this and this
        static constexpr int karmaLimit = 1000;

        /// Forgets everything, as for a new game
        void clear();

        /// How levelling up works (see LevellingRules). Until the host sets them there is no highest level and
        /// the experience of a level is 200 for the first step and 150 more for each next one.
        void setRules(const LevellingRules& rules);
        LevellingRules rules() const;

        /// Gives experience (or takes it away, down to 0), up to what the highest level needs
        void rewardExperience(int amount);
        int experience() const;
        /// The level that an amount of experience is under the default rules: 1 for the first 200 points, and one more
        /// for each next step, which is 150 points longer than the one before (200, 350, 500, ...: levels 2, 3, 4 and
        /// 5 start at 200, 550, 1,050 and 1,700).
        static int levelFor(int experience);
        /// The level the player is at: the stored level of the games, which the scripts, the health and the Pip-Boy go
        /// by. It goes up by one when the screen of a level up is done (finishLevel), not when the experience gets
        /// there (FalloutNV.exe: the screen's close at 0x7851F2 calls 0x8D5270, which stores the level plus one and
        /// looks for another level up). SetLevel and ResetXP set it at once.
        int level() const;
        /// The level the experience has reached under the rules that are set; a level up is due while it is above
        /// the levels handed out
        int reachedLevel() const;
        /// The screen of the level up that was handed out last is done: the player is at that level now
        void finishLevel();
        /// Whether the player is at the highest level of the rules (never when they have none)
        bool atHighestLevel() const;
        /// The experience that the next level needs (the same experience when the highest level is reached)
        int experienceForNextLevel() const;
        /// What GetXPForNextLevel answers: the experience still needed for the level after the one the player has,
        /// none at the highest level
        int experienceStillNeeded() const;
        /// Puts the player at that level at once (SetLevel): nothing at the level it has, else the experience becomes
        /// what the level below starts at (as FalloutNV.exe 0x8d5300 does), and the points of the levels before are
        /// taken as given
        void setLevel(int level);
        /// One level more with the same experience (AdvancePCLevel)
        void advanceLevel();
        /// Takes all the experience and leaves the level, as for ResetXP
        void resetExperience();

        /// The level up that has not been handed out yet: the level the player reached, the skill points and the
        /// perk it gives. None when the points of every level reached have been given.
        struct LevelUp
        {
            int mLevel = 0;
            int mSkillPoints = 0;
            bool mPerk = false;
        };
        /// Hands out the points of the next level that was reached and has not been given (for a player with that
        /// intelligence) and returns it
        std::optional<LevelUp> awardNextLevel(double intelligence);
        /// Skill points and perks that the player can still spend
        int skillPoints() const;
        int perkPoints() const;
        /// Spends points; false when there are not that many
        bool spendSkillPoints(int amount);
        bool spendPerkPoint();
        /// Spends points on a skill on the screen of a level up; false when there are not that many. The screen keeps
        /// what each skill got until it is done (finishLevel), so that only those points can be taken back
        bool spendSkillPoints(int skill, int amount);
        /// Takes back up to that many points that the skill got on this screen and returns how many were taken back.
        /// It goes by what was spent, not by the modifier of the skill: an effect or a script can lower the modifier
        /// below the points spent
        int refundSkillPoints(int skill, int amount);
        /// The level that the next perk is chosen at: the level that gave the oldest perk point not spent yet (an
        /// award of several levels at once keeps the level of each point), or the level of the player when the points
        /// come from elsewhere
        int perkLevel() const;
        /// Adds points that a script or an effect gives (a negative amount takes them, down to none)
        void addSkillPoints(int amount);
        void addPerkPoints(int amount);

        /// The counters of the Pip-Boy (ModPCMiscStat, GetPCMiscStat); a number past the 43 of the table changes
        /// nothing
        void modifyMiscStat(int stat, int amount);
        int miscStat(int stat) const;
        /// Called with the counter and the amount each time a counter of the games (0 to 42) is changed by an amount
        /// that is not 0, after the change (the challenges count it, FalloutNV.exe 0x4D5E10)
        void setMiscStatListener(std::function<void(int stat, int amount)> listener);

        /// Changes the karma, which stays within the limits
        void rewardKarma(int amount);
        int karma() const;
        /// Called with the amount that was asked for each time the karma is changed (the games tell the player in a
        /// message, which says more when the change is large)
        void setKarmaNotice(std::function<void(int)> notice);
        /// Called with a note the player did not hold when it is added (the games show sComputersAddedNote with the
        /// note's name and play UIItemGenericUp for 2 seconds; a note held already shows nothing, FalloutNV.exe
        /// 0x966A70, 0x7753AC)
        void setNoteNotice(std::function<void(FormId)> notice);

        /// The character gets the perk one rank higher than it has it
        void addPerk(FormId character, FormId perk);
        /// The character loses the perk, whatever its rank
        void removePerk(FormId character, FormId perk);
        /// The rank of the perk the character has, 0 for none
        int perkRank(FormId character, FormId perk) const;
        /// Where the number of ranks of a perk comes from (the byte +0x3A of the perk in the exe), which AddPerk does
        /// not go past; without it AddPerk has no limit
        void setPerkRanks(std::function<int(FormId)> ranks);
        std::optional<int> perkRanks(FormId perk) const;
        /// The perks of the character with their ranks, the one gained (or last raised) longest ago first
        std::vector<std::pair<FormId, int>> perksOf(FormId character) const;
        /// The character's perk list as the game keeps it, from its head: the newest perk first (mPerkListed)
        std::vector<std::pair<FormId, int>> perkList(FormId character) const;
        /// The characters that have a perk
        std::vector<FormId> perkOwners() const;

        /// The player's team list (FalloutNV.exe player+0xAD4, AddPerk/RemovePerk/HasPerk with a second argument that
        /// is not 0): the perks it gives its teammates, {perk, rank} in the order they were first added. It is apart
        /// from the player's own perks: HasPerk without the argument does not see it (0x9639E0).
        int teamPerkRank(FormId perk) const;
        /// Sets the rank of a perk of the team list, appending a perk it does not hold (0x963790, 0x963894-0x9638BA)
        void setTeamPerkRank(FormId perk, int rank);
        /// Takes the perk out of the team list (removed, not set to rank 0: 0x963999-0x9639BA); false when it was not
        /// there
        bool removeTeamPerk(FormId perk);
        std::vector<std::pair<FormId, int>> teamPerks() const;

        /// The player's teammates now (player+0x5FC, in its order); the host answers, none by default
        void setTeammates(std::function<std::vector<FormId>()> teammates);
        std::vector<FormId> teammates() const;
        /// The perks whose entry points are in the player's team table (+0xADC), which a teammate's numbers go by
        /// (0x5E58F0): every entry of every rank, once for each teammate there was each time the perk was added or
        /// changed rank (0x5EB73A-0x5EB7BF), less one for each teammate there was when it was removed
        /// (0x5EB856-0x5EB8CC). Nothing builds it again after a load (0x95C0A0 re-applies the own list only), so it is
        /// not saved.
        std::vector<FormId> teamTable() const;
        /// Told, with nothing held, each time a team perk's entries go to the teammates there are (the add or rank
        /// change 0x5EB73A-0x5EB7BF, add true) or come off them (the remove 0x5EB856-0x5EB8CC, add false); not when
        /// there is none (0x5EB745, 0x5EB856). The perk engine answers.
        void setTeamEntries(std::function<void(FormId perk, const std::vector<FormId>& teammates, bool add)> told);

        void addNote(FormId note);
        void removeNote(FormId note);
        bool hasNote(FormId note) const;

    private:
        /// No highest level, and the first step of 200
        static LevellingRules defaultRules();
        int levelUnderLock() const;

        mutable std::mutex mMutex;
        LevellingRules mRules = defaultRules();
        int mExperience = 0;
        int mKarma = 0;
        std::function<void(int)> mKarmaNotice;
        std::function<void(FormId)> mNoteNotice;
        std::function<void(int, int)> mMiscStatListener;
        std::function<int(FormId)> mPerkRanks;
        /// The level up to which the points have been handed out
        int mAwardedLevel = 1;
        /// The level the player is at (level()); a save keeps none of its own, a loaded game is at the level handed out
        int mLevel = 1;
        int mSkillPoints = 0;
        /// The points each skill got on the screen of the level up that is open (spendSkillPoints(skill, amount))
        std::map<int, int> mSpentOnScreen;
        int mPerkPoints = 0;
        /// The levels that gave the perk points that are not spent yet, oldest first (the points that a script gives
        /// have none)
        std::vector<int> mPerkLevels;
        std::map<int, int> mMiscStats;
        std::map<std::pair<FormId, FormId>, int> mPerks;
        /// When each perk was gained or last gained a rank (a count), which is the order of its entries in a list
        std::map<std::pair<FormId, FormId>, std::uint64_t> mPerkOrder;
        std::uint64_t mPerkCount = 0;
        /// When each perk went into the list (a count): the newest is the head, since AddPerk pushes a new perk to the
        /// front and a new rank changes it in place (FalloutNV.exe 0x963790: 0x9637E6-0x963819, 0x963867-0x96388D)
        std::map<std::pair<FormId, FormId>, std::uint64_t> mPerkListed;
        std::vector<std::pair<FormId, int>> mTeamPerks;
        std::function<std::vector<FormId>()> mTeammates;
        std::vector<FormId> mTeamTable;
        std::function<void(FormId, const std::vector<FormId>&, bool)> mTeamEntries;
        std::set<FormId> mNotes;
    };

    /// Gives the commands RewardXP, RewardKarma, AddPerk, RemovePerk, HasPerk, AddNote, RemoveNote and GetHasNote to
    /// the interpreter, and GetXPForNextLevel, SetLevel, ResetXP, ModPCMiscStat and GetPCMiscStat. Those that the
    /// command table does not have are left out.
    void addPlayerProgressCommands(Interpreter& interpreter, PlayerProgress& progress);
}

#endif
