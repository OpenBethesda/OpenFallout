#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include <components/esm4/loadarma.hpp>
#include <components/esm4/loadarmo.hpp>
#include <components/esm4/loadhair.hpp>
#include <components/esm4/loadhdpt.hpp>
#include <components/esm4/loadrace.hpp>

#include "apps/openfallout/mwclass/esm4npc.hpp"

namespace OFClass
{
    namespace
    {
        using Models = std::vector<std::string>;

        // A race with the parts that Fallout 3 and New Vegas give it: the body (upper body, left and right hand, and
        // the texture of the upper body, which has no model) and the head (head, ears, mouth, upper and lower teeth,
        // tongue, left and right eye), male and female
        ESM4::Race humanRace()
        {
            ESM4::Race race{};
            race.mBodyPartsMale = { { "male\\upperbody.nif", "" }, { "male\\lefthand.nif", "" },
                { "male\\righthand.nif", "" }, { "", "male\\skin.dds" } };
            race.mBodyPartsFemale = { { "female\\upperbody.nif", "" }, { "female\\lefthand.nif", "" },
                { "female\\righthand.nif", "" }, { "", "female\\skin.dds" } };
            // (as in the games, the head and the mouth have a picture, the ears only a picture, the eyes none)
            race.mHeadParts = { { "male\\head.nif", "male\\head.dds" }, { "", "male\\ears.dds" },
                { "male\\mouth.nif", "male\\mouth.dds" }, { "", "" }, { "", "" }, { "", "" }, { "eyes\\left.nif", "" },
                { "eyes\\right.nif", "" } };
            race.mHeadPartsFemale = { { "female\\head.nif", "female\\head.dds" }, { "", "female\\ears.dds" },
                { "female\\mouth.nif", "female\\mouth.dds" }, { "", "" }, { "", "" }, { "", "" },
                { "eyes\\left.nif", "" }, { "eyes\\right.nif", "" } };
            return race;
        }

        ESM4::Hair hairOf(const char* model)
        {
            ESM4::Hair hair;
            hair.mModel = model;
            return hair;
        }

        ESM4::HeadPart headPartOf(const char* model)
        {
            ESM4::HeadPart part;
            part.mModel = model;
            return part;
        }

        ESM4::ArmorAddon addOnOf(std::uint32_t slots, const char* model)
        {
            ESM4::ArmorAddon part;
            part.mModelMale = model;
            part.mBodyTemplate.bodyPart = slots;
            return part;
        }

        ESM4::Armor armorOf(std::uint32_t slots, const char* maleModel, const char* femaleModel = "")
        {
            ESM4::Armor armor;
            armor.mArmorFlags = slots;
            armor.mModelMale = maleModel;
            armor.mModelFemale = femaleModel;
            return armor;
        }

        TEST(OFClassNpcPartsTest, aCharacterWithNothingOnHasTheBodyAndTheHeadOfItsRace)
        {
            const ESM4::Race race = humanRace();
            EXPECT_EQ(falloutNpcModels(race, false, nullptr, {}, {}),
                (Models{ "male\\upperbody.nif", "male\\lefthand.nif", "male\\righthand.nif", "male\\head.nif",
                    "male\\mouth.nif", "eyes\\left.nif", "eyes\\right.nif" }));
        }

        TEST(OFClassNpcPartsTest, aWomanHasThePartsOfTheFemaleRace)
        {
            const ESM4::Race race = humanRace();
            EXPECT_EQ(falloutNpcModels(race, true, nullptr, {}, {}),
                (Models{ "female\\upperbody.nif", "female\\lefthand.nif", "female\\righthand.nif", "female\\head.nif",
                    "female\\mouth.nif", "eyes\\left.nif", "eyes\\right.nif" }));
        }

