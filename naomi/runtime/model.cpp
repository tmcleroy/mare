// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp; from neogecomp's runtime/model.cpp.
#include "model.h"

#include "../machine/naomi.h"
#include "colour_editor.h"
#include "colours.h"
#include "game.h"
#include "image_files.h"
#include "model_panel.h"
#include "session.h"
#include "state.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <iterator>
#include <mutex>
#include <thread>

namespace naomicomp::model {

namespace {
    constexpr int kWidth = 640, kHeight = 480;
    constexpr uint16_t kStart1 = 0x8000, kUp = 0x2000, kDown = 0x1000, kLeft = 0x0800, kRight = 0x0400;
    constexpr uint16_t kButton1 = 0x0200, kButton2 = 0x0100, kButton3 = 0x0080, kButton4 = 0x0040;
    // The "Size" choice, in quarters: the character's own size first (the default), then larger, and round to the smaller
    constexpr int kSizes[] = {4, 6, 8, 12, 16, 24, 32, 48, 64, 100, 1, 2, 3};
    // The "Speed" choice: how many times longer an animation's frames are shown
    constexpr int kSlowBy[] = {1, 2, 4, 8};
    constexpr int kFramesASecond = 60;
    constexpr int kNamedFor = 120;                    // frames an animation's name is shown for after it changes
    constexpr int kLongestFrame = 3 * kFramesASecond; // a frame the game holds longer is shown for this
    constexpr int kHeldFirst = 20, kHeldEvery = 8;    // frames a direction is held before it repeats, and between repeats
    constexpr int kFasterAfter = 90, kFasterEvery = 3; //   and held longer still
    constexpr int kSettledFor = 24;                   // frames a character or stage chosen is left alone before it is gone to
    constexpr int kArrivedFor = 90;                   // frames of the round before the viewer shows (the round's call over)
    // The exports: frames of the game each frame of an animation is shown for, past the ones the picture is behind, before
    // its picture is taken, the most frames an animation is taken to, the most a sheet has across,
    // how long what was saved is said for, and the sizes
    constexpr int kSettleFrames = 2, kMostExportFrames = 256, kSheetAcross = 8, kSaidFor = 4 * kFramesASecond;
    constexpr int kExportSizes[] = {1, 2, 3, 4, 6, 8, 12, 16};
    // The plain backgrounds, after the stages (the green for a video editor's key)
    struct PlainColour {
        const char *name;
        uint32_t colour;
    };
    constexpr PlainColour kPlain[] = {{"White", 0xFFFFFFFFu}, {"Black", 0xFF000000u}, {"Grey", 0xFF808080u}, {"Green", 0xFF40B100u}};
    constexpr int kPlainCount = static_cast<int>(std::size(kPlain));
    constexpr int kStillMost = 8;   // (the check: frames without a new picture before nothing counts as shown)
    constexpr int kReportShown = 3; // (the check: the most frames of the game a frame is shown for)
    constexpr int kPanelShift = 88; // how far right the larger sizes are drawn while the panel is at the left
    constexpr int kPanStep = 6;     // pixels of the picture a frame the view is moved

    const Description *Described() {
        return ThisGame().model;
    }
    const Description &D() {
        return *ThisGame().model;
    }
    int g_choices = 0; // the "Animation" choice's count: standing and every list's
    size_t g_firstCommand = SIZE_MAX; // the page's commands in the menu's list: Command's, in turn
    size_t g_editCommand = SIZE_MAX;  // the color editor's commands: EditStart, EditFolder, EditReload
    bool g_editing = false;           // the viewer is the color editor's
    std::vector<int> *g_values = nullptr;
    std::string g_folder; // (the player's saves')

    enum Choice { kCharacter, kBackground, kSize, kAnimation, kPlayAll, kSpeed, kRepeat, kPanelOn, kExportSize, kExportSvg, kRows };
    constexpr const char *kNames[kRows] = {"model_character", "model_background", "model_size", "model_animation", "model_all",
                                           "model_speed", "model_repeat", "model_panel",
                                           "model_export_size", "model_export_svg"};
    size_t g_at[kRows] = {};

    struct Frame {
        uint32_t at;
        int time;
    };
    struct State {
        int character = 0;  // who the viewer was begun with (the choice)
        int stage = 0;      //   and on which stage (what is shown may be a plain colour)
        int background = 0; // (the choice shown now)
        bool begun = false; // (there, the character put in its place)
        int readyFor = 0;   // frames the round has been under way
        // The animation shown (0: none, the character stands): its choice, its frames, the frame shown, how long that one
        // has left, and how long the last is still held for before the animation starts again
        int choice = 0;
        std::vector<Frame> frames;
        int from = 0; // (the frame it goes on from after its last)
        int frame = 0, left = 0, held = 0;
        std::vector<int> all; // every animation the character has
        int named = 0;        // frames the animation's name is still shown for
        float anchorX = kWidth / 2, anchorY = kHeight - 48; // where the character stands in the picture being made
        std::vector<std::pair<float, float>> anchors;       // (and as the RAM had it, the last frames')
        int size = 4;
        bool seen = false; // the character was in the last picture made
        Command exportWanted = Command::None; // (SavePicture or SaveAnimation: asked for, made after the next frame)
        uint64_t scenes = 0;                  // (pictures made)
        std::string said;
        int saidFor = 0;
        int changedFor = 0; // frames since a character or stage was chosen that is not the one here
    } g;
    // What the player does with the viewer, kept as it begins again with another character
    enum Row { kRowCharacter, kRowBackground, kRowSize, kRowAnimation, kRowFrame, kRowAll, kRowSpeed, kRowRepeat, kRowPicture, kRowSaveAll, kPanelRows };
    struct Ui {
        bool playing = false; // the controls are the character's, not the panel's
        bool paused = false;
        int row = kRowAnimation;
        int panX = 0, panY = 0;
        uint32_t held = 0, before = 0;     // player 1's controls, this frame and the last
        uint32_t way = 0;                  // the direction held, and for how many frames
        int wayFor = 0;
        // (the color editor's) A color being pointed at on the character: where in the picture, and what was chosen before;
        // whether the view was moved while button 2 was held (a press of it that moved nothing undoes)
        bool picking = false, moved = false, undo = false;
        int pickX = 320, pickY = 240, pickBefore = 0;
        int hintFor = 0;                   // frames the hints of the panel put away, or of playing, are still shown for
    } ui;
        constexpr int kHintFor = 4 * kFramesASecond;

    int Value(const std::vector<int> &values, Choice c) {
        return g_at[c] < values.size() ? values[g_at[c]] : 0;
    }
    std::vector<int> &Values() {
        static std::vector<int> none;
        return g_values ? *g_values : none;
    }
    template<size_t N> int Pick(const int (&from)[N], int value) {
        return from[std::clamp(value, 0, static_cast<int>(N) - 1)];
    }
    int Stages() {
        return static_cast<int>(D().stages.size());
    }
    bool Plain() {
        return g.background >= Stages();
    }
    int Character(const std::vector<int> &values) {
        return std::clamp(Value(values, kCharacter), 0, static_cast<int>(D().characters.size()) - 1);
    }
    int Background(const std::vector<int> &values) {
        return std::clamp(Value(values, kBackground), 0, Stages() + kPlainCount - 1);
    }

