#include "animgroups.hpp"

#include <algorithm>
#include <cctype>
#include <iterator>

namespace FalloutScript
{
    namespace
    {
        // The tables of the executables of the games (the name of the group is at the index of its number; a group
        // that a script plays has the number of this table, which differs between the games from 97 on)
        constexpr std::string_view sFallout3[] = { "Idle", "DynamicIdle", "SpecialIdle", "Forward", "Backward", "Left",
            "Right", "FastForward", "FastBackward", "FastLeft", "FastRight", "DodgeForward", "DodgeBack", "DodgeLeft",
            "DodgeRight", "TurnLeft", "TurnRight", "Aim", "AimUp", "AimDown", "AimIS", "AimISUp", "AimISDown",
            "Holster", "Equip", "Unequip", "AttackLeft", "AttackLeftUp", "AttackLeftDown", "AttackLeftIS",
            "AttackLeftISUp", "AttackLeftISDown", "AttackRight", "AttackRightUp", "AttackRightDown", "AttackRightIS",
            "AttackRightISUp", "AttackRightISDown", "Attack3", "Attack3Up", "Attack3Down", "Attack3IS", "Attack3ISUp",
            "Attack3ISDown", "Attack4", "Attack4Up", "Attack4Down", "Attack4IS", "Attack4ISUp", "Attack4ISDown",
            "Attack5", "Attack5Up", "Attack5Down", "Attack5IS", "Attack5ISUp", "Attack5ISDown", "Attack6", "Attack6Up",
            "Attack6Down", "Attack6IS", "Attack6ISUp", "Attack6ISDown", "Attack7", "Attack7Up", "Attack7Down",
            "Attack7IS", "Attack7ISUp", "Attack7ISDown", "Attack8", "Attack8Up", "Attack8Down", "Attack8IS",
            "Attack8ISUp", "Attack8ISDown", "AttackLoop", "AttackLoopUp", "AttackLoopDown", "AttackLoopIS",
            "AttackLoopISUp", "AttackLoopISDown", "AttackSpin", "AttackSpinUp", "AttackSpinDown", "AttackSpinIS",
            "AttackSpinISUp", "AttackSpinISDown", "AttackSpin2", "AttackSpin2Up", "AttackSpin2Down", "AttackSpin2IS",
            "AttackSpin2ISUp", "AttackSpin2ISDown", "AttackPower", "AttackForwardPower", "AttackBackPower",
            "AttackLeftPower", "AttackRightPower", "PlaceMine", "PlaceMineUp", "PlaceMineDown", "PlaceMineIS",
            "PlaceMineISUp", "PlaceMineISDown", "PlaceMine2", "PlaceMine2Up", "PlaceMine2Down", "PlaceMine2IS",
            "PlaceMine2ISUp", "PlaceMine2ISDown", "AttackThrow", "AttackThrowUp", "AttackThrowDown", "AttackThrowIS",
            "AttackThrowISUp", "AttackThrowISDown", "AttackThrow2", "AttackThrow2Up", "AttackThrow2Down",
            "AttackThrow2IS", "AttackThrow2ISUp", "AttackThrow2ISDown", "AttackThrow3", "AttackThrow3Up",
            "AttackThrow3Down", "AttackThrow3IS", "AttackThrow3ISUp", "AttackThrow3ISDown", "AttackThrow4",
            "AttackThrow4Up", "AttackThrow4Down", "AttackThrow4IS", "AttackThrow4ISUp", "AttackThrow4ISDown",
            "AttackThrow5", "AttackThrow5Up", "AttackThrow5Down", "AttackThrow5IS", "AttackThrow5ISUp",
            "AttackThrow5ISDown", "BlockIdle", "BlockHit", "Recoil", "ReloadA", "ReloadB", "ReloadC", "ReloadD",
            "ReloadE", "ReloadF", "ReloadG", "ReloadH", "ReloadI", "ReloadJ", "ReloadK", "JamA", "JamB", "JamC", "JamD",
            "JamE", "JamF", "JamG", "JamH", "JamI", "JamJ", "JamK", "Stagger", "Death", "Talking", "PipBoy",
            "JumpStart", "JumpLoop", "JumpLand", "HandGrip1", "HandGrip2", "HandGrip3", "JumpLoopForward",
            "JumpLoopBackward", "JumpLoopLeft", "JumpLoopRight", "PipBoyChild", "JumpLandForward", "JumpLandBackward",
            "JumpLandLeft", "JumpLandRight" };