        // FalloutNV.exe 0x654720: the race's parts but the eyes, the hair, the eyes, the character's head parts
        TEST(OFClassNpcPartsTest, theHairComesBeforeTheEyesAndTheHeadPartsOfTheCharacterLast)
        {
            const ESM4::Race race = humanRace();
            const ESM4::Hair hair = hairOf("hair\\bob.nif");
            const ESM4::HeadPart beard = headPartOf("hair\\beard.nif");
            EXPECT_EQ(falloutNpcModels(race, false, &hair, { &beard }, {}),
                (Models{ "male\\upperbody.nif", "male\\lefthand.nif", "male\\righthand.nif", "male\\head.nif",
                    "male\\mouth.nif", "hair\\bob.nif", "eyes\\left.nif", "eyes\\right.nif", "hair\\beard.nif" }));
        }

        // 0x654801 to 0x654FA9: a part of the 8 needs a model and a picture; the eyes come after the hair from
        // 0x6558B0, and only when both have a model (0x65500C, 0x655018)
        TEST(OFClassNpcPartsTest, aRacePartNeedsAModelAndAPictureAndTheEyesComeAsAPair)
        {
            ESM4::Race race = humanRace();
            race.mHeadParts[2].texture.clear();
            race.mHeadParts[6].texture = "eyes\\left.dds";
            const ESM4::Hair hair = hairOf("hair\\bob.nif");
            EXPECT_EQ(falloutNpcModels(race, false, &hair, {}, {}),
                (Models{ "male\\upperbody.nif", "male\\lefthand.nif", "male\\righthand.nif", "male\\head.nif",
                    "eyes\\left.nif", "hair\\bob.nif", "eyes\\left.nif", "eyes\\right.nif" }));
            race.mHeadParts[6].texture.clear();
            race.mHeadParts[7].mesh.clear();
            EXPECT_EQ(falloutNpcModels(race, false, &hair, {}, {}),
                (Models{ "male\\upperbody.nif", "male\\lefthand.nif", "male\\righthand.nif", "male\\head.nif",
                    "hair\\bob.nif" }));
        }

        TEST(OFClassNpcPartsTest, aPartThatHasNoModelIsLeftOut)
        {
            const ESM4::Race race = humanRace();
            const ESM4::Hair bald = hairOf("");
            const ESM4::HeadPart nothing = headPartOf("");
            EXPECT_EQ(falloutNpcModels(race, false, &bald, { nullptr, &nothing }, {}),
                falloutNpcModels(race, false, nullptr, {}, {}));
        }

        TEST(OFClassNpcPartsTest, aSuitTakesThePlaceOfTheUpperBodyOfTheRace)
        {
            const ESM4::Race race = humanRace();
            const ESM4::Armor suit = armorOf(ESM4::Armor::FO3_UpperBody, "suit\\jumpsuit.nif");
            const Models models = falloutNpcModels(race, false, nullptr, {}, { &suit });
            // in its slot, 2, before the hands and the head (0x4AC1E0 goes through the slots in order)
            EXPECT_EQ(models,
                (Models{ "suit\\jumpsuit.nif", "male\\lefthand.nif", "male\\righthand.nif", "male\\head.nif",
                    "male\\mouth.nif", "eyes\\left.nif", "eyes\\right.nif" }));
        }

        TEST(OFClassNpcPartsTest, aGloveTakesThePlaceOfTheHandItCoversOnly)
        {
            const ESM4::Race race = humanRace();
            const ESM4::Armor glove = armorOf(ESM4::Armor::FO3_RightHand, "suit\\glove.nif");
            const Models models = falloutNpcModels(race, false, nullptr, {}, { &glove });
            EXPECT_EQ(std::count(models.begin(), models.end(), "male\\righthand.nif"), 0);
            EXPECT_EQ(std::count(models.begin(), models.end(), "male\\lefthand.nif"), 1);
            EXPECT_EQ(std::count(models.begin(), models.end(), "male\\upperbody.nif"), 1);
            ASSERT_GE(models.size(), 3u);
            EXPECT_EQ(models[2], "suit\\glove.nif");
        }

