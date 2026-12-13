#ifndef OPENFALLOUT_COMPONENTS_FALLOUTSCRIPT_PERKS_H
#define OPENFALLOUT_COMPONENTS_FALLOUTSCRIPT_PERKS_H

#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include <components/esm4/script.hpp>

#include "conditions.hpp"
#include "saveaccess.hpp"
#include "script.hpp"

namespace FalloutScript
{
    class ActorValues;
    class PlayerProgress;

    /// The places where a perk changes a number that the game works out (the entry points of the format, by their
    /// numbers in the executables); New Vegas has more than are named here
    namespace EntryPoint
    {
        constexpr int weaponDamage = 0;
        constexpr int criticalChance = 1;
        constexpr int criticalDamage = 2;
        constexpr int limbDamage = 6;
        constexpr int hitChance = 8;
        constexpr int experience = 9;
        constexpr int gainedSkillPoints = 10;
        constexpr int bookSkillPoints = 11;
        constexpr int recoveredHealth = 12;
        constexpr int buyPrice = 17;
        /// The disposition of one character toward another, a number from 0 to 100 that the perks of the one asked about
        /// (the player's for a teammate) change (FalloutNV.exe 0x88032F, in the routine that gives the disposition)
        constexpr int disposition = 14;
        /// More than 0 lets a character try a terminal that locked it out once more
        constexpr int ignoreLockedTerminal = 20;
        /// What a character can carry, worked out from the actor value (FalloutNV.exe 0x8A0C20: the value of Carry Weight,
        /// then this entry point)
        constexpr int maxCarryWeight = 22;
        constexpr int addictionChance = 23;
        constexpr int chemDuration = 25;
        /// The scale of the magnitude of the spell that the water a character drinks gives it (1 for a perk-less character;
        /// FalloutNV.exe 0x5805C0 and Fallout3.exe, for the player)
        constexpr int drinkingRadiation = 26;
        /// Anything but 0 makes a lock take two failed forcings to break instead of one (FalloutNV.exe 0x430AE0 asks it
        /// with the player, starting from 0)
        constexpr int ignoreBrokenLock = 32;
        constexpr int calculateGunSpread = 34;
        constexpr int enemyCriticalChance = 36;
        /// What a perk adds to the Science that hacking a terminal goes by
        constexpr int hackingModifier = 30;
        /// More than 0 lets the player repair a weapon with another of the same kind (Mac round 12AW S12 F6, entry point 0x30)
        constexpr int repairWithSimilar = 48;
        /// New Vegas: 1 or more lets the player fast travel while carrying more than it can (entry point 0x33, read by
        /// the predicate of the world map, FalloutNV.exe 0x93D660)
        constexpr int travelOverencumbered = 51;
        constexpr int actionPointRegen = 39;
        constexpr int actionPointCost = 40;
        constexpr int runSpeed = 42;
        constexpr int attackSpeed = 43;
        /// New Vegas: the factor of the radiation that an aid item with the food flag gives (1 for no perk; FalloutNV.exe
        /// 0x816667, in the function that applies an effect of an item to the character)
        constexpr int radiationConsumed = 44;
        /// New Vegas: more than 0 makes the small things that the player carries weigh less
        constexpr int packRat = 55;
        /// New Vegas: the damage that an item takes, for a weapon fired or a piece of armor hit (FalloutNV.exe 0x891360, which
        /// the executable calls with only the damage, no other reference)
        constexpr int itemDamage = 68;
        constexpr int thresholdDefender = 56;
        constexpr int thresholdAttacker = 58;
        /// New Vegas: whether the perks make the player see through invisibility in V.A.T.S.
        constexpr int improvedDetection = 69;
    }

    /// The conditions of a group of an entry. The run on says who they are about: see PerkEngine::contextFor.
    struct PerkConditionGroup
    {
        bool mHasRunOn = false;
        int mRunOn = 0;
        std::vector<ESM4::TargetCondition> mConditions;
    };

    /// One thing a perk does at one of its ranks
    struct PerkEntry
    {
        enum Type : std::uint8_t
        {
            QuestStage = 0,
            Ability = 1,
            EntryPoint = 2,
        };
        std::uint8_t mType = EntryPoint;
        /// The rank (counted from 0) that the entry belongs to
        int mRank = 0;
        int mPriority = 0;
        /// A quest stage: the quest and the stage; an ability: the spell
        FormId mQuest = 0;
        int mStage = 0;
        FormId mAbility = 0;
        /// An entry point: which, the function (1 set value, 2 add value, 3 multiply value, 8 add leveled list, 9
        /// add activate choice) and the number the function uses
        int mEntryPoint = 0;
        int mFunction = 0;
        double mValue = 0;
        std::vector<PerkConditionGroup> mGroups;
    };

    struct PerkInfo
    {
        FormId mId = 0;
        std::string mName;
        std::string mDescription;
        /// The picture of the record (`ICON`) that the level-up screen shows beside the description
        std::string mIcon;
        int mMinimumLevel = 0;
        int mRanks = 1;
        bool mPlayable = false;
        bool mTrait = false;
        bool mHidden = false;
        /// What the character needs to be offered the perk
        std::vector<ESM4::TargetCondition> mRequirements;
        std::vector<PerkEntry> mEntries;
    };

    /// A constant effect of an ability that adds to an actor value as long as the character has it
    struct AbilityEffect
    {
        int mActorValue = 0;
        double mMagnitude = 0;
        /// The effect holds while these conditions do for the character (none: always)
        std::vector<ESM4::TargetCondition> mConditions;
    };

