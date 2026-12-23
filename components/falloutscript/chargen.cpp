#include "chargen.hpp"

#include "savestate.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <numeric>

#include "arguments.hpp"
#include "interpreter.hpp"

namespace FalloutScript
{
    namespace
    {
        // The numbers of the attributes as actor values
        constexpr int strength = 5;
        constexpr int perception = 6;
        constexpr int endurance = 7;
        constexpr int charisma = 8;
        constexpr int intelligence = 9;
        constexpr int agility = 10;
        constexpr int luck = 11;

        /// A number that a command asks for (points, skills), within what a screen can show: a value that is huge or
        /// not a number is no more than a thousand
        int countOf(double value)
        {
            constexpr double largest = 1000.0;
            if (!(value > 0.0))
                return 0;
            return static_cast<int>(std::lround(std::min(value, largest)));
        }

        bool isControl(unsigned char c)
        {
            return c < 0x20 || c == 0x7f;
        }

        bool isSpace(unsigned char c)
        {
            return c == ' ' || c == '\t';
        }
    }

    Chargen::Chargen(Game game)
        : mGame(game)
        , mSkills(skillsOf(game))
    {
        mAttributes.fill(5);
    }

    std::vector<ChargenSkill> Chargen::skillsOf(Game game)
    {
        // Skills are the actor values 32 to 45. The one at 33 (Big Guns) and the one at 44 (Survival) are in one game
        // each: Fallout 3 does not use 44, and New Vegas shows 13 skills without Big Guns.
        std::vector<ChargenSkill> skills = {
            { 32, charisma, "AVBarter", "Barter" },
        };
        if (game == Game::Fallout3)
            skills.push_back({ 33, endurance, "AVBigGuns", "Big Guns" });
        skills.push_back({ 34, perception, "AVEnergyWeapons", "Energy Weapons" });
        skills.push_back({ 35, perception, "AVExplosives", "Explosives" });
        skills.push_back({ 36, perception, "AVLockpick", "Lockpick" });
        skills.push_back({ 37, intelligence, "AVMedicine", "Medicine" });
        skills.push_back({ 38, strength, "AVMeleeWeapons", "Melee Weapons" });
        skills.push_back({ 39, intelligence, "AVRepair", "Repair" });
        skills.push_back({ 40, intelligence, "AVScience", "Science" });
        // The record of skill 41 is AVSmallGuns in both games; New Vegas gives it the text "Guns"
        skills.push_back({ 41, agility, "AVSmallGuns", game == Game::Fallout3 ? "Small Guns" : "Guns" });
        skills.push_back({ 42, agility, "AVSneak", "Sneak" });
        skills.push_back({ 43, charisma, "AVSpeech", "Speech" });
        // New Vegas made Survival of the record that was Throwing, so its record is still AVThrowing
        if (game == Game::NewVegas)
            skills.push_back({ 44, endurance, "AVThrowing", "Survival" });
        skills.push_back({ 45, endurance, "AVUnarmed", "Unarmed" });
        return skills;
    }

    void Chargen::clear()
    {
        const std::lock_guard lock(mMutex);
        mInChargen = false;
        mSpecialMade = false;
        mScreens.clear();
        mPointTotal = attributePoints;
        mTagsAllowed = tagLimit;
        mValues.clear();
        mSerial = 0;
        mTagsAtStart.clear();
        mLastAdd = false;
        mLastTagged.clear();
        mLastUntagged.clear();
        mName.clear();
        mFemale.reset();
        mBaseFemale.clear();
        mRace = 0;
        mLook.reset();
        ++mRevision;
        mAttributes.fill(5);
        mTagSlots.clear();
        mTraits.clear();
        mGivenTraits.clear();
    }

    void Chargen::setInChargen(bool inChargen)
    {
        const std::lock_guard lock(mMutex);
        mInChargen = inChargen;
    }

    bool Chargen::inChargen() const
    {
        const std::lock_guard lock(mMutex);
        return mInChargen;
    }

