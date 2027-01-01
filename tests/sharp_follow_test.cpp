// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// boards/zn/sharp.h, the copy of the chip that follows the board on a thread of its own for the list the graphics card draws from: made-up
// frames (shapes, textures sent and copied, the screen copied) against the same copy that draws all of it when the picture is shown: the
// lists must be the same. Frames nobody sees, looks ahead, states put back. Built with -fsanitize=thread too (make check-sharp-follow).
#include "../boards/zn/sharp.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <random>

using mare::zn::Gpu;
using mare::zn::SharpList;
using mare::zn::SharpPicture;

namespace {
int failures = 0;
void Expect(const char *what, bool ok) {
    if (!ok) {
        printf("FAILED: %s\n", what);
        failures++;
    }
}

using Words = std::vector<uint64_t>;
std::mt19937 dice(20261228);
uint32_t Roll(uint32_t below) { return static_cast<uint32_t>(dice() % below); }

// A frame: the whole screen drawn anew, so that what a copy of the chip had there before doesn't matter
Words MadeUp() {
    Words w = {0xE3000000, 0xE4000000 | 239 << 10 | 319, 0xE5000000, 0xE6000000, 0x02000000 | (dice() & 0xFFFFFF), 0, 240u << 16 | 320};
    const auto point = [] { return Roll(240) << 16 | Roll(320); };
    const uint32_t page = 10; // (at 640)
    for (int n = 20 + static_cast<int>(Roll(300)); n > 0; n--) {
        const uint32_t colour = dice() & 0xFFFFFF;
        switch (Roll(12)) {
        case 0: { // a texture sent
            const uint32_t wide = 2 + 2 * Roll(32), high = 1 + Roll(64);
            w.insert(w.end(), {0xA0000000, (Roll(190) << 16) | (640 + Roll(190)), high << 16 | wide});
            for (uint32_t i = 0; i < wide * high / 2; i++) {
                w.push_back(static_cast<uint32_t>(dice()));
            }
            break;
        }
        case 1: // a piece of the screen into the textures, or elsewhere on the screen
            w.insert(w.end(), {0x80000000, Roll(180) << 16 | Roll(250), Roll(2) ? Roll(180) << 16 | (640 + Roll(180)) : Roll(180) << 16 | Roll(250), (1 + Roll(60)) << 16 | (1 + Roll(70))});
            break;
        case 2:
        case 3: // a rectangle with a texture
            w.insert(w.end(), {0xE1000000 | page | 2 << 7, 0x64000000 | colour, point(), Roll(128) << 8 | Roll(128), (1 + Roll(60)) << 16 | (1 + Roll(60))});
            break;
        case 4: // a shaded triangle, seen through
            w.insert(w.end(), {0x32000000 | colour, point(), dice() & 0xFFFFFF, point(), dice() & 0xFFFFFF, point()});
            break;
        default: { // four corners with a texture
            const uint32_t x = Roll(260), y = Roll(180), wide = 1 + Roll(60), high = 1 + Roll(60), u = Roll(128), v = Roll(128), many = 1 + Roll(100);
            w.insert(w.end(), {(Roll(3) ? 0x2C000000 : 0x2E000000) | colour, y << 16 | x, v << 8 | u, y << 16 | (x + wide), (page | 2 << 7) << 16 | v << 8 | (u + many), (y + high) << 16 | x,
                               (v + many) << 8 | u, (y + high) << 16 | (x + wide), (v + many) << 8 | (u + many)});
        }
        }
    }
    return w;
}

void Send(Gpu &gpu, const Words &words) {
    for (const uint64_t w : words) {
        w >> 32 ? gpu.Control(static_cast<uint32_t>(w)) : gpu.Command(static_cast<uint32_t>(w));
    }
}

struct Side {
    explicit Side(bool follows) {
        follows ? unsetenv("MARE_SHARP_INLINE") : setenv("MARE_SHARP_INLINE", "1", 1);
        sharp = std::make_unique<SharpPicture>(4, 1, &list);
        Send(gpu, {1ull << 32 | 0x03000000, 1ull << 32 | 0x05000000, 1ull << 32 | 0x06C60260, 1ull << 32 | 0x07040010, 1ull << 32 | 0x08000001});
    }
    void Frame(const Words &words, bool ahead = false, bool sure = false) {
        sharp->Begin(gpu, ahead);
        for (size_t n = 0; n < words.size(); n++) {
            if (sure && n == words.size() / 3) {
                sharp->Sure();
            }
            Send(gpu, {words[n]});
        }
        sharp->End(gpu);
    }
    void Picture() {
        int w = 0, h = 0;
        std::vector<uint32_t> none;
        sharp->Show(gpu, none, w, h);
    }
    void PutBack(const Gpu &kept) {
        gpu = kept;
        gpu.run = Gpu::NewRun();
    }
    Gpu gpu;
    SharpList list;
    std::unique_ptr<SharpPicture> sharp;
};

bool Same(const SharpList &a, const SharpList &b) {
    return a.data == b.data && a.fallback == b.fallback && std::equal(a.passes.begin(), a.passes.end(), b.passes.begin(), b.passes.end(), [](const auto &x, const auto &y) {
               return x.kind == y.kind && x.offset == y.offset && x.count == y.count;
           });
}

void Play() {
    Side some(true), plain(false);
    size_t drawn = 0, looks = 0, unshown = 0, backs = 0, unseen = 0;
    bool over = false; // (more than 4 at some time)
    int since = 0; // (frames since a picture: of more than 4 the one that follows has drawn the first 4 too, the other the last 4 alone)
    const auto both = [&](const Words &words, bool seen, bool ahead = false, bool sure = false) {
        some.Frame(words, ahead, sure);
        plain.Frame(words, ahead);
        over = ++since > 4 || over;
        if (seen) {
            some.Picture();
            plain.Picture();
            Expect("the list is as it is when all is drawn at once", over || Same(some.list, plain.list));
            drawn += some.list.passes.size();
            since = 0;
            over = false;
        }
    };
    for (int n = 0; n < 240; n++) {
        switch (Roll(8)) {
        case 0: // fast forward: one frame in many is seen
            for (int i = static_cast<int>(Roll(12)); i > 0; i--, unseen++) {
                both(MadeUp(), false);
            }
            both(MadeUp(), true);
            break;
        case 1: { // a state put back, after frames seen or not
            const Gpu kept = some.gpu, keptToo = plain.gpu;
            both(MadeUp(), Roll(2));
            both(MadeUp(), Roll(2));
            some.PutBack(kept);
            plain.PutBack(keptToo);
            both(MadeUp(), true);
            backs++;
            break;
        }
        case 2:
        case 3:
        case 4: { // a look ahead, shown or not, known to be or not; then the frame itself, the same or not
            const Words next = MadeUp();
            const Gpu kept = some.gpu, keptToo = plain.gpu;
            const bool shown = Roll(4), sure = shown && Roll(2);
            some.sharp->Leave(some.gpu);
            plain.sharp->Leave(plain.gpu);
            both(next, shown, true, sure);
            since -= !shown;
            unshown += !shown;
            some.PutBack(kept);
            plain.PutBack(keptToo);
            some.sharp->Back(some.gpu);
            plain.sharp->Back(plain.gpu);
            both(Roll(3) ? next : MadeUp(), Roll(2));
            looks++;
            break;
        }
        default:
            both(MadeUp(), true);
        }
    }
    Expect("(the test itself: there were lists, looks, some not shown, states put back and unseen frames)", drawn > 200 && looks && unshown && backs && unseen);
}
} // namespace

int main() {
    Play();
    printf(failures ? "sharp_follow: %d failed\n" : "sharp_follow: passed\n", failures);
    return failures != 0;
}