    /// Where the game finds the perks
    class PerkRecords
    {
    public:
        virtual ~PerkRecords() = default;

        /// What the record of the perk says; false for a form that is no perk
        virtual bool perk(FormId perk, PerkInfo& info) = 0;
        /// Every perk of the loaded files
        virtual std::vector<FormId> perks() = 0;
        /// The effects that change actor values for as long as the ability is there; false for a form that is no
        /// ability
        virtual bool abilityEffects(FormId ability, std::vector<AbilityEffect>& effects) = 0;
    };

    /// What perks do. A character who has a perk at a rank gets the entries of that rank: an entry point changes a
    /// number that the game works out (apply), an ability adds to actor values and a quest stage is set once, when
    /// the character first has the rank (refresh). It can be used from any thread.
    class PerkEngine
    {
        template <class T>
        friend struct SaveAccess;

    public:
        PerkEngine(PerkRecords& records, PlayerProgress& progress, ActorValues& values);
        ~PerkEngine();

        /// Whether the conditions hold for the context
        using ConditionCheck = std::function<bool(const std::vector<ESM4::TargetCondition>&, const ConditionContext&)>;
        void setConditions(ConditionCheck check);
        /// Sets a quest to a stage (for the entries of the type quest stage)
        void setQuestSetter(std::function<void(FormId quest, int stage)> setter);
        /// Called, with nothing held, when a refresh took away some of the health of a character (an ability that gave
        /// health is gone, or one that costs health has come), so that the one who lived on it can be found dead or
        /// fallen
        void setHealthLowered(std::function<void(FormId owner)> callback);
        /// Gives a teammate the spell of a team perk's ability entry, or takes it away (actor vfunc 0x3E0 = 0x8C32F0,
        /// 0x3E4 = 0x8C3400, from 0x5E9EE0 / 0x5E9F20): AddSpell's and RemoveSpell's rules (Magic::addSpell,
        /// Magic::removeSpell)
        void setTeamAbility(std::function<void(FormId teammate, FormId spell, bool add)> handler);

        /// The other reference of an exchange that a number is worked out for: the character that is hit when the
        /// owner strikes, the attacker when the owner is the one that is hit; the weapon of the exchange (the item
        /// for a price)
        struct Context
        {
            FormId mOther = 0;
            FormId mWeapon = 0;
        };

        /// What the number becomes in the hands of the character, as the games work it out: the entries of its perks
        /// for the entry point that have their conditions true, one after the other in the order of the games'
        /// lists (the perk gained last first, and of one perk the entry that comes last in the record first; a
        /// higher priority before a lower one), each setting the number, adding to it or multiplying it
        double apply(int entryPoint, FormId owner, double value, const Context& context);
        double apply(int entryPoint, FormId owner, double value);

        /// Brings the abilities and quest stages of the perks of the character up to date: those of a rank it has
        /// gained are applied and those of a rank it lost are taken back
        void refresh(FormId owner);

        /// A row of the list that the game shows when the player gains a perk
        struct Offer
        {
            FormId mPerk = 0;
            /// False for a perk that is shown but cannot be chosen yet (dimmed in the game)
            bool mAvailable = false;
        };

        /// The list of the level-up screen as the executables build it: the perks that are playable, not a trait,
        /// have a level to be offered at (a record with level 0 is never listed), are not at the highest rank
        /// already and, when the last condition of the record asks for the sex, pass that one. Hidden perks are not
        /// tested. A perk is available when it is of that level or below and all its conditions hold; the game
        /// lists the ones that are not too (its setting to hide them is off by default). Available perks first,
        /// then by level and by name.
        std::vector<Offer> levelUpList(FormId owner, int level);

        /// The perks the character can choose at a level: the available rows of the level-up list
        std::vector<FormId> offered(FormId owner, int level);

        /// The record of a perk (kept once read)
        bool info(FormId perk, PerkInfo& info);

        /// Forgets what was applied, as for a new game
        void clear();

    private:
        /// Who the conditions of a group are about. The number of a group is the tab of the entry point it belongs to:
        /// 0 for the owner of the perk, 1 and 2 for the arguments the entry point has after it (the executables'
        /// tables say which: a weapon, the other character of the exchange, or an item).
        ConditionContext contextFor(
            const PerkConditionGroup& group, int entryPoint, FormId owner, const Context& context) const;
        bool holds(const PerkEntry& entry, FormId owner, const Context& context) const;

        PerkRecords& mRecords;
        PlayerProgress& mProgress;
        ActorValues& mValues;
        ConditionCheck mConditions;
        std::function<void(FormId, int)> mQuestSetter;
        std::function<void(FormId)> mHealthLowered;
        std::function<void(FormId, FormId, bool)> mTeamAbility;

        /// A team perk's ability and quest-stage entries for the teammates (0x5EB6A0 / 0x5EB800, team branch)
        void teamEntries(FormId perk, const std::vector<FormId>& teammates, bool add);

        std::mutex mMutex;
        /// Held while a refresh checks what is applied and applies what is missing, so that two refreshes of a
        /// character (the ticks of the host and the calls of a script) do not both apply the same perk
        std::mutex mRefreshMutex;
        std::map<FormId, PerkInfo> mKnown;
        std::map<FormId, bool> mUnknown;
        /// What is applied to a character: by the perk, the rank it was applied for and the effects
        struct Applied
        {
            int mRank = 0;
            std::vector<AbilityEffect> mEffects;
            /// For each effect, whether it is added to the actor value now (its conditions hold)
            std::vector<bool> mOn;
        };
        std::map<std::pair<FormId, FormId>, Applied> mApplied;
    };
}

#endif
