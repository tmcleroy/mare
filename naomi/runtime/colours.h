// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp; from neogecomp's runtime/colours.h.
//
// The player's own colors for a fighting game's characters (the Display page's Custom colors), made in the color editor
// (colour_editor.h) or by hand in text files. They are put in as the picture is drawn (Naomi::onPalette) and restored at
// once, so nothing of the board's state changes: online matches, match replays, rewind, rollback and save states are the
// same with them and without, and online each player sees their own.
//
// A game says in a Description (Game::colours) where each character's sets of colors are, which fighters are loaded in
// each palette slot now (1v1 or teams with assists), and the character's parts. A set is what one button chooses: up to
// 64 palettes of 16 colors (all 1,024 entries of PowerVR2 palette RAM), each stored as 0x00RRGGBB and packed back into
// the board's PAL_RAM_CTRL format (ARGB1555, RGB565, ARGB4444 or ARGB8888) with each entry's live alpha preserved.
//
// The files, beside the game's saves: palettes/<Character>.txt, with a [name] line a set and under it a line a palette,
// of 16 colors: #RRGGBB, #RGB, or - for the game's own (a line of one - is all the game's; what follows a # that is no
// color is a remark). palettes/presets/<Character>/<name>.txt is one set by itself, for any of the character's buttons.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace naomicomp {

class Naomi;
class Pvr;
namespace video { struct ModelPoly; }