    // --- The animations ---
    uint32_t AnimationAt(Naomi &b, int choice) {
        return choice >= 1 && choice < g_choices ? D().animationAt(b, (choice - 1) / D().perList, (choice - 1) % D().perList) : 0;
    }
    // The animation after `choice` (or before it) that the character has, going round from the last to the first
    int Step(int choice, int by) {
        if (g.all.empty()) {
            return 0;
        }
        const int count = static_cast<int>(g.all.size());
        const auto at = std::lower_bound(g.all.begin(), g.all.end(), choice);
        const int place = static_cast<int>(at - g.all.begin()) + (by > 0 && (at == g.all.end() || *at != choice) ? -1 : 0);
        return g.all[static_cast<size_t>(((place + by) % count + count) % count)];
    }
    int FrameTime(Naomi &b, uint32_t frame) {
        return std::clamp(D().frameTime(b, frame), 1, kLongestFrame);
    }
    const std::vector<std::string> &FeatureNames() {
        static const std::vector<std::string> names = [] {
            std::vector<std::string> list;
            for (const recomp::FeatureInfo &f : AllFeatures()) {
                list.push_back(f.name);
            }
            return list;
        }();
        return names;
    }
    std::string AnimationName(int choice) {
        return std::string(1, static_cast<char>('A' + (choice - 1) / D().perList)) + std::to_string((choice - 1) % D().perList);
    }

    void SetChoice(std::vector<int> &values, Choice c, int value) {
        if (g_at[c] < values.size() && values[g_at[c]] != value) {
            values[g_at[c]] = value;
        }
    }
    // The animation of a choice taken up from its first frame (0: the character stands)
    void Take(Naomi &b, int choice) {
        const uint32_t first = AnimationAt(b, choice);
        g.frames.clear();
        g.frame = g.held = g.from = 0;
        g.choice = first ? choice : 0;
        g.named = first ? kNamedFor : 0;
        for (uint32_t at = first; at && static_cast<int>(g.frames.size()) < kMostExportFrames;) {
            g.frames.push_back({at, FrameTime(b, at)});
            const uint32_t next = D().nextFrame(b, at);
            // (its end, or back to an earlier frame)
            const auto was = std::find_if(g.frames.begin(), g.frames.end(), [&](const Frame &f) { return f.at == next; });
            if (!next || was != g.frames.end()) {
                g.from = next ? static_cast<int>(was - g.frames.begin()) : 0;
                break;
            }
            at = next;
        }
        if (first) {
            g.left = g.frames[0].time;
        } else {
            D().showFrame(b, 0);
        }
    }
    int SlowBy(const std::vector<int> &values) {
        return Pick(kSlowBy, Value(values, kSpeed));
    }

    // The animation chosen, shown: gone through, and its frame put in the fighter's block
    bool ToReport();
    void ShowAnimation(Naomi &b, std::vector<int> &values) {
        const bool all = Value(values, kPlayAll) > 0 && !ui.playing;
        int choice = ui.playing ? 0 : std::clamp(Value(values, kAnimation), 0, g_choices - 1);
        // (one the character has not got: the next it has; "Play all" with nothing chosen: the first)
        if (choice ? !std::binary_search(g.all.begin(), g.all.end(), choice) : all) {
            choice = Step(choice, 1);
            SetChoice(values, kAnimation, choice);
        }
        const int slowBy = SlowBy(values);
        const auto take = [&] {
            Take(b, choice);
            for (size_t n = 0; ToReport() && n < g.frames.size(); n++) { // (the check: each frame briefly, the first until it is drawn)
                g.frames[n].time = std::min(g.frames[n].time, kReportShown) + (n ? 0 : D().behind);
                g.left = n ? g.left : g.frames[n].time;
            }
        };
        if (choice != g.choice) {
            take();
            g.left *= slowBy;
        } else if (g.choice && !ui.paused) {
            const int last = static_cast<int>(g.frames.size()) - 1;
            const auto go = [&](int frame) {
                g.frame = frame;
                g.left = g.frames[static_cast<size_t>(frame)].time * slowBy;
            };
            g.left = std::min(g.left, g.frames[static_cast<size_t>(g.frame)].time * slowBy); // (made faster in its middle)
            if (g.held > 0) {
                if (--g.held == 0) {
                    go(0);
                }
            } else if (--g.left <= 0) {
                // (the frame's time is up. After the last: again, after the wait chosen; or with "Play all" the next one)
                const int wait = std::clamp(Value(values, kRepeat), 0, 10) * kFramesASecond;
                if (g.frame < last) {
                    go(g.frame + 1);
                } else if (all && !(wait && g.held == 0)) {
                    choice = Step(choice, 1);
                    SetChoice(values, kAnimation, choice);
                    take();
                    g.left *= slowBy;
                } else if (wait) {
                    g.held = wait;
                } else {
                    go(g.from);
                }
            }
        }
        if (g.choice) {
            D().showFrame(b, g.frames[static_cast<size_t>(g.frame)].at);
        }
    }

    // --- The panel ---
    // What the panel shows, for whoever draws it: made once a frame
    Panel g_panel;
    int Ordered(const std::vector<int> &values) { // (the size chosen, by its place from the smallest)
        const int size = Pick(kSizes, Value(values, kSize));
        return static_cast<int>(std::count_if(std::begin(kSizes), std::end(kSizes), [&](int s) { return s < size; }));
    }
    void SetOrdered(std::vector<int> &values, int place) {
        for (size_t n = 0; n < std::size(kSizes); n++) {
            if (std::count_if(std::begin(kSizes), std::end(kSizes), [&](int s) { return s < kSizes[n]; }) ==
                std::clamp(place, 0, static_cast<int>(std::size(kSizes)) - 1)) {
                SetChoice(values, kSize, static_cast<int>(n));
            }
        }
    }
    int Choices(Choice c) {
        const std::vector<std::string> &names = AllFeatures()[g_at[c]].choices;
        return names.empty() ? 2 : static_cast<int>(names.size());
    }
    // A row's choice changed by one, round from the last to the first
    void Turn(std::vector<int> &values, Choice c, int by) {
        const int count = Choices(c);
        SetChoice(values, c, ((Value(values, c) + by) % count + count) % count);
    }
    void StepAnimation(std::vector<int> &values, int by) {
        SetChoice(values, kAnimation, Step(std::clamp(Value(values, kAnimation), 0, g_choices - 1), by));
    }
    void Change(std::vector<int> &values, int row, int by) {
        switch (row) {
        case kRowCharacter: Turn(values, kCharacter, by); break;
        case kRowBackground: Turn(values, kBackground, by); break;
        case kRowSize: SetOrdered(values, Ordered(values) + by); break;
        case kRowAnimation: {
            // (standing is before the first and after the last)
            const int now = Value(values, kAnimation);
            const bool end = !g.all.empty() && now == (by > 0 ? g.all.back() : g.all.front());
            if (end) {
                SetChoice(values, kAnimation, 0);
            } else if (!now && !g.all.empty()) {
                SetChoice(values, kAnimation, by > 0 ? g.all.front() : g.all.back());
            } else {
                StepAnimation(values, by);
            }
            break;
        }
        case kRowFrame:
            if (g.choice) {
                const int count = static_cast<int>(g.frames.size());
                ui.paused = true;
                g.held = 0;
                g.frame = ((g.frame + by) % count + count) % count;
                g.left = g.frames[static_cast<size_t>(g.frame)].time * SlowBy(values);
            }
            break;
        case kRowAll: Turn(values, kPlayAll, by); break;
        case kRowSpeed: Turn(values, kSpeed, by); break;
        case kRowRepeat: Turn(values, kRepeat, by); break;
        default: break;
        }
    }