    void Chargen::open(const std::vector<ChargenPage>& pages, const std::vector<double>& values, int menu, int count,
        bool add, bool countsTagged)
    {
        const std::lock_guard lock(mMutex);
        const bool wasOpen = !mScreens.empty();
        for (const ChargenPage page : pages)
        {
            // A game without traits has no screen for them
            if (page == ChargenPage::Traits && mGame != Game::NewVegas)
                continue;
            mScreens.push_back({ page, menu, count, add, countsTagged, values });
        }
        if (!wasOpen && !mScreens.empty())
        {
            ++mSerial;
            activate();
        }
    }

    void Chargen::activate()
    {
        if (mScreens.empty())
            return;
        const Screen& screen = mScreens.front();
        mValues = screen.mValues;
        if (screen.mPage == ChargenPage::Special)
        {
            const int sum = attributeSum();
            const int total = screen.mCount <= 0 ? attributePoints : screen.mAdd ? sum + screen.mCount : screen.mCount;
            // The book keeps its number as it is, the total of the seven (FalloutNV.exe 0x7C608F, 0x794D80)
            mPointTotal = screen.mMenu == ChargenMenu::specialBookMenu
                ? screen.mCount
                : std::clamp(total, attributeCount * minimumAttribute, attributeCount * maximumAttribute);
        }
        else if (screen.mPage == ChargenPage::Skills)
        {
            // SetTagSkills with a second number other than 1 does not count the tags the player has against the
            // number (0x5D73A1-0x5D73B4 flag k == 1; 0x753CD9-0x753CED); the menu commands always count them
            const int allowed = screen.mCount <= 0     ? tagLimit
                : screen.mAdd || !screen.mCountsTagged ? taggedCount() + screen.mCount
                                                       : screen.mCount;
            mTagsAllowed = std::clamp(allowed, 0, static_cast<int>(mSkills.size()));
            mTagsAtStart = tagsLocked();
        }
    }

    int Chargen::attributeSum() const
    {
        return std::accumulate(mAttributes.begin(), mAttributes.end(), 0);
    }

    int Chargen::taggedCount() const
    {
        return static_cast<int>(tagsLocked().size());
    }

    int Chargen::menu() const
    {
        const std::lock_guard lock(mMutex);
        return mScreens.empty() ? 0 : mScreens.front().mMenu;
    }

    std::optional<ChargenPage> Chargen::page() const
    {
        const std::lock_guard lock(mMutex);
        if (mScreens.empty())
            return std::nullopt;
        return mScreens.front().mPage;
    }

    std::vector<double> Chargen::values() const
    {
        const std::lock_guard lock(mMutex);
        return mValues;
    }

    std::uint32_t Chargen::serial() const
    {
        const std::lock_guard lock(mMutex);
        return mSerial;
    }

    std::optional<ChargenPage> Chargen::finishPage()
    {
        const std::lock_guard lock(mMutex);
        if (mScreens.empty())
            return std::nullopt;
        const Screen screen = mScreens.front();
        const ChargenPage done = screen.mPage;
        // More points given than the screen has: the player takes some back before going on. The book goes on only
        // when the seven add up to its number (0x7C65B6)
        if (done == ChargenPage::Special
            && (screen.mMenu == ChargenMenu::specialBookMenu ? attributeSum() != mPointTotal
                                                             : attributeSum() > mPointTotal))
            return std::nullopt;
        mLastAdd = screen.mAdd;
        mLastTagged.clear();
        mLastUntagged.clear();
        if (done == ChargenPage::Skills)
        {
            const std::vector<int> now = tagsLocked();
            std::set_difference(
                now.begin(), now.end(), mTagsAtStart.begin(), mTagsAtStart.end(), std::back_inserter(mLastTagged));
            std::set_difference(
                mTagsAtStart.begin(), mTagsAtStart.end(), now.begin(), now.end(), std::back_inserter(mLastUntagged));
        }
        mScreens.pop_front();
        if (done == ChargenPage::Special)
            mSpecialMade = true;
        if (!mScreens.empty())
        {
            ++mSerial;
            activate();
        }
        return done;
    }

    bool Chargen::lastFinishAdded() const
    {
        const std::lock_guard lock(mMutex);
        return mLastAdd;
    }

