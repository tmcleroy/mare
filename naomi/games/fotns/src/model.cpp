// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Fist of the North Star: the model viewer's facts (runtime/model.h).
//
// A fighter's record has at +0xC4 its animation player (44 bytes): +0 the animation, +8 the data of the command that
// last gave it a picture (its +0x0C: what to do when the frame's time is up, 0 the next), +0x0C the animation's number,
// +0x0E the frame, +0x14 to +0x19 a change waiting (-1: none), +0x1E the game's frames left of this one, +0x24 flags
// (0x8C03321C sets an animation, 0x8C03300C steps it). A character's animations are its bank's, at +0x34 of one of
// the 60-byte records at *(0x8C19EC54) (the one the game finds by character and side): their count (16 bits)
// at +0x10, from +0x40 a pointer each (0: none). An animation has its frames' count at +0x20 and
// from +0x24 a pointer each to the frame's commands; a command is its number and length (16 bits each) and then its
// data, number 50 the picture (its data's +8: the frames it is shown for). Found by watching what writes the player,
// reading those routines, and the dump of a fight.
//
// A frame is shown by setting the player one frame short with a frame's time to go: the game's own step then runs that
// frame's commands.
//
// Some pictures (an intro's, a win's, a special's) are not in memory in a round: the game loads them from the record's
// load list for the animation that begins the move, and drawn without that they are blocks of whatever is there. For an
// animation with such pictures the player is asked for the game's change-with-a-load (0x8C033310) instead. A later part
// of a move has no list and is given the nearest one that has all its pictures (ListFor). And a list's pictures are
// about a frame each in coming from the ROM while the first frame is decompressed at once, so after the first load the
// fighter is shown standing for a few frames and the load is asked again (ShowFrame).
//
// The character select keeps each side's cursor as a number in its record (kSelectRecord) at +0xF8 and +0xFC, in the
// order the list goes; written and then chosen with A, that one is taken (tried). A two-player fight is on player 2's
// character's stage (fotns.h), which is what the Stage row chooses.
#include "../../../machine/naomi.h"
#include "../../../runtime/model.h"
#include "fotns.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <utility>
#include <vector>

namespace naomicomp::fotns {

namespace {
    constexpr const char *kCharacters[] = {"Kenshiro", "Raoh", "Toki", "Jagi", "Shin", "Rei", "Juda", "Thouther", "Heart", "Mamiya"};
    constexpr const char *kStages[] = {"Kenshiro's", "Raoh's", "Toki's", "Jagi's", "Shin's", "Rei's", "Juda's", "Thouther's", "Heart's", "Mamiya's"};

    template<typename T> T Get(Naomi &naomi, uint32_t address) {
        T value;
        memcpy(&value, &naomi.cpu.ram[address & (SH4::kRamSize - 1)], sizeof value);
        return value;
    }
    template<typename T> void Put(Naomi &naomi, uint32_t address, T value) {
        memcpy(&naomi.cpu.ram[address & (SH4::kRamSize - 1)], &value, sizeof value);
    }
    uint32_t Pointer(Naomi &naomi, uint32_t address) {
        const uint32_t p = Get<uint32_t>(naomi, address);
        return (p >> 24) == 0x8C ? p : 0;
    }
    uint32_t Fighter(Naomi &naomi, int side) {
        const uint32_t fight = Pointer(naomi, kFighters);
        return fight ? Pointer(naomi, fight + kFighterTable + 4 * static_cast<uint32_t>(side)) : 0;
    }

