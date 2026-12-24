#ifndef OPENFALLOUT_MWRENDER_FALLOUTANIMATION_H
#define OPENFALLOUT_MWRENDER_FALLOUTANIMATION_H

#include <string>
#include <string_view>
#include <vector>

#include <osg/MatrixTransform>

namespace OFRender
{
    /// The folder with the animation files (.kf) of a character of Fallout 3 or New Vegas: the folder of its skeleton,
    /// with a slash at the end, lower case. The path is one under the virtual file system (`meshes/...`). A path with
    /// no folder gives an empty one.
    std::string falloutAnimationFolder(std::string_view skeleton);

    /// The skeleton of the arms that the player sees in the first person (the games keep it, and the animations of those
    /// arms, in a folder of their own: `_1stperson`). It has no mesh: the hands are put on it by bone name.
    inline constexpr std::string_view sFirstPersonSkeleton = "meshes/characters/_1stperson/skeleton.nif";

    /// The model of a hand, or of the Pip-Boy glove, that the first person sees: the games keep a second file for each,
    /// named like the first with `1st` before the extension (`lefthand.nif` and `lefthand1st.nif`). A model that has the
    /// suffix is given back as it is.
    std::string falloutFirstPersonModel(std::string_view model);

    /// Whether what is in a biped slot is one that the first person sees: 2 to 6, the body, the hands, the weapon and
    /// the Pip-Boy (NV 0x4AC1E0)
    bool falloutIsFirstPersonPart(int slot);

    /// Whether a skinned shape of a worn or bare part is kept, by its name (NV 0x4AD4A0): the first person has no
    /// `UpperBody` shapes, which leaves the arms, and of the shapes with `PipBoyOn` and `PipBoyOff` in their name one
    /// kind is there, as something is in the slot of the Pip-Boy or not
    bool falloutKeepsShape(std::string_view name, bool firstPerson, bool pipBoy);

    /// The animation a character plays when it stands, chosen among the paths of the files in the folder of its
    /// skeleton (lower case, as the virtual file system lists them, files of folders below that one included): the file
    /// `mtidle.kf`, else `locomotion/mtidle.kf` (the standing pose of the people of the games, whose folder has none
    /// of its own), else `idle.kf`, else `h2hidle.kf`, else the first of the files in the folder itself (in the order
    /// of their names) that has `idle` in its name. Empty when there is none.
    std::string chooseFalloutIdle(std::string_view folder, const std::vector<std::string>& files);

    /// The animation files with which a character walks and runs forward
    struct FalloutLocomotion
    {
        std::string mWalk;
        std::string mRun;
    };

    /// The files `mtforward.kf` (walking) and `mtfastforward.kf` (running) among the paths of the files in the folder
    /// of the skeleton of a character (lower case, as the virtual file system lists them, files of folders below that
    /// one included). They are in the folder `locomotion` below that of the skeleton or in one below it: a folder named
    /// for the sex of the character comes first, then `locomotion` itself and the folder of the skeleton (where a
    /// robot, a radroach or a bloatfly has its movements), then any other, except those named for children and for the
    /// hurt, which hold the movements of those. Some creatures name the movements otherwise: when the usual file is not
    /// there, the walk is `mtfoward` (a misspelling in the files of the deathclaw), `forwardwalk`, `forward` or
    /// `h2hforward`, the run `fastforward` or `h2hfastforward`, and when none of those is there, the first file of
    /// `locomotion` whose name has "forward" in it (and "fast" in it for the run, and not "fast", "run" or "sprint" for
    /// the walk). Empty for a file that is not there.
    FalloutLocomotion chooseFalloutLocomotion(
        std::string_view folder, const std::vector<std::string>& files, bool female);

    /// The way a character moves relative to where it faces
    enum class FalloutDirection
    {
        Forward,
        Backward,
        Left,
        Right,
    };

    /// The direction of a movement that goes `forward` units a second ahead of the character (negative: behind it) and
    /// `side` to its right (negative: to its left), from the direction it was moving in: the one with the larger share,
    /// and the one it was in unless the other has clearly more (a character that turns while it walks does not flicker
    /// between two of them).
    FalloutDirection chooseFalloutDirection(float forward, float side, FalloutDirection current);