    std::vector<int> Chargen::lastTagged() const
    {
        const std::lock_guard lock(mMutex);
        return mLastTagged;
    }

    std::vector<int> Chargen::lastUntagged() const
    {
        const std::lock_guard lock(mMutex);
        return mLastUntagged;
    }

    bool Chargen::specialMade() const
    {
        const std::lock_guard lock(mMutex);
        return mSpecialMade;
    }

    bool Chargen::menuOpen() const
    {
        const std::lock_guard lock(mMutex);
        return !mScreens.empty();
    }

    std::string Chargen::setName(std::string_view name)
    {
        std::string cleaned;
        cleaned.reserve(name.size());
        for (const char c : name)
            if (!isControl(static_cast<unsigned char>(c)))
                cleaned += c;
        const auto first = std::find_if(cleaned.begin(), cleaned.end(), [](char c) { return !isSpace(c); });
        cleaned.erase(cleaned.begin(), first);
        while (!cleaned.empty() && isSpace(static_cast<unsigned char>(cleaned.back())))
            cleaned.pop_back();
        if (cleaned.size() > nameLimit)
        {
            // Not in the middle of a character of UTF-8 (a byte that continues one starts with the bits 10)
            std::size_t cut = nameLimit;
            while (cut > 0 && (static_cast<unsigned char>(cleaned[cut]) & 0xC0) == 0x80)
                --cut;
            cleaned.resize(cut);
            while (!cleaned.empty() && isSpace(static_cast<unsigned char>(cleaned.back())))
                cleaned.pop_back();
        }
        const std::lock_guard lock(mMutex);
        mName = cleaned;
        return cleaned;
    }

    std::string Chargen::name() const
    {
        const std::lock_guard lock(mMutex);
        return mName;
    }

    void Chargen::setBaseFemale(FormId base, bool female)
    {
        const std::lock_guard lock(mMutex);
        mBaseFemale[base] = female;
    }

    std::optional<bool> Chargen::baseFemale(FormId base) const
    {
        const std::lock_guard lock(mMutex);
        const auto found = mBaseFemale.find(base);
        return found != mBaseFemale.end() ? std::optional<bool>(found->second) : std::nullopt;
    }

    void Chargen::setFemale(bool female)
    {
        const std::lock_guard lock(mMutex);
        mFemale = female;
        if (mLook)
            mLook->mFemale = female;
        ++mRevision;
    }

    std::optional<bool> Chargen::female() const
    {
        const std::lock_guard lock(mMutex);
        return mFemale;
    }

    void Chargen::setRace(FormId race)
    {
        const std::lock_guard lock(mMutex);
        mRace = race;
        if (mLook)
            mLook->mRace = race;
        mLostForms &= ~1u;
        ++mRevision;
    }

    FormId Chargen::race() const
    {
        const std::lock_guard lock(mMutex);
        return mRace;
    }

    void Chargen::setLook(const FaceLook& look)
    {
        const std::lock_guard lock(mMutex);
        mLook = look;
        mLostForms = 0;
        mFemale = look.mFemale;
        if (look.mRace != 0)
            mRace = look.mRace;
        ++mRevision;
    }

    std::uint32_t Chargen::revision() const
    {
        const std::lock_guard lock(mMutex);
        return mRevision;
    }

    std::optional<FaceLook> Chargen::look() const
    {
        const std::lock_guard lock(mMutex);
        return mLook;
    }

    bool Chargen::hasLostForms() const
    {
        const std::lock_guard lock(mMutex);
        return mLook && mLostForms != 0;
    }

    void Chargen::resolveLostForms(const FaceLook& record)
    {
        const std::lock_guard lock(mMutex);
        if (mLook)
        {
            if ((mLostForms & 1u) != 0)
                mLook->mRace = record.mRace;
            if ((mLostForms & 2u) != 0)
                mLook->mHair = record.mHair;
            if ((mLostForms & 4u) != 0)
                mLook->mEyes = record.mEyes;
        }
        mLostForms = 0;
        ++mRevision;
    }

    int Chargen::attribute(int number) const
    {
        if (number < firstAttribute || number >= firstAttribute + attributeCount)
            return 0;
        const std::lock_guard lock(mMutex);
        return mAttributes[static_cast<std::size_t>(number - firstAttribute)];
    }

