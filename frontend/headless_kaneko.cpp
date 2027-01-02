// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// A game of Kaneko's three-Z80 board with no window, for checks: runs frames, presses buttons, writes pictures, sound and a hash a frame.
//
//   mare-kaneko-headless --game games/<id>/game.cfg --roms FOLDER [--frames N] [--shot FRAME:FILE.png]...
//       [--hold PORT:FIRST:LAST:MASK]...   (PORT s, 1, 2, a, b; MASK the bits pressed: Machine::Inputs; a and b: the switches, turned over)
//       [--shots STEP:PREFIX]  (a picture every STEP frames: PREFIX00000.png)
//       [--hash-log FILE] [--wav FILE] [--restore-every N] [--no-picture]
//       [--play SEED:FRAME]   (coins, start and buttons at random from that frame on, the same ones for the same seed)
//       [--keep ADDRESS:VALUE[:FIRST[:LAST]]]...   (after each frame, a byte of RAM, by Machine::Ram's addresses, put so: a player at random who cannot lose
//                             sees the whole game)
//       [--explore PREFIX]    (each processor's instructions that were interpreted: PREFIX.main, .sub, .sound, .mcu)
//       [--explore-from FRAME] (only those from that frame on)
//       [--programs PREFIX]   (each processor's program as it is in the set, for the translators: PREFIX.main and so on)
//       [--watch ADDRESS:BYTES] (a value in RAM, by the same addresses, low byte first, printed when it changes)
//       [--ram FRAME:FILE]    (the game Z80's RAM after that frame, C000 to FFFF, after it the second Z80's, C000 to DFFF, and the Mermaid's)
//       [--songs] (each tune the game asks for, and when its tune ends)   [--no-music] (the music's voices left out of --wav)
//       [--pc-log N]          (every N frames: where the processors are)
#include "../boards/kaneko/machine.h"
#include "../boards/kaneko/native.h"
#include "../runtime/state.h"
#include "png_write.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include <zlib.h>

using namespace mare;
using kaneko::Machine;

namespace {
} // namespace

