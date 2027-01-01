// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Frame data at a board speed that runs some of the fight's frames twice (runtime/training.h, FightSteps): a move reads the
// same whichever of its frames are doubled, and run-ahead's hidden frames are not counted.
#include "../runtime/training.h"

#include <cstdio>

using namespace naomicomp;

namespace {
int failures = 0;

// One move of 7 frames before its box is out, 8 with it and 14 after, from the fight's frame 10 on; a frame of the board
// in `every` runs the fight twice (0 none), `phase` which one, `hidden` frames run ahead after each
void Once(unsigned every, unsigned phase, unsigned hidden) {
    training::Frames frames;
    training::FightSteps steps;
    unsigned at = 0; // the fight's frame
    const auto look = [&] {
        training::Frames::Seen seen;
        seen.busy[0] = at >= 10 && at < 10 + 7 + 8 + 14;
        seen.active[0] = at >= 17 && at < 25;
        return seen;
    };
    for (uint64_t frame = 0; frame < 80; frame++) {
        steps.Take(frames, frame, look);
        for (unsigned n = every && frame % every == phase ? 2 : 1; n; n--) {
            steps.Step(frame, look);
            at++;
        }
        const unsigned was = at;
        for (unsigned n = 0; n < hidden; n++) {
            steps.Step(frame + 1 + n, look);
            at++;
        }
        at = was;
    }
    const auto move = frames.LastMove(0);
    if (move.startup != 8 || move.active != 8 || move.recovery != 14) {
        fprintf(stderr, "frame data: doubled every %u from %u, %u hidden: startup %u active %u recovery %u, wanted 8 8 14\n", every, phase, hidden,
                move.startup, move.active, move.recovery);
        failures++;
    }
}
} // namespace

int main() {
    for (unsigned hidden = 0; hidden < 4; hidden++) {
        Once(0, 0, hidden);
        for (unsigned every = 2; every < 9; every++) {
            for (unsigned phase = 0; phase < every; phase++) {
                Once(every, phase, hidden);
            }
        }
    }
    if (!failures) {
        printf("frame data: ok\n");
    }
    return failures != 0;
}