    void Chargen::setAttributes(const std::array<int, attributeCount>& values)
    {
        const std::lock_guard lock(mMutex);
        for (std::size_t i = 0; i < values.size(); ++i)
            mAttributes[i] = std::clamp(values[i], minimumAttribute, maximumAttribute);
        // A screen that gives out points on top of what the attributes are when it opens counts them from here
        if (!mScreens.empty() && mScreens.front().mPage == ChargenPage::Special)
            activate();
    }

    int Chargen::pointsLeft() const
    {
        const std::lock_guard lock(mMutex);
        return mPointTotal - attributeSum();
    }

    int Chargen::pointTotal() const
    {
        const std::lock_guard lock(mMutex);
        return mPointTotal;
    }

    bool Chargen::adjustAttribute(int number, int delta)
    {
        if (number < firstAttribute || number >= firstAttribute + attributeCount)
            return false;
        const std::lock_guard lock(mMutex);
        int& value = mAttributes[static_cast<std::size_t>(number - firstAttribute)];
        // A change that is out of the whole range is no change (and adding it could overflow)
        if (delta < minimumAttribute - maximumAttribute || delta > maximumAttribute - minimumAttribute)
            return false;
        const int wanted = value + delta;
        if (wanted < minimumAttribute || wanted > maximumAttribute)
            return false;
        // Taking points back is always allowed; giving them needs them to be left
        const int left = mPointTotal - attributeSum();
        if (delta > 0 && delta > left)
            return false;
        value = wanted;
        return true;
    }

    bool Chargen::isSkill(int number) const
    {
        return std::any_of(
            mSkills.begin(), mSkills.end(), [number](const ChargenSkill& s) { return s.mNumber == number; });
    }

    int Chargen::skillValue(int skill) const
    {
        const auto found = std::find_if(
            mSkills.begin(), mSkills.end(), [skill](const ChargenSkill& s) { return s.mNumber == skill; });
        if (found == mSkills.end())
            return 0;
        const std::lock_guard lock(mMutex);
        const int governing = mAttributes[static_cast<std::size_t>(found->mAttribute - firstAttribute)];
        const int lucky = mAttributes[static_cast<std::size_t>(luck - firstAttribute)];
        const bool isTagged = std::find(mTagSlots.begin(), mTagSlots.end(), skill) != mTagSlots.end();
        // Half the luck rounded up (FalloutNV.exe 0x643C6C ceil): Luck 5 gives 3, so all-5 untagged skills are 15
        return skillBase + 2 * governing + (lucky + 1) / 2 + (isTagged ? tagBonus : 0);
    }

    bool Chargen::tagged(int skill) const
    {
        const std::lock_guard lock(mMutex);
        return skill != 0 && std::find(mTagSlots.begin(), mTagSlots.end(), skill) != mTagSlots.end();
    }

    std::vector<int> Chargen::tags() const
    {
        const std::lock_guard lock(mMutex);
        return tagsLocked();
    }

    std::vector<int> Chargen::tagsLocked() const
    {
        std::vector<int> result;
        for (const int skill : mTagSlots)
            if (skill != 0)
                result.push_back(skill);
        // A skill can be in two places (SetPlayerTagSkill does not clear the others); it is one tag
        std::sort(result.begin(), result.end());
        result.erase(std::unique(result.begin(), result.end()), result.end());
        return result;
    }

    void Chargen::setTags(const std::vector<int>& skills)
    {
        const std::lock_guard lock(mMutex);
        mTagSlots.clear();
        for (const int skill : skills)
        {
            if (static_cast<int>(mTagSlots.size()) >= mTagsAllowed)
                break;
            if (isSkill(skill) && std::find(mTagSlots.begin(), mTagSlots.end(), skill) == mTagSlots.end())
                mTagSlots.push_back(skill);
        }
    }

    int Chargen::tagsAllowed() const
    {
        const std::lock_guard lock(mMutex);
        return mTagsAllowed;
    }