    // (one direction at a time: at a press, and again while held, faster after a while)
    bool Repeats(uint32_t stick) {
        const bool one = stick == kUp || stick == kDown || stick == kLeft || stick == kRight;
        ui.wayFor = one && stick == ui.way ? ui.wayFor + 1 : 0;
        const bool fresh = one && stick != ui.way;
        ui.way = stick;
        const int every = ui.wayFor >= kFasterAfter ? kFasterEvery : kHeldEvery;
        return fresh || (one && ui.wayFor >= kHeldFirst && (ui.wayFor - kHeldFirst) % every == 0);
    }

    // The color editor's rows that are the viewer's, by colour_editor::FighterRow
    int ViewerRow(int row) {
        switch (row) {
        case colour_editor::kCharacter: return kRowCharacter;
        case colour_editor::kBackground: return kRowBackground;
        case colour_editor::kSize: return kRowSize;
        case colour_editor::kAnimation: return kRowAnimation;
        case colour_editor::kFrame: return kRowFrame;
        case colour_editor::kSpeed: return kRowSpeed;
        default: return -1;
        }
    }

    // Pixel -> PVR palette entry map for color picking (grabbed by MakeScene when entering pick mode)
    struct PickMap {
        bool wanted = false;
        std::vector<int16_t> entries;
    } g_pick;

    void SteerPick(Naomi &b, uint32_t stick, uint32_t pressed) {
        if (pressed & (kButton1 | kButton2)) {
            ui.picking = false;
            if (pressed & kButton2) {
                colour_editor::Choose(b, ui.pickBefore);
            }
            ui.moved = true;
            return;
        }
        ui.wayFor = stick ? ui.wayFor + 1 : 0;
        const int by = ui.wayFor == 1 ? 1 : ui.wayFor < 12 ? 0 : ui.wayFor < 40 ? 2 : 5;
        ui.pickX = std::clamp(ui.pickX + (stick & kRight ? by : stick & kLeft ? -by : 0), 0, kWidth - 1);
        ui.pickY = std::clamp(ui.pickY + (stick & kDown ? by : stick & kUp ? -by : 0), 0, kHeight - 1);
        if (g_pick.entries.size() == static_cast<size_t>(kWidth) * kHeight) {
            const int entry = g_pick.entries[static_cast<size_t>(ui.pickY) * kWidth + static_cast<size_t>(ui.pickX)];
            if (entry >= 0) {
                colour_editor::Point(b, colours::EntryOf(b, entry));
            }
        }
    }

    void SteerEditor(Naomi &b, std::vector<int> &values, uint32_t pressed) {
        const uint32_t stick = ui.held & (kUp | kDown | kLeft | kRight);
        colour_editor::Compare((ui.held & kButton3) != 0);
        if (ui.picking) {
            SteerPick(b, stick, pressed);
            return;
        }
        if (pressed & kButton2) {
            ui.moved = false;
        }
        if (ui.held & kButton2) {
            const int dx = stick & kRight ? -kPanStep : stick & kLeft ? kPanStep : 0;
            const int dy = stick & kDown ? -kPanStep : stick & kUp ? kPanStep : 0;
            ui.panX = std::clamp(ui.panX + dx, -60 * g.size, 60 * g.size);
            ui.panY = std::clamp(ui.panY + dy, -60 * g.size, 60 * g.size);
            ui.moved = ui.moved || dx || dy;
            ui.way = stick;
            ui.wayFor = 0;
            ui.undo = true;
            return;
        }
        if (ui.undo && !ui.moved) {
            colour_editor::Undo(b);
        }
        ui.undo = false;
        if (pressed & kButton4) {
            colour_editor::NextPage();
            ui.hintFor = kHintFor;
        }
        const colour_editor::Page page = colour_editor::ShownPage();
        if (pressed & kButton1) {
            if (page == colour_editor::kColours || page == colour_editor::kSet) {
                if (!colour_editor::Act(b)) {
                    ui.picking = true;
                    ui.paused = ui.paused || g.choice;
                    ui.pickBefore = colour_editor::Chosen();
                    const bool large = g.size > 8;
                    ui.pickX = std::clamp(static_cast<int>(std::lround(large ? kWidth / 2.0f : g.anchorX)) + ui.panX + (g.size > 4 ? kPanelShift : 0), 0, kWidth - 1);
                    ui.pickY = std::clamp(static_cast<int>(std::lround(large ? kHeight / 2.0f : g.anchorY - 100.0f * g.size / 4.0f)) + ui.panY, 0, kHeight - 1);
                    ui.wayFor = 0;
                    g_pick.wanted = true;
                    return;
                }
            } else if (g.choice) {
                ui.paused = !ui.paused;
            }
        }
        const bool held = ui.wayFor > 0;
        if (!Repeats(stick)) {
            return;
        }
        const int across = stick == kRight ? 1 : stick == kLeft ? -1 : 0, down = stick == kDown ? 1 : stick == kUp ? -1 : 0;
        if (page == colour_editor::kHidden) {
            Change(values, across ? (ui.paused ? kRowFrame : kRowAnimation) : kRowSize, across ? across : -down);
        } else if (down) {
            for (size_t n = 0; n < g_panel.rows.size(); n++) {
                colour_editor::Down(down);
                const size_t row = static_cast<size_t>(colour_editor::Row());
                if (row >= g_panel.rows.size() || !g_panel.rows[row].dim) {
                    break;
                }
            }
        } else if (page != colour_editor::kFighter) {
            colour_editor::Across(b, across, held && ui.wayFor > 0);
        } else if (colour_editor::Row() == colour_editor::kButton) {
            colour_editor::StepButton(b, across);
        } else {
            Change(values, ViewerRow(colour_editor::Row()), across);
        }
    }

