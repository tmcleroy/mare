// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The King of Fighters XI: the model viewer's facts (runtime/model.h).
//
// A character's file (kofxi.h kFiles) begins with its table of actions: a count (0x400), then each action's first record,
// as an offset into the file. An action is its records one after the other; a record is what one frame of the animation
// shows and does, of a length that follows from its own bytes (read by 0x8C082D78, which this follows; kofxi.h). The
// stepper (0x8C0829AC) reads the record at the fighter's next-record offset when the counter has reached the time of the
// one shown, so showing a frame is pointing it there with the counter run out, once, and keeping the counter at nothing
// after: the game's own stepping never comes round.
//
// The picture: fighters and their shadows are 4-bit textures, player 1's in the palette banks from 0 and player 2's from
// 20; the HUD and the credits are at 15 and nearer (a vertex's z), the fighters at 4 to 14, their shadows just over 4, black;
// the stage is 8-bit textures.
#include "../../../machine/naomi.h"
#include "../../../runtime/colours.h"
#include "../../../runtime/model.h"
#include "kofxi.h"
#include "records.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <iterator>
#include <utility>

namespace naomicomp::kofxi {

namespace {
    constexpr int kCharacters = static_cast<int>(std::size(kCharacterNames));
    using snk::kRecordEnds;

    template<typename T> T Get(Naomi &naomi, uint32_t address) {
        T value;
        memcpy(&value, &naomi.cpu.ram[address & (SH4::kRamSize - 1)], sizeof value);
        return value;
    }
    template<typename T> void Put(Naomi &naomi, uint32_t address, T value) {
        if (Get<T>(naomi, address) != value) {
            memcpy(naomi.RamWrite(address, sizeof(T)), &value, sizeof value);
        }
    }
    bool InRam(uint32_t address) {
        return (address >> 24) == 0x8C;
    }

    // The fighter of a side that is out: its object (0: none)
    uint32_t Object(Naomi &naomi, int side) {
        const uint32_t member = std::min<int>(Get<uint8_t>(naomi, Team(side) + kOrder), kMembersEach - 1);
        const uint32_t task = Get<uint32_t>(naomi, Team(side) + kTasks + 4 * member);
        const uint32_t object = InRam(task) ? Get<uint32_t>(naomi, task + kTaskObject) : 0;
        return InRam(object) ? object : 0;
    }
    // Player 1's character's file (0: none)
    uint32_t File(Naomi &naomi) {
        const uint32_t object = Object(naomi, 0);
        if (!object) {
            return 0;
        }
        const uint16_t character = Get<uint16_t>(naomi, object + kCharacterOf);
        const uint32_t place = Get<uint8_t>(naomi, kFilePlaces + character);
        const uint32_t file = Get<uint32_t>(naomi, kFiles + place * kFileSize);
        return InRam(file) ? file : 0;
    }

    uint32_t g_shown = 0; // the record last asked for (0: none since standing)