    bool Chargen::toggleTag(int skill)
    {
        if (!isSkill(skill))
            return false;
        const std::lock_guard lock(mMutex);
        const auto found = std::find(mTagSlots.begin(), mTagSlots.end(), skill);
        if (found != mTagSlots.end())
        {
            std::replace(mTagSlots.begin(), mTagSlots.end(), skill, 0);
            return true;
        }
        if (taggedCount() >= mTagsAllowed)
            return false;
        const auto free = std::find(mTagSlots.begin(), mTagSlots.end(), 0);
        if (free != mTagSlots.end())
            *free = skill;
        else
            mTagSlots.push_back(skill);
        return true;
    }

    bool Chargen::setTagSlot(int slot, int skill)
    {
        // The class has four places (FalloutNV.exe 0x5D962E-0x5D9639); the skill is written with no test of the other
        // places (0x5F6EA9)
        constexpr int slotLimit = 4;
        if (slot < 0 || slot >= slotLimit || !isSkill(skill))
            return false;
        const std::lock_guard lock(mMutex);
        if (mTagSlots.size() <= static_cast<std::size_t>(slot))
            mTagSlots.resize(static_cast<std::size_t>(slot) + 1, 0);
        mTagSlots[static_cast<std::size_t>(slot)] = skill;
        return true;
    }

    void Chargen::setClassTags(const std::array<std::int32_t, 4>& places)
    {
        const std::lock_guard lock(mMutex);
        mTagSlots.clear();
        for (const std::int32_t skill : places)
            mTagSlots.push_back(isSkill(skill) ? skill : 0);
    }

    bool Chargen::hasTrait(FormId trait) const
    {
        const std::lock_guard lock(mMutex);
        return std::find(mTraits.begin(), mTraits.end(), trait) != mTraits.end();
    }

    std::vector<FormId> Chargen::traits() const
    {
        const std::lock_guard lock(mMutex);
        return mTraits;
    }

    void Chargen::setTraits(const std::vector<FormId>& traits)
    {
        const std::lock_guard lock(mMutex);
        mTraits.clear();
        for (const FormId trait : traits)
        {
            if (mTraits.size() >= static_cast<std::size_t>(traitLimit))
                break;
            if (trait != 0 && std::find(mTraits.begin(), mTraits.end(), trait) == mTraits.end())
                mTraits.push_back(trait);
        }
    }

    bool Chargen::toggleTrait(FormId trait)
    {
        if (trait == 0)
            return false;
        const std::lock_guard lock(mMutex);
        const auto found = std::find(mTraits.begin(), mTraits.end(), trait);
        if (found != mTraits.end())
        {
            mTraits.erase(found);
            return true;
        }
        if (mTraits.size() >= static_cast<std::size_t>(traitLimit))
            return false;
        mTraits.push_back(trait);
        return true;
    }

    std::vector<FormId> Chargen::givenTraits() const
    {
        const std::lock_guard lock(mMutex);
        return mGivenTraits;
    }

    void Chargen::setGivenTraits(std::vector<FormId> traits)
    {
        const std::lock_guard lock(mMutex);
        mGivenTraits = std::move(traits);
    }

    void Chargen::write(SaveWriter& out) const
    {
        const std::lock_guard lock(mMutex);
        out.boolean(mFemale.has_value());
        out.boolean(mFemale.value_or(false));
        out.form(mRace);
        out.boolean(mLook.has_value());
        if (mLook)
            writeLook(*mLook, out);
        // Version 2: the name the player typed, which the text of messages and lines puts in for &PCName;
        out.string(mName);
        // Version 3: the sex that SexChange gave the bases of other characters
        out.count(mBaseFemale.size());
        for (const auto& [base, female] : mBaseFemale)
        {
            out.form(base);
            out.boolean(female);
        }
    }

    void Chargen::writeLook(const FaceLook& look, SaveWriter& out)
    {
        out.form(look.mRace);
        out.boolean(look.mFemale);
        out.form(look.mHair);
        out.f32(look.mHairLength);
        out.form(look.mEyes);
        for (const std::uint8_t channel : look.mHairColour)
            out.u8(channel);
        out.count(look.mHeadParts.size());
        for (const FormId part : look.mHeadParts)
            out.form(part);
        for (const std::vector<float>* numbers : { &look.mShape, &look.mAsymmetric, &look.mTone })
        {
            out.count(numbers->size());
            for (const float number : *numbers)
                out.f32(number);
        }
    }