    // Player 1's controls, a frame of them: the panel's, or none of them while the character is being played
    void Steer(Naomi &b, std::vector<int> &values) {
        const uint32_t pressed = ui.held & ~ui.before;
        ui.before = ui.held;
        if (ui.held == ~0u) { // (the viewer's first frame, the controls not read yet: they would move the view)
            return;
        }
        if (ui.hintFor > 0) {
            ui.hintFor--;
        }
        if (pressed & kStart1) {
            ui.playing = !ui.playing;
            ui.paused = false;
            ui.hintFor = kHintFor;
            ui.picking = false;
            colour_editor::Compare(false);
        }
        if (ui.playing) {
            return;
        }
        if (g_editing) {
            SteerEditor(b, values, pressed);
            return;
        }
        const uint32_t stick = ui.held & (kUp | kDown | kLeft | kRight);
        if (ui.held & kButton2) {
            // (held: the stick moves the view)
            ui.panX = std::clamp(ui.panX + (stick & kRight ? -kPanStep : stick & kLeft ? kPanStep : 0), -60 * g.size, 60 * g.size);
            ui.panY = std::clamp(ui.panY + (stick & kDown ? -kPanStep : stick & kUp ? kPanStep : 0), -60 * g.size, 60 * g.size);
            ui.way = stick;
            ui.wayFor = 0;
            return;
        }
        const bool shown = Value(values, kPanelOn) == 0;
        if (pressed & kButton4) {
            SetChoice(values, kPanelOn, shown ? 1 : 0);
            ui.hintFor = kHintFor;
        }
        if (pressed & kButton3) {
            ui.panX = ui.panY = 0;
            if (D().begin) {
                D().begin(b); // (and the character back in the middle of the stage)
            }
        }
        if (pressed & kButton1) {
            if (shown && (ui.row == kRowPicture || ui.row == kRowSaveAll)) {
                g.exportWanted = ui.row == kRowPicture ? Command::SavePicture : Command::SaveAnimation;
            } else if (g.choice) {
                ui.paused = !ui.paused;
            }
        }
        if (!Repeats(stick)) {
            return;
        }
        const int across = stick == kRight ? 1 : stick == kLeft ? -1 : 0, down = stick == kDown ? 1 : stick == kUp ? -1 : 0;
        if (shown) {
            for (int n = 0; down && n < kPanelRows; n++) { // (past the rows with nothing to change just now)
                ui.row = (ui.row + down + kPanelRows) % kPanelRows;
                if (static_cast<size_t>(ui.row) >= g_panel.rows.size() || !g_panel.rows[static_cast<size_t>(ui.row)].dim) {
                    break;
                }
            }
            if (across) {
                Change(values, ui.row, across);
            }
        } else if (across) {
            Change(values, ui.paused ? kRowFrame : kRowAnimation, across);
        } else {
            Change(values, kRowSize, -down);
        }
    }

    void MakePanel(Naomi &b, const std::vector<int> &values) {
        Panel p;
        const auto named = [&](Choice c) {
            const std::vector<std::string> &names = AllFeatures()[g_at[c]].choices;
            const int value = Value(values, c);
            return names.empty() ? std::string(value ? "On" : "Off") : names[static_cast<size_t>(std::clamp(value, 0, static_cast<int>(names.size()) - 1))];
        };
        const bool editorHidden = g_editing && (colour_editor::ShownPage() == colour_editor::kHidden || ui.picking);
        p.shown = !ui.playing && (g_editing ? !editorHidden : Value(values, kPanelOn) == 0);
        p.picking = g_editing && ui.picking;
        p.pickX = ui.pickX;
        p.pickY = ui.pickY;
        if (g.saidFor > 0) {
            p.note = g.said;
        }
        if (ui.playing) {
            if (ui.hintFor) {
                p.hints = {{"START", g_editing ? "Back to the editor" : "Back to the viewer"}};
            }
        } else if (g_editing && ui.picking) {
            p.hints = {{"Stick", "Point"}, {D().buttons[0], "Take"}, {D().buttons[1], "Cancel"}};
        } else if (!p.shown) {
            if (ui.hintFor) {
                p.hints = {{D().buttons[3], "Panel"}, {"<>", ui.paused ? "Frame" : "Animation"}, {"^v", "Size"}, {D().buttons[0], ui.paused ? "Play" : "Pause"}};
            }
            if (g.named > 0 && g.choice && p.note.empty()) {
                p.note = AnimationName(g.choice);
            }
        } else if (g_editing) {
            const colour_editor::Page page = colour_editor::ShownPage();
            const std::string aWhat = page == colour_editor::kColours ? "Pick" : page == colour_editor::kSet ? "Do" : ui.paused ? "Play" : "Pause";
            p.hints = {{D().buttons[0], aWhat}, {D().buttons[1], "Undo / Move"}, {D().buttons[2], "Compare"},
                       {D().buttons[3], page == colour_editor::kSet ? "Hide" : "Page"}, {"START", "Try"}};
            const int place = static_cast<int>(std::lower_bound(g.all.begin(), g.all.end(), g.choice) - g.all.begin()) + 1;
            std::string frame = "-";
            if (g.choice) {
                frame = std::to_string(g.frame + 1) + "/" + std::to_string(g.frames.size()) + "  " +
                        std::to_string(g.frames[static_cast<size_t>(g.frame)].time) + "f" + (ui.paused ? "  Paused" : "");
            }
            std::vector<Panel::Row> viewer(colour_editor::kFighterRows);
            viewer[colour_editor::kCharacter] = {"Character", D().characters[static_cast<size_t>(Character(values))], false, false, Value(values, kCharacter) != 0};
            viewer[colour_editor::kBackground] = {"Background", named(kBackground), false, false, Value(values, kBackground) != 0};
            viewer[colour_editor::kSize] = {"Size", named(kSize), false, false, Value(values, kSize) != 0};
            viewer[colour_editor::kAnimation] = {"Animation", g.choice ? AnimationName(g.choice) + "  " + std::to_string(place) + "/" + std::to_string(g.all.size()) : "Standing", false, true, Value(values, kAnimation) != 0};
            viewer[colour_editor::kFrame] = {"Frame", frame, !g.choice, false, g.choice && ui.paused};
            viewer[colour_editor::kSpeed] = {"Speed", named(kSpeed), false, false, Value(values, kSpeed) != 0};
            colour_editor::Fill(b, p, std::move(viewer));
        } else {
            const bool save = ui.row == kRowPicture || ui.row == kRowSaveAll;
            p.hints = {{D().buttons[0], save ? "Save" : ui.paused ? "Play" : "Pause"},
                       {std::string(D().buttons[1]) + "+stick", "Move"},
                       {D().buttons[2], "Center"},
                       {D().buttons[3], "Hide"},
                       {"START", "Control them"}};
            p.title = "Model viewer";
            const int place = static_cast<int>(std::lower_bound(g.all.begin(), g.all.end(), g.choice) - g.all.begin()) + 1;
            std::string frame = "-";
            if (g.choice) {
                frame = std::to_string(g.frame + 1) + "/" + std::to_string(g.frames.size()) + "  " +
                        std::to_string(g.frames[static_cast<size_t>(g.frame)].time) + "f" + (ui.paused ? "  Paused" : "");
                for (const Frame &f : g.frames) {
                    p.times.push_back(f.time);
                }
                p.frame = g.frame;
                p.paused = ui.paused;
            }
            p.chosen = ui.row;
            p.rows.resize(kPanelRows);
            p.rows[kRowCharacter] = {"Character", D().characters[static_cast<size_t>(Character(values))]};
            p.rows[kRowBackground] = {"Background", named(kBackground)};
            p.rows[kRowSize] = {"Size", named(kSize)};
            p.rows[kRowAnimation] = {"Animation", g.choice ? AnimationName(g.choice) + "  " + std::to_string(place) + "/" + std::to_string(g.all.size()) : "Standing", false, true};
            p.rows[kRowFrame] = {"Frame", frame, !g.choice};
            p.rows[kRowAll] = {"Play all", named(kPlayAll)};
            p.rows[kRowSpeed] = {"Speed", named(kSpeed)};
            p.rows[kRowRepeat] = {"Repeat after", named(kRepeat)};
            p.rows[kRowPicture] = {"Save picture", "", false, true};
            p.rows[kRowSaveAll] = {"Save animation", "", !g.choice};
            for (const auto &[row, choice] : {std::pair{kRowCharacter, kCharacter}, {kRowBackground, kBackground}, {kRowSize, kSize}, {kRowAnimation, kAnimation},
                                              {kRowAll, kPlayAll}, {kRowSpeed, kSpeed}, {kRowRepeat, kRepeat}}) {
                p.rows[static_cast<size_t>(row)].changed = Value(values, choice) != 0;
            }
            p.rows[kRowFrame].changed = g.choice && ui.paused;
        }
        g_panel = std::move(p);
    }

