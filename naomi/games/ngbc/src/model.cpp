// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// NeoGeo Battle Coliseum: the model viewer's facts (runtime/model.h).
//
// The engine is The King of Fighters XI's, and so are the animations (games/kofxi/src/model.cpp): a character's file
// begins with its table of actions, a record is what one frame shows (records.h, the same sizes), and the stepper reads
// the next when the counter reaches the time of the one shown.
//
// The characters cannot be changed in memory on the way to a match (the game stops as it loads: ngbc.h), so each is
// chosen as a player does, the select screen's hovered character written and the button pressed on it.
//
// The picture: fighters and their shadows are 4-bit textures, player 1's in the palette banks under 20 and player 2's
// from 20, the shadows black; the HUD and the credits are at 9 and nearer (a vertex's z), the world near nothing; the
// stage is 8-bit textures. The camera is in depth: where the fighter stands in the picture is by the game's matrix.
#include "../../../machine/naomi.h"
#include "../../../runtime/colours.h"
#include "../../../runtime/model.h"
#include "../../kofxi/src/records.h"
#include "ngbc.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <iterator>

namespace naomicomp::ngbc {

namespace {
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

    void Choose(Naomi &naomi, int character, int stage) {
        if (Get<uint8_t>(naomi, kKind) != kKindGame) {
            return;
        }
        const uint8_t scene = Get<uint8_t>(naomi, kScene);
        if (scene == kSceneSelect) {
            // (player 1's first pick is the character; the second, who is not shown, another one; player 2 takes whom
            // the cursor is on)
            const uint8_t picks = Get<uint8_t>(naomi, Team(0) + kPicks);
            if (picks < 2) {
                const int partner = character == 0 ? 1 : 0;
                Put<uint16_t>(naomi, kHovered, static_cast<uint16_t>(picks == 0 ? character : partner));
            }
        } else if (scene == kSceneMatch) {
            Put<uint8_t>(naomi, kStage, static_cast<uint8_t>(stage));
        }
    }
    bool Ready(Naomi &naomi) {
        return Get<uint8_t>(naomi, kKind) == kKindGame && Get<uint8_t>(naomi, kScene) == kSceneMatch &&
               Get<uint32_t>(naomi, Team(0) + kTasks + 4) != 0 && Get<uint32_t>(naomi, Team(1) + kTasks + 4) != 0 &&
               Get<uint8_t>(naomi, Team(0) + kResult) == 0 && Get<uint8_t>(naomi, Team(1) + kResult) == 0 &&
               (Get<uint16_t>(naomi, kClockSeconds) != 0 || Get<uint16_t>(naomi, kClockFrames) != 0);
    }
    void PutAcross(Naomi &naomi, uint32_t object, int16_t x) {
        Put<int16_t>(naomi, object + kAcross, x);
        Put<uint32_t>(naomi, object + kAcrossFine, static_cast<uint32_t>(x) << 16);
        for (const uint32_t copy : kAcrossCopies) {
            Put<int16_t>(naomi, object + copy, x);
        }
    }
    void Stand(Naomi &naomi, uint32_t object) {
        PutAcross(naomi, object, 0);
        Put<int16_t>(naomi, object + kDown, kGround);
        Put<int32_t>(naomi, object + kSpeedAcross, 0);
        Put<int32_t>(naomi, object + kSpeedDown, 0);
    }
    void Begin(Naomi &naomi) {
        g_shown = 0;
        Put<int16_t>(naomi, kViewMiddle, 0);
        Put<int16_t>(naomi, kViewLeft, -kViewHalf);
        Put<int16_t>(naomi, kViewRight, kViewHalf);
        for (int side = 0; side < 2; side++) {
            if (const uint32_t object = Object(naomi, side)) {
                PutAcross(naomi, object, 0);
            }
        }
    }
    constexpr int16_t kBelow = kGround + 728;
    void Keep(Naomi &naomi) {
        const uint32_t one = Object(naomi, 0), two = Object(naomi, 1);
        // (an animation's records set the fighter going: while one is shown it is held where it stands)
        if (one && g_shown) {
            Stand(naomi, one);
        }
        // (the second player under the ground where the first stands, so that the camera is on the first alone, and with
        // no boxes: nothing of either's touches the other; nobody loses on time)
        if (one && two) {
            PutAcross(naomi, two, Get<int16_t>(naomi, one + kAcross));
            Put<int16_t>(naomi, two + kDown, kBelow);
            Put<uint8_t>(naomi, two + kBoxesThere, 0);
        }
        Put<uint16_t>(naomi, kClockSeconds, 99);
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
        constexpr float kHud = 9.0f;
        constexpr unsigned k4Bits = 5, kBanksEach = 20;
        if (p.nearest >= kHud) {
            return ModelPart::Hidden;
        }
        if (!p.Textured() || p.Format() != k4Bits) {
            return ModelPart::Stage;
        }
        if (p.Palette() / 16 >= kBanksEach) {
            return ModelPart::Hidden;
        }
        return (p.colour & 0xFFFFFF) == 0 ? ModelPart::Shadow : ModelPart::Model;
    }
    // (the feet through the game's camera, as the hit boxes are put in the picture: ngbc.h kCamera)
    void Anchor(Naomi &naomi, float &x, float &y) {
        const uint32_t object = Object(naomi, 0);
        if (!object) {
            return;
        }
        const float across = static_cast<float>(Get<int16_t>(naomi, object + kAcross));
        const float down = static_cast<float>(Get<int16_t>(naomi, object + kDown)) - kCameraRow;
        float seen[3];
        for (int n = 0; n < 3; n++) {
            const uint32_t column = kCamera + 4 * static_cast<uint32_t>(n);
            seen[n] = across * Get<float>(naomi, column) + down * Get<float>(naomi, column + 16) + kDepth * Get<float>(naomi, column + 32) +
                      Get<float>(naomi, column + 48);
        }
        if (seen[2] < -1.0f) {
            x = 320.0f + Get<float>(naomi, kLens) * seen[0] / -seen[2];
            y = 240.0f + Get<float>(naomi, kLens + 4) * seen[1] / -seen[2];
        }
    }