        TEST(OFClassNpcPartsTest, aWomanWearsTheFemaleModelOfAPieceAndTheMaleOneWhenItHasNoOtherModel)
        {
            const ESM4::Race race = humanRace();
            const ESM4::Armor dress = armorOf(ESM4::Armor::FO3_UpperBody, "suit\\male.nif", "suit\\female.nif");
            const ESM4::Armor hat = armorOf(ESM4::Armor::FO3_Hat, "suit\\hat.nif");
            const Models models = falloutNpcModels(race, true, nullptr, {}, { &dress, &hat });
            EXPECT_EQ(std::count(models.begin(), models.end(), "suit\\hat.nif"), 1);
            EXPECT_EQ(falloutNpcModels(race, true, nullptr, {}, { &dress }).front(), "suit\\female.nif");
            EXPECT_EQ(falloutNpcModels(race, false, nullptr, {}, { &dress }).front(), "suit\\male.nif");
        }

        TEST(OFClassNpcPartsTest, aPieceThatCoversWhatAnotherCoversIsNotWorn)
        {
            const ESM4::Race race = humanRace();
            const ESM4::Armor first = armorOf(ESM4::Armor::FO3_UpperBody, "suit\\first.nif");
            const ESM4::Armor second
                = armorOf(ESM4::Armor::FO3_UpperBody | ESM4::Armor::FO3_LeftHand, "suit\\second.nif");
            const ESM4::Armor hat = armorOf(ESM4::Armor::FO3_Hat, "suit\\hat.nif");
            const Models models = falloutNpcModels(race, false, nullptr, {}, { &first, &second, &hat });
            EXPECT_EQ(std::count(models.begin(), models.end(), "suit\\first.nif"), 1);
            EXPECT_EQ(std::count(models.begin(), models.end(), "suit\\second.nif"), 0);
            EXPECT_EQ(std::count(models.begin(), models.end(), "suit\\hat.nif"), 1);
            // the second was not worn, so the hand that it would have covered is the one of the race
            EXPECT_EQ(std::count(models.begin(), models.end(), "male\\lefthand.nif"), 1);
        }

        TEST(OFClassNpcPartsTest, aPieceThatCoversNothingOrHasNoModelIsNotWornAndBlocksNothing)
        {
            const ESM4::Race race = humanRace();
            const ESM4::Armor noSlots = armorOf(0, "suit\\nothing.nif");
            const ESM4::Armor noModel = armorOf(ESM4::Armor::FO3_UpperBody, "");
            const ESM4::Armor suit = armorOf(ESM4::Armor::FO3_UpperBody, "suit\\jumpsuit.nif");
            const Models models = falloutNpcModels(race, false, nullptr, {}, { nullptr, &noSlots, &noModel, &suit });
            EXPECT_EQ(models.front(), "suit\\jumpsuit.nif");
            EXPECT_EQ(std::count(models.begin(), models.end(), "suit\\nothing.nif"), 0);
            EXPECT_EQ(std::count(models.begin(), models.end(), "male\\upperbody.nif"), 0);
        }

        TEST(OFClassNpcPartsTest, aHelmetThatCoversTheHeadTakesTheFaceAndItsPartsAway)
        {
            const ESM4::Race race = humanRace();
            const ESM4::Hair hair = hairOf("hair\\bob.nif");
            const ESM4::HeadPart beard = headPartOf("hair\\beard.nif");
            const ESM4::Armor helmet = armorOf(ESM4::Armor::FO3_Head, "suit\\helmet.nif");
            // NV 0x606371: the hair is on the head that the helmet hides
            EXPECT_EQ(falloutNpcModels(race, false, &hair, { &beard }, { &helmet }),
                (Models{ "suit\\helmet.nif", "male\\upperbody.nif", "male\\lefthand.nif", "male\\righthand.nif" }));
            // an add-on part of a suit that covers the head does the same (0x4C8D7A)
            ESM4::Armor suit = armorOf(ESM4::Armor::FO3_UpperBody, "suit\\stealth.nif");
            suit.mBipedModels = ESM::FormId{ 1, 0 };
            const ESM4::ArmorAddon hood = addOnOf(ESM4::Armor::FO3_Head, "suit\\hood.nif");
            const FalloutNpcParts inSuit = falloutNpcParts(
                race, false, &hair, { &beard }, { &suit }, false, [&](ESM::FormId) { return std::vector{ &hood }; });
            EXPECT_EQ(inSuit.mParts.front().mModel, "suit\\hood.nif");
            EXPECT_TRUE(inSuit.mParts.front().mForHead);
            EXPECT_EQ(std::count_if(inSuit.mParts.begin(), inSuit.mParts.end(),
                          [](const FalloutNpcPart& part) {
                              return part.mKind == FalloutPartKind::Hair || part.mKind == FalloutPartKind::Head;
                          }),
                0);
        }