    // --- The picture ---
    video::ModelView g_view;
    // An export's picture: asked for (the character of the next picture made, by itself) and what came
    struct Grab {
        bool wanted = false;
        video::ModelPicture picture;
    } g_grab;
    // Where the character is made larger about, and where that place goes: its feet for the smaller sizes; for the larger
    // ones a place in its middle, put in the middle of the picture, so that it is not all legs
    void Place(const std::vector<int> &values) {
        const bool large = g.size > 8;
        g_view.scale = static_cast<float>(g.size) / 4;
        g_view.fromX = g.anchorX;
        g_view.fromY = g.anchorY - static_cast<float>(large ? D().largeLift : 0);
        g_view.toX = (large ? kWidth / 2 : g.anchorX) + static_cast<float>(ui.panX + (g_panel.shown && g.size > 4 ? kPanelShift : 0));
        g_view.toY = (large ? kHeight / 2 : g.anchorY) + static_cast<float>(ui.panY);
        g_view.plain = Plain();
        g_view.plainColour = Plain() ? kPlain[g.background - Stages()].colour : 0;
        g_view.shadow = g.size == 4 && !ui.panX && !ui.panY && !Plain();
        (void)values;
    }
    // A picture's lists, as the board is about to draw them (Naomi::onScene)
    bool MakeScene(Naomi &naomi, const Pvr &pvr, std::vector<uint32_t> &out) {
        if (!g.begun) {
            return false; // (the viewer is over)
        }
        g.scenes++;
        if (D().look) {
            D().look(naomi);
        }
        video::LogModelScene(pvr.renderData, g_view, pvr.renders);
        int seen = 0;
        out = video::ModelScene(pvr.renderData, g_view, seen);
        g.seen = seen > 0;
        if (g_grab.wanted) {
            g_grab.wanted = false;
            g_grab.picture = video::DrawModel(pvr, pvr.renderData, g_view);
        }
        if (g_pick.wanted) {
            g_pick.wanted = false;
            g_pick.entries = video::ModelEntries(pvr, pvr.renderData, g_view);
        }
        return true;
    }

    // --- The exports: the picture shown, or every frame of the animation shown, as files in the player's folder ---

    struct Taken {
        video::ModelPicture picture;
        int anchorX = 0, anchorY = 0;
        int time = 0; // sixtieths of a second it is shown for
    };

    // A UTF-8 name as a path (a folder with an accent, on Windows)
    std::filesystem::path PathOf(const std::string &text) {
        return std::filesystem::path(std::u8string(text.begin(), text.end()));
    }
    std::string Folder() {
        return (g_folder.empty() ? std::string(".") : g_folder) + "/exports/";
    }
    std::string CharacterName() {
        std::string name = D().characters[static_cast<size_t>(g.character)];
        while (!name.empty() && (name.back() == '.' || name.back() == ' ')) {
            name.pop_back(); // (Windows will not have them at the end)
        }
        return name;
    }

    // What was saved, said over the picture: from the frame, or from the thread writing the files
    std::mutex g_sayLock;
    std::string g_toSay;
    bool g_saying = false;
    std::atomic<bool> g_writing{false}; // (an export's files are being written)
    void Say(const std::string &text) {
        std::lock_guard<std::mutex> lock(g_sayLock);
        g_toSay = text;
        g_saying = true;
        fprintf(stderr, "model viewer: %s\n", text.c_str());
    }
    void TakeSaid() {
        std::lock_guard<std::mutex> lock(g_sayLock);
        if (g_saying) {
            g.said = g_toSay;
            g.saidFor = g_writing ? 1 << 30 : kSaidFor; // ("saving" stays until it is done)
            g_saying = false;
        } else if (g.saidFor > 0) {
            g.saidFor--;
        }
    }

    // Frames taken as pictures of one size, the character standing in the same place in each: as small as holds all of
    // them, at the board's own size (made larger as they are written). (anchorX and anchorY: where it stands in them.)
    std::vector<image_files::Picture> Cut(const std::vector<Taken> &taken, int &anchorX, int &anchorY) {
        int left = 1 << 20, top = 1 << 20, right = -(1 << 20), bottom = -(1 << 20); // (from the anchor)
        for (const Taken &one : taken) {
            const int width = one.picture.width;
            for (int y = 0; y < one.picture.height; y++) {
                for (int x = 0; x < width; x++) {
                    if (one.picture.pixels[static_cast<size_t>(y) * width + x]) {
                        left = std::min(left, x - one.anchorX);
                        right = std::max(right, x - one.anchorX);
                        top = std::min(top, y - one.anchorY);
                        bottom = std::max(bottom, y - one.anchorY);
                    }
                }
            }
        }
        std::vector<image_files::Picture> pictures;
        if (right < left) {
            return pictures; // (nothing drawn in any of them)
        }
        anchorX = -left;
        anchorY = -top;
        for (const Taken &one : taken) {
            image_files::Picture picture;
            picture.width = right - left + 1;
            picture.height = bottom - top + 1;
            picture.pixels.assign(static_cast<size_t>(picture.width) * picture.height, 0);
            for (int y = 0; y < picture.height; y++) {
                for (int x = 0; x < picture.width; x++) {
                    const int fromX = x + left + one.anchorX, fromY = y + top + one.anchorY;
                    if (fromX >= 0 && fromX < one.picture.width && fromY >= 0 && fromY < one.picture.height) {
                        picture.pixels[static_cast<size_t>(y) * picture.width + x] = one.picture.pixels[static_cast<size_t>(fromY) * one.picture.width + fromX];
                    }
                }
            }
            pictures.push_back(std::move(picture));
        }
        return pictures;
    }