    // (the viewer's own presses, the choosing button on both sticks, then choose whatever the cursors are on)
    bool g_newRound = true; // (chosen for since the viewer last began: Begin is also its button)
    void Choose(Naomi &naomi, int character, int stage) {
        g_newRound = true;
        const uint32_t record = Pointer(naomi, kSelectRecord);
        if (record && Get<uint8_t>(naomi, kScene) == kSceneSelect) {
            Put<uint32_t>(naomi, record + kSelectCursor, static_cast<uint32_t>(character));
            Put<uint32_t>(naomi, record + kSelectCursor + 4, static_cast<uint32_t>(stage));
        }
    }
    bool Ready(Naomi &naomi) {
        const uint8_t scene = Get<uint8_t>(naomi, kScene);
        // (10 too: player 2 joining as the viewer's presses have it is a challenger)
        return (IsFight(scene) || scene == kSceneChallenge) && Get<uint8_t>(naomi, kSceneStep) == 5 && Fighter(naomi, 0) && Fighter(naomi, 1);
    }
    void Stand(Naomi &naomi, uint32_t record, float x) {
        Put<float>(naomi, record + kPosX, x);
        Put<float>(naomi, record + kPosXCopy, x);
    }
    void Camera(Naomi &naomi, float middle) {
        const float left = std::clamp(middle - kPictureWidth / 2, 0.0f, kStageWidth - kPictureWidth);
        for (const uint32_t camera : kCameraLefts) {
            Put<float>(naomi, camera, left);
        }
        Put<float>(naomi, kCameraTarget, middle);
    }
    float g_ground = 0; // player 1's y as the viewer began
    int g_primed = -1, g_prime = 0; // the animation a load was made for, and the frames until it is asked again
    void StageOwn(Naomi &naomi);
    void Begin(Naomi &naomi) {
        if (const uint32_t record = Fighter(naomi, 0)) {
            if (!g_ground) { // (also the viewer's button, perhaps in the air)
                g_ground = Get<float>(naomi, record + kPosY);
            }
            Stand(naomi, record, kStageWidth / 2);
            Camera(naomi, kStageWidth / 2);
            g_primed = -1, g_prime = 0; // (another character's, perhaps)
            if (std::exchange(g_newRound, false)) {
                StageOwn(naomi);
            }
        }
    }
    uint32_t g_twoStands = 0; // player 2's standing animation, this round's
    void EndMarked(Naomi &naomi);
    void Keep(Naomi &naomi) {
        const uint32_t one = Fighter(naomi, 0), two = Fighter(naomi, 1), match = Pointer(naomi, kMatch);
        if (!one || !two || !match) {
            return;
        }
        Put<uint32_t>(naomi, match + kClock, kClockFull);
        for (int side = 0; side < 2; side++) {
            if (const uint32_t work = Pointer(naomi, kWorkTable + 4 * static_cast<uint32_t>(side))) {
                Put<uint16_t>(naomi, work + kHealth, kHealthFull);
            }
        }
        // (the second player under the ground, a little to the side: at the same place the game still pushes the two
        // apart, and walks the first into the wall)
        const float x = Get<float>(naomi, one + kPosX);
        Stand(naomi, two, x + (x < kStageWidth / 2 ? kApart : -kApart));
        Put<float>(naomi, two + kPosY, kAway);
        Put<float>(naomi, two + kPosY + 8, kAway);
        // (and standing: some attacks reach it there, and it slid and lay in dust that is drawn on the ground)
        if (const uint32_t player = Pointer(naomi, two + kAnimator)) {
            if (Get<uint16_t>(naomi, player + kAnimatorNumber) == 0) {
                g_twoStands = Get<uint32_t>(naomi, player);
            } else if (g_twoStands) {
                Put<uint32_t>(naomi, player, g_twoStands);
                Put<uint32_t>(naomi, player + kAnimatorData, two + kRecordNothing);
                Put<uint16_t>(naomi, player + kAnimatorNumber, 0);
                Put<uint16_t>(naomi, player + kAnimatorFrame, 0);
                Put<int16_t>(naomi, player + kAnimatorLeft, 100);
            }
        }
        EndMarked(naomi);
    }