        // NV 0x606050, 0x6061B0 and 0x4ABAD0
        TEST(OFClassNpcPartsTest, theAddOnPartsOfASuitAndAWeaponTakeTheHandsAndAnotherPieceTakesTheirs)
        {
            const ESM4::Race race = humanRace();
            const ESM::FormId suitList{ 1, 0 };
            const ESM::FormId weaponList{ 2, 0 };
            ESM4::Armor suit = armorOf(
                ESM4::Armor::FO3_UpperBody | ESM4::Armor::FO3_LeftHand | ESM4::Armor::FO3_RightHand, "suit\\space.nif");
            suit.mBipedModels = suitList;
            const ESM4::ArmorAddon left = addOnOf(ESM4::Armor::FO3_LeftHand, "suit\\left.nif");
            ESM4::ArmorAddon right = addOnOf(ESM4::Armor::FO3_RightHand, "suit\\right.nif");
            right.mModelFemale = "suit\\right_f.nif";
            const ESM4::ArmorAddon fist = addOnOf(ESM4::Armor::FO3_RightHand, "hand\\powerfist.nif");
            using Parts = std::vector<const ESM4::ArmorAddon*>;
            const FalloutAddOns addOns = [&](ESM::FormId list) {
                return list == suitList ? Parts{ &left, &right } : Parts{ &fist };
            };
            const auto models = [&](bool female, const std::vector<const ESM4::Armor*>& armor, ESM::FormId weapon) {
                Models result;
                for (const FalloutNpcPart& part :
                    falloutNpcParts(race, female, nullptr, {}, armor, false, addOns, weapon).mParts)
                    if (part.mSlot >= 0)
                        result.push_back(part.mModel);
                return result;
            };
            // the suit is in its lowest slot only, so its gloves do not take it off
            EXPECT_EQ(models(false, { &suit }, {}), (Models{ "suit\\space.nif", "suit\\left.nif", "suit\\right.nif" }));
            EXPECT_EQ(
                models(true, { &suit }, {}), (Models{ "suit\\space.nif", "suit\\left.nif", "suit\\right_f.nif" }));
            // the weapon comes last
            EXPECT_EQ(models(false, { &suit }, weaponList),
                (Models{ "suit\\space.nif", "suit\\left.nif", "hand\\powerfist.nif" }));
            EXPECT_EQ(models(false, {}, weaponList),
                (Models{ "male\\upperbody.nif", "male\\lefthand.nif", "hand\\powerfist.nif" }));
            // and the left hand after the rest: the glove of the Pip-Boy goes over that of a suit
            suit.mArmorFlags = ESM4::Armor::FO3_UpperBody;
            const ESM4::Armor glove = armorOf(ESM4::Armor::FO3_LeftHand, "pipboyglove.nif");
            EXPECT_EQ(models(false, { &glove, &suit }, {}),
                (Models{ "suit\\space.nif", "pipboyglove.nif", "suit\\right.nif" }));
        }