    void Chargen::read(SaveReader& in, std::uint32_t version)
    {
        std::optional<bool> female;
        const bool hasFemale = in.boolean();
        const bool femaleValue = in.boolean();
        if (hasFemale)
            female = femaleValue;
        // A form of a plugin that is not loaded any more is none, and the look marks it as lost: the record's own race, hair
        // or eyes show again (resolveLostForms)
        const FormId race = in.form().value_or(0);
        std::optional<FaceLook> look;
        unsigned lost = 0;
        if (in.boolean())
        {
            FaceLook read;
            // A form that has no plugin any more is marked as lost; the null form is a look without one, on purpose
            const auto lookForm = [&in, &lost](unsigned flag) {
                const std::optional<FormId> form = in.form();
                if (!form)
                    lost |= flag;
                return form.value_or(0);
            };
            read.mRace = lookForm(1);
            read.mFemale = in.boolean();
            read.mHair = lookForm(2);
            read.mHairLength = in.f32();
            read.mEyes = lookForm(4);
            for (std::uint8_t& channel : read.mHairColour)
                channel = in.u8();
            const std::size_t parts = in.count(4);
            for (std::size_t i = 0; i < parts; ++i)
                if (const std::optional<FormId> part = in.form(); part && *part != 0)
                    read.mHeadParts.push_back(*part);
            // The numbers of the face are as many as the face has; what a save has beyond is not kept
            const std::array<std::pair<std::vector<float>*, std::size_t>, 3> lists = { {
                { &read.mShape, static_cast<std::size_t>(FaceLook::shapeCount) },
                { &read.mAsymmetric, static_cast<std::size_t>(FaceLook::asymmetricCount) },
                { &read.mTone, static_cast<std::size_t>(FaceLook::toneCount) },
            } };
            for (const auto& [numbers, size] : lists)
            {
                const std::size_t saved = in.count(4);
                numbers->assign(size, 0.f);
                for (std::size_t i = 0; i < saved; ++i)
                {
                    const float number = in.f32();
                    if (i < size)
                        (*numbers)[i] = number;
                }
            }
            look = std::move(read);
        }
        // A save of before version 2 has no name: the game loads with none, as it did
        std::string name;
        if (version >= 2)
            name = in.string();
        std::map<FormId, bool> baseFemale;
        if (version >= 3)
        {
            const std::size_t count = in.count(5);
            for (std::size_t i = 0; i < count; ++i)
            {
                const std::optional<FormId> base = in.form();
                const bool female = in.boolean();
                // (a base of a plugin that is not loaded any more is gone with it)
                if (base)
                    baseFemale[*base] = female;
            }
        }
        const std::lock_guard lock(mMutex);
        mFemale = female;
        mRace = race;
        mLook = std::move(look);
        mLostForms = lost;
        mName = std::move(name);
        mBaseFemale = std::move(baseFemale);
        ++mRevision;
    }