    // --- the animations ---
    // Player 1's files: the 60-byte record the game finds by the fighter's character and side
    uint32_t Files(Naomi &naomi) {
        const uint32_t files = Pointer(naomi, kBanks), record = Fighter(naomi, 0);
        if (!files || !record) {
            return 0;
        }
        const uint32_t character = Get<uint16_t>(naomi, record + kCharacter), side = Get<uint16_t>(naomi, record + kSide) & 1;
        for (uint32_t slot = 0; slot < kFileSlots; slot++) {
            const uint32_t at = files + kBankRecord * slot;
            if (Get<uint16_t>(naomi, at) == character && (Get<uint32_t>(naomi, at + kFilesSide) & 1) == side && Pointer(naomi, at + kBankOf)) {
                return at;
            }
        }
        return 0;
    }
    uint32_t Bank(Naomi &naomi) {
        const uint32_t files = Files(naomi);
        return files ? Pointer(naomi, files + kBankOf) : 0;
    }
    uint32_t Animation(Naomi &naomi, int index) {
        const uint32_t bank = Bank(naomi);
        if (!bank || index < 0 || index >= Get<uint16_t>(naomi, bank + kBankCount)) {
            return 0;
        }
        return Pointer(naomi, bank + kBankFirst + 4 * static_cast<uint32_t>(index));
    }
    int Frames(Naomi &naomi, int index) {
        const uint32_t animation = Animation(naomi, index);
        return animation ? std::min<int>(static_cast<int>(Get<uint32_t>(naomi, animation + kAnimationCount)), 0xFFF) : 0;
    }
    // --- the pictures an animation needs ---
    // Most are decompressed from memory as they are drawn. The rest (an intro's, a win's, a special's) have a place in
    // video memory, which the game fills from a list it has for the animation that begins the move
    bool NeedsLoading(Naomi &naomi, uint32_t pictures, uint32_t picture) {
        if (picture >= Get<uint32_t>(naomi, pictures + kPictureCount)) {
            return false;
        }
        uint32_t header = Get<uint32_t>(naomi, pictures + kPictureFirst + 4 * picture);
        if (!(Get<uint16_t>(naomi, pictures + kPictureFlags) & kPicturePointers)) {
            header += pictures;
        }
        return Get<uint32_t>(naomi, header + kPictureVideo) != kNoVideo;
    }
    // Those of an image of the animations' image file (`group`: the animation that owns it)
    void AddPictures(Naomi &naomi, uint32_t images, uint32_t pictures, uint32_t group, uint32_t image, std::vector<uint16_t> &to) {
        if (group >= Get<uint32_t>(naomi, images + kImageGroups)) {
            return;
        }
        const uint32_t entry = images + kImageFirst + kImageGroup * group, table = Pointer(naomi, entry + kImageTable);
        if (!table || image >= Get<uint32_t>(naomi, entry + kImageCount)) {
            return;
        }
        uint32_t chunk = table + Get<uint32_t>(naomi, table + 4 * image);
        chunk += Get<uint16_t>(naomi, chunk + 2); // (past its head)
        for (int n = 0; n < 64; n++) {
            const uint16_t which = Get<uint16_t>(naomi, chunk), length = Get<uint16_t>(naomi, chunk + 2);
            if (which == 0xFFFF || which == 1 || length < 4) {
                return;
            }
            const uint16_t picture = Get<uint16_t>(naomi, chunk + 4);
            if (which == kChunkPicture && NeedsLoading(naomi, pictures, picture)) {
                to.push_back(picture);
            }
            chunk += length;
        }
    }
    std::vector<uint16_t> Needed(Naomi &naomi, int index) {
        std::vector<uint16_t> need;
        const uint32_t files = Files(naomi), animation = Animation(naomi, index);
        const uint32_t images = files ? Pointer(naomi, files + kFilesImages) : 0, pictures = files ? Pointer(naomi, files + kFilesPictures) : 0;
        if (!animation || !images || !pictures) {
            return need;
        }
        const uint32_t frames = std::min<uint32_t>(Get<uint32_t>(naomi, animation + kAnimationCount), 0xFFF);
        for (uint32_t frame = 0; frame < frames; frame++) {
            uint32_t command = Pointer(naomi, animation + kAnimationFirst + 4 * frame);
            for (int n = 0; command && n < 64; n++) {
                const uint16_t which = Get<uint16_t>(naomi, command), length = Get<uint16_t>(naomi, command + 2);
                if (which == kCommandPicture) {
                    AddPictures(naomi, images, pictures, Get<uint32_t>(naomi, command + 4), Get<uint32_t>(naomi, command + 8), need);
                    break;
                }
                if (length < 4) {
                    break;
                }
                command += length;
            }
        }
        return need;
    }
    // The game's list of pictures to load for an animation (0: none)
    uint32_t ListOf(Naomi &naomi, uint32_t lists, int index) {
        return index >= 0 && index < Get<uint16_t>(naomi, lists + kListCount) ? Pointer(naomi, lists + kListFirst + 4 * static_cast<uint32_t>(index)) : 0;
    }
    bool Covers(Naomi &naomi, uint32_t list, const std::vector<uint16_t> &need) {
        if (!list) {
            return false;
        }
        const uint16_t count = Get<uint16_t>(naomi, list);
        std::vector<uint16_t> has(count);
        for (uint32_t i = 0; i < count; i++) {
            has[i] = Get<uint16_t>(naomi, list + 2 + 2 * i);
        }
        return std::all_of(need.begin(), need.end(), [&](uint16_t p) { return std::find(has.begin(), has.end(), p) != has.end(); });
    }
    // A list with all of `need`: the animation's own; else (a move's later parts have none) that of the nearest before
    // it, then after it, which its own place in the table is then given (0: none)
    uint32_t ListFor(Naomi &naomi, int index, const std::vector<uint16_t> &need) {
        const uint32_t files = Files(naomi), lists = files ? Pointer(naomi, files + kFilesLists) : 0;
        const int count = lists ? Get<uint16_t>(naomi, lists + kListCount) : 0;
        if (index >= count) {
            return 0;
        }
        for (int i = index; i >= 0; i--) {
            if (Covers(naomi, ListOf(naomi, lists, i), need)) {
                return ListOf(naomi, lists, i);
            }
        }
        for (int i = index + 1; i < count; i++) {
            if (Covers(naomi, ListOf(naomi, lists, i), need)) {
                return ListOf(naomi, lists, i);
            }
        }
        return 0;
    }