    // The picture shown: the character as it is now, by itself
    void ExportPicture(const std::vector<int> &values) {
        if (!g.seen) {
            Say("NOTHING TO SAVE: THE CHARACTER IS NOT SHOWN");
            return;
        }
        int anchorX = 0, anchorY = 0;
        const std::vector<image_files::Picture> pictures = Cut({{std::move(g_grab.picture), static_cast<int>(std::lround(g.anchorX)), static_cast<int>(std::lround(g.anchorY)), 0}}, anchorX, anchorY);
        const std::string folder = Folder(), name = CharacterName() + (g.choice ? " " + AnimationName(g.choice) : "");
        std::error_code error;
        std::filesystem::create_directories(PathOf(folder), error);
        std::string file = name;
        for (int n = 2; std::filesystem::exists(PathOf(folder + file + ".png"), error); n++) {
            file = name + " " + std::to_string(n);
        }
        const bool saved = !pictures.empty() && image_files::WritePng(folder + file + ".png", pictures[0], Pick(kExportSizes, Value(values, kExportSize)));
        const bool svg = saved && Value(values, kExportSvg) > 0;
        if (svg) {
            const int size = Pick(kExportSizes, Value(values, kExportSize));
            if (!image_files::WriteSvg(folder + file + ".svg", pictures[0], pictures[0].width * size, pictures[0].height * size)) {
                Say("NOT SAVED");
                return;
            }
        }
        Say(saved ? "SAVED  exports/" + file + (svg ? ".png .svg" : ".png") : "NOT SAVED");
    }

    // Every frame of the animation shown, each put in the fighter's block and the game run until the picture is its; the
    // board is then put back as it was. From its first frame to its end, or to where it goes back to an earlier one
    void ExportAnimation(Naomi &b, const std::vector<int> &values) {
        if (!g.choice) {
            Say("CHOOSE AN ANIMATION TO SAVE (STANDING IS THE GAME'S OWN)");
            return;
        }
        std::vector<Taken> taken;
        std::vector<uint8_t> kept;
        {
            Archive ar(kept, true);
            b.Serialize(ar);
        }
        const JvsInputs held = b.mie.inputs;
        const size_t sound = b.aica.audio.size();
        std::function<void(Pvr &)> drawer = std::move(b.onRender);
        b.onRender = [](Pvr &) {};
        const auto now = g_view;
        for (const Frame &frame : g.frames) {
            Taken one;
            const int frames = D().behind + kSettleFrames;
            for (int n = 0; n < frames + 6; n++) {
                b.mie.inputs.player[0] = b.mie.inputs.player[1] = 0;
                if (D().keep) {
                    D().keep(b);
                }
                D().showFrame(b, frame.at);
                float x = 0, y = 0;
                D().anchor(b, x, y);
                one.anchorX = static_cast<int>(std::lround(x));
                one.anchorY = static_cast<int>(std::lround(y));
                if (n + 1 == frames) {
                    g_grab = {true, {}};
                }
                std::vector<int> quiet = values;
                session::Values(quiet, FeatureNames());
                SetFrame(b, quiet);
                b.RunFrame();
                if (n + 1 >= frames && !g_grab.wanted) { // (a game that draws every other frame: the next it does)
                    break;
                }
            }
            one.picture = std::move(g_grab.picture);
            one.time = frame.time;
            taken.push_back(std::move(one));
        }
        g_view = now;
        g_grab = {};
        {
            Archive ar(kept, false);
            b.Serialize(ar);
        }
        b.onRender = std::move(drawer);
        b.mie.inputs = held;
        b.aica.audio.resize(std::min(sound, b.aica.audio.size()));
        int anchorX = 0, anchorY = 0;
        std::vector<image_files::Picture> pictures = Cut(taken, anchorX, anchorY);
        if (pictures.empty()) {
            Say("NOTHING TO SAVE: THE CHARACTER IS NOT DRAWN IN IT");
            return;
        }
        // (a folder of its own: "name", or "name 2" and on if there is one already)
        const std::string animation = AnimationName(g.choice), name = CharacterName() + " " + animation;
        std::string shown = name;
        std::error_code error;
        for (int n = 2; std::filesystem::exists(PathOf(Folder() + shown), error); n++) {
            shown = name + " " + std::to_string(n);
        }
        const std::string folder = Folder() + shown + "/";
        std::filesystem::create_directories(PathOf(folder), error);
        if (error) {
            Say("NOT SAVED: NO FOLDER");
            return;
        }
        // (the animated files play at the viewer's speed; the frames' own times, in animation.json, stay the game's)
        const bool svg = Value(values, kExportSvg) > 0;
        const int slowBy = SlowBy(values), size = Pick(kExportSizes, Value(values, kExportSize));
        const int wide = pictures[0].width, tall = pictures[0].height, count = static_cast<int>(pictures.size());
        std::vector<int> times;
        std::string frames;
        for (int n = 0; n < count; n++) {
            times.push_back(taken[static_cast<size_t>(n)].time * slowBy);
            char line[96];
            snprintf(line, sizeof line, "%s    {\"file\": \"frame %02d.png\", \"time\": %d}", n ? ",\n" : "", n, taken[static_cast<size_t>(n)].time);
            frames += line;
        }
        // (the sheet: the frames in rows of up to eight, left to right)
        image_files::Picture sheet;
        const int across = std::min(count, kSheetAcross);
        sheet.width = wide * across;
        sheet.height = tall * ((count + kSheetAcross - 1) / kSheetAcross);
        sheet.pixels.assign(static_cast<size_t>(sheet.width) * sheet.height, 0);
        for (int n = 0; n < count; n++) {
            for (int y = 0; y < tall; y++) {
                std::copy_n(&pictures[static_cast<size_t>(n)].pixels[static_cast<size_t>(y) * wide], wide,
                            &sheet.pixels[static_cast<size_t>(n / kSheetAcross * tall + y) * sheet.width + n % kSheetAcross * wide]);
            }
        }
        char head[320];
        snprintf(head, sizeof head,
                 "  \"frames per second\": 60,\n  \"animated files slowed by\": %d,\n  \"scale\": %d,\n  \"width\": %d,\n  \"height\": %d,\n"
                 "  \"anchor\": {\"x\": %d, \"y\": %d},\n  \"sheet columns\": %d,\n  \"frames\": [\n",
                 slowBy, size, wide * size, tall * size, anchorX * size, anchorY * size, across);
        const std::string json = "{\n  \"character\": \"" + CharacterName() + "\",\n  \"animation\": \"" + animation + "\",\n" + head + frames + "\n  ]\n}\n";
        // (the files written on a thread of their own: at the larger sizes they take a while, and the viewer goes on)
        g_writing = true;
        Say("SAVING " + std::to_string(count) + " FRAMES...");
        std::thread([folder, name, shown, size, json, times, count, svg, pictures = std::move(pictures), sheet = std::move(sheet)] {
            bool ok = true;
            char file[32];
            for (int n = 0; n < count; n++) {
                snprintf(file, sizeof file, "frame %02d.png", n);
                ok = image_files::WritePng(folder + file, pictures[static_cast<size_t>(n)], size) && ok;
                if (svg) {
                    const image_files::Picture &picture = pictures[static_cast<size_t>(n)];
                    snprintf(file, sizeof file, "frame %02d.svg", n);
                    ok = image_files::WriteSvg(folder + file, picture, picture.width * size, picture.height * size) && ok;
                }
            }
            if (svg) {
                ok = image_files::WriteSvg(folder + "sheet.svg", sheet, sheet.width * size, sheet.height * size) && ok;
            }
            ok = image_files::WritePng(folder + "sheet.png", sheet, size) && ok;
            ok = image_files::WriteApng(folder + name + ".png", pictures, times, size) && ok;
            ok = image_files::WriteGif(folder + name + ".gif", pictures, times, size) && ok;
            ok = image_files::WriteAll(folder + "animation.json", std::vector<uint8_t>(json.begin(), json.end())) && ok;
            g_writing = false;
            Say(ok ? "SAVED " + std::to_string(count) + " FRAMES  exports/" + shown : "NOT ALL SAVED  exports/" + shown);
        }).detach();
    }