        TEST(OFClassNpcPartsTest, aHatThatCoversTheHairTakesTheHairAway)
        {
            const ESM4::Race race = humanRace();
            const ESM4::Hair hair = hairOf("hair\\bob.nif");
            const ESM4::Armor hat = armorOf(ESM4::Armor::FO3_Hair, "suit\\hat.nif");
            const Models models = falloutNpcModels(race, false, &hair, {}, { &hat });
            EXPECT_EQ(std::count(models.begin(), models.end(), "hair\\bob.nif"), 0);
            EXPECT_EQ(std::count(models.begin(), models.end(), "male\\head.nif"), 1);
            EXPECT_EQ(models.front(), "suit\\hat.nif");
        }

        TEST(OFClassNpcPartsTest, theHairAndTheHeadPartsOfTheCharacterAreMarkedForTheHead)
        {
            const ESM4::Race race = humanRace();
            const ESM4::Hair hair = hairOf("hair\\bob.nif");
            const ESM4::HeadPart beard = headPartOf("hair\\beard.nif");
            const FalloutNpcParts parts = falloutNpcParts(race, false, &hair, { &beard }, {});
            std::size_t marked = 0;
            for (const FalloutNpcPart& part : parts.mParts)
            {
                const bool named = part.mKind == FalloutPartKind::Hair || part.mKind == FalloutPartKind::HeadPart;
                EXPECT_EQ(part.mForHead, named) << part.mModel;
                marked += part.mForHead ? 1 : 0;
            }
            EXPECT_EQ(marked, 2u);
        }

        TEST(OFClassNpcPartsTest, aPieceWornOnTheHeadIsMarkedForTheHead)
        {
            const ESM4::Race race = humanRace();
            const ESM4::Armor hat = armorOf(ESM4::Armor::FO3_Hat | ESM4::Armor::FO3_Hair, "suit\\hat.nif");
            const ESM4::Armor glasses = armorOf(ESM4::Armor::FO3_EyeGlasses, "suit\\glasses.nif");
            const ESM4::Armor suit = armorOf(ESM4::Armor::FO3_UpperBody, "suit\\jumpsuit.nif");

            const FalloutNpcParts parts = falloutNpcParts(race, false, nullptr, {}, { &hat, &glasses, &suit });
            std::size_t worn = 0;
            for (const FalloutNpcPart& part : parts.mParts)
            {
                if (part.mKind != FalloutPartKind::Worn)
                {
                    EXPECT_FALSE(part.mForHead) << part.mModel;
                    continue;
                }
                ++worn;
                EXPECT_EQ(part.mForHead, part.mModel != "suit\\jumpsuit.nif") << part.mModel;
            }
            EXPECT_EQ(worn, 3u);
        }

        // FalloutNV.exe 0x4AC66A: a piece whose model has flag bit 0 waits for the head (0x43FB80), but on the player
        TEST(OFClassNpcPartsTest, aPieceWhoseModelHasFlagOneComesAfterTheHeadButOnThePlayer)
        {
            const ESM4::Race race = humanRace();
            ESM4::Armor glasses = armorOf(ESM4::Armor::FO3_EyeGlasses, "suit\\glasses.nif");
            glasses.mModelFlagsMale = 1;
            ESM4::Armor hat = armorOf(ESM4::Armor::FO3_Hat, "suit\\hat.nif");
            hat.mModelFlagsMale = 1;
            const ESM4::Armor suit = armorOf(ESM4::Armor::FO3_UpperBody, "suit\\jumpsuit.nif");
            const auto models = [&](bool player) {
                Models result;
                for (const FalloutNpcPart& part :
                    falloutNpcParts(race, false, nullptr, {}, { &glasses, &hat, &suit }, player).mParts)
                    result.push_back(part.mModel);
                return result;
            };
            EXPECT_EQ(models(false),
                (Models{ "suit\\jumpsuit.nif", "male\\lefthand.nif", "male\\righthand.nif", "male\\head.nif",
                    "male\\mouth.nif", "eyes\\left.nif", "eyes\\right.nif", "suit\\hat.nif", "suit\\glasses.nif" }));
            EXPECT_EQ(models(true),
                (Models{ "suit\\jumpsuit.nif", "male\\lefthand.nif", "male\\righthand.nif", "suit\\hat.nif",
                    "suit\\glasses.nif", "male\\head.nif", "male\\mouth.nif", "eyes\\left.nif", "eyes\\right.nif" }));
            // the flag of the female model goes with that model
            glasses.mModelFlagsMale = 0;
            glasses.mModelFemale = "suit\\glasses_f.nif";
            glasses.mModelFlagsFemale = 1;
            const FalloutNpcParts female = falloutNpcParts(race, true, nullptr, {}, { &glasses });
            ASSERT_FALSE(female.mParts.empty());
            EXPECT_EQ(female.mParts.back().mModel, "suit\\glasses_f.nif");
        }

