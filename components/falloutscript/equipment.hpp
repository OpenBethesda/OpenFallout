#ifndef OPENFALLOUT_COMPONENTS_FALLOUTSCRIPT_EQUIPMENT_H
#define OPENFALLOUT_COMPONENTS_FALLOUTSCRIPT_EQUIPMENT_H

#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <vector>

#include "itemcopy.hpp"
#include "saveaccess.hpp"
#include "script.hpp"
#include "wear.hpp"

namespace FalloutScript
{
    class ActorValues;
    class FormLists;
    class ActorState;
    class Interpreter;

    /// What an item is for a character who carries it
    enum class ItemKind : std::uint8_t
    {
        Other, // not worn or held: miscellaneous items, books, keys, notes
        Weapon,
        Armor, // armor and clothing
        Ammo,
        Aid, // food, drink, chems: used up, not worn
    };

    /// What the records say about an item
    struct ItemInfo
    {
        ItemKind mKind = ItemKind::Other;
        /// Armor: the parts of the body it covers (the biped flags of the record)
        std::uint32_t mSlots = 0;
        /// Weapon: how it is held (the animation type of the record)
        std::uint32_t mAnimationType = 0;
        /// Armor: the rating (what the games show) and the damage threshold (New Vegas)
        double mRating = 0;
        double mThreshold = 0;
        /// What one of the item weighs
        double mWeight = 0;
        /// Weapons and armor: the most health a copy has (the record's health; 0 for an item that does not wear out)
        double mHealth = 0;
        /// Armor: power armor (the general flag 0x20 of its record, FalloutNV.exe 0x480D10 on item+0x70)
        bool mPowerArmor = false;
        /// Armor: the general flag 0x40 of its record (NV 0x480D90 on item+0x70), which RemoveAllItems leaves behind
        bool mNonPlayable = false;
        /// The record's quest item flag 0x400 (NV vfunc 0x94, 0x401190)
        bool mQuestItem = false;
        /// Armor: the general flags byte of its record (BMDT, NV item+0x70 byte 8; 0x80 heavy), which
        /// GetArmorRatingUpperBody reads
        std::uint8_t mGeneralFlags = 0;
    };

    /// The biped flags that armor covers a body part with that the rest of this component has to know by name
    namespace BipedSlot
    {
        constexpr std::uint32_t head = 0x00000001;
        constexpr std::uint32_t hair = 0x00000002;
        constexpr std::uint32_t upperBody = 0x00000004;
        constexpr std::uint32_t leftHand = 0x00000008;
        constexpr std::uint32_t rightHand = 0x00000010;
        constexpr std::uint32_t weapon = 0x00000020;
    }

    /// Where the game finds out what an item is
    class ItemRecords
    {
    public:
        virtual ~ItemRecords() = default;

        /// What the item is. False when the form is no item the host knows (it counts as nothing that can be worn).
        virtual bool itemInfo(FormId item, ItemInfo& info) = 0;

        /// The armor a character wears when it first appears in the world (its record lists it, or a list that the
        /// record names gives it). False when the host can not tell yet, and it is asked again; by default a
        /// character wears nothing until a script puts something on it.
        virtual bool startingArmor(FormId actor, std::vector<FormId>& armor)
        {
            (void)actor;
            (void)armor;
            return true;
        }
        /// Whether the reference is an actor with a high process (FalloutNV.exe vfunc 0x100 and 0x8D8520 non-null: in
        /// a loaded cell). GetWeaponAnimType and GetWeaponHealthPerc answer 0 without one.
        virtual bool hasHighProcess(FormId /*reference*/) { return true; }
    };

    /// What characters hold and wear: one weapon and its ammunition, and any armor whose body parts do not overlap. An
    /// item is held or worn only as long as the character has it (ActorState has the items), so that an item that a
    /// script removed, or that was given away, is off the character without anyone telling this. It can be used from
    /// any thread.
    class Equipment
    {
        template <class T>
        friend struct SaveAccess;

    public:
        Equipment(ItemRecords& records, ActorState& state);

        /// Forgets everything, as for a new game
        void clear();
        /// Forgets what one character has on, so that it is dressed from its record again the next time it is asked
        /// about: a character that came back by respawn with a new inventory
        void reset(FormId actor);

        enum class Outcome
        {
            Equipped,
            AlreadyEquipped,
            NotCarried, // the character does not have the item
            NotEquippable, // no weapon, armor or ammunition
            Broken, // the copy has no health left (the executable's EquipItem refuses it: sCantEquipBrokenItem)
            NeedsPowerArmorTraining, // the player may not wear power armor yet (sCantEquipPowerArmor)
            Locked, // what is on in its place is locked there (EquipItem's second argument)
        };