int main(int argc, char **argv) {
    setvbuf(stdout, nullptr, _IOLBF, 0);
    std::string cfg, where, hashLog, wav, prefix, explored, programs;
    uint64_t frames = 600, restoreEvery = 0, pcLog = 0, playSeed = 0, playFrom = UINT64_MAX, shotStep = 0, exploreFrom = 0;
    bool pictures = true, songs = false, noMusic = false;
    uint32_t asked = 0;
    int32_t song = -1;
    struct Shot {
        uint64_t frame;
        std::string file;
    };
    struct Hold {
        char port;
        unsigned long long first, last;
        unsigned mask;
    };
    struct Keep {
        unsigned at, value;
        unsigned long long first, last;
    };
    struct Look {
        unsigned at;
        int bytes;
        int64_t last = -1;
    };
    std::vector<Shot> shots, rams;
    std::vector<Hold> holds;
    std::vector<Keep> keeps;
    std::vector<Look> looks;
    for (int i = 1; i < argc; i++) {
        const std::string a = argv[i];
        if (a == "--songs") {
            songs = true;
            continue;
        }
        if (a == "--no-music") {
            noMusic = true;
            continue;
        }
        if (a == "--no-picture") {
            pictures = false;
            continue;
        }
        if (i + 1 == argc) {
            return fprintf(stderr, "%s needs a value\n", a.c_str()), 2;
        }
        const std::string v = argv[++i];
        const size_t colon = v.find(':');
        const uint64_t number = strtoull(v.c_str(), nullptr, 0);
        const std::string rest = colon == std::string::npos ? "" : v.substr(colon + 1);
        if (a == "--game") {
            cfg = v;
        } else if (a == "--roms") {
            where = v;
        } else if (a == "--frames") {
            frames = number;
        } else if (a == "--shot" && !rest.empty()) {
            shots.push_back({number, rest});
        } else if (a == "--ram" && !rest.empty()) {
            rams.push_back({number, rest});
        } else if (a == "--shots") {
            shotStep = number;
            prefix = rest.empty() ? "shot" : rest;
        } else if (a == "--hold") {
            Hold h{};
            if (sscanf(v.c_str(), "%c:%llu:%llu:%i", &h.port, &h.first, &h.last, reinterpret_cast<int *>(&h.mask)) != 4) {
                return fprintf(stderr, "--hold needs PORT:FIRST:LAST:MASK\n"), 2;
            }
            holds.push_back(h);
        } else if (a == "--keep") {
            Keep k{0, 0, 0, ~0ull};
            if (sscanf(v.c_str(), "%x:%u:%llu:%llu", &k.at, &k.value, &k.first, &k.last) < 2 || !Machine::IsRam(k.at)) {
                return fprintf(stderr, "--keep needs ADDRESS:VALUE, the address in RAM (Machine::Ram)\n"), 2;
            }
            keeps.push_back(k);
        } else if (a == "--watch") {
            Look l{0, 1};
            if (sscanf(v.c_str(), "%x:%d", &l.at, &l.bytes) < 1 || l.bytes < 1 || l.bytes > 4 || !Machine::IsRam(l.at) || !Machine::IsRam(l.at + static_cast<unsigned>(l.bytes) - 1)) {
                return fprintf(stderr, "--watch needs ADDRESS:BYTES, the address in RAM (Machine::Ram)\n"), 2;
            }
            looks.push_back(l);
        } else if (a == "--hash-log") {
            hashLog = v;
        } else if (a == "--wav") {
            wav = v;
        } else if (a == "--restore-every") {
            restoreEvery = number;
        } else if (a == "--explore") {
            explored = v;
        } else if (a == "--explore-from") {
            exploreFrom = number;
        } else if (a == "--programs") {
            programs = v;
        } else if (a == "--pc-log") {
            pcLog = number;
        } else if (a == "--play") {
            playSeed = number;
            playFrom = rest.empty() ? 0 : strtoull(rest.c_str(), nullptr, 0);
        } else {
            return fprintf(stderr, "unknown option %s\n", a.c_str()), 2;
        }
    }
    GameConfig game;
    std::string error;
    auto roms = std::make_shared<kaneko::Roms>();
    if (!ReadGameConfig(cfg, game, error) || !kaneko::LoadRoms(game, where, *roms, error)) {
        return fprintf(stderr, "%s\n", error.c_str()), 1;
    }
    if (!programs.empty()) {
        const std::pair<const char *, const std::vector<uint8_t> *> all[] = {{".main", &roms->main}, {".sub", &roms->sub}, {".sound", &roms->sound}, {".mcu", &roms->mcu}};
        for (const auto &[end, bytes] : all) {
            FILE *out = fopen((programs + end).c_str(), "wb");
            if (!out || fwrite(bytes->data(), 1, bytes->size(), out) != bytes->size() || fclose(out)) {
                return fprintf(stderr, "cannot write %s%s\n", programs.c_str(), end), 1;
            }
        }
    }
    // (what each processor ran and its program has not translated: main, second, sound, and the microcontroller's)
    std::vector<uint8_t> ran[4];
    for (int i = 0; i < 4; i++) {
        ran[i].assign(i < 3 ? Z80::kRanSize : roms->mcu.size(), 0);
    }
    uint64_t translated[4] = {}, interpreted[4] = {}, unknown = 0;
    auto held = std::make_unique<Machine>(roms);
    const auto watch = [&](Machine &m) {
        m.mainCpu.ran = ran[0].data();
        m.subCpu.ran = ran[1].data();
        m.soundCpu.ran = ran[2].data();
        m.mermaid.ran = ran[3].data();
    };
    const auto count = [&](const Machine &m) {
        const Z80 *const z[3] = {&m.mainCpu, &m.subCpu, &m.soundCpu};
        for (int i = 0; i < 3; i++) {
            translated[i] += z[i]->translated;
            interpreted[i] += z[i]->interpreted;
        }
        translated[3] += m.mermaid.translated;
        interpreted[3] += m.mermaid.interpreted;
        unknown += m.mermaid.unknown;
    };
    watch(*held);
    FILE *hashes = hashLog.empty() ? nullptr : fopen(hashLog.c_str(), "w");
    std::vector<int16_t> sound;
    std::vector<float> times;
    uint64_t scrolled = 0;
    const auto start = std::chrono::steady_clock::now();
    for (uint64_t f = 0; f < frames; f++) {
        if (restoreEvery && f && f % restoreEvery == 0) {
            std::vector<uint8_t> state;
            Archive out(state, true);
            held->Serialize(out);
            held->DrawPicture();
            const std::vector<uint32_t> before = held->picture;
            count(*held);
            held = std::make_unique<Machine>(roms);
            watch(*held);
            Archive in(state, false);
            held->Serialize(in);
            if (!in.Ok() || !in.AtEnd()) {
                return fprintf(stderr, "the state did not read back\n"), 1;
            }
            held->DrawPicture();
            if (held->picture != before) {
                return fprintf(stderr, "frame %llu: the picture did not come back with the state\n", static_cast<unsigned long long>(f)), 1;
            }
        }
        Machine &board = *held;
        board.SilenceMusic(noMusic);
        if (f && f == exploreFrom) {
            for (std::vector<uint8_t> &one : ran) {
                std::fill(one.begin(), one.end(), static_cast<uint8_t>(0));
            }
        }
        board.inputs = {};
        if (f >= playFrom) {
            // (each hand holds one thing for a few frames; one player alone with an even seed, two in turn with an odd one)
            const auto random = [&](uint64_t what, uint64_t span) {
                uint64_t x = playSeed * 0x9E3779B97F4A7C15ull + what * 0xBF58476D1CE4E5B9ull + f / span;
                x = (x ^ x >> 30) * 0xBF58476D1CE4E5B9ull;
                x = (x ^ x >> 27) * 0x94D049BB133111EBull;
                return x ^ x >> 31;
            };
            const auto hand = [&](uint64_t who) {
                const uint64_t way = random(who, 17), press = random(who + 1, 3);
                const uint8_t ways[8] = {0, 1, 2, 4, 8, 9, 10, 5};
                return static_cast<uint8_t>(~(ways[way & 7] | (press & 1 ? 0x10 : 0) | ((press & 0x1E) == 2 ? 0x20 : 0)));
            };
            const bool second = playSeed & 1;
            const uint64_t turn = (f - playFrom) % 420;
            const auto at = [turn](uint64_t from) { return turn >= from && turn < from + 6; };
            board.inputs.player[0] = hand(10);
            board.inputs.player[1] = hand(20);
            board.inputs.system = static_cast<uint8_t>(~((at(0) || at(40) ? 4 : 0) | (at(80) ? (second ? 2 : 1) : 0)));
        }
        for (const Hold &h : holds) {
            if (f >= h.first && f <= h.last) {
                if (h.port == 'a' || h.port == 'b') {
                    board.inputs.switches[h.port == 'b'] ^= static_cast<uint8_t>(h.mask);
                } else {
                    (h.port == 's' ? board.inputs.system : board.inputs.player[h.port == '2']) &= static_cast<uint8_t>(~h.mask);
                }
            }
        }
        const bool shot = shotStep && f % shotStep == 0;
        board.chip.out.clear();
        const auto began = std::chrono::steady_clock::now();
        board.RunFrame();
        if (songs && (board.music.serial != asked || board.music.song != song)) {
            asked = board.music.serial;
            song = board.music.song;
            printf("%llu: song %d, ship %u, scene %02X, whose turn %u\n", static_cast<unsigned long long>(f), song, *board.Ram(0xE008), *board.Ram(0xE030), *board.Ram(0xE109));
        }
        if (pictures || shot) {
            board.DrawPicture();
        }
        times.push_back(std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - began).count());
        scrolled += board.scrolled != 0;
        for (const Keep &k : keeps) {
            if (f >= k.first && f <= k.last) {
                *board.Ram(k.at) = static_cast<uint8_t>(k.value);
            }
        }
        for (Look &l : looks) {
            uint32_t v = 0;
            for (int i = l.bytes - 1; i >= 0; i--) {
                v = v << 8 | *board.Ram(l.at + static_cast<unsigned>(i));
            }
            if (l.last != v) {
                printf("%llu: %04X is %u (%X)\n", static_cast<unsigned long long>(f), l.at, v, v);
                l.last = v;
            }
        }
        if (pcLog && f % pcLog == 0) {
            printf("%llu: main %04X bank %u, second %04X bank %u%s, sound %04X bank %u, Mermaid %03X\n", static_cast<unsigned long long>(f), board.mainCpu.pc, board.w.bank[0], board.subCpu.pc, board.w.bank[1],
                   board.w.subHeld ? " (held)" : "", board.soundCpu.pc, board.w.bank[2], board.mermaid.Pc());
        }
        if (!wav.empty()) {
            sound.insert(sound.end(), board.chip.out.begin(), board.chip.out.end());
        }
        if (hashes) {
            const auto crc = [](const void *p, size_t n) { return static_cast<unsigned>(crc32(0, static_cast<const Bytef *>(p), static_cast<uInt>(n))); };
            fprintf(hashes, "%llu ram %08x %08x %08x %08x sound %08x picture %08x main %04x %llu second %04x %llu sound %04x %llu mermaid %03x %llu %08x\n", static_cast<unsigned long long>(f), crc(board.mainRam, sizeof board.mainRam),
                    crc(board.shared, sizeof board.shared), crc(board.subRam, sizeof board.subRam), crc(board.soundRam, sizeof board.soundRam), crc(board.chip.out.data(), board.chip.out.size() * 2),
                    pictures ? crc(board.picture.data(), board.picture.size() * 4) : 0, board.mainCpu.pc, static_cast<unsigned long long>(board.mainCpu.cycles), board.subCpu.pc,
                    static_cast<unsigned long long>(board.subCpu.cycles), board.soundCpu.pc, static_cast<unsigned long long>(board.soundCpu.cycles), board.mermaid.Pc(), static_cast<unsigned long long>(board.mermaid.cycles), crc(board.mermaid.Ram(), 0x80));
        }
        for (const Shot &s : shots) {
            if (s.frame == f) {
                board.DrawPicture();
                WritePng(s.file.c_str(), board.picture.data(), Machine::kWidth, Machine::kHeight);
            }
        }
        for (const Shot &s : rams) {
            if (FILE *out = s.frame == f ? fopen(s.file.c_str(), "wb") : nullptr) {
                fwrite(board.spriteRam, 1, sizeof board.spriteRam, out);
                fwrite(board.mainRam, 1, sizeof board.mainRam, out);
                fwrite(board.shared, 1, sizeof board.shared, out);
                fwrite(board.subRam, 1, sizeof board.subRam, out);
                fwrite(board.mermaid.Ram(), 1, 0x80, out);
                fclose(out);
            }
        }
        if (shot) {
            char name[16];
            snprintf(name, sizeof name, "%05llu.png", static_cast<unsigned long long>(f));
            WritePng((prefix + name).c_str(), board.picture.data(), Machine::kWidth, Machine::kHeight);
        }
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    count(*held);
    printf("%llu frames in %.2f s: %.0f a second\n", static_cast<unsigned long long>(frames), seconds, static_cast<double>(frames) / seconds);
    if (!kaneko::kMainProgram) {
        printf("NOT TRANSLATED, this program is an interpreter; don't time it\n");
    }
    if (!times.empty()) {
        std::sort(times.begin(), times.end());
        printf("a frame: %.2f ms median, %.2f p99, %.2f most\n", static_cast<double>(times[times.size() / 2]), static_cast<double>(times[times.size() * 99 / 100]), static_cast<double>(times.back()));
    }
    const char *const names[4] = {"main Z80", "second Z80", "sound Z80", "Mermaid"};
    for (int i = 0; i < 4; i++) { // (taking an interrupt, and stopped until one: no instruction's, so neither)
        printf("%s: %.4f %% translated (%llu of %llu clocks interpreted)\n", names[i], 100.0 * static_cast<double>(translated[i]) / std::max(1.0, static_cast<double>(translated[i] + interpreted[i])),
               static_cast<unsigned long long>(interpreted[i]), static_cast<unsigned long long>(translated[i] + interpreted[i]));
    }
    if (scrolled) {
        printf("the scroll was written while lines were shown in %llu frames\n", static_cast<unsigned long long>(scrolled));
    }
    if (unknown) {
        printf("not known here: %llu instructions or timer modes of the Mermaid's\n", static_cast<unsigned long long>(unknown));
    }
    if (!explored.empty()) {
        const char *const ends[4] = {".main", ".sub", ".sound", ".mcu"};
        for (int i = 0; i < 4; i++) { // (a line each: the address, and for one in a bank BANK:ADDRESS)
            FILE *out = fopen((explored + ends[i]).c_str(), "w");
            if (!out) {
                return fprintf(stderr, "cannot write %s%s\n", explored.c_str(), ends[i]), 1;
            }
            for (size_t at = 0; at < ran[i].size(); at++) {
                if (ran[i][at]) {
                    at < 0x10000 ? fprintf(out, "%04zx\n", at) : fprintf(out, "%zx:%04zx\n", (at - 0x10000) >> 14, 0x8000 + (at & 0x3FFF));
                }
            }
            fclose(out);
        }
    }
    if (hashes) {
        fclose(hashes);
    }
    if (!wav.empty()) {
        const uint32_t bytes = static_cast<uint32_t>(sound.size() * 2), rate = kaneko::SoundChip::kHz;
        const uint32_t header[11] = {0x46464952, 36 + bytes, 0x45564157, 0x20746D66, 16, 0x00010001, rate, rate * 2, 0x00100002, 0x61746164, bytes};
        if (FILE *f = fopen(wav.c_str(), "wb")) {
            fwrite(header, 1, 44, f);
            fwrite(sound.data(), 1, bytes, f);
            fclose(f);
        }
    }
    return 0;
}