        TEST(OFClassNpcPartsTest, aRaceWithNoPartsGivesOnlyWhatTheCharacterWears)
        {
            const ESM4::Race race{};
            const ESM4::Armor suit = armorOf(ESM4::Armor::FO3_UpperBody, "suit\\jumpsuit.nif");
            EXPECT_TRUE(falloutNpcModels(race, false, nullptr, {}, {}).empty());
            EXPECT_EQ(falloutNpcModels(race, true, nullptr, {}, { &suit }), (Models{ "suit\\jumpsuit.nif" }));
        }

        TEST(OFClassNpcPartsTest, aPictureOfARecordIsAPathUnderTextures)
        {
            EXPECT_EQ(falloutTexturePath("Characters\\Male\\HeadHuman.dds"), "textures/Characters/Male/HeadHuman.dds");
            EXPECT_EQ(falloutTexturePath("Characters/Hair/Bob.dds"), "textures/Characters/Hair/Bob.dds");
            EXPECT_EQ(falloutTexturePath("textures\\characters\\bob.dds"), "textures/characters/bob.dds");
            EXPECT_EQ(falloutTexturePath(""), "");
        }

        TEST(OFClassNpcPartsTest, thePartsKnowWhatTheyAreAndThePictureThatTheRecordsGiveThem)
        {
            ESM4::Race race = humanRace();
            race.mBodyPartsMale[0].texture = "Characters\\Male\\UpperBodyMale.dds";
            race.mBodyPartsMale[1].texture = "Characters\\Male\\HandMale.dds";
            race.mHeadParts[0].texture = "Characters\\Male\\HeadHumanOld.dds";
            race.mHeadParts[2].texture = "Characters\\Mouth\\MouthHuman.dds";
            ESM4::Hair hair = hairOf("hair\\bob.nif");
            hair.mIcon = "Characters\\Hair\\Bob.dds";
            const ESM4::HeadPart beard = headPartOf("hair\\beard.nif");
            const ESM4::Armor suit = armorOf(ESM4::Armor::FO3_UpperBody, "suit\\jumpsuit.nif");

            const FalloutNpcParts parts = falloutNpcParts(race, false, &hair, { &beard }, { &suit });
            ASSERT_EQ(parts.mParts.size(), 9u);
            const auto expect = [&](std::size_t i, const char* model, const char* texture, FalloutPartKind kind) {
                EXPECT_EQ(parts.mParts[i].mModel, model) << i;
                EXPECT_EQ(parts.mParts[i].mTexture, texture) << i;
                EXPECT_EQ(parts.mParts[i].mKind, kind) << i;
            };
            // the suit takes the place of the upper body of the race
            expect(0, "suit\\jumpsuit.nif", "", FalloutPartKind::Worn);
            expect(1, "male\\lefthand.nif", "textures/Characters/Male/HandMale.dds", FalloutPartKind::Hand);
            expect(2, "male\\righthand.nif", "", FalloutPartKind::Hand);
            expect(3, "male\\head.nif", "textures/Characters/Male/HeadHumanOld.dds", FalloutPartKind::Head);
            expect(4, "male\\mouth.nif", "textures/Characters/Mouth/MouthHuman.dds", FalloutPartKind::Face);
            expect(5, "hair\\bob.nif", "textures/Characters/Hair/Bob.dds", FalloutPartKind::Hair);
            expect(6, "eyes\\left.nif", "", FalloutPartKind::Eye);
            expect(7, "eyes\\right.nif", "", FalloutPartKind::Eye);
            expect(8, "hair\\beard.nif", "", FalloutPartKind::HeadPart);
        }