    // --- The check's words (tools/check_model_viewer.sh: NAOMICOMP_REPORT_MODEL=1) ---
    // Each animation as it is left, "model: A34 20 2": the frames it was shown for and how many of them had nothing drawn.
    // Once "Play all" is back at its first, "model: round", an animation with something drawn is saved and the run is
    // over; "model: lost": the round went away under the viewer (the game began again), and it is over at once
    enum class Reporting { Not, Shown, Round, Saving, Over } g_reporting = Reporting::Not;
    bool ToReport() {
        static const bool report = getenv("NAOMICOMP_REPORT_MODEL") != nullptr;
        return report;
    }
    void Report() {
        static int first = 0, shown = 0, frames = 0, empty = 0;
        if (!ToReport()) {
            return;
        }
        if (g_reporting == Reporting::Not) {
            g_reporting = Reporting::Shown;
        }
        // (the picture just made is of the frame before: the animation then shown has it still)
        frames++;
        // (a game that has stopped making pictures shows nothing new, whatever its last one had)
        static uint64_t scenes = 0;
        static int still = 0;
        still = g.scenes == scenes ? still + 1 : 0;
        scenes = g.scenes;
        g.seen = g.seen && still < kStillMost;
        empty += !g.seen && frames > D().behind;
        if (g.choice != shown) {
            if (shown) {
                printf("model: %s %d %d\n", AnimationName(shown).c_str(), std::max(frames - D().behind, 0), empty);
                if (g_reporting == Reporting::Shown && g.choice == first) {
                    printf("model: round\n");
                    g_reporting = Reporting::Round;
                }
            }
            first = first ? first : g.choice;
            shown = g.choice;
            frames = empty = 0;
        }
        if (g_reporting == Reporting::Round && g.seen && frames > kSettleFrames + D().behind) { // (its own by now, not the last one's)
            g.exportWanted = Command::SaveAnimation;
            g_reporting = Reporting::Saving;
        } else if (g_reporting == Reporting::Saving && g.exportWanted == Command::None && g.saidFor > 0 && !g.said.starts_with("SAVING")) {
            g_reporting = Reporting::Over;
        }
    }
} // namespace

bool Reported() {
    return g_reporting == Reporting::Over;
}
void Use(std::vector<int> *values) {
    g_values = values;
    for (size_t c = 0; c < kRows; c++) {
        g_at[c] = FeatureIndex(kNames[c]);
    }
    if (Described()) {
        g_choices = 1 + D().lists * D().perList;
    }
}
void SavesFolder(const std::string &folder) {
    g_folder = folder;
    colours::SavesFolder(folder);
}
std::string ExportsFolder() {
    std::error_code error;
    std::filesystem::create_directories(PathOf(Folder()), error);
    return Folder();
}
std::string PalettesFolder() {
    std::error_code error;
    std::filesystem::create_directories(PathOf(colours::Folder()), error);
    return colours::Folder();
}
Command CommandOf(size_t which) {
    if (Described() && which >= g_firstCommand && which < g_firstCommand + 6) {
        return static_cast<Command>(which - g_firstCommand + 1);
    }
    if (colours::HasColours() && which >= g_editCommand && which < g_editCommand + 3) {
        return static_cast<Command>(static_cast<size_t>(Command::EditStart) + (which - g_editCommand));
    }
    return Command::None;
}
void Do(Command command, Naomi *naomi) {
    if (command == Command::Reset) {
        for (size_t c = 0; c < kRows; c++) {
            SetChoice(Values(), static_cast<Choice>(c), 0);
        }
    } else if (command == Command::SavePicture || command == Command::SaveAnimation) {
        g.exportWanted = command;
    } else if (command == Command::EditReload) {
        const bool on = colour_editor::On();
        if (on && naomi) {
            colour_editor::End(*naomi);
        }
        colours::Reload();
        if (on && naomi) {
            colour_editor::Begin(*naomi, g.character);
        }
    }
}

void Begin(bool again, bool editing) {
    const std::vector<int> &values = Values();
    const int stage = g.stage;
    const std::string said = g.said;
    const int saidFor = g.saidFor;
    g_editing = editing && colours::HasColours();
    g = State();
    g.character = Character(values);
    g.background = Background(values);
    g.stage = !Plain() ? g.background : again ? stage : 0;
    if (again) {
        g.said = said;
        g.saidFor = saidFor;
    } else {
        ui = Ui();
    }
    g_pick = {};
}
bool Changed() {
    // (a plain background needs no other stage)
    const std::vector<int> &values = Values();
    const int background = Background(values);
    const bool changed = Character(values) != g.character || (background < Stages() && background != g.stage);
    g.changedFor = changed ? g.changedFor + 1 : 0;
    return g.changedFor > kSettledFor;
}

void Choose(Naomi &naomi, JvsInputs &inputs, uint64_t frame) {
    const bool press = static_cast<int>(frame % static_cast<uint64_t>(D().every)) < D().press;
    inputs.player[0] = inputs.player[1] = press && !g.readyFor ? D().pressed : 0; // (not once the round is on: they would hit each other)
    D().choose(naomi, g.character, g.stage);
}
bool Arrived(Naomi &naomi) {
    g.readyFor = D().ready(naomi) ? g.readyFor + 1 : 0;
    return g.readyFor > kArrivedFor;
}

int SlowedBy() {
    return ui.playing ? SlowBy(Values()) : 1;
}

bool BeforeFrame(Naomi &naomi, JvsInputs &inputs) {
    if (!D().ready(naomi)) {
        return false;
    }
    std::vector<int> &values = Values();
    ui.held = inputs.player[0];
    inputs.player[1] = 0;
    if (!g.begun) {
        g.begun = true;
        if (D().begin) {
            D().begin(naomi);
        }
        for (int choice = 1; choice < g_choices; choice++) {
            if (AnimationAt(naomi, choice)) {
                g.all.push_back(choice);
            }
        }
        ui.before = ~0u; // (what is held as it begins is let go first)
        naomi.onScene = [&naomi](const Pvr &pvr, std::vector<uint32_t> &out) { return MakeScene(naomi, pvr, out); };
        g_view = {};
        g_view.part = D().part;
        if (g_editing) {
            colour_editor::Begin(naomi, g.character);
        }
    } else {
        Steer(naomi, values);
    }
    if (g_editing) {
        colour_editor::Frame(naomi);
        if (const int wanted = colour_editor::WantedAnimation(); wanted != -3) {
            SetChoice(values, kAnimation, wanted >= 0 ? wanted + 1 : 0);
            ui.paused = false;
        }
        if (const std::string said = colour_editor::Said(); !said.empty()) {
            Say(said);
        }
        if (colour_editor::WantsPicture()) {
            g.exportWanted = Command::SavePicture;
        }
    }
    inputs.player[0] = ui.playing ? static_cast<uint16_t>(inputs.player[0] & ~kStart1) : uint16_t{0};
    if (Background(values) == g.stage || Background(values) >= Stages()) {
        g.background = Background(values);
    }
    g.size = Pick(kSizes, Value(values, kSize));
    // (where the character stands in the picture this frame draws: as the RAM had it so many frames ago)
    float x = 0, y = 0;
    D().anchor(naomi, x, y);
    g.anchors.push_back({x, y});
    if (g.anchors.size() > static_cast<size_t>(D().behind) + 1) {
        g.anchors.erase(g.anchors.begin());
    }
    g.anchorX = g.anchors.front().first;
    g.anchorY = g.anchors.front().second;
    if (D().keep) {
        D().keep(naomi);
    }
    ShowAnimation(naomi, values);
    MakePanel(naomi, values);
    Place(values);
    if (g.exportWanted == Command::SavePicture && !g_grab.wanted) {
        g_grab = {true, {}};
    }
    return true;
}

const Panel &ShownPanel() {
    return g_panel;
}

void AfterFrame(Naomi &naomi) {
    const std::vector<int> &values = Values();
    if (g.exportWanted == Command::SaveAnimation) {
        g.exportWanted = Command::None;
        if (g_writing) {
            Say("STILL SAVING THE LAST ONE");
        } else {
            ExportAnimation(naomi, values);
        }
    } else if (g.exportWanted == Command::SavePicture && !g_grab.wanted) {
        g.exportWanted = Command::None;
        ExportPicture(values);
    }
    if (g.named > 0) {
        g.named--;
    }
    TakeSaid();
    Report();
}

void Off(Naomi *naomi) {
    if (g_reporting != Reporting::Not && g_reporting != Reporting::Over) {
        printf("model: lost\n");
        g_reporting = Reporting::Over;
    }
    if (naomi) {
        colour_editor::End(*naomi);
        naomi->onScene = nullptr;
    }
    g_editing = false;
    g_grab = {};
    g_pick = {};
    g = State();
    ui = Ui();
    g_panel = Panel();
}

void AddMenu(recomp::MenuConfig &menu) {
    if (!Described()) {
        return;
    }
    menu.pages.push_back({kPage, "Alternative modes",
                          "Look at one character, with every animation, at any size.",
                          false});
    menu.pages.push_back({kExportPage, kPage, "Save the character shown, or every frame of the animation shown, as pictures and a GIF.", false});
    g_firstCommand = menu.commands.size();
    menu.commands.push_back({kPage, "Start",
                             "Opens the viewer. Start: play as the character."});
    menu.commands.push_back({kPage, "Leave the viewer", "Ends the viewer: the game starts again from its beginning."});
    menu.commands.push_back({kPage, "Reset options",
                             "Puts everything on this page back."});
    menu.commands.push_back({kExportPage, "Save picture",
                             "Saves the character as a PNG in the exports folder."});
    menu.commands.push_back({kExportPage, "Save animation",
                             "Saves the animation as PNGs, one sheet and a GIF, in the exports folder."});
    menu.commands.push_back({kExportPage, "Show pictures folder",
                             "Opens the exports folder."});
    if (colours::HasColours()) {
        g_editCommand = menu.commands.size();
        menu.pages.push_back({colour_editor::kPage, "Alternative modes",
                              "Change a character's colors while you watch: point at one on the character and slide it and its shades.",
                              false});
        menu.commands.push_back({colour_editor::kPage, "Start",
                                 "Opens the color editor, a set for each button. Changes are saved as you go and used in every fight (Display, Custom colors)."});
        menu.commands.push_back({colour_editor::kPage, "Show palettes folder",
                                 "Opens the palettes folder, a text file per character, to share them or add someone else's."});
        menu.commands.push_back({colour_editor::kPage, "Load color files again",
                                 "Reads the palettes folder again, for files changed while the game runs."});
    }
}

std::vector<recomp::FeatureInfo> Features() {
    std::vector<recomp::FeatureInfo> features;
    if (!Described()) {
        return features;
    }
    g_choices = 1 + D().lists * D().perList;
    std::vector<std::string> backgrounds(D().stages.begin(), D().stages.end()), animations = {"Standing"};
    for (const PlainColour &plain : kPlain) {
        backgrounds.push_back(plain.name);
    }
    for (int choice = 1; choice < g_choices; choice++) {
        animations.push_back(AnimationName(choice));
    }
    const auto add = [&](Choice c, const char *page, const char *title, const char *words, std::vector<std::string> choices) {
        // (for this run only: the launcher has no use for them, and a viewer begins as its page says each time)
        features.push_back({kNames[c], page, title, words, recomp::kFeatureSession, std::move(choices)});
    };
    add(kCharacter, kPage, "Character", "Who is shown. Changed while viewing, the viewer starts again with them.",
        {D().characters.begin(), D().characters.end()});
    add(kBackground, kPage, "Background", "The stage behind the character, or a plain colour (Green: for a video editor to take out).", std::move(backgrounds));
    add(kSize, kPage, "Size", "How large the character is shown: the game's own size, up to 25 times it, or down to a quarter.",
        {"1x", "1.5x", "2x", "3x", "4x", "6x", "8x", "12x", "16x", "25x", "0.25x", "0.5x", "0.75x"});
    add(kAnimation, kPage, "Animation",
        "What the character does: stands, or loops one of its animations.",
        std::move(animations));
    add(kPlayAll, kPage, "Play all", "Every animation the character has, one after another, from the one chosen.", {});
    add(kSpeed, kPage, "Speed", "How fast the animations go, and the game while you play as the character.", {"Full", "1/2", "1/4", "1/8"});
    add(kRepeat, kPage, "Repeat after", "How long an animation's last frame stays before it starts again.",
        {"At once", "1 second", "2 seconds", "3 seconds", "4 seconds", "5 seconds", "6 seconds", "7 seconds", "8 seconds", "9 seconds", "10 seconds"});
    add(kPanelOn, kPage, "Panel", "The panel on the picture while viewing (the fourth button shows it and puts it away).", {"Shown", "Hidden"});
    add(kExportSize, kExportPage, "Export size", "How large the saved pictures are, the board's pixels kept square.",
        {"1x", "2x", "3x", "4x", "6x", "8x", "12x", "16x"});
    add(kExportSvg, kExportPage, "SVG pictures too", "An SVG beside each PNG, which scales to any size exactly.", {});
    return features;
}

} // namespace naomicomp::model
