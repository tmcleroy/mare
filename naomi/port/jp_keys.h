// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// A US keyboard's keys as the Japanese keyboard a NAOMI keyboard game reads (The Typing of the Dead: the Dreamcast's
// Japanese keyboard, its punctuation on other keys). Each key is a USB HID usage code; `shifted` whether Shift is held.
// The key and Shift the game must see for the character the US key types, so a word's ' " ( ) : and the rest type as
// they show. Letters, digits and the punctuation in the same place on both (! ? , . / # $ % ; -) are let through.
#pragma once

#include <cstdint>

namespace port {

struct JpKey {
    uint8_t code;
    bool shifted;
};

inline JpKey UsToJp(uint8_t code, bool shifted) {
    constexpr uint8_t k2 = 31, k6 = 35, k7 = 36, k8 = 37, k9 = 38, k0 = 39, kMinus = 45, kEquals = 46, kLeftBracket = 47,
                      kRightBracket = 48, kBackslash = 49, kSemicolon = 51, kQuote = 52, kGrave = 53, kRo = 0x87, kYen = 0x89;
    if (!shifted) {
        switch (code) {
        case kEquals: return {kMinus, true};         // =
        case kQuote: return {k7, true};              // '
        case kLeftBracket: return {kRightBracket, false}; // [
        case kRightBracket: return {kBackslash, false};   // ]
        case kBackslash: return {kRo, false};        // backslash (the Ro key's)
        case kGrave: return {kLeftBracket, true};    // `
        default: return {code, false};
        }
    }
    switch (code) {
    case k2: return {kLeftBracket, false};    // @
    case k6: return {kEquals, false};         // ^
    case k7: return {k6, true};               // &
    case k8: return {kQuote, true};           // *
    case k9: return {k8, true};               // (
    case k0: return {k9, true};               // )
    case kMinus: return {kRo, true};          // _
    case kEquals: return {kSemicolon, true};  // +
    case kSemicolon: return {kQuote, false};  // :
    case kQuote: return {k2, true};           // "
    case kLeftBracket: return {kRightBracket, true}; // {
    case kRightBracket: return {kBackslash, true};   // }
    case kBackslash: return {kYen, true};     // |
    case kGrave: return {kEquals, true};      // ~
    default: return {code, true};
    }
}

} // namespace port