    /// Whether the folder has the plain file of the way, the one with no weapon's letters (`mtbackward.kf`): what the
    /// executables ask of an actor's animations with the bare group number (NV 0x494710 with 4, 5 and 6)
    bool hasFalloutPlainMove(
        std::string_view folder, FalloutDirection direction, bool female, const std::vector<std::string>& files);

    /// The animation file for one way of moving, among the paths of the files in the folder of the skeleton of a
    /// character (lower case, as the virtual file system lists them, files of folders below that one included). The
    /// games name them by what the character holds, whether it sneaks, whether it runs and which way it goes:
    /// `1hpforward.kf` and `1hpfastleft.kf` for a pistol, `sneakmtforward.kf` for sneaking with whatever is held (a few
    /// types have names of their own, `sneak2hhforward.kf`), `mtbackward.kf` for the hands free. `prefix` is that of
    /// the weapon type (`falloutWeaponPrefix`, empty for no weapon out). A name the files do not have is taken from the
    /// next of: the sneaking one with the weapon's prefix, the sneaking one of `mt`, the one of the weapon, the one of
    /// `mt`; a direction none of those has is the forward one. A file of the folder for the sex of the character comes
    /// before one of the folder `locomotion` or the folder itself, then any other; those named for children and for
    /// the hurt are left out, except when `hurt` asks for the limping files of a character with a crippled leg (the files
    /// `<name>_hurt.kf` of the folder `hurt`: `mtforward_hurt.kf`, `1hpfastleft_hurt.kf`; the games have none for
    /// sneaking), which come before the ordinary ones. Empty when there is none (a creature, whose movements
    /// `chooseFalloutLocomotion` finds).
    std::string chooseFalloutMove(std::string_view folder, std::string_view prefix, bool sneak,
        FalloutDirection direction, bool run, bool female, const std::vector<std::string>& files, bool hurt = false);

    /// What a character does that is not walking: in the air (`JumpLoop`, a jump or a fall) or touching the ground again
    /// (`JumpLand`), or swimming
    enum class FalloutAction
    {
        JumpLoop,
        JumpLand,
        Swim,
        /// Standing and turning to the left or to the right (`mtturnleft.kf`, `1hpturnright.kf`, `sneakmtturnleft.kf`,
        /// `swimmtturnleft.kf`)
        TurnLeft,
        TurnRight,
    };

    /// The animation file for an action, among the files of the folder of the skeleton of a character (as
    /// `chooseFalloutMove`): the games name them `mtjumploopforward.kf`, `1hpjumpland.kf`, `sneakmtjumploopleft.kf`,
    /// `swimmtfastbackward.kf`, `swimmtidle.kf`. A jump or a landing with the character standing still (`still`) takes
    /// the file with no direction in its name, one that goes takes the file of its direction, and each takes the other
    /// when its own is not there; swimming takes `swimmt` with `fast` (when it runs, `run`) and the direction, and
    /// `swimmtidle` when it is `still`. The weapon's prefix, else `mt` (and `sneakmt` for a sneaking character, for
    /// the jumps and turns) come first; a turn in water takes the one of swimming (`swimming`). Empty when there is none.
    std::string chooseFalloutAction(std::string_view folder, std::string_view prefix, bool sneak, FalloutAction action,
        FalloutDirection direction, bool still, bool run, bool female, const std::vector<std::string>& files,
        bool swimming = false);

    /// The animation of a character that stands sneaking: `sneak` and the prefix of the weapon it holds, else
    /// `sneakmtidle.kf` (its folder or `locomotion`). Empty when there is none.
    std::string chooseFalloutSneakIdle(
        std::string_view folder, std::string_view prefix, bool female, const std::vector<std::string>& files);

    enum class FalloutGait
    {
        Idle,
        Walk,
        Run,
    };

    /// What the animations a character has to move with look like
    struct FalloutGaits
    {
        bool mHasWalk = false;
        bool mHasRun = false;
        /// The units a second that the root of the animation travels, 0 when the file does not say
        float mWalkVelocity = 0.f;
        float mRunVelocity = 0.f;
    };

    /// The gait of a character that moves at a speed (units a second), from the gait it is in: it starts to move above
    /// a few units a second and stops below fewer, and runs above the speed half way between those of the animations
    /// (a little more to start, a little less to stop), or above a fixed speed when an animation does not say. A
    /// character that has only one of the two animations moves with that one.
    FalloutGait chooseFalloutGait(float speed, FalloutGait current, const FalloutGaits& gaits);

