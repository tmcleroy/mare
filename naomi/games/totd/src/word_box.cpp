// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The Typing of the Dead's word boxes one line tall round English words and the player's own (games/totd/PROGRESS.md,
// "The word boxes").
//
// The arcade's box has two lines: the Japanese word, and under it the letters to type. An English word has no first
// line: its text is plain ASCII, which the game's font has no characters for, so it drew an empty one. For such a word,
// decided by the word and not by the setting, the box loses that line and stays in the middle of where it was.
//
// The game's own code draws it all. At five places in it a number it is about to use is changed: on its stack or in a
// register, nothing it keeps. So a word's place, width and typing, and the cycles the code takes, are the game's.
#include "word_box.h"

#include "../../../machine/naomi.h"

#include <bit>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace naomicomp::totd {
namespace {
    // A word on the screen: the text shown (an address), and how many letters there are to type
    constexpr uint32_t kText = 0x4C, kLetters = 0x94;
    // Where one is drawn (on the stack of the routine that draws it): x, y (up), z, and its size
    constexpr uint32_t kY = 4, kSize = 12;

    // The routine that draws a word (0x0C0B50E4; the word in R13, its place in R14) calls these:
    constexpr uint32_t kBoxPlaced = 0x0C0B47C6;  // the box's (0x0C0B4792), with the place kept on the screen and sized
    constexpr uint32_t kBoxBottom = 0x0C0B4916;  // ... with the first piece of the bottom edge drawn, the sides' height on its stack
    constexpr uint32_t kBoxWord = 96;            // ... the word, in the box's routine: R13 as it saved it on its stack
    constexpr uint32_t kBoxDrawn = 0x0C0B5220;   // the box and the brackets are drawn; then the icon and the letters
    constexpr uint32_t kBrackets = 0x0C0B4AB4;   // the brackets round the word being typed: FR5 half their height
    constexpr uint32_t kFromWord = kBoxDrawn;    // ... called for a word drawn,
    constexpr uint32_t kFromClosing = 0x0C02921E; // ... or as they close in on a word just begun (the word in R14)
    constexpr uint32_t kIcon = 0x0C0B4FFA;       // the picture over the box of a word that gives something
    constexpr uint32_t kIconPlace = 20;          // ... 16 bytes of its caller's stack not in use yet

    // Half the height of a line, in the word's size
    constexpr float kHalfLine = 0.5f;
    // How far under the middle of the line the letters were: they stood close to the box's lower edge, the Japanese over them
    constexpr float kLettersUp = 0.28f;

    float GetFloat(const Naomi &naomi, uint32_t address) {
        float v;
        std::memcpy(&v, naomi.RamRead(address), 4);
        return v;
    }
    void AddFloat(Naomi &naomi, uint32_t address, float add) {
        const float v = GetFloat(naomi, address) + add;
        std::memcpy(naomi.RamWrite(address), &v, 4);
    }
    uint32_t Get32(const Naomi &naomi, uint32_t address) {
        uint32_t v;
        std::memcpy(&v, naomi.RamRead(address), 4);
        return v;
    }

    // Whether a word has no Japanese line: letters to type, and a text all ASCII (the set's own are Shift-JIS, their
    // letters and digits too: but for 18 numbers that are not typed and have no box)
    bool OneLine(const Naomi &naomi, uint32_t word) {
        const uint32_t text = Get32(naomi, word + kText);
        if ((text >> 24 & 0x1F) != 0x0C || *naomi.RamRead(word + kLetters) == 0) {
            return false;
        }
        int n = 0;
        for (uint8_t c; n < 64 && (c = *naomi.RamRead(text + n)) != 0; n++) {
            if (c < 0x20 || c > 0x7E) {
                return false;
            }
        }
        return n > 0;
    }

    // (each returns false: the game's code there runs on)
    bool BoxPlaced(SH4 &cpu, void *context) {
        Naomi &naomi = *static_cast<Naomi *>(context);
        if (OneLine(naomi, Get32(naomi, cpu.R[15] + kBoxWord))) {
            // (the line left is the lower one: up by half a line, with all that is drawn from here on)
            AddFloat(naomi, cpu.R[14] + kY, kHalfLine * GetFloat(naomi, cpu.R[14] + kSize));
        }
        return false;
    }
    bool BoxBottom(SH4 &cpu, void *context) {
        Naomi &naomi = *static_cast<Naomi *>(context);
        if (OneLine(naomi, Get32(naomi, cpu.R[15] + kBoxWord))) {
            AddFloat(naomi, cpu.R[15], -kHalfLine);
        }
        return false;
    }
    bool Brackets(SH4 &cpu, void *context) {
        Naomi &naomi = *static_cast<Naomi *>(context);
        const uint32_t from = cpu.PR & 0x1FFFFFFFu;
        if ((from == kFromWord && OneLine(naomi, cpu.R[13])) || (from == kFromClosing && OneLine(naomi, cpu.R[14]))) {
            const float half = kHalfLine * GetFloat(naomi, cpu.R[4] + kSize);
            cpu.fr[5] = std::bit_cast<uint32_t>(std::bit_cast<float>(cpu.fr[5]) - half);
            if (from == kFromClosing) {
                AddFloat(naomi, cpu.R[4] + kY, half); // (no box drawn here to have moved the place)
            }
        }
        return false;
    }
    bool BoxDrawn(SH4 &cpu, void *context) {
        Naomi &naomi = *static_cast<Naomi *>(context);
        if (OneLine(naomi, cpu.R[13])) {
            AddFloat(naomi, cpu.R[14] + kY, kLettersUp * GetFloat(naomi, cpu.R[14] + kSize));
        }
        return false;
    }
    bool Icon(SH4 &cpu, void *context) {
        Naomi &naomi = *static_cast<Naomi *>(context);
        if (OneLine(naomi, cpu.R[13])) {
            // (down with the top edge, from a copy of the place: the word's text is still to be drawn from it)
            const uint32_t place = cpu.R[15] + kIconPlace;
            for (uint32_t i = 0; i < 16; i += 4) {
                std::memcpy(naomi.RamWrite(place + i), naomi.RamRead(cpu.R[4] + i), 4);
            }
            AddFloat(naomi, place + kY, -(2 * kHalfLine + kLettersUp) * GetFloat(naomi, place + kSize));
            cpu.R[4] = place;
        }
        return false;
    }
} // namespace

void HookWordBoxes(Naomi &naomi) {
    // (NAOMICOMP_WORD_BOXES=0: the arcade's two lines round every word, for tools/check_totd_boxes.sh)
    if (const char *off = getenv("NAOMICOMP_WORD_BOXES"); off && *off == '0') {
        return;
    }
    naomi.cpu.SetNativeCall(kBoxPlaced, BoxPlaced, &naomi);
    naomi.cpu.SetNativeCall(kBoxBottom, BoxBottom, &naomi);
    naomi.cpu.SetNativeCall(kBrackets, Brackets, &naomi);
    naomi.cpu.SetNativeCall(kBoxDrawn, BoxDrawn, &naomi);
    naomi.cpu.SetNativeCall(kIcon, Icon, &naomi);
}

} // namespace naomicomp::totd