namespace colours {

constexpr int kRows = 64, kInRow = 16, kEntries = kRows * kInRow;
constexpr const char *kFeature = "custom_colours";
using Set = std::array<uint32_t, kEntries>; // 0x00RRGGBB per entry

// PowerVR2 PAL_RAM_CTRL bits 1:0
enum class Format : uint8_t { Argb1555 = 0, Rgb565 = 1, Argb4444 = 2, Argb8888 = 3 };

inline uint32_t Expand5(uint32_t v) { return (v << 3) | (v >> 2); }
inline uint32_t Expand6(uint32_t v) { return (v << 2) | (v >> 4); }
inline uint32_t Expand4(uint32_t v) { return v * 0x11u; }
inline uint32_t Shrink(uint32_t v, uint32_t max) { return (v * max + 127u) / 255u; }

inline uint32_t Unpack(uint32_t raw, Format fmt) {
    switch (fmt) {
    case Format::Argb1555:
        return (Expand5((raw >> 10) & 31) << 16) | (Expand5((raw >> 5) & 31) << 8) | Expand5(raw & 31);
    case Format::Rgb565:
        return (Expand5((raw >> 11) & 31) << 16) | (Expand6((raw >> 5) & 63) << 8) | Expand5(raw & 31);
    case Format::Argb4444:
        return (Expand4((raw >> 8) & 15) << 16) | (Expand4((raw >> 4) & 15) << 8) | Expand4(raw & 15);
    case Format::Argb8888:
        return raw & 0x00FFFFFFu;
    }
    return raw & 0x00FFFFFFu;
}

inline uint32_t Pack(uint32_t rgb, Format fmt, uint32_t originalRaw) {
    const uint32_t r = (rgb >> 16) & 0xFF, g = (rgb >> 8) & 0xFF, b = rgb & 0xFF;
    switch (fmt) {
    case Format::Argb1555:
        return (originalRaw & 0x8000u) | (Shrink(r, 31) << 10) | (Shrink(g, 31) << 5) | Shrink(b, 31);
    case Format::Rgb565:
        return (Shrink(r, 31) << 11) | (Shrink(g, 63) << 5) | Shrink(b, 31);
    case Format::Argb4444:
        return (originalRaw & 0xF000u) | (Shrink(r, 15) << 8) | (Shrink(g, 15) << 4) | Shrink(b, 15);
    case Format::Argb8888:
        return (originalRaw & 0xFF000000u) | (rgb & 0x00FFFFFFu);
    }
    return rgb;
}

inline uint32_t Quantize(uint32_t rgb, Format fmt) {
    return Unpack(Pack(rgb, fmt, 0xFFFFFFFFu), fmt);
}

inline int Steps(Format fmt, int part) {
    switch (fmt) {
    case Format::Argb1555: return 31;
    case Format::Rgb565: return part == 1 ? 63 : 31;
    case Format::Argb4444: return 15;
    case Format::Argb8888: return 255;
    }
    return 31;
}

inline int Level(uint32_t rgb, Format fmt, int part) {
    const uint32_t v = (rgb >> (16 - 8 * part)) & 0xFF;
    return static_cast<int>(Shrink(v, static_cast<uint32_t>(Steps(fmt, part))));
}

inline uint32_t FromLevels(int red, int green, int blue, Format fmt) {
    const int r = std::clamp(red, 0, Steps(fmt, 0));
    const int g = std::clamp(green, 0, Steps(fmt, 1));
    const int b = std::clamp(blue, 0, Steps(fmt, 2));
    switch (fmt) {
    case Format::Argb1555:
        return (Expand5(static_cast<uint32_t>(r)) << 16) | (Expand5(static_cast<uint32_t>(g)) << 8) | Expand5(static_cast<uint32_t>(b));
    case Format::Rgb565:
        return (Expand5(static_cast<uint32_t>(r)) << 16) | (Expand6(static_cast<uint32_t>(g)) << 8) | Expand5(static_cast<uint32_t>(b));
    case Format::Argb4444:
        return (Expand4(static_cast<uint32_t>(r)) << 16) | (Expand4(static_cast<uint32_t>(g)) << 8) | Expand4(static_cast<uint32_t>(b));
    case Format::Argb8888:
        return (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | static_cast<uint32_t>(b);
    }
    return 0;
}

struct Description {
    // The sets by name ("LP": the button that chooses it), and how many of them a character has (nullptr: all)
    std::vector<const char *> sets;
    int (*setsOf)(int character) = nullptr;
    // The board's palette format for this game (used for quantizing and sliders; PAL_RAM_CTRL is used when packing)
    Format format = Format::Argb1555;
    // Which 16-color rows of a set belong to the character (a bit each)
    uint64_t rows = 0xFF;
    // One 16-color row of a set from the game's data (RAM or ROM), as 0x00RRGGBB; false if unavailable
    bool (*palette)(Naomi &naomi, int character, int set, int row, uint32_t out[kInRow]) = nullptr;
    // Active fighter slots on the board right now (empty outside fights). Each slot names its side (0=P1, 1=P2),
    // character index, button/color set index, and starting 16-color row in PVR PAL_RAM (0..63).
    struct Slot {
        int side = 0;
        int character = -1;
        int set = 0;
        int paletteRow = 0;
        uint64_t rows = 0; // (0: use Description::rows)
    };
    std::vector<Slot> (*slots)(Naomi &naomi) = nullptr;
    // A character's parts, in the editor's order: a row and an animation (model::Description's: list * perList + index)
    // that shows it best. -1: standing shows it; -2: no animation does (in play). nullptr: default non-empty rows.
    struct Part {
        uint8_t row;
        int16_t animation;
    };
    std::vector<Part> (*parts)(Naomi &naomi, int character) = nullptr;
    // HUD pieces drawn with a fighter's own palette.
    bool (*portrait)(const video::ModelPoly &) = nullptr;
};

// Whether the current game supports custom colors / color editor
bool HasColours();
const Description &TheDescription();

// Where palettes/ lives (beside the player's saves)
void SavesFolder(const std::string &folder);
std::string Folder();

// Attach the draw-only palette overlay to a board (called whenever a board is created or reset)
void Attach(Naomi &naomi);
// Each frame, with the features' values taken (reads custom_colours)
void BeforeFrame(const std::vector<int> &values);

int Sets(int character);
// A set as the game has it, and as the player does
Set GameSet(Naomi &naomi, int character, int set);
const Set &OwnSet(Naomi &naomi, int character, int set);
void Change(Naomi &naomi, int character, int set, const Set &colours);
// The character's file written (or removed when every set is the game's own)
bool Save(Naomi &naomi, int character);
// Every file read again
void Reload();

// Maps a PVR PAL_RAM entry (0..1023) of side 0's first slot to a set entry (row * 16 + color); -1 if none
int EntryOf(Naomi &naomi, int entry);
// The editor's preview: shown on side 0's first slot in place of its set (nullptr: normal play)
void Preview(const Set *colours, int character = -1);

// Saved presets (palettes/presets/<Character>/<name>.txt)
std::vector<std::string> Presets(int character);
bool SavePreset(Naomi &naomi, int character, int set, std::string &name);
bool ReadPreset(int character, const std::string &name, Set &colours);
bool RemovePreset(int character, const std::string &name);

// Repaint a 16-color row in PVR PAL_RAM (fades/flashes/glows preserved, alpha preserved)
bool RepaintRow(const uint32_t game[kInRow], const uint32_t own[kInRow], const uint32_t nowRaw[kInRow], Format fmt, uint32_t outRaw[kInRow]);

std::string Text(uint32_t rgb); // "#RRGGBB"

} // namespace colours
} // namespace naomicomp