    void addChargenCommands(Interpreter& interpreter, Chargen& chargen, std::function<void()> opened,
        CharacterBaseOf characterBase, std::function<void(FormId reference, bool newFace)> sexChanged)
    {
        using namespace ChargenMenu;

        // What a command opens: the screens, the number of the menu, and whether its first argument is a count that the
        // screen gives out (a count of 0 or less opens nothing, unless the screen has a default) and adds to what the
        // character has
        struct Menu
        {
            std::vector<ChargenPage> mPages;
            int mNumber = 0;
            bool mCounted = false;
            bool mNeedsCount = false;
            bool mAdd = false;
        };
        const auto open = [&chargen, opened](const Menu& menu) {
            return [&chargen, opened, menu](CallContext& call) {
                std::vector<double> values;
                for (const Value& argument : call.mArguments)
                    values.push_back(argument.mNumber);
                const int count = menu.mCounted && !values.empty() ? countOf(values[0]) : 0;
                if (menu.mNeedsCount && count <= 0)
                    return 0.0;
                // The flag k is an integer parameter (0x5D73A1): 1.5 is 1
                const bool countsTagged = values.size() < 2 || intArgument(call, 1) == 1;
                chargen.open(menu.mPages, values, menu.mNumber, count, menu.mAdd, countsTagged);
                if (opened)
                    opened();
                return 0.0;
            };
        };

        // The scripts of the games ask for the name with GetPlayerName, after ShowRaceMenu in the same script; the menu
        // for the name is the same
        interpreter.setHandler("GetPlayerName", open({ { ChargenPage::Name }, textEditMenu }));
        interpreter.setHandler("ShowNameMenu", open({ { ChargenPage::Name }, textEditMenu }));
        interpreter.setHandler("ShowRaceMenu", open({ { ChargenPage::Race }, raceSexMenu }));
        // The barber and the plastic surgeon are the same menu in two other modes (2 and 3: the screen starts on the hair
        // or the face, and the race and sex are not changed; no cost, which the scripts of the games see to): the
        // mode is the screen's one value (FalloutNV.exe 0x705870, Mac round 12AY R2 D)
        const auto lookMenu = [&chargen, opened](double mode) {
            return [&chargen, opened, mode](CallContext&) {
                chargen.open({ ChargenPage::Race }, { mode }, raceSexMenu);
                if (opened)
                    opened();
                return 0.0;
            };
        };
        interpreter.setHandler("ShowBarberMenu", lookMenu(raceSexBarber));
        interpreter.setHandler("ShowPlasticSurgeonMenu", lookMenu(raceSexSurgeon));
        // The Gene Projector of Tale of Two Wastelands is the menu of the face and the race, called where Fallout 3
        // calls ShowRaceMenu (its own interface is the extender's, so this is the menu the engine has)
        interpreter.setHandler("TTW_ShowGeneProjector", open({ { ChargenPage::Race }, raceSexMenu }));
        // The scripts of the games give the book and the vigor tester 40 points, and SetSPECIALPoints too
        const Menu book{ { ChargenPage::Special }, specialBookMenu, true };
        const Menu tester{ { ChargenPage::Special }, loveTesterMenu, true };
        // Without a number the book and the tester have 35 points (FalloutNV.exe 0x7C5FB3 and 0x7915E3; Fallout3.exe
        // 0x679590): the parser fails for a command without parameters (0x5ACCB9) and the exec takes its default
        const auto defaultPoints = [&chargen, opened](const Menu& menu) {
            return [&chargen, opened, menu](CallContext&) {
                constexpr int points = 35;
                chargen.open(menu.mPages, { points }, menu.mNumber, points, menu.mAdd);
                if (opened)
                    opened();
                return 0.0;
            };
        };
        interpreter.setHandler("ShowSPECIALBookMenu", defaultPoints(book));
        interpreter.setHandler("ShowSPECIALBookMenuParams", open(book));
        interpreter.setHandler("ShowLoveTesterMenu", defaultPoints(tester));
        interpreter.setHandler("ShowLoveTesterMenuParams", open(tester));
        // These four are what the scripts of the games use to give out the points of SPECIAL and to pick the tags,
        // when the player makes the character and again with each perk that gives a point or a tag
        interpreter.setHandler("SetSPECIALPoints", open({ { ChargenPage::Special }, chargenMenu, true, true }));
        interpreter.setHandler("AddSPECIALPoints", open({ { ChargenPage::Special }, chargenMenu, true, true, true }));
        interpreter.setHandler("SetTagSkills", open({ { ChargenPage::Skills }, chargenMenu, true, true }));
        interpreter.setHandler("AddTagSkills", open({ { ChargenPage::Skills }, chargenMenu, true, true, true }));
        // The menu with the numbers: the first number is the points of SPECIAL, and when there are none the third is
        // the skills to tag; with none the games open nothing. No script of the games calls these. ModValues adds to
        // what the player has (0x7062A0 with add 1, 0x5D7252/0x5D726C), Params sets (add 0, 0x5D71B5)
        const auto numberedAdding = [&chargen, opened](bool add) {
            return [&chargen, opened, add](CallContext& call) {
                std::vector<double> values;
                for (const Value& argument : call.mArguments)
                    values.push_back(argument.mNumber);
                const auto at
                    = [&values](std::size_t index) { return index < values.size() ? countOf(values[index]) : 0; };
                if (at(0) > 0)
                    chargen.open({ ChargenPage::Special }, values, chargenMenu, at(0), add);
                else if (at(2) > 0)
                    chargen.open({ ChargenPage::Skills }, values, chargenMenu, at(2), add);
                else
                    return 0.0;
                if (opened)
                    opened();
                return 0.0;
            };
        };
        // ShowChargenMenu has no parameter list, so the parser fails and the exec returns false having opened nothing
        // (FalloutNV.exe 0x5D7197, 0x5D71A6)
        interpreter.setHandler("ShowChargenMenu", [](CallContext& call) {
            call.mFailed = true;
            return 0.0;
        });
        interpreter.setHandler("ShowChargenMenuParams", numberedAdding(false));
        interpreter.setHandler("ShowChargenMenuModValues", numberedAdding(true));
        interpreter.setHandler("ShowTraitMenu", open({ { ChargenPage::Traits }, traitMenu }));
        interpreter.setHandler("ShowTraitSelectMenu", open({ { ChargenPage::Traits }, traitSelectMenu }));

        // NV 0x5C65A0: SexChange [sex] [face]. A character changes its base; a creature, another object or no reference
        // changes the player (0x5C6616: vfunc 0x218 is true for a Character and the player only)
        interpreter.setHandler("SexChange", [&chargen, characterBase, sexChanged](CallContext& call) {
            const FormId player = call.mHost.player();
            const auto baseOf = [&characterBase](FormId reference) -> std::optional<CharacterBase> {
                return reference != 0 && characterBase ? characterBase(reference) : std::nullopt;
            };
            FormId target = call.mReference;
            std::optional<CharacterBase> base = baseOf(target);
            if (!base)
            {
                target = player;
                base = baseOf(player);
            }
            if (!base)
                return 0.0;
            // 0x87F4C0: the sex the base has now (the flag 1 of its ACBS, 0x5F0CC0)
            const bool current
                = (target == player ? chargen.female() : chargen.baseFemale(base->mBase)).value_or(base->mFemale);
            // -1 without a number (0x5C65C5); the sex it has already does nothing (0x5C664B)
            const int asked = call.mArguments.empty() ? -1 : intArgument(call, 0);
            if (asked == (current ? 1 : 0))
                return 0.0;
            // 0x5C6699..0x5C66BA: no number turns it over; else only 1 is female
            const bool female = asked == -1 ? !current : asked == 1;
            if (target == player)
                chargen.setFemale(female);
            else
                chargen.setBaseFemale(base->mBase, female);
            // 0x5C66E3 to 0x5C66F6: only the player, and only with a face argument other than 0 (none is 0, 0x5C65CC)
            const bool newFace = target == player && call.mArguments.size() > 1 && intArgument(call, 1) != 0;
            if (sexChanged)
                sexChanged(target, newFace);
            return 0.0;
        });
        // The tests of the games fill the places of the tags one after the other, and the screen of the skills starts
        // from them
        // Missing feature: the places start from the tags of the player's class record (CLAS DATA 0..15), which the
        // engine does not read; they start empty. The result is not written (0x5D9658)
        interpreter.setHandler("SetPlayerTagSkill", [&chargen](CallContext& call) {
            chargen.setTagSlot(intArgument(call, 1), intArgument(call, 0));
            return 0.0;
        });
        interpreter.setHandler("IsPlayerTagSkill",
            [&chargen](CallContext& call) { return chargen.tagged(intArgument(call, 0)) ? 1.0 : 0.0; });

        interpreter.setHandler("SetInChargen", [&chargen](CallContext& call) {
            chargen.setInChargen(intArgument(call, 0) != 0);
            return 0.0;
        });
        interpreter.setHandler("GetInCharGen", [&chargen](CallContext&) { return chargen.inChargen() ? 1.0 : 0.0; });
    }
}
