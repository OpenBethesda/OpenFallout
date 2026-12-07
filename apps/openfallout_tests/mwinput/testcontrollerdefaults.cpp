#include "apps/openfallout/mwinput/actions.hpp"
#include "apps/openfallout/mwinput/controllerdefaults.hpp"

#include <SDL_gamecontroller.h>

#include <gtest/gtest.h>

namespace
{
    using namespace OFInput;
    using SDLUtil::DesktopPlatform;

    TEST(OFInputControllerDefaultsTest, onTheMacTheHomeButtonIsBoundToNothing)
    {
        // The Home (Guide) button opens the system's game overlay on macOS
        for (const auto& [action, button] : defaultControllerButtons(DesktopPlatform::Mac))
            EXPECT_NE(button, SDL_CONTROLLER_BUTTON_GUIDE) << "action " << action;
        EXPECT_EQ(defaultControllerButtons(DesktopPlatform::Mac).count(A_QuickSave), 0u);
    }

    TEST(OFInputControllerDefaultsTest, elsewhereTheHomeButtonQuickSavesAsBefore)
    {
        const std::map<int, int> buttons = defaultControllerButtons(DesktopPlatform::Other);
        ASSERT_EQ(buttons.count(A_QuickSave), 1u);
        EXPECT_EQ(buttons.at(A_QuickSave), SDL_CONTROLLER_BUTTON_GUIDE);
    }

    TEST(OFInputControllerDefaultsTest, theOtherButtonsAreTheSameEverywhere)
    {
        std::map<int, int> mac = defaultControllerButtons(DesktopPlatform::Mac);
        std::map<int, int> other = defaultControllerButtons(DesktopPlatform::Other);
        other.erase(A_QuickSave);
        EXPECT_EQ(mac, other);
        EXPECT_EQ(mac.at(A_Activate), SDL_CONTROLLER_BUTTON_A);
        EXPECT_EQ(mac.at(A_GameMenu), SDL_CONTROLLER_BUTTON_START);
    }

    TEST(OFInputControllerDefaultsTest, theWorldButtonsAreThoseOfTheGamesPadTable)
    {
        // FalloutNV.exe 0xA24E65 and 0xA24E6F
        const std::map<int, int> buttons = defaultControllerButtons(DesktopPlatform::Mac);
        EXPECT_EQ(buttons.at(A_Grab), SDL_CONTROLLER_BUTTON_RIGHTSTICK);
        EXPECT_EQ(buttons.at(A_TogglePOV), SDL_CONTROLLER_BUTTON_LEFTSHOULDER);
        EXPECT_EQ(buttons.at(A_Rest), SDL_CONTROLLER_BUTTON_BACK);
        // The right bumper is left to V.A.T.S. (0xA24E97)
        for (const auto& [action, button] : buttons)
            if (action != A_Grab && action != A_TogglePOV)
                EXPECT_TRUE(button != SDL_CONTROLLER_BUTTON_RIGHTSTICK && button != SDL_CONTROLLER_BUTTON_LEFTSHOULDER
                    && button != SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)
                    << "action " << action;
    }

    TEST(OFInputControllerDefaultsTest, onTheMacTheHomeButtonIsNotTheGames)
    {
        EXPECT_FALSE(isGameControllerButton(SDL_CONTROLLER_BUTTON_GUIDE, DesktopPlatform::Mac));
        EXPECT_TRUE(isGameControllerButton(SDL_CONTROLLER_BUTTON_A, DesktopPlatform::Mac));
        EXPECT_TRUE(isGameControllerButton(SDL_CONTROLLER_BUTTON_START, DesktopPlatform::Mac));
    }

    TEST(OFInputControllerDefaultsTest, elsewhereEveryButtonIsTheGames)
    {
        EXPECT_TRUE(isGameControllerButton(SDL_CONTROLLER_BUTTON_GUIDE, DesktopPlatform::Other));
        EXPECT_TRUE(isGameControllerButton(SDL_CONTROLLER_BUTTON_A, DesktopPlatform::Other));
    }
}