    // (the first member of player 1's team is the leader and first out: kept as the one chosen; the other two and player
    // 2's three are whoever is chosen next in the list, so that the same three files are not asked for twice)
    void Choose(Naomi &naomi, int character, int stage) {
        const uint8_t scene = Get<uint8_t>(naomi, kScene);
        if (Get<uint8_t>(naomi, kKind) != kKindGame || (scene != kSceneSelect && scene != kSceneOrder)) {
            if (scene == kSceneMatch) {
                Put<uint8_t>(naomi, kStage, static_cast<uint8_t>(stage));
            }
            return;
        }
        for (int side = 0; side < 2; side++) {
            for (int member = 0; member < kMembersEach; member++) {
                const uint32_t at = Team(side) + kMembers + static_cast<uint32_t>(member) * kMemberSize + kCharacter;
                if (Get<uint8_t>(naomi, at) != 0xFF) {
                    const int n = side * kMembersEach + member;
                    Put<uint8_t>(naomi, at, static_cast<uint8_t>((character + n) % (n ? kHiddenFrom : kCharacters)));
                }
            }
        }
        Put<uint8_t>(naomi, kStage, static_cast<uint8_t>(stage));
    }
    bool Ready(Naomi &naomi) {
        return Get<uint8_t>(naomi, kKind) == kKindGame && Get<uint8_t>(naomi, kScene) == kSceneMatch &&
               Get<uint32_t>(naomi, kFought) != 0 && Get<uint8_t>(naomi, Team(0) + kResult) == kResultNone &&
               Get<uint8_t>(naomi, Team(1) + kResult) == kResultNone;
    }
    void PutAcross(Naomi &naomi, uint32_t object, int16_t x) {
        Put<int16_t>(naomi, object + kAcross, x);
        Put<uint32_t>(naomi, object + kAcrossFine, static_cast<uint32_t>(x) << 16);
        for (const uint32_t copy : kAcrossCopies) {
            Put<int16_t>(naomi, object + copy, x);
        }
    }
    constexpr int16_t kMiddle = kViewFirst + kViewWidth / 2;
    void Stand(Naomi &naomi, uint32_t object) {
        PutAcross(naomi, object, kMiddle);
        Put<int16_t>(naomi, object + kDown, kGround);
        Put<int32_t>(naomi, object + kSpeedAcross, 0);
        Put<int32_t>(naomi, object + kSpeedDown, 0);
    }
    void Begin(Naomi &naomi) {
        g_shown = 0;
        Put<int16_t>(naomi, kViewLeft, kViewFirst);
        Put<int16_t>(naomi, kViewLeftAgain, kViewFirst);
        Put<int16_t>(naomi, kViewRight, kViewFirst + kViewWidth);
        for (int side = 0; side < 2; side++) {
            if (const uint32_t object = Object(naomi, side)) {
                PutAcross(naomi, object, kMiddle);
            }
        }
    }
    // (the second player where the first stands, so that the camera is on the first alone, and with no boxes: nothing
    // of either's touches the other; nobody loses on time)
    constexpr int16_t kBelow = 1400;
    void Keep(Naomi &naomi) {
        const uint32_t one = Object(naomi, 0), two = Object(naomi, 1);
        // (an animation's records set the fighter going, as a dash or a jump does: while one is shown it is held where it
        // stands, or the next would be shown from wherever this one had thrown it)
        if (one && g_shown) {
            Stand(naomi, one);
        }
        if (one && two) {
            PutAcross(naomi, two, Get<int16_t>(naomi, one + kAcross));
            Put<int16_t>(naomi, two + kDown, kBelow);
            Put<uint8_t>(naomi, two + kBoxesThere, 0);
        }
        Put<uint16_t>(naomi, kClockSeconds, kClockFull);
        Put<uint16_t>(naomi, kClockFrames, kClockFramesFull);
    }