    // A frame's number: its animation, one up, over its frame
    uint32_t Number(int index, int frame) {
        return static_cast<uint32_t>(index + 1) << 16 | static_cast<uint32_t>(frame);
    }
    int IndexOf(uint32_t number) {
        return static_cast<int>(number >> 16) - 1;
    }
    uint32_t AnimationAt(Naomi &naomi, int, int index) {
        if (Frames(naomi, index) <= 0) {
            return 0;
        }
        // (one with pictures that no list loads would draw what else is in video memory: left out)
        const std::vector<uint16_t> need = Needed(naomi, index);
        return need.empty() || ListFor(naomi, index, need) ? Number(index, 0) : 0;
    }
    int FrameTime(Naomi &naomi, uint32_t number) {
        const uint32_t animation = Animation(naomi, IndexOf(number));
        uint32_t command = animation ? Pointer(naomi, animation + kAnimationFirst + 4 * (number & 0xFFFF)) : 0;
        for (int n = 0; command && n < 64; n++) {
            const uint16_t which = Get<uint16_t>(naomi, command), length = Get<uint16_t>(naomi, command + 2);
            if (which == kCommandPicture) {
                return std::clamp<int>(static_cast<int>(Get<uint32_t>(naomi, command + 4 + 8)), 1, 120);
            }
            if (length < 4) {
                break;
            }
            command += length;
        }
        return 1;
    }
    uint32_t NextFrame(Naomi &naomi, uint32_t number) {
        const int frame = static_cast<int>(number & 0xFFFF) + 1;
        return frame < Frames(naomi, IndexOf(number)) ? Number(IndexOf(number), frame) : 0;
    }
    // What the last animation, or this one's last time round, threw off is ended as the game ends it: all that was not
    // there as the viewer began (the stage's own). Left, it stays on the picture, and an animation that goes round makes
    // more until there is no room: the game then chains the fighter to itself and never comes out of the chain
    uint16_t g_stageOwn[kObjects] = {}; // (what each was, 0 none)
    template<typename F> void EachObject(Naomi &naomi, F &&then) {
        const uint32_t fight = Pointer(naomi, kFighters), objects = fight ? Pointer(naomi, fight) : 0;
        for (uint32_t n = 2; objects && n < kObjects; n++) { // (after the two fighters)
            const uint32_t object = objects + kObjectRecord * n;
            if (Get<uint16_t>(naomi, object + kObjectNumber) == n && !(Get<uint16_t>(naomi, object + kObjectFlags) & kObjectOver)) {
                then(fight, n, object);
            }
        }
    }
    uint16_t g_ending[kObjects] = {}; // (what each to be ended was, 0 none)
    void EndThrown(Naomi &naomi) {
        EachObject(naomi, [&](uint32_t, uint32_t n, uint32_t object) {
            const uint16_t kind = Get<uint16_t>(naomi, object + kObjectKind);
            g_ending[n] = g_stageOwn[n] == kind ? 0 : kind;
        });
        EndMarked(naomi);
    }
    // (a special's portrait and the picture behind it are loaded as they come in: taken away before that was done, two
    // frames after, the game froze)
    void EndMarked(Naomi &naomi) {
        uint16_t still[kObjects] = {};
        EachObject(naomi, [&](uint32_t fight, uint32_t n, uint32_t object) {
            const uint16_t kind = Get<uint16_t>(naomi, object + kObjectKind);
            const uint32_t count = Get<uint32_t>(naomi, fight + kEndingCount);
            if (!g_ending[n] || g_ending[n] != kind) {
                return;
            }
            if (count >= kObjects || (kind >= kLoadedKinds && Get<uint16_t>(naomi, object + kObjectAge) < kLoadFrames)) {
                still[n] = kind;
                return;
            }
            Put<uint16_t>(naomi, object + kObjectFlags, Get<uint16_t>(naomi, object + kObjectFlags) | kObjectEnds);
            Put<uint32_t>(naomi, fight + kEndingList + 4 * count, object);
            Put<uint32_t>(naomi, fight + kEndingCount, count + 1);
        });
        std::copy(std::begin(still), std::end(still), g_ending);
    }
    // The stage put back for a special's blue, red or dark (its end does that in a fight, and an animation alone has
    // none): the game's own routine, called right after the one that takes the ended away, once the picture is in
    bool g_stageBack = false, g_dropAttached = false;
    uint32_t g_calledFrom = 0, g_behind = 0; // (g_behind: which it is, and g_behindFor frames of it)
    int g_behindFor = 0;
    uint32_t Behind(SH4 &cpu) {
        const auto word = [&](uint32_t address) {
            uint32_t value;
            memcpy(&value, &cpu.ram[address & (SH4::kRamSize - 1)], sizeof value);
            return value;
        };
        const uint32_t behind = word(kBehind);
        return behind ? word(behind + kBehindWhich) : 0;
    }
    struct Asked {
        uint32_t routine, with;
    };
    std::vector<Asked> g_asked; // (routines of the game's to call, the last first)
    bool AfterEnded(SH4 &cpu, void *context) {
        if (cpu.PR != kObjectsRun) {
            const uint32_t behind = Behind(cpu);
            g_behindFor = behind == g_behind ? g_behindFor + 1 : 0;
            g_behind = behind;
            g_stageBack = g_stageBack && behind;
            if (g_stageBack && g_behindFor >= kLoadFrames) {
                g_stageBack = false;
                g_asked.push_back({kStageBack, 0});
            }
            if (g_dropAttached) {
                g_dropAttached = false;
                for (int side = 0; side < 2; side++) {
                    if (const uint32_t record = Fighter(*static_cast<Naomi *>(context), side)) {
                        g_asked.push_back({kDropAttached, record});
                    }
                }
            }
            if (!g_asked.empty()) {
                g_calledFrom = cpu.PR;
                cpu.PR = kObjectsRun; // (its return comes here again)
            }
            return false;
        }
        if (g_asked.empty()) {
            cpu.PC = cpu.PR = g_calledFrom;
        } else {
            cpu.PC = g_asked.back().routine;
            cpu.R[4] = g_asked.back().with;
            g_asked.pop_back();
        }
        return true;
    }
    // Both sides' work areas and records as the round began: put back before each animation. A move leaves much there
    // that its end in a fight would undo (Heart's red, Juda's pink, dust kicked up for ever, player 2 hit and sliding)
    std::vector<uint8_t> g_work[2], g_record[2], g_recordScale[2];
    uint32_t g_palette[1024];
    template<typename F> void EachState(Naomi &naomi, F &&then) {
        for (uint32_t side = 0; side < 2; side++) {
            const uint32_t work = Pointer(naomi, kWorkTable + 4 * side), record = Fighter(naomi, static_cast<int>(side));
            if (work && record) {
                then(g_work[side], &naomi.cpu.ram[work & (SH4::kRamSize - 1)], kWorkSize);
                then(g_record[side], &naomi.cpu.ram[record & (SH4::kRamSize - 1)], kObjectAge);
                // (not between them: the chains of what is thrown and attached, and the picture shown)
                then(g_recordScale[side], &naomi.cpu.ram[(record + kScale) & (SH4::kRamSize - 1)], kScaleSize);
            }
        }
    }
    void KeepState(Naomi &naomi) {
        EachState(naomi, [](std::vector<uint8_t> &to, const uint8_t *from, uint32_t size) { to.assign(from, from + size); });
        std::copy_n(&naomi.Video().regs[ta::kPalette >> 2], std::size(g_palette), g_palette);
    }
    // (the palette too: a flash of the fighter's colours is mixed in the work area and sent there step by step)
    void PutState(Naomi &naomi) {
        for (auto *regs : {&naomi.Video().regs, &naomi.videoBoard.regs}) { // (the renderer's, and the board's as the game sees them)
            std::copy_n(g_palette, std::size(g_palette), &(*regs)[ta::kPalette >> 2]);
        }
        naomi.Video().paletteGen++;
        EachState(naomi, [](const std::vector<uint8_t> &from, uint8_t *to, uint32_t size) {
            if (from.size() == size) {
                memcpy(to, from.data(), size);
            }
        });
    }
    void StageOwn(Naomi &naomi) {
        KeepState(naomi);
        std::fill(std::begin(g_stageOwn), std::end(g_stageOwn), uint16_t{0});
        std::fill(std::begin(g_ending), std::end(g_ending), uint16_t{0});
        g_twoStands = 0;
        EachObject(naomi, [&](uint32_t, uint32_t n, uint32_t object) {
            const uint16_t kind = Get<uint16_t>(naomi, object + kObjectKind);
            g_stageOwn[n] = kind >= kFightersKinds && kind < kFightersKindsEnd ? 0 : kind; // (not what an intro threw off)
        });
        naomi.cpu.SetNativeCall(kObjectsRun, AfterEnded, &naomi);
        g_asked.clear();
        g_dropAttached = false;
        g_stageBack = false;
    }
    void Clear(Naomi &naomi) {
        EndThrown(naomi);
        PutState(naomi);
        g_dropAttached = true;
        g_stageBack = Behind(naomi.cpu) != 0;
    }
    void ShowFrame(Naomi &naomi, uint32_t number) {
        const uint32_t record = Fighter(naomi, 0), player = record ? Pointer(naomi, record + kAnimator) : 0;
        if (!player) {
            return;
        }
        const int shown = Get<uint16_t>(naomi, player + kAnimatorNumber), at = Get<int16_t>(naomi, player + kAnimatorFrame);
        if (!number && shown == 0) {
            return; // (standing, the game's own)
        }
        const int index = number ? IndexOf(number) : 0, frame = number ? static_cast<int>(number & 0xFFFF) : 0;
        const uint32_t animation = Animation(naomi, index);
        if (!animation) {
            return;
        }
        // A list's first load: decompressing starts before its pictures are in from the ROM, and what was decompressed is
        // kept while the same picture stays. So after it the fighter is shown standing for a few frames, by when the first
        // picture is in RAM, and the load asked again
        if (g_prime > 0 && index == g_primed && --g_prime > 0) {
            if (shown != 0) {
                const int left = g_prime;
                g_prime = 0;
                ShowFrame(naomi, Number(0, 0));
                g_prime = left;
            }
            return;
        }
        g_prime = 0;
        if (number && shown == index && at == frame) {
            Put<int16_t>(naomi, player + kAnimatorLeft, 100); // (held)
            return;
        }
        // (each from the middle of the ground: an animation's own moves stay when it ends, and after a few the fighter is
        // at a wall or over the picture's top)
        if (!number || shown != index || frame == 0) {
            Clear(naomi);
            Stand(naomi, record, kStageWidth / 2);
            Put<float>(naomi, record + kPosY, g_ground);
            Put<float>(naomi, record + kPosY + 8, g_ground);
        }
        if (index && index != g_primed) {
            g_primed = -1; // (another's load takes the memory)
        }
        Put<uint32_t>(naomi, player, animation);
        Put<uint32_t>(naomi, player + kAnimatorData, record + kRecordNothing);
        Put<uint16_t>(naomi, player + kAnimatorNumber, static_cast<uint16_t>(index));
        Put<int16_t>(naomi, player + kAnimatorFrame, static_cast<int16_t>(frame - 1));
        for (uint32_t wait = 0x14; wait <= 0x18; wait += 2) {
            Put<int16_t>(naomi, player + wait, -1);
        }
        Put<int16_t>(naomi, player + kAnimatorLeft, 1);
        const uint32_t flags = Get<uint32_t>(naomi, player + kAnimatorFlags);
        Put<uint32_t>(naomi, player + kAnimatorFlags, (flags & ~1u) | kAnimatorRuns | kAnimatorStepped);
        // Its pictures not loaded: ask for the change the game makes with a load (the flag and the animation and frame
        // at +0x10: the fighter's update then has 0x8C033310 load that animation's list and set it, not stepping). Asked
        // as long as the player holds another animation: in the frame the game changes it too, its request is the one done
        const std::vector<uint16_t> need = number && shown != index ? Needed(naomi, index) : std::vector<uint16_t>();
        const uint32_t list = need.empty() ? 0 : ListFor(naomi, index, need);
        if (list) {
            Put<uint32_t>(naomi, Pointer(naomi, Files(naomi) + kFilesLists) + kListFirst + 4 * static_cast<uint32_t>(index), list);
            if (g_primed != index) {
                // (about a frame for each picture of the list before the first one drawn; meanwhile out of sight)
                g_primed = index;
                g_prime = kPrimeFrames;
                for (uint32_t i = 0; i < Get<uint16_t>(naomi, list) && Get<uint16_t>(naomi, list + 2 + 2 * i) != need.front(); i++) {
                    g_prime++;
                }
                Put<float>(naomi, record + kPosY, kAway);
                Put<float>(naomi, record + kPosY + 8, kAway);
            }
            Put<int16_t>(naomi, player + kAnimatorLoad, static_cast<int16_t>(index));
            Put<int16_t>(naomi, player + kAnimatorLoadFrame, static_cast<int16_t>(frame));
            Put<uint32_t>(naomi, player + kAnimatorFlags, Get<uint32_t>(naomi, player + kAnimatorFlags) | kAnimatorLoadAsked);
        }
    }