        TEST(OFClassNpcPartsTest, theSkinOfTheUpperBodyMayBeTheFourthEntryThatHasOnlyAPicture)
        {
            // humanRace() has the picture of the skin in the fourth entry, none in the first
            ESM4::Race race = humanRace();
            FalloutNpcParts parts = falloutNpcParts(race, false, nullptr, {}, {});
            ASSERT_FALSE(parts.mParts.empty());
            EXPECT_EQ(parts.mParts.front().mKind, FalloutPartKind::Body);
            EXPECT_EQ(parts.mParts.front().mTexture, "textures/male/skin.dds");
            parts = falloutNpcParts(race, true, nullptr, {}, {});
            EXPECT_EQ(parts.mParts.front().mTexture, "textures/female/skin.dds");

            // one that names a picture on the upper body itself keeps it
            race.mBodyPartsMale[0].texture = "Characters\\Male\\UpperBodyMale.dds";
            parts = falloutNpcParts(race, false, nullptr, {}, {});
            EXPECT_EQ(parts.mParts.front().mTexture, "textures/Characters/Male/UpperBodyMale.dds");
            // and the hands do not take the picture of the fourth entry
            EXPECT_EQ(parts.mParts[1].mTexture, "");
        }

        TEST(OFClassNpcPartsTest, theUpperBodyOfTheRaceIsTheBodyAndTheTextureOfTheBodyAloneIsNotAPart)
        {
            const ESM4::Race race = humanRace();
            const FalloutNpcParts parts = falloutNpcParts(race, false, nullptr, {}, {});
            ASSERT_FALSE(parts.mParts.empty());
            EXPECT_EQ(parts.mParts.front().mKind, FalloutPartKind::Body);
            EXPECT_EQ(std::count_if(parts.mParts.begin(), parts.mParts.end(),
                          [](const FalloutNpcPart& part) { return part.mModel.empty(); }),
                0);
        }

        TEST(OFClassNpcPartsTest, aHatPutsTheHairUnderItAndAHeadbandDoesNot)
        {
            const ESM4::Race race = humanRace();
            const ESM4::Hair hair = hairOf("hair\\bob.nif");
            const ESM4::Armor cap = armorOf(ESM4::Armor::FO3_Hat | ESM4::Armor::FO3_Headband, "suit\\cap.nif");
            const ESM4::Armor band = armorOf(ESM4::Armor::FO3_Headband, "suit\\band.nif");
            const ESM4::Armor glasses = armorOf(ESM4::Armor::FO3_EyeGlasses, "suit\\glasses.nif");
            const ESM4::Armor helmet = armorOf(ESM4::Armor::FO3_Hat | ESM4::Armor::FO3_Hair, "suit\\helmet.nif");

            EXPECT_FALSE(falloutNpcParts(race, false, &hair, {}, {}).mHatOn);
            EXPECT_FALSE(falloutNpcParts(race, false, &hair, {}, { &glasses }).mHatOn);
            // a cap that leaves the hair shows the hair that fits under it
            const FalloutNpcParts underCap = falloutNpcParts(race, false, &hair, {}, { &cap });
            EXPECT_TRUE(underCap.mHatOn);
            EXPECT_EQ(std::count_if(underCap.mParts.begin(), underCap.mParts.end(),
                          [](const FalloutNpcPart& part) { return part.mKind == FalloutPartKind::Hair; }),
                1);
            EXPECT_FALSE(falloutNpcParts(race, false, &hair, {}, { &band }).mHatOn);
            // one that covers the hair too shows the hair under it all the same, when the hair has one (NV 0x6064BA)
            const FalloutNpcParts underHelmet = falloutNpcParts(race, false, &hair, {}, { &helmet });
            EXPECT_TRUE(underHelmet.mHatOn);
            EXPECT_TRUE(underHelmet.mHairCovered);
            EXPECT_EQ(std::count_if(underHelmet.mParts.begin(), underHelmet.mParts.end(),
                          [](const FalloutNpcPart& part) { return part.mKind == FalloutPartKind::Hair; }),
                1);
        }

