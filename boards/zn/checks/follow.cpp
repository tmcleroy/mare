// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The larger picture followed on a thread of its own (boards/zn/sharp.h, SharpFollower) in a game: three boards play the same, with no window
// and no graphics card. One has the thread, one draws the same list all at once when a picture is shown, and one is the plain board with
// nothing beside it. The two lists must be the same at every picture, word for word, and so must the board's own picture; and all three
// boards' states and sound at every frame. Meanwhile, by turns and by chance: One frame less, Draw at once, frames run ahead and kept or
// thrown away, fast forward, pictures nobody wants large, a state put back, the size changed or none, the board's thread ended in the middle.
//   checks/<id>-follow ROMS [--frames 3000] [--from FRAME] [--seed N]      (built with -fsanitize=thread too: no two threads at the same memory)
#include "../../../runtime/game.h"
#include "../../../runtime/inputs.h"
#include "../../../runtime/romset.h"
#include "../sharp_list.h"
#include "hand.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace mare;

namespace {
int failures = 0;
void Expect(bool ok, const char *what, uint64_t f, int mode) {
    if (!ok && ++failures <= 12) {
        printf("FAILED at %llu (way %d): %s\n", static_cast<unsigned long long>(f), mode, what);
    }
}

bool Same(const zn::SharpList &a, const zn::SharpList &b) {
    return a.data == b.data && a.fallback == b.fallback && a.scale == b.scale && a.mask == b.mask &&
           std::equal(a.passes.begin(), a.passes.end(), b.passes.begin(), b.passes.end(), [](const auto &x, const auto &y) { return x.kind == y.kind && x.offset == y.offset && x.count == y.count; });
}
} // namespace