    // Cached 4-set (A/B/C/D) x 8-row ARGB1555 palettes per character, captured when the game's palette loader
    // (0x8C0E5956) copies a character's freshly loaded palette file (*0x8C161B5C) into the active buffer (0x8C43A920).
    constexpr int kCharacters = static_cast<int>(std::size(kCharacterNames));
    constexpr uint32_t kPaletteCopy = 0x8C0E5956u;
    constexpr uint32_t kPaletteFilePtr = 0x8C161B5Cu;
    constexpr uint32_t kActivePalettes = 0x8C43A920u; // 4 slots x 0x100 bytes (8 rows x 16 ARGB1555 colors)
    constexpr uint32_t kMemberColour = 0x05;          // member record byte: 0..3 (A, B, C, D)
    constexpr int kPaletteRows = 8;
    std::array<std::array<uint16_t, 4 * kPaletteRows * colours::kInRow>, kCharacters> g_palettes{};
    std::array<bool, kCharacters> g_hasPalette{};

    bool AtPaletteCopy(SH4 &c, void *context) {
        auto &naomi = *static_cast<Naomi *>(context);
        const uint32_t buf = Get<uint32_t>(naomi, kPaletteFilePtr);
        const uint32_t rec = Get<uint32_t>(naomi, c.R[15] + 0x010Cu);
        if (InRam(buf) && InRam(buf + 4 * 0x100u - 2) && InRam(rec)) {
            const uint8_t ch = Get<uint8_t>(naomi, rec + kCharacter);
            if (ch < kCharacters) {
                for (int set = 0; set < 4; set++) {
                    for (int row = 0; row < kPaletteRows; row++) {
                        for (int i = 0; i < colours::kInRow; i++) {
                            g_palettes[ch][static_cast<size_t>((set * kPaletteRows + row) * colours::kInRow + i)] =
                                Get<uint16_t>(naomi, buf + static_cast<uint32_t>(set * 0x100 + row * 32 + i * 2));
                        }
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
        c.rows = 0xFF; // 8 rows of 16 colors per fighter (active P1 at PVR rows 6..13, active P2 at 22..29)
        c.slots = [](Naomi &naomi) {
            std::vector<colours::Description::Slot> out;
            if (Get<uint8_t>(naomi, kKind) != kKindGame || Get<uint8_t>(naomi, kScene) != kSceneMatch ||
                Get<uint8_t>(naomi, kLeaving) != 0) {
                return out;
            }
            for (int side = 0; side < 2; side++) {
                const uint8_t order = Get<uint8_t>(naomi, Team(side) + kOrder);
                const int active = order < kMembersEach ? static_cast<int>(order) : 0;
                const uint32_t rec = Team(side) + kMembers + static_cast<uint32_t>(active) * kMemberSize;
                const int ch = Get<uint8_t>(naomi, rec + kCharacter);
                const int col = Get<uint8_t>(naomi, rec + kMemberColour);
                if (ch < kCharacters && col < 4) {
                    out.push_back({side, ch, col, 6 + side * 16, 0});
                }
            }
            return out;
        };
        c.palette = [](Naomi &naomi, int character, int set, int row, uint32_t out[colours::kInRow]) {
            if (character < 0 || character >= kCharacters || set < 0 || set >= 4 || row < 0 || row >= kPaletteRows) {
                return false;
            }
            if (g_hasPalette[static_cast<size_t>(character)]) {
                const size_t base = static_cast<size_t>((set * kPaletteRows + row) * colours::kInRow);
                for (int i = 0; i < colours::kInRow; i++) {
                    out[i] = colours::Unpack(g_palettes[static_cast<size_t>(character)][base + static_cast<size_t>(i)],
                                             colours::Format::Argb1555);
                }
                return true;
            }
            // Fallback (mid-fight state loaded before kPaletteCopy ran for this character): read active slot buffer.
            for (int side = 0; side < 2; side++) {
                for (int member = 0; member < kMembersEach; member++) {
                    const uint32_t rec = Team(side) + kMembers + static_cast<uint32_t>(member) * kMemberSize;
                    if (Get<uint8_t>(naomi, rec + kCharacter) == character && Get<uint8_t>(naomi, rec + kMemberColour) == set) {
                        const int slot = side * kMembersEach + member;
                        const uint32_t at = kActivePalettes + static_cast<uint32_t>(slot * 0x100 + row * 32);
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

} // namespace naomicomp::ngbc
