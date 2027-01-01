// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
//
// The dummy's Coin keys and the in-game menu (runtime/dummy.h, Dummy::MenuOpens), with run-ahead and without: a coin that went in
// just before the menu opened is no tap, and the menu's row says what the taps chose, so that choosing in it always counts.
// Built with a game that has the dummy's rows (any other: nothing to test); no game's files are needed.
#include "../runtime/dummy.h"

#include <cstdio>
#include <string>
#include <vector>

using namespace naomicomp;

namespace {

constexpr uint16_t kUpBit = 0x2000, kDownBit = 0x1000;

// The board as far as the dummy sees it, and the port's frames: each run once, then so many ahead, and the board put back
struct Run {
    training::Dummy dummy{[] {
        training::DummyOptions o;
        return o;
    }()};
    std::vector<int> on = std::vector<int>(AllFeatures().size(), 0);
    struct Board {
        uint64_t frame = 1000;
        uint16_t coins = 7;
    } board;
    int ahead = 0;

    void Set(const char *name, int value) {
        on[FeatureIndex(name)] = value;
    }
    int Row() const {
        return on[FeatureIndex("dummy")];
    }
    uint16_t Frame(uint16_t one) {
        uint16_t two = 0;
        training::DummyView view;
        view.frame = board.frame;
        view.fighting = true;
        dummy.BeforeFrame(one, two, board.coins, view, on);
        board.frame++;
        return two;
    }
    uint16_t Step(uint16_t one = 0, bool coin = false) {
        board.coins = static_cast<uint16_t>(board.coins + coin);
        const uint16_t two = Frame(one);
        const Board kept = board;
        for (int n = 0; n < ahead; n++) {
            Frame(one);
        }
        board = kept;
        return two;
    }
    int Ups(int frames) {
        int up = 0;
        for (int n = 0; n < frames; n++) {
            up += (Step() & kUpBit) != 0;
        }
        return up;
    }
    // A coin down (`after` -1: none), the menu opened so many frames later (0: before the board counts it), a row chosen in it (-1:
    // none), and closed
    void Menu(int after, int choice) {
        if (after == 0) {
            board.coins++;
        }
        for (int n = 0; n < after; n++) {
            Step(0, n == 0);
        }
        training::Dummy::MenuOpens(board.frame, on);
        if (choice >= 0) {
            Set("dummy", choice);
        }
    }
};

} // namespace

int main() {
    if (FeatureIndex("dummy_coin_keys") >= AllFeatures().size() || !ThisGame().session) {
        printf("dummy and menu: this game has no Coin keys, nothing to test\n");
        return 0;
    }
    int failed = 0;
    const auto expect = [&](const std::string &what, bool right) {
        if (!right) {
            printf("FAILED: %s\n", what.c_str());
            failed++;
        }
    };
    session::Begin();
    for (const int ahead : {0, 1, 3}) {
        const std::string with = ", " + std::to_string(ahead) + " frames ahead";
        Run run;
        run.ahead = ahead;
        run.Set("dummy_coin_keys", 1);
        run.Set("dummy", training::kRecord);
        for (int n = 0; n < 40; n++) {
            run.Step(n >= 5 && n < 30 ? kDownBit : 0);
        }
        run.Set("dummy", training::kOwnControls);
        run.Step();
        const uint16_t credits = run.board.coins;
        for (int after = 0; after < 5; after++) {
            const std::string when = ", the coin " + std::to_string(after) + " frames before the menu" + with;
            run.Menu(after, training::kJumps);
            const int jumps = run.Ups(200);
            expect("Jumps chosen, held up in " + std::to_string(jumps) + " of 200 frames" + when, jumps >= 198);
            run.Menu(after, training::kReplay);
            const int replay = run.Ups(200);
            expect("Replay chosen, held up in " + std::to_string(replay) + " of 200 frames" + when, replay == 0);
        }
        // A tap by itself still begins a replay, the menu's row then says so, and what is chosen there counts: the way it had before
        run.Menu(-1, training::kJumps);
        run.Ups(5);
        run.Step(0, true);
        run.Ups(20);
        expect("a tap begins a replay" + with, run.Ups(100) == 0);
        run.Menu(-1, -1);
        expect("the row says Replay while a tap's replay goes on" + with, run.Row() == training::kReplay);
        expect("nothing chosen, the replay goes on" + with, run.Ups(100) == 0);
        run.Menu(-1, training::kJumps);
        expect("Jumps chosen during a tap's replay jumps" + with, run.Ups(100) >= 98);
        // Two taps still record
        run.Step(0, true);
        run.Ups(5);
        run.Step(0, true);
        run.Step();
        expect("two taps record" + with, run.dummy.Recording());
        expect("the board hears none of the taps" + with, run.board.coins == credits);
    }
    session::End();
    printf(failed ? "%d failed\n" : "dummy and menu: ok\n", failed);
    return failed != 0;
}