        /// The player, whom SetPCCanUsePowerArmor is about
        void setPlayer(FormId player) { mPlayer = player; }
        /// SetPCCanUsePowerArmor (NV 0x5DC6A0: [player+0x7C7]); false for a new game (0x938FC8, 0x95CB63), and the
        /// save keeps it (written 0x959798, read back 0x95AA52)
        void setPowerArmorTraining(bool can);
        bool powerArmorTraining() const;
        /// What the host does when EquipItem refuses power armor to the player: the exe shows sCantEquipPowerArmor
        /// for 2 seconds with the sad face (0x88C911 to 0x88C931)
        void setPowerArmorRefusedListener(std::function<void()> listener) { mPowerArmorRefused = std::move(listener); }
        /// What the host does when a locked item of the player does not come off: the exe shows sCantUnequipGeneric
        /// (0x88D83D)
        void setLockRefusedListener(std::function<void()> listener) { mLockRefused = std::move(listener); }

        /// RemoveAllItems (NV 0x5B5690, mover 0x4CE380; Fallout 3 0x51E520, 0x489D70): what the source holds goes to
        /// the target, or out of the game with none. The player's quest items stay and a worn one is only taken off
        /// (0x4CE4C1); a non-playable item stays whoever holds it (ActorState::keptByRemoveAll, 0x4CE580). The first
        /// loop takes the items of the base container (`setBaseContainer`), the second the rest (0x4CEC92). Copies
        /// with a list of extra data (wear, mods, an owner) are stacks; the rest are plain. Owned copies keep their
        /// owner, but the player's own (0x892590). With `retain` (the second argument, 0x5B56E6) copies with no owner
        /// get one: stacks the source's owner (`setStampOwner`, 0x4CE783) unless they are caps, form 0xF (0x4CE7EB,
        /// 0x4CF353); the plain copies of the first loop the source's base form (0x4CEA24), caps too; those of the
        /// second loop the source's owner unless they are caps when the item has no stack (0x4CF930), and none when it
        /// has (0x4CF690). The listener is told what the player gets unless `quiet`: in the first loop the plain
        /// copies (0x4CEAD7), in the second each stack and then the plain copies (0x4CF460, 0x4CF6E5), a stack as one
        /// copy when no more than one is left after it (0x4CF494), or all of an item with no stack (0x4CFA18).
        /// RemoveAllTypedItems (NV 0x5B55A0) is the same mover with items to leave (0x4CE454-0x4CE491, before all
        /// else).
        void removeAllItems(
            FormId source, FormId target, bool retain, bool quiet, const std::function<bool(FormId item)>& leaves = {});
        /// How many rows a list of what the holder has would show (NV 0x575590, 0x4C8FD0): for each item its stacks,
        /// one for the copies that only have an owner, and one for plain copies; -2 for a thing that can hold nothing
        int inventoryRows(FormId holder);
        /// The items the base of a holder lists, in its order, but for those a levelled list gave as well (they have a
        /// stack with ExtraLeveledItem, 0x2F, which the first loop leaves to the second: 0x4CE5A5, 0x4CED66)
        void setBaseContainer(std::function<std::vector<FormId>(FormId holder)> items)
        {
            mBaseContainer = std::move(items);
        }
        /// The host's owner for the stamp of RemoveAllItems (NV 0x4CE783 to 0x4CE7D4), and the player's base
        void setStampOwner(std::function<FormId(FormId source)> ownerOf, std::function<FormId()> playerBase)
        {
            mStampOwnerOf = std::move(ownerOf);
            mPlayerBase = std::move(playerBase);
        }
        void setItemAddedListener(std::function<void(FormId item, int count)> listener)
        {
            mItemAdded = std::move(listener);
        }
        /// Puts the item on. A weapon takes the place of the weapon held, armor the place of the armor that covers
        /// any of the same body parts, and ammunition the place of the ammunition chosen. `condition` says which copy of
        /// the item goes on (the condition it has, as ActorState counts it); a negative one is the best copy. A copy of
        /// the item that is on already is put in place of by the other copy (it is not a change of what is worn). A weapon
        /// with mods installed is another copy than one without them: `mods` is the mask of the copy that is asked for.
        Outcome equip(FormId actor, FormId item, int condition = -1, int mods = 0);
        /// Puts on the best armor for each part of the body out of all the character has, as the executables do when a
        /// script gives a character something (FalloutNV.exe 0x6047C0, 0x4C8220; Fallout3.exe 0x555DB0, 0x488040)
        void wearBestArmor(FormId actor);
        /// Takes the item off; false when it was not on, or is locked where it is (0x88D80D)
        bool unequip(FormId actor, FormId item);
        bool isEquipped(FormId actor, FormId item);
        /// Locks what is on where it is, or no longer (extra 0x3E)
        void setLocked(FormId actor, FormId item, bool locked);
        bool isLocked(FormId actor, FormId item);
        /// Whether scripts see the item as worn (extra 0x16 or 0x17 on it): a weapon or armor that is on, but not the
        /// ammunition in use, which the character's process keeps (GetEquipped 0x59DA90, 0x88CDE4)
        bool isWorn(FormId actor, FormId item);
        /// Whether that copy of the item (the one at that condition, with those mods) is the one on
        bool isEquipped(FormId actor, FormId item, int condition, int mods = 0);
        /// The condition of the copy that is on, -1 when the item is not on. Ammunition has none: it is full.
        int equippedCondition(FormId actor, FormId item);
        /// The same, with `mendedCondition` for a copy that a repair made whole
        int ownCondition(FormId actor, FormId item);
        /// The mods installed in the weapon that is on (a mask of its slots); 0 when the item is not on or has none
        int equippedMods(FormId actor, FormId item);
        /// The same copies as the numbers a list names them by (see copyOf); -1 for the copy that is on when none is
        int equippedCopy(FormId actor, FormId item)
        {
            const int condition = ownCondition(actor, item);
            return condition < 0 ? -1 : copyOf(condition, equippedMods(actor, item));
        }
        bool isEquippedCopy(FormId actor, FormId item, int copy)
        {
            return isEquipped(actor, item, copyCondition(copy), copyMods(copy));
        }
        Outcome equipCopy(FormId actor, FormId item, int copy = -1)
        {
            return equip(actor, item, copyCondition(copy), copyMods(copy));
        }
        /// The copy of the item that is on wears out or is mended to that condition (the copy in ActorState goes with
        /// it). False when the item is not on.
        bool setEquippedCondition(FormId actor, FormId item, int condition);