        constexpr std::string_view sNewVegas[] = { "Idle", "DynamicIdle", "SpecialIdle", "Forward", "Backward", "Left",
            "Right", "FastForward", "FastBackward", "FastLeft", "FastRight", "DodgeForward", "DodgeBack", "DodgeLeft",
            "DodgeRight", "TurnLeft", "TurnRight", "Aim", "AimUp", "AimDown", "AimIS", "AimISUp", "AimISDown",
            "Holster", "Equip", "Unequip", "AttackLeft", "AttackLeftUp", "AttackLeftDown", "AttackLeftIS",
            "AttackLeftISUp", "AttackLeftISDown", "AttackRight", "AttackRightUp", "AttackRightDown", "AttackRightIS",
            "AttackRightISUp", "AttackRightISDown", "Attack3", "Attack3Up", "Attack3Down", "Attack3IS", "Attack3ISUp",
            "Attack3ISDown", "Attack4", "Attack4Up", "Attack4Down", "Attack4IS", "Attack4ISUp", "Attack4ISDown",
            "Attack5", "Attack5Up", "Attack5Down", "Attack5IS", "Attack5ISUp", "Attack5ISDown", "Attack6", "Attack6Up",
            "Attack6Down", "Attack6IS", "Attack6ISUp", "Attack6ISDown", "Attack7", "Attack7Up", "Attack7Down",
            "Attack7IS", "Attack7ISUp", "Attack7ISDown", "Attack8", "Attack8Up", "Attack8Down", "Attack8IS",
            "Attack8ISUp", "Attack8ISDown", "AttackLoop", "AttackLoopUp", "AttackLoopDown", "AttackLoopIS",
            "AttackLoopISUp", "AttackLoopISDown", "AttackSpin", "AttackSpinUp", "AttackSpinDown", "AttackSpinIS",
            "AttackSpinISUp", "AttackSpinISDown", "AttackSpin2", "AttackSpin2Up", "AttackSpin2Down", "AttackSpin2IS",
            "AttackSpin2ISUp", "AttackSpin2ISDown", "AttackPower", "AttackForwardPower", "AttackBackPower",
            "AttackLeftPower", "AttackRightPower", "AttackCustom1Power", "AttackCustom2Power", "AttackCustom3Power",
            "AttackCustom4Power", "AttackCustom5Power", "PlaceMine", "PlaceMineUp", "PlaceMineDown", "PlaceMineIS",
            "PlaceMineISUp", "PlaceMineISDown", "PlaceMine2", "PlaceMine2Up", "PlaceMine2Down", "PlaceMine2IS",
            "PlaceMine2ISUp", "PlaceMine2ISDown", "AttackThrow", "AttackThrowUp", "AttackThrowDown", "AttackThrowIS",
            "AttackThrowISUp", "AttackThrowISDown", "AttackThrow2", "AttackThrow2Up", "AttackThrow2Down",
            "AttackThrow2IS", "AttackThrow2ISUp", "AttackThrow2ISDown", "AttackThrow3", "AttackThrow3Up",
            "AttackThrow3Down", "AttackThrow3IS", "AttackThrow3ISUp", "AttackThrow3ISDown", "AttackThrow4",
            "AttackThrow4Up", "AttackThrow4Down", "AttackThrow4IS", "AttackThrow4ISUp", "AttackThrow4ISDown",
            "AttackThrow5", "AttackThrow5Up", "AttackThrow5Down", "AttackThrow5IS", "AttackThrow5ISUp",
            "AttackThrow5ISDown", "Attack9", "Attack9Up", "Attack9Down", "Attack9IS", "Attack9ISUp", "Attack9ISDown",
            "AttackThrow6", "AttackThrow6Up", "AttackThrow6Down", "AttackThrow6IS", "AttackThrow6ISUp",
            "AttackThrow6ISDown", "AttackThrow7", "AttackThrow7Up", "AttackThrow7Down", "AttackThrow7IS",
            "AttackThrow7ISUp", "AttackThrow7ISDown", "AttackThrow8", "AttackThrow8Up", "AttackThrow8Down",
            "AttackThrow8IS", "AttackThrow8ISUp", "AttackThrow8ISDown", "Counter", "stomp", "BlockIdle", "BlockHit",
            "Recoil", "ReloadWStart", "ReloadXStart", "ReloadYStart", "ReloadZStart", "ReloadA", "ReloadB", "ReloadC",
            "ReloadD", "ReloadE", "ReloadF", "ReloadG", "ReloadH", "ReloadI", "ReloadJ", "ReloadK", "ReloadL",
            "ReloadM", "ReloadN", "ReloadO", "ReloadP", "ReloadQ", "ReloadR", "ReloadS", "ReloadW", "ReloadX",
            "ReloadY", "ReloadZ", "JamA", "JamB", "JamC", "JamD", "JamE", "JamF", "JamG", "JamH", "JamI", "JamJ",
            "JamK", "JamL", "JamM", "JamN", "JamO", "JamP", "JamQ", "JamR", "JamS", "JamW", "JamX", "JamY", "JamZ",
            "Stagger", "Death", "Talking", "PipBoy", "JumpStart", "JumpLoop", "JumpLand", "HandGrip1", "HandGrip2",
            "HandGrip3", "HandGrip4", "HandGrip5", "HandGrip6", "JumpLoopForward", "JumpLoopBackward", "JumpLoopLeft",
            "JumpLoopRight", "PipBoyChild", "JumpLandForward", "JumpLandBackward", "JumpLandLeft", "JumpLandRight" };

        template <std::size_t N>
        std::string_view find(const std::string_view (&groups)[N], int number)
        {
            return number >= 0 && static_cast<std::size_t>(number) < N ? groups[number] : std::string_view();
        }

        bool equalIgnoringCase(std::string_view left, std::string_view right)
        {
            return std::equal(left.begin(), left.end(), right.begin(), right.end(), [](char a, char b) {
                return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
            });
        }
    }

    std::string_view animationGroupName(Game game, int number)
    {
        return game == Game::Fallout3 ? find(sFallout3, number) : find(sNewVegas, number);
    }

    bool isGroupVariant(std::string_view group, std::string_view name)
    {
        return group.size() > name.size() + 1 && group[name.size()] == '_'
            && equalIgnoringCase(group.substr(0, name.size()), name);
    }

    bool isPowerActionGroup(std::string_view group)
    {
        // The entries of 0x11977D8 whose +0xC is 6 and +8 is 4
        constexpr std::string_view powerActions[] = { "AttackPower", "AttackForwardPower", "AttackBackPower",
            "AttackLeftPower", "AttackRightPower", "AttackCustom1Power", "AttackCustom2Power", "AttackCustom3Power",
            "AttackCustom4Power", "AttackCustom5Power", "Counter", "stomp" };
        return std::any_of(std::begin(powerActions), std::end(powerActions),
            [&](std::string_view name) { return equalIgnoringCase(group, name) || isGroupVariant(group, name); });
    }
}
