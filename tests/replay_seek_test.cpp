// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The replay viewer's seeking (frontend/replay_viewer.h) with a made-up game, one with rounds and one without: SEEK FASTER clicked in
// the bar and REWIND and FAST held with the mouse; the game always as the frame it is at says; no round to go to where there are none.
//   replay_seek_test [PICTURE.ppm]    (the bar of the one without rounds, to look at)
#include "../frontend/replay_viewer.h"

#include <cstdio>
#include <cstring>
#include <thread>

using V = port::ReplayViewer;

static int failed = 0;
static void Check(bool good, const char *what) {
    printf("  %s   %s\n", good ? "ok" : "FAILED", what);
    failed += !good;
}

struct Made { // (a "game": its state says the frame it is at, and is as long as that has it)
    std::vector<uint8_t> state = std::vector<uint8_t>(200'000, 3);
    V viewer;
    uint32_t wrong = 0, ran = 0;
    static constexpr int kWide = 1280, kTall = 960;

    uint32_t At() const {
        uint32_t at = 0;
        std::memcpy(&at, state.data(), 4);
        return at;
    }
    explicit Made(bool rounds) {
        std::memset(state.data(), 0, 4);
        viewer.host.keep = [this](std::vector<uint8_t> &to) { to = state; };
        viewer.host.putBack = [this](const std::vector<uint8_t> &from) {
            state = from;
            return true;
        };
        viewer.host.run = [this](uint32_t at, bool) {
            wrong += At() != at;
            ran++;
            const uint32_t next = at + 1;
            state.resize(200'000 + next % 700, static_cast<uint8_t>(next));
            std::memcpy(state.data(), &next, 4);
        };
        viewer.host.inStep = [this](uint32_t frames) { return At() == frames; };
        if (rounds) {
            viewer.host.fighting = [this] { return At() % 2000 > 100; };
        }
        viewer.names = {"cross", "Left", "Right", "LB", "RB", "Y", "X", "LT", "RT", "B", "Start", "Select", "Select", "Start and Select", "RB + Left/Right"};
        viewer.bar = V::Bar::Always;
        viewer.Open(state, 7200, rounds ? std::set<uint32_t>{0, 2000, 4000, 6000} : std::set<uint32_t>{}, 60, "MADE UP");
        viewer.Tick(0);
        Draw();
    }
    std::vector<V::Picture> pictures;
    void Draw() {
        viewer.Draw(pictures, kWide, kTall, V::Type{24, false});
    }
    // Where in the bar a click has such an effect: every place of it tried
    template <class Effect> bool Click(Effect effect, float &x, float &y) {
        for (y = 0.80f; y < 1; y += 0.01f) {
            for (x = 0.005f; x < 1; x += 0.01f) {
                if (effect(x, y)) {
                    return true;
                }
            }
        }
        return false;
    }
    void Tick(uint32_t held = 0) {
        viewer.Tick(held);
        Draw();
    }
};

int main(int argc, char **argv) {
    for (const bool rounds : {true, false}) {
        printf("%s\n", rounds ? "a game with rounds" : "a game without");
        Made game(rounds);
        V &v = game.viewer;
        for (int n = 0; n < 1500; n++) {
            game.Tick();
        }
        // SEEK FASTER: found as the click after which left held goes back further than rewind does
        float x = 0, y = 0;
        const auto seeks = [&](uint32_t act) {
            const uint32_t from = v.At();
            for (int n = 0; n < 12; n++) {
                game.Tick(act);
                std::this_thread::sleep_for(std::chrono::milliseconds(16));
            }
            game.Tick();
            const uint32_t to = v.At();
            return from > to ? from - to : to - from;
        };
        const uint32_t rewound = seeks(V::kBack), faster = seeks(V::kBack | V::kFaster);
        Check(rewound > 10 && rewound < 40 && faster > 150, "left: rewind; with RB or Shift, much further");
        int clicks = 0;
        const bool found = game.Click(
            [&](float fx, float fy) {
                if (fy < 0.94f) {
                    return false; // (the hints' line: below the buttons)
                }
                v.Seek(1500, true);
                v.Settle();
                v.GoOn();
                game.Tick();
                if (v.AnyTaken()) {
                    return false;
                }
                clicks++;
                v.MouseAt(V::Mouse::Down, fx, fy);
                v.MouseAt(V::Mouse::Up, fx, fy);
                game.Tick();
                if (v.AnyTaken()) { // (PLAY AS P1: watched again)
                    v.Seek(1500, true);
                    return false;
                }
                const uint32_t from = v.At();
                game.Tick(V::kBack);
                return from > v.At() + 20;
            },
            x, y);
        game.Tick();
        Check(found, "SEEK FASTER clicked: on");
        // REWIND and FAST held with the mouse: they go faster now
        v.Seek(3000, true);
        v.Settle();
        v.GoOn();
        game.Tick();
        float bx = 0, by = 0, fx2 = 0, fy2 = 0;
        const auto held = [&](bool back, float &px, float &py) {
            return game.Click(
                [&](float fx, float fy) {
                    if (fy > y - 0.01f || fy < 0.86f) {
                        return false;
                    }
                    v.Seek(3000, true);
                    v.Settle();
                    v.GoOn();
                    game.Tick();
                    v.MouseAt(V::Mouse::Down, fx, fy);
                    game.Tick();
                    std::this_thread::sleep_for(std::chrono::milliseconds(16));
                    game.Tick();
                    const uint32_t to = v.At();
                    v.MouseAt(V::Mouse::Up, fx, fy);
                    game.Tick();
                    return back ? to < 2990 && to > 2700 : to > 3040 && to < 3400;
                },
                px, py);
        };
        Check(held(true, bx, by), "REWIND held with the mouse: faster");
        Check(held(false, fx2, fy2) && fx2 > bx, "FAST held with the mouse: faster, to its right");
        if (!rounds && argc > 1) {
            game.Tick();
            std::vector<uint8_t> out(static_cast<size_t>(Made::kWide) * Made::kTall * 3, 90);
            for (const V::Picture &p : game.pictures) {
                for (int py = 0; py < p.height; py++) {
                    for (int px = 0; px < p.width; px++) {
                        const uint32_t c = p.pixels[static_cast<size_t>(py) * p.width + px], a = c >> 24;
                        for (int n = 0; n < 3; n++) {
                            uint8_t &to = out[(static_cast<size_t>(p.y + py) * Made::kWide + p.x + px) * 3 + n];
                            to = static_cast<uint8_t>((((c >> (8 * n)) & 255) * a + to * (255 - a)) / 255);
                        }
                    }
                }
            }
            if (FILE *f = fopen(argv[1], "wb")) {
                fprintf(f, "P6\n%d %d\n255\n", Made::kWide, Made::kTall);
                fwrite(out.data(), 1, out.size(), f);
                fclose(f);
            }
        }
        // Clicked again: off
        v.Seek(3000, true);
        v.Settle();
        v.GoOn();
        game.Tick();
        v.MouseAt(V::Mouse::Down, x, y);
        v.MouseAt(V::Mouse::Up, x, y);
        game.Tick();
        const uint32_t from = v.At();
        game.Tick(V::kBack);
        Check(from - v.At() < 10, "clicked again: off");
        game.Tick();
        // The rounds
        v.Seek(3000, true);
        v.Settle();
        v.GoOn();
        game.Tick();
        game.Tick(V::kNext);
        for (int n = 0; n < 5; n++) {
            game.Tick();
        }
        const uint32_t next = v.At();
        Check(rounds ? next >= 3999 && next < 4110 : next < 3020, rounds ? "RB: the next round" : "RB: nothing, no jump of a minute");
        // Back to its first frame and on to its last
        for (int n = 0; n < 3000 && v.At() > 0; n++) {
            v.SeekBy(-V::kSeekFrames);
        }
        Check(v.At() == 0 && game.At() == 0, "back to the start");
        for (int n = 0; n < 3000 && !v.Over(); n++) {
            v.SeekBy(V::kSeekFrames);
        }
        Check(v.Over() && v.At() == 7200 && game.At() == 7200, "on to the end");
        Check(game.wrong == 0 && !v.OutOfStep(), "every frame run from the one before it");
    }
    failed ? printf("replay seeking: %d FAILED\n", failed) : printf("replay seeking: ok\n");
    return failed ? 1 : 0;
}