    uint32_t AnimationAt(Naomi &naomi, int, int index) {
        const uint32_t file = File(naomi);
        const uint32_t count = file ? Get<uint32_t>(naomi, file) : 0;
        if (static_cast<uint32_t>(index) >= count || count > 0x1000) {
            return 0;
        }
        const uint32_t first = Get<uint32_t>(naomi, file + 4 + 4 * static_cast<uint32_t>(index));
        // (the numbers not used have another's records: each animation once)
        for (int before = 0; before < index; before++) {
            if (Get<uint32_t>(naomi, file + 4 + 4 * static_cast<uint32_t>(before)) == first) {
                return 0;
            }
        }
        return first;
    }
    int FrameTime(Naomi &naomi, uint32_t frame) {
        const uint32_t file = File(naomi);
        return file ? Get<uint8_t>(naomi, file + frame) : 1;
    }
    uint32_t NextFrame(Naomi &naomi, uint32_t frame) {
        const uint32_t file = File(naomi);
        if (!file || (Get<uint8_t>(naomi, file + frame + 1) & kRecordEnds)) {
            return 0;
        }
        const uint32_t bytes = snk::RecordBytes([&](uint32_t offset) { return Get<uint16_t>(naomi, file + frame + offset); });
        return bytes ? frame + bytes : 0;
    }
    void ShowFrame(Naomi &naomi, uint32_t frame) {
        const uint32_t object = Object(naomi, 0);
        if (!object) {
            return;
        }
        const uint32_t stepper = object + kNextFrame;
        if (!frame) {
            // (standing is action 0: its first record put in place, and the stepper goes round it by itself. Asked for as
            // the game's states ask for an action, it was not always taken, and a walk shown before went on walking)
            const uint32_t file = File(naomi);
            if (g_shown && file) {
                Stand(naomi, object);
                Put<uint16_t>(naomi, stepper + kPendingAction, kNoAction);
                Put<uint32_t>(naomi, stepper, Get<uint32_t>(naomi, file + 4));
                Put<uint8_t>(naomi, stepper + kStepCounter, 0xFF);
                g_shown = 0;
            }
            return;
        }
        Put<uint16_t>(naomi, stepper + kPendingAction, kNoAction);
        if (frame != g_shown) {
            Put<uint32_t>(naomi, stepper, frame);
            Put<uint8_t>(naomi, stepper + kStepCounter, 0xFF);
            g_shown = frame;
        } else {
            Put<uint8_t>(naomi, stepper + kStepCounter, 0);
        }
    }

    video::ModelPart Part(const video::ModelPoly &p) {
        using video::ModelPart;
        constexpr float kHud = 14.5f, kNearest = 3.5f;
        constexpr unsigned k4Bits = 5, kBanksEach = 20;
        if (p.nearest >= kHud) {
            return ModelPart::Hidden;
        }
        if (!p.Textured() || p.Format() != k4Bits || p.nearest < kNearest) {
            return ModelPart::Stage;
        }
        if (p.Palette() / 16 >= kBanksEach) {
            return ModelPart::Hidden;
        }
        // (a shadow is the fighter's own piece again, flat on the ground and black)
        return (p.colour & 0xFFFFFF) == 0 ? ModelPart::Shadow : ModelPart::Model;
    }
    void Anchor(Naomi &naomi, float &x, float &y) {
        const uint32_t object = Object(naomi, 0);
        if (object) {
            x = static_cast<float>(Get<int16_t>(naomi, object + kAcross) - Get<int16_t>(naomi, kViewLeft));
            y = static_cast<float>(Get<int16_t>(naomi, object + kDown) - Get<int16_t>(naomi, kViewTop));
        }
    }

    // Cached 4-set (A/B/C/D) row-0 ARGB1555 palettes per character, captured when the game's palette loader
    // (0x8C0CF258) copies a character's freshly loaded palette file into the active slot buffer (0x8C3654BC).
    constexpr uint32_t kPaletteCopy = 0x8C0CF258u;
    constexpr uint32_t kActivePalettes = 0x8C3654BCu; // 6 slots x 0x200 bytes (16 rows x 16 ARGB1555 colors)
    constexpr uint32_t kMemberColour = 0x05;          // member record byte: 0..3 (A, B, C, D)
    std::array<std::array<uint16_t, 4 * colours::kInRow>, kCharacters> g_palettes{};
    std::array<bool, kCharacters> g_hasPalette{};

