#ifndef GAME_MWCLASS_ESM4ACTOR_H
#define GAME_MWCLASS_ESM4ACTOR_H

#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include <components/esm4/loadcrea.hpp>
#include <components/esm4/loadnpc.hpp>

#include "../mwgui/tooltips.hpp"

#include "../mwrender/objects.hpp"
#include "../mwrender/renderinginterface.hpp"
#include "../mwworld/cellstore.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/registeredclass.hpp"

#include "esm4base.hpp"

namespace ESM4
{
    struct AIPackage;
    struct Armor;
    struct ArmorAddon;
    struct Hair;
    struct HeadPart;
    struct Race;
}

namespace OFClass
{
    /// The head parts of a character: those it names and, after each, the extra parts that it names in turn (a head
    /// part can be only a name for others, as a beard of several pieces is). A part is listed once whatever names it,
    /// so records that name each other end the walk. A part that `find` does not have is left out, and so are its extra
    /// parts.
    std::vector<const ESM4::HeadPart*> expandHeadParts(
        const std::vector<ESM::FormId>& ids, const std::function<const ESM4::HeadPart*(ESM::FormId)>& find);

    /// The models that make up a character of Fallout 3 or New Vegas, as the records name them (paths under meshes), in
    /// the order of falloutNpcParts. The race has the body (upper body, left hand, right hand) and the head
    /// (head, ears, mouth, teeth, tongue, eyes) of each sex; the character has a hair and may have more parts of the
    /// head. A piece of armour or clothing is the model of the sex of the character (the male one when there is no
    /// female one) and takes the place of the parts of the race at the biped slots that it covers: the upper body, a
    /// hand, the head (which takes the face parts too), the hair. A piece is worn when no piece before it in the list
    /// covers a slot that it covers; one that covers no slot or has no model is not. Null pointers are left out.
    std::vector<std::string> falloutNpcModels(const ESM4::Race& race, bool isFemale, const ESM4::Hair* hair,
        const std::vector<const ESM4::HeadPart*>& headParts, const std::vector<const ESM4::Armor*>& armor);

    /// What a part of a character is, which tells what the pictures of the records do to it
    enum class FalloutPartKind
    {
        Body, ///< the upper body of the race
        Hand, ///< a hand of the race
        Head, ///< the head of the race
        Eye, ///< an eye of the race
        Face, ///< the other parts of the head of the race (ears, mouth, teeth, tongue)
        HeadPart, ///< a part that the character names: eyebrows, beards
        Hair, ///< the hair that the character names
        Worn, ///< a piece of armour or clothing
    };

    struct FalloutNpcPart
    {
        std::string mModel; ///< a path under meshes, as the record names it
        std::string mTexture; ///< the picture that the record gives it, a path under textures; empty when it has none
        FalloutPartKind mKind = FalloutPartKind::Worn;
        bool mForHead = false; ///< a piece for the head (hair, eyebrows, beards, a hat, glasses, a mask)
        int mSlot = -1; ///< the biped slot it is in, for the body, the hands and what is worn
    };

    struct FalloutNpcParts
    {
        std::vector<FalloutNpcPart> mParts;
        bool mHatOn = false; ///< a worn piece covers the hat slot, so the hair is the one that fits under a hat
        bool mHairCovered = false; ///< a worn piece covers the hair slot: only the hair under a hat shows
    };

    /// A picture that a record names (the ICON of a race, hair or eyes: "Characters\\Male\\HeadHuman.dds") as a path of
    /// the files of the game, under textures. Empty when the record names none.
    std::string falloutTexturePath(std::string_view icon);

    /// The parts that make up a character, as falloutNpcModels lists the models, with what the records say of the
    /// picture of each: the race gives the part of its body, head and eyes a picture (the ICON), the hair record gives
    /// the hair its picture. The eyes of the character get theirs from the record of the eyes it names, which the
    /// caller reads.
    /// They are in the order FalloutNV.exe puts them on a character as its cell loads (Fallout 3 the same): the
    /// slots 0 to 19 (the race's body in 2 to 4), then the head (race parts, hair, eyes, head parts), then the pieces
    /// whose model has flag bit 0, unless `player`, which takes those with the other slots.
    /// `addOns` gives the add-on parts (ARMA) of a list, which is that of a piece (Armor::mBipedModels) or that of the
    /// weapon in the hands (`weaponList`, Weapon::mBipedModels). They are put on as 0x606050 and 0x6061B0 do.
    using FalloutAddOns = std::function<std::vector<const ESM4::ArmorAddon*>(ESM::FormId list)>;
    FalloutNpcParts falloutNpcParts(const ESM4::Race& race, bool isFemale, const ESM4::Hair* hair,
        const std::vector<const ESM4::HeadPart*>& headParts, const std::vector<const ESM4::Armor*>& armor,
        bool player = false, const FalloutAddOns& addOns = {}, ESM::FormId weaponList = {});