        // The head parts of the test: the records by form ID, the way the store has them
        struct HeadPartStore
        {
            std::map<ESM::FormId, ESM4::HeadPart> mParts;
            std::vector<ESM::FormId> mAsked;

            ESM4::HeadPart& add(std::uint32_t id, const char* model, std::vector<std::uint32_t> extra = {})
            {
                ESM4::HeadPart& part = mParts[ESM::FormId::fromUint32(id)];
                part.mModel = model;
                for (const std::uint32_t extraId : extra)
                    part.mExtraParts.push_back(ESM::FormId::fromUint32(extraId));
                return part;
            }

            std::function<const ESM4::HeadPart*(ESM::FormId)> finder()
            {
                return [this](ESM::FormId id) -> const ESM4::HeadPart* {
                    mAsked.push_back(id);
                    const auto found = mParts.find(id);
                    return found == mParts.end() ? nullptr : &found->second;
                };
            }
        };

        std::vector<std::string> modelsOf(const std::vector<const ESM4::HeadPart*>& parts)
        {
            std::vector<std::string> models;
            for (const ESM4::HeadPart* part : parts)
                models.push_back(part->mModel.getOriginal());
            return models;
        }

        TEST(OFClassNpcPartsTest, aHeadPartThatNamesOthersIsFollowedByThemInOrder)
        {
            HeadPartStore store;
            store.add(0x801, "", { 0x802, 0x803 });
            store.add(0x802, "beard\\left.nif");
            store.add(0x803, "beard\\right.nif", { 0x804 });
            store.add(0x804, "beard\\chin.nif");
            store.add(0x805, "brow.nif");
            const auto parts
                = expandHeadParts({ ESM::FormId::fromUint32(0x801), ESM::FormId::fromUint32(0x805) }, store.finder());
            EXPECT_EQ(
                modelsOf(parts), (Models{ "", "beard\\left.nif", "beard\\right.nif", "beard\\chin.nif", "brow.nif" }));

            // the parent has no model, but the parts it names are worn
            const ESM4::Race race{};
            EXPECT_EQ(falloutNpcModels(race, false, nullptr, parts, {}),
                (Models{ "beard\\left.nif", "beard\\right.nif", "beard\\chin.nif", "brow.nif" }));
        }

        TEST(OFClassNpcPartsTest, headPartsThatNameEachOtherOrThemselvesAreListedOnce)
        {
            HeadPartStore store;
            store.add(0x801, "a.nif", { 0x802, 0x801 });
            store.add(0x802, "b.nif", { 0x801 });
            const auto parts
                = expandHeadParts({ ESM::FormId::fromUint32(0x801), ESM::FormId::fromUint32(0x802) }, store.finder());
            EXPECT_EQ(modelsOf(parts), (Models{ "a.nif", "b.nif" }));
        }

        TEST(OFClassNpcPartsTest, aHeadPartThatIsNotThereOrIsNullLeavesOutItsOwnExtraPartsOnly)
        {
            HeadPartStore store;
            store.add(0x802, "b.nif");
            const auto parts = expandHeadParts(
                { ESM::FormId::fromUint32(0x801), ESM::FormId(), ESM::FormId::fromUint32(0x802) }, store.finder());
            EXPECT_EQ(modelsOf(parts), (Models{ "b.nif" }));
            // the unset form ID is not looked up
            EXPECT_EQ(store.mAsked.size(), 2u);
        }
    }
}