        /// The copy of the weapon or armor that is on loses `points` of health (what is less than a tenth of a percent is
        /// kept for the next time) and tells the listener when it did. Returns the condition after, -1 when the item is
        /// not on or has no health to lose.
        int wear(FormId actor, FormId item, double points);
        /// Told after an item that is on lost health: the condition before and after
        using WearListener = std::function<void(FormId actor, FormId item, int before, int after)>;
        void setWearListener(WearListener listener);
        /// What wears and rates things in the game that runs (New Vegas when this is not set). The host gives it when the
        /// game data is ready; it is asked for every time armor is rated, from a thread that holds no lock of this.
        using WearSettings = std::function<const Wear::Settings&()>;
        void setWearSettings(WearSettings settings);
        /// Gives copies of an item with a share of its health (1 is whole); an item that does not wear out is whole
        void addWithHealth(FormId actor, FormId item, int count, double fraction);
        ItemRecords& records() { return mRecords; }
        /// What the host does with an item that EquipItem names and that is not worn: a character eats, drinks or takes
        /// it, the player reads a book (0x88C830). Set before scripts run.
        void setUseHandler(std::function<void(FormId actor, FormId item)> handler);
        /// Uses an item that the actor carries
        void useCarried(FormId actor, FormId item);
        ActorState& state() { return mState; }
        /// The health of the weapon in the hands in percent, 100 for the hands
        double weaponPercent(FormId actor);
        /// What SetWeaponHealthPerc and ModWeaponHealthPerc do to the weapon in the hands (0xA20..: the executable lowers
        /// health through the code of wear, raises it by writing it, and a set never reaches the whole): false when there
        /// is no weapon in the hands
        bool setWeaponPercent(FormId actor, double percent);
        bool modWeaponPercent(FormId actor, double percent);

        /// The weapon held (0 for none, hands only), the ammunition chosen, and the armor worn
        FormId weapon(FormId actor);
        FormId ammo(FormId actor);
        std::vector<FormId> armor(FormId actor);

        /// The armor worn with the condition of the copy that is on, in the order it was put on
        struct WornPiece
        {
            FormId mItem = 0;
            int mCondition = 1000;
        };
        std::vector<WornPiece> wornArmor(FormId actor);

        /// The animation type of the weapon held (0, hands, for none)
        std::uint32_t weaponAnimationType(FormId actor);

