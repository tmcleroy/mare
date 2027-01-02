// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The model viewer's facts (runtime/model.h) for the Guilty Gear XX games, written against the names ggxx.h and
// ggxxac.h both give; engine.h includes it inside its own namespace, after what it uses (At, Read, Write, Object).
//
// An animation is an action's script, a frame the address of one of its instructions that show a sprite. A frame is
// shown by having the game's own interpreter run a script of the viewer's: that instruction twice, so that it shows the
// sprite (loaded as the game loads it, its boxes with it) and stops before the second, with none of what the action's
// other instructions do.

constexpr uint8_t kOpFrame = 0, kOpEnd = 0xFF;
constexpr int kMostActions = 512, kMostSkipped = 256;
constexpr uint16_t kPunch = 0x0040; // (the choice made with Punch: the character's first colours)
constexpr int32_t kAbove = -200000; // (how high the second player is held, hundredths of a pixel: far off the picture)
constexpr uint16_t kRunNow = 0x100; // (an elapsed time past any sprite's: the next instruction is run this frame)

bool InRam(uint32_t address) {
    return (address >> 24) == 0x0C || (address >> 24) == 0x0D;
}
// How many bytes an instruction is (0: not one of the game's)
uint32_t InstructionSize(Naomi &naomi, uint8_t op) {
    const uint32_t size = op == kOpFrame ? 4 : Read<uint32_t>(naomi, gg::kOpcodes + static_cast<uint32_t>(op) * 8 + 4);
    return size > 64 ? 0 : size;
}
// The first instruction from `at` on that shows a sprite (0: the script ends first)
uint32_t FrameFrom(Naomi &naomi, uint32_t at) {
    for (int n = 0; n < kMostSkipped && InRam(at); n++) {
        const uint8_t op = Read<uint8_t>(naomi, at);
        if (op == kOpFrame || op == gg::kOpFrameToo) {
            return at;
        }
        if (op == kOpEnd) {
            break;
        }
        const uint32_t size = InstructionSize(naomi, op);
        if (!size) {
            break;
        }
        at += size;
    }
    return 0;
}

void ViewerChoose(Naomi &naomi, int character, int stage) {
    if (!Selecting(naomi)) {
        return;
    }
    const uint8_t chosen[2] = {static_cast<uint8_t>(character + 1), gg::kStages[stage].opponent};
    uint32_t records = gg::kSelectRecord;
    if (gg::kSelectRecordWork) { // (in the select screen's own memory, whose address is kept there)
        const uint32_t work = Read<uint32_t>(naomi, gg::kSelectRecordWork);
        if (!InRam(work)) {
            return;
        }
        records += work;
    }
    for (int side = 0; side < 2; side++) {
        if (!Chosen(naomi, side)) {
            if constexpr (std::size(gg::kSelectCursor) > 1) { // (a free cursor: the character is read from where it is)
                const uint32_t record = records + static_cast<uint32_t>(side) * gg::kSelectRecordSize;
                const auto &at = gg::kSelectCursor[(chosen[side] - 1u) % std::size(gg::kSelectCursor)];
                Write<float>(naomi, record, at.first);
                Write<float>(naomi, record + 4, at.second);
                continue;
            }
            Write<uint32_t>(naomi, records + static_cast<uint32_t>(side) * gg::kSelectRecordSize + gg::kSelectRecordCharacter,
                            static_cast<uint32_t>(chosen[side] - gg::kSelectRecordBias));
        }
    }
}

void ViewerBegin(Naomi &naomi) {
    Write<int32_t>(naomi, Object(0) + gg::kPosX, 0);
    Write<int32_t>(naomi, Object(1) + gg::kPosX, 0);
    for (const uint32_t at : gg::kCameraMiddle) {
        Write<int32_t>(naomi, at, 0);
    }
    Write<int32_t>(naomi, gg::kCameraLeft, -gg::kViewWidth / 2);
    for (int side = 0; side < 2; side++) {
        Write<int32_t>(naomi, gg::kCameraFollows + static_cast<uint32_t>(side) * 4, 0);
    }
}

void ViewerKeep(Naomi &naomi) {
    // (the camera on player 1 alone, player 2 held high above it, where it pushes nothing: moved only to the side, it
    // would be kept within the picture. Nobody loses on time or health)
    Write<uint32_t>(naomi, gg::kCameraFlags, Read<uint32_t>(naomi, gg::kCameraFlags) | 5u);
    const int32_t x = Read<int32_t>(naomi, Object(0) + gg::kPosX);
    Write<int32_t>(naomi, Object(1) + gg::kPosX, x + 100);
    Write<int32_t>(naomi, Object(1) + gg::kPosY, kAbove);
    Write<uint16_t>(naomi, gg::kClock, gg::kClockFull);
    for (int side = 0; side < 2; side++) {
        Write<uint16_t>(naomi, Record(side) + gg::kHealth, gg::kHealthFull);
    }
}