    /// The model of the head of the race for the sex (the first part of the head, as opposed to the ears, mouth, teeth,
    /// tongue and eyes), as the race names it; empty when it names none. The face texture of a character belongs to it.
    std::string falloutHeadModel(const ESM4::Race& race, bool isFemale);

    /// The model of the upper body of the race for the sex, as the race names it; empty when it names none. The body
    /// texture of a character belongs to it.
    std::string falloutBodyModel(const ESM4::Race& race, bool isFemale);

    class ESM4Npc final : public OFWorld::RegisteredClass<ESM4Npc>
    {
    public:
        ESM4Npc()
            : OFWorld::RegisteredClass<ESM4Npc>(ESM4::Npc::sRecordId)
        {
        }

        OFWorld::Ptr copyToCellImpl(const OFWorld::ConstPtr& ptr, OFWorld::CellStore& cell) const override
        {
            const OFWorld::LiveCellRef<ESM4::Npc>* ref = ptr.get<ESM4::Npc>();
            return OFWorld::Ptr(cell.insert(ref), &cell);
        }

        void insertObjectRendering(const OFWorld::Ptr& ptr, const std::string& model,
            OFRender::RenderingInterface& renderingInterface) const override
        {
            renderingInterface.getObjects().insertNPC(ptr);
        }

        void insertObject(const OFWorld::Ptr& ptr, const std::string& model, const osg::Quat& rotation,
            OFPhysics::PhysicsSystem& physics) const override
        {
            insertObjectPhysics(ptr, model, rotation, physics);
        }

        void insertObjectPhysics(const OFWorld::Ptr& ptr, const std::string& model, const osg::Quat& rotation,
            OFPhysics::PhysicsSystem& physics) const override;

        /// The player talks to a character of Fallout
        std::unique_ptr<OFWorld::Action> activate(const OFWorld::Ptr& ptr, const OFWorld::Ptr& actor) const override;

        bool hasToolTip(const OFWorld::ConstPtr& ptr) const override { return true; }
        OFGui::ToolTipInfo getToolTipInfo(const OFWorld::ConstPtr& ptr, int count) const override
        {
            return ESM4Impl::getToolTipInfo(getName(ptr), count);
        }

        std::uint32_t getFalloutScript(const OFWorld::ConstPtr& ptr) const override
        {
            return ESM4Impl::scriptOf(*ptr.get<ESM4::Npc>()->mBase);
        }

        VFS::Path::NormalizedView getModel(const OFWorld::ConstPtr& ptr) const override;
        std::string_view getName(const OFWorld::ConstPtr& ptr) const override;

        static const ESM4::Npc* getTraitsRecord(const OFWorld::Ptr& ptr);
        static const ESM4::Race* getRace(const OFWorld::Ptr& ptr);
        static bool isFemale(const OFWorld::Ptr& ptr);
        /// Whether `setLook` gave the character its look: the face is then the one the numbers of that look make, and a
        /// texture that the editor wrote for the record the character was made from is not the face
        static bool isLookGiven(const OFWorld::Ptr& ptr);
        /// The character looks as `traits` say (its race, sex, hair, eyes, head parts and face numbers) in place of the
        /// record it was made from, and wears nothing: what the screen of the face shows of the player, whose own
        /// record is not what the player picked. `traits` must outlive the character.
        static void setLook(const OFWorld::Ptr& ptr, const ESM4::Npc& traits);
        /// The character wears these pieces of armor (and nothing else) in place of what its record dresses it in: what
        /// the body of the player shows of the armor the player has put on. `weaponParts` is the list of the parts on
        /// the body of the weapon it holds (Weapon::mBipedModels). The records must outlive the character.
        static void setWornArmor(
            const OFWorld::Ptr& ptr, const std::vector<const ESM4::Armor*>& armor, ESM::FormId weaponParts);
        static ESM::FormId getWeaponParts(const OFWorld::Ptr& ptr);
        static const std::vector<const ESM4::Armor*>& getEquippedArmor(const OFWorld::Ptr& ptr);
        static const std::vector<const ESM4::Clothing*>& getEquippedClothing(const OFWorld::Ptr& ptr);
        /// The AI packages of a character of Fallout, in the order of their priority (the first is the highest):
        /// those of its record or, for a record that takes them from a template, of the template. A package that no
        /// file has a record for is null. Always empty for a character of the games before Fallout.
        static const std::vector<const ESM4::AIPackage*>& getPackages(const OFWorld::Ptr& ptr);

    private:
        static ESM4NpcCustomData& getCustomData(const OFWorld::ConstPtr& ptr);
    };
}

#endif // GAME_MWCLASS_ESM4ACTOR_H