    // Every picture is a sprite, told apart by its depth (1/w) and palette: the stage and its people at 1 / 60000 and
    // further, the fighters and what they throw at about 1 / 44000 (player 1's palette in the first 256 entries, player
    // 2's in the next), the HUD nearer or at 1 / 56000. The half-lit copy of a fighter on the ground is its shadow
    video::ModelPart Part(const video::ModelPoly &p) {
        using video::ModelPart;
        constexpr float kStageBehind = 1.7e-5f, kFightersFrom = 1.9e-5f, kFightersTo = 3.5e-5f;
        constexpr unsigned kTwosPalette = 0x100, kStagesPalette = 0x200;
        constexpr uint32_t kShadowColour = 0x80808080;
        if (p.nearest < kStageBehind) {
            return ModelPart::Stage;
        }
        if (p.nearest < kFightersFrom || p.nearest > kFightersTo || (p.Palette() >= kTwosPalette && p.Palette() < kStagesPalette)) {
            return ModelPart::Hidden;
        }
        return p.colour == kShadowColour ? ModelPart::Shadow : ModelPart::Model; // (half-lit effects are not shadows)
    }
    void Anchor(Naomi &naomi, float &x, float &y) {
        if (const uint32_t record = Fighter(naomi, 0)) {
                x = Get<float>(naomi, record + kPosX) - Get<float>(naomi, kCameraLeft);
            y = Get<float>(naomi, record + kPosY) - Get<float>(naomi, kCameraTop);
        }
    }
} // namespace

const model::Description &Viewer() {
    static const model::Description d = [] {
        model::Description m;
        m.characters.assign(std::begin(kCharacters), std::end(kCharacters));
        m.stages.assign(std::begin(kStages), std::end(kStages));
        m.choose = Choose;
        m.ready = Ready;
        m.begin = Begin;
        m.keep = Keep;
        m.lists = 1;
        m.perList = 256;
        m.animationAt = AnimationAt;
        m.frameTime = FrameTime;
        m.nextFrame = NextFrame;
        m.showFrame = ShowFrame;
        m.part = Part;
        m.anchor = Anchor;
        m.behind = 2;
        return m;
    }();
    return d;
}

} // namespace naomicomp::fotns