int main(int argc, char **argv) {
    uint64_t frames = 3000, from = 900;
    Hand hand;
    for (int i = 2; i + 1 < argc; i += 2) {
        const std::string a = argv[i];
        const uint64_t v = std::strtoull(argv[i + 1], nullptr, 0);
        (a == "--frames" ? frames : a == "--from" ? from : hand.seed) = v;
    }
    if (argc < 2) {
        fprintf(stderr, "%s ROMS [options]\n", argv[0]);
        return 2;
    }
    GameConfig config;
    ParseGameConfig(BuiltInGameConfig(), config);
    Board follows, atOnce, plain;
    Board *const all[3] = {&follows, &atOnce, &plain}, *const large[2] = {&follows, &atOnce};
    const Game &game = ThisGame();
    std::string error;
    for (Board *b : all) {
        if (!LoadSet(argv[1], config, *b, error)) {
            fprintf(stderr, "%s\n", error.c_str());
            return 1;
        }
        b->onePicture = game.onePicture;
        b->drawLines = game.drawLines;
    }
    const auto press = [&](Board &b, uint64_t f, uint32_t other = 0) {
        const uint64_t turn = f >= from ? (f - from) % 420 : 400;
        b.inputs[0] = f >= from ? hand.At(f, 10) ^ other : 0;
        b.inputs[1] = 0;
        b.system = turn < 6 || (turn >= 40 && turn < 46) ? kSysCoin1 : turn >= 80 && turn < 86 ? kSysStart1 : 0u;
    };
    // To play, on one board; then all three from there
    const uint64_t begin = from + 600;
    for (uint64_t f = 0; f < begin; f++) {
        press(plain, f);
        plain.RunFrame();
        plain.soundOut.clear();
    }
    std::vector<uint8_t> state;
    plain.Save(state);
    for (Board *b : large) {
        b->Load(state);
    }
    const auto size = [&](int scale) {
        unsetenv("MARE_SHARP_INLINE");
        follows.SetSharp(scale, true);
        setenv("MARE_SHARP_INLINE", "1", 1);
        atOnce.SetSharp(scale, true);
    };
    std::vector<uint32_t> picture[2];
    for (auto &p : picture) {
        p.resize(static_cast<size_t>(Board::kWidth) * Board::kHeight);
    }
    int mode = 0, since = 0;
    bool over = false, kept = false; // (more than 4 frames since a picture: what the two have drawn of them may differ; the next frame has been run)
    uint64_t lists = 0, words = 0, skipped = 0, keeps = 0, thrown = 0, puts = 0, sizes = 0, sound = 0, heard = 0;
    uint64_t hash[2] = {};
    std::vector<int16_t> sounds[2];
    const auto count = [&] { over = ++since > 4 || over; };
    const auto run = [&](uint64_t f, uint32_t other = 0) {
        count();
        for (int n = 0; n < 2; n++) {
            large[n]->soundOut.clear();
            press(*large[n], f, other);
            large[n]->RunFrame();
            hash[n] = large[n]->StateHash();
            sounds[n].assign(large[n]->soundOut.begin(), large[n]->soundOut.end());
        }
    };
    const auto show = [&](uint64_t f, int how, bool wanted) { // (how: 0 the board's picture, 1 One frame less, 2 Draw at once)
        for (int n = 0; n < 2; n++) {
            large[n]->sharpWanted = wanted;
            how ? static_cast<void>(large[n]->PictureAhead(picture[n].data(), how == 2)) : large[n]->Picture(picture[n].data());
            large[n]->sharpWanted = false;
        }
        Expect(picture[0] == picture[1], "the board's picture", f, mode);
        if (how) {
            count();
        }
        if (wanted && follows.sharpList && atOnce.sharpList) {
            if (over) {
                skipped++;
            } else {
                Expect(Same(*follows.sharpList, *atOnce.sharpList), "the larger picture's list", f, mode);
                lists++;
                words += follows.sharpList->data.size();
            }
            since = 0;
            over = false;
        }
    };
    size(4);
    std::vector<uint8_t> whole[3];
    for (uint64_t f = begin; f < begin + frames; f++) {
        const uint64_t chance = hand.Random(77, f);
        if ((f - begin) % 60 == 0) {
            mode = static_cast<int>((f - begin) / 60 % 7);
            if (chance % 3 == 0) {
                static constexpr int kSizes[4] = {2, 4, 3, 1};
                size(kSizes[chance >> 8 & 3]);
                since = 5; // (a new list has nothing drawn: as after fast forward)
                sizes++;
            } else if (!follows.sharpList) {
                size(4);
            }
        }
        press(plain, f);
        plain.soundOut.clear();
        plain.RunFrame();
        if (!kept) {
            run(f);
        }
        kept = false;
        const uint64_t want = plain.StateHash();
        Expect(hash[0] == want && hash[1] == want, "the state", f, mode);
        const std::vector<int16_t> own(plain.soundOut.begin(), plain.soundOut.end());
        Expect(sounds[0] == own && sounds[1] == own, "the sound", f, mode);
        sound += own.size();
        heard += static_cast<uint64_t>(std::count_if(own.begin(), own.end(), [](int16_t s) { return s != 0; }));
        if (f % 50 == 49 && mode != 6) { // (all there is to a state, not the hash of it alone)
            for (int n = 0; n < 3; n++) {
                all[n]->Save(whole[n]);
            }
            Expect(whole[0] == whole[2] && whole[1] == whole[2], "a state saved", f, mode);
        }
        const int how = (chance >> 16 & 1) && game.drawsNext ? 2 : 1;
        switch (mode) {
        case 0:
            show(f, 0, chance % 5 != 0);
            break;
        case 1:
            show(f, 1, chance % 5 != 0);
            break;
        case 2:
            show(f, game.drawsNext ? 2 : 1, true);
            break;
        case 3: // fast forward
            if (f % 9 == 0) {
                show(f, 0, true);
            }
            break;
        case 4: // a state put back, with frames after it seen or not
            if (chance % 4 == 0) {
                std::vector<uint8_t> now[2];
                for (int n = 0; n < 2; n++) {
                    large[n]->Save(now[n]);
                }
                for (uint64_t k = 1; k <= 1 + (chance >> 4 & 3); k++) {
                    run(f + k, kInButton2);
                    if (chance >> (8 + k) & 1) {
                        show(f, how, true);
                    }
                }
                for (int n = 0; n < 2; n++) {
                    large[n]->Load(now[n]);
                }
                puts++;
            }
            show(f, how, true);
            break;
        case 5: // run-ahead, always put back
            for (int n = 0; n < 2; n++) {
                large[n]->KeepNow(0);
            }
            run(f + 1);
            show(f, how, true);
            for (int n = 0; n < 2; n++) {
                large[n]->PutBack(0);
            }
            break;
        default: { // run-ahead, taken as the game's next frame when the controls stay
            const bool changes = chance % 6 == 0;
            for (int n = 0; n < 2; n++) {
                large[n]->KeepNow(0);
            }
            run(f + 1, changes ? kInButton1 | kInLeft : 0u);
            show(f, how, true);
            kept = !changes && (f + 1 - begin) % 60 != 0;
            if (!kept) {
                for (int n = 0; n < 2; n++) {
                    large[n]->PutBack(0);
                }
            }
            (kept ? keeps : thrown)++;
        }
        }
    }
    // The board gone with a frame sent and not shown
    run(begin + frames);
    size(1);
    Expect(lists > frames / 3 && words / std::max<uint64_t>(lists, 1) > 100 && heard, "(the check itself: there were lists, something in them, and sound)", 0, -1);
    printf("follow %s: %s: %llu lists the same (%llu words each), %llu not compared after fast forward; %llu frames' states and %llu samples (%llu %% not 0) as the plain board's; "
           "ahead kept %llu, thrown away %llu; states put back %llu; sizes changed %llu\n",
           FOLLOW_GAME, failures ? "FAILED" : "passed", static_cast<unsigned long long>(lists), static_cast<unsigned long long>(words / std::max<uint64_t>(lists, 1)), static_cast<unsigned long long>(skipped),
           static_cast<unsigned long long>(frames), static_cast<unsigned long long>(sound), static_cast<unsigned long long>(heard * 100 / std::max<uint64_t>(sound, 1)), static_cast<unsigned long long>(keeps),
           static_cast<unsigned long long>(thrown), static_cast<unsigned long long>(puts), static_cast<unsigned long long>(sizes));
    return failures != 0;
}