uint32_t ViewerAnimationAt(Naomi &naomi, int list, int index) {
    const uint32_t table = Read<uint32_t>(naomi, Object(0) + gg::kActions);
    const int action = list * 256 + index;
    if (!InRam(table) || action >= kMostActions) {
        return 0;
    }
    uint32_t script = 0;
    for (int n = 0; n <= action; n++) { // (the table ends at the first long that is no address)
        script = Read<uint32_t>(naomi, table + static_cast<uint32_t>(n) * 4);
        if (!InRam(script) || (script & 3)) {
            return 0;
        }
    }
    return FrameFrom(naomi, script + 8);
}
int ViewerFrameTime(Naomi &naomi, uint32_t frame) {
    const uint8_t time = Read<uint8_t>(naomi, frame + 1);
    return time ? time : 1;
}
uint32_t ViewerNextFrame(Naomi &naomi, uint32_t frame) {
    return FrameFrom(naomi, frame + InstructionSize(naomi, Read<uint8_t>(naomi, frame)));
}
void ViewerShowFrame(Naomi &naomi, uint32_t frame) {
    const uint32_t o = Object(0);
    if (!frame) {
        const uint32_t table = Read<uint32_t>(naomi, o + gg::kActions);
        if (!Read<uint16_t>(naomi, o + gg::kState)) {
            // (standing: its script again from the start)
            Write<uint32_t>(naomi, o + gg::kScript, Read<uint32_t>(naomi, table) + 8);
        } else {
            // (in the middle of something else: a script that ends at once, so that the game goes back to standing)
            const uint32_t first = FrameFrom(naomi, Read<uint32_t>(naomi, table) + 8);
            Write<uint32_t>(naomi, gg::kViewerScript + 8, (Read<uint32_t>(naomi, first) & 0xFFFF0000u) | 0x0100u);
            Write<uint32_t>(naomi, gg::kViewerScript + 12, kOpEnd);
            Write<uint32_t>(naomi, o + gg::kScript, gg::kViewerScript + 8);
        }
        Write<uint16_t>(naomi, o + gg::kScriptElapsed, kRunNow);
        return;
    }
    const uint16_t sprite = Read<uint16_t>(naomi, frame + 2);
    const uint32_t ours = static_cast<uint32_t>(sprite) << 16 | 0x7F00u; // (a frame instruction: shown for 127)
    if (Read<uint32_t>(naomi, gg::kViewerScript) != ours || Read<uint32_t>(naomi, o + gg::kScript) != gg::kViewerScript + 4 ||
        Read<uint16_t>(naomi, o + gg::kSprite) != sprite) {
        Write<uint32_t>(naomi, gg::kViewerScript, ours);
        Write<uint32_t>(naomi, gg::kViewerScript + 4, ours);
        Write<uint32_t>(naomi, o + gg::kScript, gg::kViewerScript);
        Write<uint16_t>(naomi, o + gg::kScriptElapsed, kRunNow);
    } else {
        Write<uint16_t>(naomi, o + gg::kScriptElapsed, 0);
    }
}

video::ModelPart ViewerPart(const video::ModelPoly &p) {
    using video::ModelPart;
    const float depth = p.nearest > 0 ? 1.0f / p.nearest : 1e9f;
    if (std::fabs(depth - gg::kDepthPlayer) < 0.3f) {
        if (p.right <= gg::kFaceRight && p.bottom <= gg::kFaceBottom) {
            return ModelPart::Hidden;
        }
        return ModelPart::Model;
    }
    // (what stands with a character in both games: before Ky and Dizzy at 160, behind Dizzy at 240, Testament's crow at 225
    // and its shadow at 235; the second player's are 7 further, as its sprite is)
    for (const float with : {160.0f, 225.0f, 240.0f}) {
        if (std::fabs(depth - with) < 0.3f) {
            return ModelPart::Model;
        }
    }
    if (std::fabs(depth - 235.0f) < 0.3f) {
        return ModelPart::Shadow;
    }
    if (std::fabs(depth - gg::kDepthShadow) < 0.3f) {
        return ModelPart::Shadow;
    }
    bool hud = false;
    for (const auto &[from, to] : gg::kDepthsHud) {
        hud = hud || (depth > from && depth < to);
    }
    const bool fighters = depth > 166 && depth < 249; // (the second player, its shadow, the face by player 1's bar, effects)
    return hud || fighters ? ModelPart::Hidden : ModelPart::Stage;
}

