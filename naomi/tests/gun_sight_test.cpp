// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
//
// When each player's crosshair is on show in a light-gun game (runtime/gun_sight.h), with frames run once and with frames run
// ahead and again.
#include "../runtime/gun_sight.h"

#include <cmath>
#include <cstdio>
#include <string>

using naomicomp::GunSights;

namespace {

struct Run {
    GunSights sights;
    uint64_t frame = 100;
    int ahead = 0;
    int16_t aim[2][2] = {{320, 240}, {320, 240}};
    bool fires[2] = {}, gyro[2] = {};
    bool shown[2] = {}; // (after the frame itself, before those ahead)

    void Step() {
        sights.Frame(frame, aim, fires, gyro);
        shown[0] = sights.Shown(0), shown[1] = sights.Shown(1);
        for (int n = 1; n <= ahead; n++) {
            sights.Frame(frame + static_cast<uint64_t>(n), aim, fires, gyro);
        }
        frame++;
    }
    // The frames a player's is still on show for, no more than 1000
    int Lasts(int player) {
        int n = 0;
        for (; n < 1000 && shown[player]; n++) {
            Step();
        }
        return n;
    }
};

} // namespace

int main() {
    int failed = 0;
    for (const int ahead : {0, 1, 3, 8}) {
        const auto expect = [&](const std::string &what, bool right) {
            if (!right) {
                printf("FAILED: %s, %d frames ahead\n", what.c_str(), ahead);
                failed++;
            }
        };
        Run r;
        r.ahead = ahead;
        for (int n = 0; n < 400; n++) {
            r.Step();
            expect("nobody has aimed: none", !r.shown[0] && !r.shown[1]);
        }
        r.aim[1][0] += 8; // (a direction key held for one frame)
        r.Step();
        expect("player 2 aims: theirs at once, and only theirs", r.shown[1] && !r.shown[0]);
        const int lasts = r.Lasts(1);
        expect("gone 180 frames after it moved, not " + std::to_string(lasts), lasts == GunSights::kShownFor);
        r.fires[1] = true;
        r.Step();
        r.fires[1] = false;
        expect("back at once on a shot", r.shown[1]);
        // Player 1 aims on: player 2's still goes, player 1's stays
        for (int n = 1; n <= 400; n++) {
            r.aim[0][0] = static_cast<int16_t>(200 + n % 100 * 2);
            r.Step();
            expect("player 1 aiming keeps theirs", r.shown[0]);
            expect("player 2's goes on its own", r.shown[1] == (n < GunSights::kShownFor));
        }
        r.fires[0] = true;
        for (int n = 0; n < 400; n++) {
            r.Step();
        }
        expect("a held trigger keeps it", r.shown[0]);
        r.fires[0] = false;
        // Drift, four pixels a second for a minute, and a tremble of a pixel or two: both go, and stay gone
        for (int n = 0; n < 3600; n++) {
            r.aim[0][0] = static_cast<int16_t>(100 + n / 15);
            r.aim[1][1] = static_cast<int16_t>(240 + n % 3);
            r.Step();
            expect("drift does not keep it", n < 200 || (!r.shown[0] && !r.shown[1]));
        }
        // Slow aiming, ten pixels a second
        for (int n = 0; n < 600; n++) {
            r.aim[0][1] = static_cast<int16_t>(240 + n / 6);
            r.Step();
            expect("slow aiming brings it back and keeps it", n < 30 || r.shown[0]);
        }
        // Player 2 aims with a gyro: hands that sway half a degree each way, twice a second, let it go; a turn brings it back
        r.gyro[1] = true;
        r.aim[1][0] = 320;
        for (int n = 0; n < 1200; n++) {
            r.aim[1][0] = static_cast<int16_t>(320 + std::lround(5.3 * std::sin(n * 0.2094)));
            r.Step();
            expect("a pad in the hands does not keep it", n < 200 || !r.shown[1]);
        }
        for (int n = 0; n < 60; n++) {
            r.aim[1][0] = static_cast<int16_t>(320 + n * 2); // (eleven degrees a second)
            r.Step();
            expect("turning the pad brings it back", n < 16 || r.shown[1]);
        }
    }
    printf(failed ? "%d failed\n" : "gun sights: ok\n", failed);
    return failed != 0;
}