    bool AtPaletteCopy(SH4 &c, void *context) {
        auto &naomi = *static_cast<Naomi *>(context);
        const uint32_t buf = c.R[4];
        const uint32_t slot = c.R[5] & 0xFFu;
        if (slot < 6 && InRam(buf) && InRam(buf + 4 * 0x200u - 2)) {
            const int side = static_cast<int>(slot / 3);
            const int member = static_cast<int>(slot % 3);
            const uint8_t ch = Get<uint8_t>(naomi, Team(side) + kMembers + static_cast<uint32_t>(member) * kMemberSize + kCharacter);
            if (ch < kCharacters) {
                for (int set = 0; set < 4; set++) {
                    for (int i = 0; i < colours::kInRow; i++) {
                        g_palettes[ch][static_cast<size_t>(set * colours::kInRow + i)] =
                            Get<uint16_t>(naomi, buf + static_cast<uint32_t>(set * 0x200 + i * 2));
                    }
                }
                g_hasPalette[ch] = true;
            }
        }
        return false;
    }
} // namespace

const model::Description &Viewer() {
    static const model::Description d = [] {
        model::Description m;
        m.characters.assign(std::begin(kCharacterNames), std::end(kCharacterNames));
        m.stages.assign(std::begin(kStageNames), std::end(kStageNames));
        std::copy_n(kButtonNames, 4, m.buttons);
        m.choose = Choose;
        m.ready = Ready;
        m.pressed = kA;
        m.begin = Begin;
        m.keep = Keep;
        m.lists = 1;
        m.perList = 1024;
        m.animationAt = AnimationAt;
        m.frameTime = FrameTime;
        m.nextFrame = NextFrame;
        m.showFrame = ShowFrame;
        m.part = Part;
        m.anchor = Anchor;
        return m;
    }();
    return d;
}

void OnBoardColours(Naomi &naomi) {
    naomi.cpu.SetNativeCall(kPaletteCopy, AtPaletteCopy, &naomi);
}

const colours::Description &Colours() {
    static const colours::Description d = [] {
        colours::Description c;
        c.sets = {"A", "B", "C", "D"};
        c.format = colours::Format::Argb1555;
        c.rows = 0x01; // 1 row of 16 colors per fighter (PVR rows 2, 8, 14 for P1; 20, 26, 32 for P2)
        c.slots = [](Naomi &naomi) {
            std::vector<colours::Description::Slot> out;
            if (Get<uint8_t>(naomi, kKind) != kKindGame || Get<uint8_t>(naomi, kScene) != kSceneMatch ||
                Get<uint8_t>(naomi, kSettingUp) != 0) {
                return out;
            }
            for (int side = 0; side < 2; side++) {
                for (int member = 0; member < kMembersEach; member++) {
                    const uint32_t rec = Team(side) + kMembers + static_cast<uint32_t>(member) * kMemberSize;
                    const int ch = Get<uint8_t>(naomi, rec + kCharacter);
                    const int col = Get<uint8_t>(naomi, rec + kMemberColour);
                    const int slot = side * kMembersEach + member;
                    if (ch < kCharacters && col < 4) {
                        out.push_back({side, ch, col, 2 + slot * 6, 0});
                    }
                }
            }
            return out;
        };
        c.palette = [](Naomi &naomi, int character, int set, int row, uint32_t out[colours::kInRow]) {
            if (character < 0 || character >= kCharacters || set < 0 || set >= 4 || row != 0) {
                return false;
            }
            if (g_hasPalette[static_cast<size_t>(character)]) {
                for (int i = 0; i < colours::kInRow; i++) {
                    out[i] = colours::Unpack(g_palettes[static_cast<size_t>(character)][static_cast<size_t>(set * colours::kInRow + i)],
                                             colours::Format::Argb1555);
                }
                return true;
            }
            // Fallback (e.g. mid-fight state loaded before kPaletteCopy ran for this character): read active slot buffer.
            for (int side = 0; side < 2; side++) {
                for (int member = 0; member < kMembersEach; member++) {
                    const uint32_t rec = Team(side) + kMembers + static_cast<uint32_t>(member) * kMemberSize;
                    if (Get<uint8_t>(naomi, rec + kCharacter) == character && Get<uint8_t>(naomi, rec + kMemberColour) == set) {
                        const int slot = side * kMembersEach + member;
                        const uint32_t at = kActivePalettes + static_cast<uint32_t>(slot * 0x200);
                        for (int i = 0; i < colours::kInRow; i++) {
                            out[i] = colours::Unpack(Get<uint16_t>(naomi, at + static_cast<uint32_t>(i * 2)), colours::Format::Argb1555);
                        }
                        return true;
                    }
                }
            }
            return false;
        };
        return c;
    }();
    return d;
}

} // namespace naomicomp::kofxi
