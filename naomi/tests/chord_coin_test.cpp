// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The coin and the menu's chord (port/chord_coin.h): a gamepad's Select alone is a coin as it is let go, a key's coin as it
// is pressed, and the Select of Start + Select (the menu opened, or closed) no coin at all.
#include "../port/chord_coin.h"

#include <cstdio>
#include <initializer_list>

namespace {
int failures = 0;
// Readings in turn: c the coin held, s a pad's Select held, k the chord; the coins that went in
int Coins(const char *what, std::initializer_list<const char *> readings) {
    port::ChordCoin coin;
    int in = 0;
    for (const char *r : readings) {
        const bool c = r[0] == 'c', s = r[1] == 's', k = r[2] == 'k';
        in += coin.Step(c, s, k) ? 1 : 0;
    }
    (void)what;
    return in;
}
void Expect(const char *what, int got, int want) {
    if (got != want) {
        fprintf(stderr, "chord coin: %s: %d coins, wanted %d\n", what, got, want);
        failures++;
    }
}
} // namespace

int main() {
    // (a key: the coin with no Select held)
    Expect("a key's coin", Coins("key", {"...", "c..", "c..", "...", "c..", "..."}), 2);
    Expect("a key's coin goes in as it is pressed", Coins("key press", {"...", "c.."}), 1);
    // (a pad's Select bound to the coin)
    Expect("Select alone", Coins("select", {"...", "cs.", "cs.", "cs.", "..."}), 1);
    Expect("Select alone waits for it to be let go", Coins("select held", {"...", "cs.", "cs."}), 0);
    Expect("Select then Start: the menu", Coins("chord", {"...", "cs.", "csk", "csk", "cs.", "..."}), 0);
    Expect("Start then Select: the menu", Coins("chord", {"...", "csk", "csk", "..."}), 0);
    Expect("the chord seen only between readings", Coins("chord between", {"...", "cs.", "..k", "..."}), 0);
    Expect("Select let go after the menu, then a coin", Coins("after", {"cs.", "csk", "...", "cs.", "..."}), 1);
    Expect("two coins in a row", Coins("two", {"cs.", "...", "cs.", "..."}), 2);
    if (failures) {
        return 1;
    }
    printf("chord coin: all cases right\n");
    return 0;
}