void ViewerAnchor(Naomi &naomi, float &x, float &y) {
    const float zoom = Read<float>(naomi, gg::kStageCamera + 8);
    x = (static_cast<float>(Read<int32_t>(naomi, Object(0) + gg::kPosX)) / 100.0f - Read<float>(naomi, gg::kStageCamera)) * zoom;
    y = (static_cast<float>(Read<int32_t>(naomi, Object(0) + gg::kPosY)) / 100.0f - Read<float>(naomi, gg::kStageCamera + 4)) * zoom;
}

const model::Description &Viewer() {
    static const model::Description d = [] {
        model::Description m;
        m.characters.assign(std::begin(gg::kCharacterNames), std::end(gg::kCharacterNames));
        for (const auto &s : gg::kStages) {
            m.stages.push_back(s.name);
        }
        for (int n = 0; n < 4; n++) {
            m.buttons[n] = gg::kButtonNames[n];
        }
        m.choose = ViewerChoose;
        m.ready = Fighting;
        m.pressed = kPunch;
        m.begin = ViewerBegin;
        m.keep = ViewerKeep;
        m.lists = 2;
        m.perList = 256;
        m.animationAt = ViewerAnimationAt;
        m.frameTime = ViewerFrameTime;
        m.nextFrame = ViewerNextFrame;
        m.showFrame = ViewerShowFrame;
        m.part = ViewerPart;
        m.anchor = ViewerAnchor;
        m.behind = 1;
        return m;
    }();
    return d;
}

const colours::Description &Colours() {
    static const colours::Description d = [] {
        colours::Description c;
        static constexpr const char *kNames[10] = {"P", "K", "S", "HS", "D", "Start+P", "Start+K", "Start+S", "Start+HS", "Start+D"};
        for (int i = 0; i < gg::kColourSets && i < 10; i++) {
            c.sets.push_back(kNames[i]);
        }
        c.format = colours::Format::Argb1555;
        c.rows = 0xFFFF; // 16 rows of 16 colors (256-color fighter palettes: P1 rows 0..15, P2 rows 16..31)
        c.slots = [](Naomi &naomi) {
            std::vector<colours::Description::Slot> out;
            if (!gg::kPaletteTables || !Read<uint8_t>(naomi, gg::kRoundPhase)) {
                return out;
            }
            constexpr int kCount = static_cast<int>(std::size(gg::kCharacterNames));
            for (int side = 0; side < 2; side++) {
                const int ch = static_cast<int>(Read<uint16_t>(naomi, gg::kCharacters + static_cast<uint32_t>(side) * 2)) - 1;
                const int col = Read<uint8_t>(naomi, gg::kColourIndex + static_cast<uint32_t>(side));
                const uint32_t tbl = ch >= 0 && ch < kCount ? Read<uint32_t>(naomi, gg::kPaletteTables + static_cast<uint32_t>(ch) * 4) : 0;
                if (ch >= 0 && ch < kCount && col < gg::kColourSets && InRam(tbl)) {
                    out.push_back({side, ch, col, side * 16, 0});
                }
            }
            return out;
        };
        c.palette = [](Naomi &naomi, int character, int set, int row, uint32_t out[colours::kInRow]) {
            constexpr int kCount = static_cast<int>(std::size(gg::kCharacterNames));
            if (!gg::kPaletteTables || character < 0 || character >= kCount || set < 0 || set >= gg::kColourSets || row < 0 || row >= 16) {
                return false;
            }
            const uint32_t tbl = Read<uint32_t>(naomi, gg::kPaletteTables + static_cast<uint32_t>(character) * 4);
            if (!InRam(tbl)) {
                return false;
            }
            const uint32_t ent = Read<uint32_t>(naomi, tbl + static_cast<uint32_t>(set) * 4);
            if (!InRam(ent)) {
                return false;
            }
            const uint32_t at = ent + 12 + static_cast<uint32_t>(row) * 32;
            if (!InRam(at) || !InRam(at + 30)) {
                return false;
            }
            for (int i = 0; i < colours::kInRow; i++) {
                out[i] = colours::Unpack(Read<uint16_t>(naomi, at + static_cast<uint32_t>(i * 2)), colours::Format::Argb1555);
            }
            return true;
        };
        return c;
    }();
    return d;
}