        /// The rating and damage threshold of all that is worn, and of what covers the upper body. A piece that is worn
        /// below half its health gives less in New Vegas, below its whole in Fallout 3 (`Wear::armorFactor`).
        double armorRating(FormId actor);
        /// GetArmorRating: the rating held to fMaxArmorRating when that is above 0 (FalloutNV.exe 0x8D243D-0x8D2492)
        double cappedArmorRating(FormId actor);
        double damageThreshold(FormId actor);
        /// GetArmorRatingUpperBody (FalloutNV.exe eval 0x5A2CE0, Fallout3.exe 0x5126F0): 0 when no armor covers the
        /// upper body, 2 when its general flags have 0x80 or 0x08 (0x514410; Fallout 3 0x80 only, 0x4B4F80), else 1
        int upperBodyClass(FormId actor);

        /// Whether the weapon is out of its holster
        bool weaponDrawn(FormId actor);
        void setWeaponDrawn(FormId actor, bool drawn);

        /// What everything the character carries weighs; false when the host can not tell yet what it carries
        bool inventoryWeight(FormId actor, double& weight);

        /// An item that was put on or taken off
        struct WornChange
        {
            FormId mActor = 0;
            FormId mItem = 0;
            bool mWorn = false;
            std::uint32_t mScript = 0; // the number of the copy (ActorState::Stack)
        };
        /// The changes since this was last called (at most 1024 are kept), for the events of the items (OnEquip,
        /// OnUnequip), which the game raises when it is ready for scripts to run
        std::vector<WornChange> takeChanges();

        /// A number that changes whenever a piece of armor is put on or taken off by that character (or all worn is
        /// cleared), for whoever draws the character to know that what it wears has changed. A weapon, ammunition, or
        /// another character's clothes do not change it.
        std::uint32_t revision(FormId actor) const;

    private:
        struct Worn
        {
            FormId mWeapon = 0;
            FormId mAmmo = 0;
            std::vector<FormId> mArmor; // in the order it was put on
            /// The condition of the copies that are on (a copy of full condition is not listed for armor)
            int mWeaponCondition = 1000;
            int mWeaponMods = 0; // the mods installed in the weapon that is on
            std::map<FormId, int> mArmorConditions;
            bool mDrawn = false;
            bool mSeeded = false; // what the character wears at the start is in mArmor
            bool mMarked = false; // what is on is a stack of its own in the holder's list (ActorState::putOn)
        };

        /// What the actor holds and wears; a character that is looked at for the first time wears what its record says
        /// (the changes this makes are no events: the character was dressed from the start). The caller holds the lock.
        Worn& wornOf(FormId actor);

        /// Takes off what the actor no longer has, and notes it. The caller holds the lock.
        void tidy(FormId actor, Worn& worn);

        /// Puts the armor on in the place of what covers any of the same parts of the body. The caller holds the lock.
        void wearArmor(FormId actor, Worn& worn, FormId item, const ItemInfo& info, bool note, int condition);
        /// The condition that the copy of the item that is on has, in the copies that the actor holds. The caller holds
        /// the lock.
        int conditionOn(const Worn& worn, FormId item) const;

        void noteChange(FormId actor, FormId item, bool worn);

        /// What a quantity of each piece of armor is, with the piece's condition in it, added up
        template <class Pick>
        double sumOfWornArmor(FormId actor, Pick pick);

        /// How much of the next tenth of a percent a copy has lost, for the next time
        std::map<std::pair<FormId, FormId>, double> mWearRemainders;
        WearListener mWearListener;
        WearSettings mWearSettings;
        std::function<void(FormId, FormId)> mUseHandler;

        ItemRecords& mRecords;
        ActorState& mState;
        FormId mPlayer = 0;
        bool mPowerArmorTraining = false;
        std::function<void()> mPowerArmorRefused;
        std::function<void()> mLockRefused;
        std::function<void(FormId, int)> mItemAdded;
        std::function<FormId(FormId)> mStampOwnerOf;
        std::function<FormId()> mPlayerBase;
        std::function<std::vector<FormId>(FormId)> mBaseContainer;
        mutable std::mutex mMutex;
        std::map<FormId, Worn> mWorn;
        std::vector<WornChange> mChanges;
        /// Changes when all that is worn is cleared; the number of each character's armor changes is added to it
        std::uint32_t mRevision = 0;
        std::map<FormId, std::uint32_t> mArmorRevisions;
    };

    /// Gives the commands about what characters hold and wear to the interpreter: EquipItem, UnequipItem, GetEquipped,
    /// IsWeaponOut, GetWeaponAnimType, GetArmorRating and GetArmorRatingUpperBody. Those that the command table does
    /// not have are left out.
    /// `lists`: as for addActorCommands, so that a form list stands for its members (GetEquipped)
    /// With values, GetArmorRating answers as the exe's DamageResist (see the handler); without, the worn armor alone
    void addEquipmentCommands(
        Interpreter& interpreter, Equipment& equipment, FormLists* lists = nullptr, ActorValues* values = nullptr);
}

#endif