    /// How fast to play an animation whose root travels at `velocity` units a second so that the feet keep up with a
    /// character that moves at `speed`: the ratio of the two, kept within what looks right, 1 when the animation has no
    /// velocity
    float falloutAnimationSpeed(float speed, float velocity);

    /// The letters in front of the names of the animation files of a weapon, by the animation type of its record
    /// (0 to 10: bare hands, one-handed and two-handed melee, one-handed pistol, two-handed rifle, automatic, handle,
    /// launcher, grenade throw and the two mines, as FalloutNV.exe lists them at 0x11977A8). A negative type is a
    /// character with no weapon, which uses the hands. Empty for a type that is none of those.
    std::string_view falloutWeaponPrefix(int animationType);

    /// What a character does with the weapon in its hands
    enum class FalloutWeaponMove
    {
        /// One attack: the files differ with the type, and a melee weapon takes them in turn (`counter` counts them)
        Attack,
        /// Taking the weapon out
        Equip,
        /// Putting it away
        Unequip,
        /// Holding it ready, in a loop
        Aim,
        /// Reeling from a blow
        Recoil,
    };

    /// The animation file of a character for a move with a weapon, among the paths of the files in the folder of its
    /// skeleton (lower case, as the virtual file system lists them): the file named by the prefix of the weapon type
    /// and the move (`1hpattack3.kf`, `h2hattackleft_a.kf`, `2hrequip.kf`). Guns attack with `attack3` and, when the
    /// files have no such, the next of `attack4` to `attack8`; a melee weapon and bare hands take, in turn, the files
    /// of the left and the right blow (`attackleft_a`, `attackright_a`, then the second variants and those without a
    /// variant); a thrown weapon takes `attackthrow` and its numbered forms. Empty when the files have none.
    std::string chooseFalloutWeaponAnimation(std::string_view folder, int animationType, FalloutWeaponMove move,
        const std::vector<std::string>& files, unsigned counter = 0);

    /// The animation a character holds while it uses a piece of furniture whose marker entry is of the kind (the
    /// position reference byte of the entry in the model of the furniture: 1 and 2 beds, 3 and 4 beds on the floor, 5
    /// and 6 sleeping on the floor, 10 to 14 and 16, 17 and 20 sitting, 15 a stool, 18 restrained, 19 leaning on a
    /// wall), chosen among the paths of the files in the folder of its skeleton (lower case, as the virtual file
    /// system lists them): the loop of the pose that the games keep in the folder `idleanims` (`dynamicidle_sit.kf`,
    /// `dynamicidle_sleep.kf`). The games also play a file to get in and one to get out, chosen among the idles by
    /// their conditions; those are not played. Empty when the kind has no pose or the files do not have it.
    std::string chooseFalloutPose(std::string_view folder, int entryKind, const std::vector<std::string>& files);

    /// Whether a character has to start the pose of the furniture entry it is in (`wantedKind`, 0 when it is in none)
    /// this frame: the entry is not the one whose pose it holds (`heldKind`), or it holds that one and the group of it
    /// (`heldGroup`, empty when the kind has no pose) is no longer among the states of the animation. A group that
    /// plays at the priority of the pose takes it off the states, as the walking and running ones do when the place of
    /// a character that sits changes by a few units (a game loaded, or put on its seat), and nothing started the pose
    /// again: the characters of a loaded game stood in their seats with the idle (found on the Mac, round 10O).
    bool falloutPoseToStart(int wantedKind, int heldKind, bool heldGroupKnown, bool heldGroupPresent);

    /// Takes the height out of the place of a node and keeps the rest of it (the place across the floor and the turn).
    /// The skeleton file of a person has its node "Bip01" at the standing height of the pelvis (67.77), but the
    /// animations of the games put that height on the child "Bip01 NonAccum" and key "Bip01" at 0 (the walking ones do;
    /// the idle and sitting ones leave "Bip01" out), so that a person for whom nothing keys "Bip01" has both and stands
    /// above the floor by the 67.77.
    void lowerToTheFloor(osg::MatrixTransform& node);
}

#endif
