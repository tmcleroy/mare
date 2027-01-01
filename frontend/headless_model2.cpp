// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// A Model 2 game with no window, for checks: runs frames, presses buttons, writes pictures, sound and a hash a frame.
//
//   mare-model2-headless --game games/<id>/game.cfg --roms FOLDER [--frames N] [--shot FRAME:FILE.png]...
//       [--hold PORT:FIRST:LAST:MASK]...   (PORT s, 1, 2; MASK the bits pressed: Machine::Inputs)
//       [--shots STEP:PREFIX]  (a picture every STEP frames: PREFIX00000.png)
//       [--hash-log FILE] [--wav FILE] [--restore-every N] [--log] [--no-picture]
//       [--play SEED:FRAME]   (coins, start and buttons at random from that frame on, the same ones for the same seed)
//       [--at-most ADDRESS:BYTES:VALUE]... [--at-least ADDRESS:BYTES:VALUE]...   (after each frame, a number in work RAM kept so: a
//                             player at random who cannot lose sees the whole game)
//       [--explore PREFIX]    (in mare-model2-explore: what of each processor's program ran: PREFIX.i960, .tgp, .m68k)
//       [--pc-log N]          (every N frames: where the processors are)
//       [--watch ADDRESS:BYTES] (a value of work RAM, printed when it changes)
//       [--frame-log FILE]   (a line a frame: its number, ms, where the i960 is, its instructions so far, polygons, and each --watch's value)
//       [--second FRAME]      (with --play and an even seed: the second player puts coins in and plays from this frame)
//       [--save-state FRAME:FILE] (the board after that frame, for the front end's --load-state)
//       [--saved-with ADDRESS:BYTES:VALUE]... (numbers of work RAM put so in the saved boards only)
//       [--sharp N[:THREADS]] (every frame drawn N times as large as well, Internal resolution, and the --shot pictures of that; the hashes stay
//                             the board's. With 3 the middle pixels are held against the board's: how many differ is printed)
//       [--at-once]           (Draw at once: the polygons as soon as they are sent, not two frames later as the board)
//       [--look-check]        (that making the board's picture, which looks into the next blank, leaves no trace: the whole state before and after)
//       [--small FILE]        (every frame's picture at an eighth, 62 x 48, 8 bits each of red, green and blue: tools/reference/model2)
#include "../boards/model2/machine.h"
#include "../cpus/i960/native.h"
#ifdef R3000_WATCH
#include "../boards/model2/explore.h"
#endif
#include "../runtime/free_play.h"
#include "../runtime/state.h"
#include "png_write.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <sstream>
#include <zlib.h>

#ifdef MARE_COMPARE_SHARP
#include "../tests/model2_sharp_play.h"
#endif
using namespace mare;
using model2::Machine;

int main(int argc, char **argv) {
    setvbuf(stdout, nullptr, _IOLBF, 0);
    std::string cfg, where, hashLog, wav, prefix, explored, frameLog;
    std::string smallFile;
#ifdef MARE_COMPARE_SHARP
    uint64_t compareFrom = 0;
#endif
    int sharp = 1, sharpThreads = 1;
    std::vector<float> times;
    uint64_t compared = 0, differ = 0, far = 0;
    uint64_t frames = 600, restoreEvery = 0, pcLog = 0, playSeed = 0, playFrom = UINT64_MAX, shotStep = 0;
    bool log = false, pictures = true, atOnce = false, lookCheck = false;
    struct Shot {
        uint64_t frame;
        std::string file;
    };
    struct Hold {
        char port;
        uint64_t first, last;
        uint8_t mask;
    };
    struct Keep {
        uint32_t at;
        int bytes;
        uint32_t value;
        bool most;
        unsigned long long until = ~0ull;
    };
    struct Look {
        uint32_t at;
        int bytes;
        int64_t last = -1;
    };
    std::vector<Look> looks;
    std::vector<Shot> saves;
    std::vector<Keep> savedWith;
    uint64_t secondFrom = UINT64_MAX;
    std::vector<Keep> keeps;
    std::vector<Shot> shots;
    std::vector<Hold> holds;
    for (int i = 1; i < argc; i++) {
        const std::string a = argv[i];
        if (a == "--log") {
            log = true;
            continue;
        }
        if (a == "--at-once" || a == "--look-check") {
            (a == "--at-once" ? atOnce : lookCheck) = true;
            continue;
        }
        if (a == "--no-picture") {
            pictures = false;
            continue;
        }
        if (i + 1 == argc) {
            fprintf(stderr, "%s needs a value\n", a.c_str());
            return 2;
        }
        const std::string v = argv[++i];
        const size_t colon = v.find(':');
        if (a == "--game") {
            cfg = v;
        } else if (a == "--roms") {
            where = v;
        } else if (a == "--frames") {
            frames = strtoull(v.c_str(), nullptr, 0);
        } else if (a == "--shot") {
            shots.push_back({strtoull(v.c_str(), nullptr, 0), colon == std::string::npos ? "shot.png" : v.substr(colon + 1)});
        } else if (a == "--shots") {
            shotStep = strtoull(v.c_str(), nullptr, 0);
            prefix = colon == std::string::npos ? "shot" : v.substr(colon + 1);
        } else if (a == "--hold") {
            unsigned long long first = 0, last = 0;
            unsigned mask = 0;
            char port = 0;
            if (sscanf(v.c_str(), "%c:%llu:%llu:%i", &port, &first, &last, reinterpret_cast<int *>(&mask)) != 4) {
                return fprintf(stderr, "--hold needs PORT:FIRST:LAST:MASK\n"), 2;
            }
            holds.push_back({port, first, last, static_cast<uint8_t>(mask)});
        } else if (a == "--at-most" || a == "--at-least") {
            Keep k{0, 0, 0, a == "--at-most"};
            if (sscanf(v.c_str(), "%x:%d:%u:%llu", &k.at, &k.bytes, &k.value, &k.until) < 3 || k.bytes < 1 || k.bytes > 4 || k.at < 0x500000 || k.at + 4 > 0x600000) {
                return fprintf(stderr, "%s needs ADDRESS:BYTES:VALUE or ADDRESS:BYTES:VALUE:LAST_FRAME, the address in work RAM (00500000 to 005FFFFF)\n", a.c_str()), 2;
            }
            keeps.push_back(k);
        } else if (a == "--watch") {
            Look l{0, 0};
            if (sscanf(v.c_str(), "%x:%d", &l.at, &l.bytes) != 2 || l.bytes < 1 || l.bytes > 4 || l.at < 0x500000 || l.at + 4 > 0x600000) {
                return fprintf(stderr, "--watch needs ADDRESS:BYTES, the address in work RAM (00500000 to 005FFFFF)\n"), 2;
            }
            looks.push_back(l);
        } else if (a == "--second") {
            secondFrom = strtoull(v.c_str(), nullptr, 0);
        } else if (a == "--save-state" && colon != std::string::npos) {
            saves.push_back({strtoull(v.c_str(), nullptr, 0), v.substr(colon + 1)});
        } else if (a == "--saved-with") {
            Keep k{0, 0, 0, false};
            if (sscanf(v.c_str(), "%x:%d:%u", &k.at, &k.bytes, &k.value) != 3 || k.bytes < 1 || k.bytes > 4 || k.at < 0x500000 || k.at + 4 > 0x600000) {
                return fprintf(stderr, "--saved-with needs ADDRESS:BYTES:VALUE, the address in work RAM (00500000 to 005FFFFF)\n"), 2;
            }
            savedWith.push_back(k);
        } else if (a == "--hash-log") {
            hashLog = v;
        } else if (a == "--frame-log") {
            frameLog = v;
        } else if (a == "--wav") {
            wav = v;
        } else if (a == "--restore-every") {
            restoreEvery = strtoull(v.c_str(), nullptr, 0);
        } else if (a == "--explore") {
            explored = v;
#ifdef MARE_COMPARE_SHARP
        } else if (a == "--compare-from") {
            compareFrom = strtoull(v.c_str(), nullptr, 0);
#endif
        } else if (a == "--sharp") {
            sscanf(v.c_str(), "%d:%d", &sharp, &sharpThreads);
        } else if (a == "--small") {
            smallFile = v;
        } else if (a == "--pc-log") {
            pcLog = strtoull(v.c_str(), nullptr, 0);
        } else if (a == "--play") {
            playSeed = strtoull(v.c_str(), nullptr, 0);
            playFrom = colon == std::string::npos ? 0 : strtoull(v.c_str() + colon + 1, nullptr, 0);
        } else {
            fprintf(stderr, "unknown option %s\n", a.c_str());
            return 2;
        }
    }
    GameConfig game;
    std::string error;
    auto roms = std::make_shared<model2::Roms>();
    if (!ReadGameConfig(cfg, game, error) || !model2::LoadRoms(game, where, *roms, error)) {
        fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    auto held = std::make_unique<Machine>(roms);
#ifdef MARE_COMPARE_SHARP
    model2::PictureCheck check;
    if (!pictures || restoreEvery || !keeps.empty() || !check.Start(roms, sharp, *held)) {
        return 2;
    }
#endif
#ifdef R3000_WATCH
    model2::Explorer explorer(*held);
#endif
    FILE *hashes = hashLog.empty() ? nullptr : fopen(hashLog.c_str(), "w");
    FILE *small = smallFile.empty() ? nullptr : fopen(smallFile.c_str(), "wb");
    FILE *perFrame = frameLog.empty() ? nullptr : fopen(frameLog.c_str(), "w");
    std::vector<int16_t> sound;
    const auto start = std::chrono::steady_clock::now();
    for (uint64_t f = 0; f < frames; f++) {
        if (restoreEvery && f && f % restoreEvery == 0) {
            std::vector<uint8_t> state;
            Archive out(state, true);
            held->Serialize(out);
            held->SerializeHeld(out);
            const std::vector<uint32_t> before = held->picture;
            const bool drawn = held->draw;
            held = std::make_unique<Machine>(roms);
            Archive in(state, false);
            held->Serialize(in);
            held->SerializeHeld(in);
            if (!in.Ok() || !in.AtEnd()) {
                return fprintf(stderr, "the state did not read back\n"), 1;
            }
            held->atOnce = atOnce;
            if (drawn) { // (rewind, the practice point and a loaded state show the moment's own picture: Cabinet::Picture)
                held->DrawPicture();
                if (held->picture != before) {
                    return fprintf(stderr, "frame %llu: the picture did not come back with the state\n", static_cast<unsigned long long>(f)), 1;
                }
            }
        }
        Machine &board = *held;
        board.logUnknown = log;
        board.atOnce = atOnce;
        board.video.SetSharp(sharp);
        board.video.SetThreads(sharpThreads);
        board.inputs = {};
        if (f >= playFrom) {
            // (each hand holds one thing for a few frames; one player alone with an even seed, and a second who joins with an odd one)
            const auto random = [&](uint64_t what, uint64_t span) {
                uint64_t x = playSeed * 0x9E3779B97F4A7C15ull + what * 0xBF58476D1CE4E5B9ull + f / span;
                x = (x ^ x >> 30) * 0xBF58476D1CE4E5B9ull;
                x = (x ^ x >> 27) * 0x94D049BB133111EBull;
                return x ^ x >> 31;
            };
            const auto hand = [&](uint64_t who) {
                const uint64_t way = random(who, 11), press = random(who + 1, 5);
                const uint8_t ways[8] = {0, 0x20, 0x10, 0x80, 0x40, 0x40, 0x60, 0x90};
                return static_cast<uint8_t>(~(ways[way & 7] | ((press & 3) ? (press >> 2 & press >> 6 & 7) : 0)));
            };
            const bool second = playSeed & 1 || f >= secondFrom;
            const uint64_t turn = (f - (f >= secondFrom ? secondFrom : playFrom)) % 420;
            const auto at = [turn](uint64_t from) { return turn >= from && turn < from + 6; };
            board.inputs.player[0] = hand(10);
            if (second) {
                board.inputs.player[1] = hand(20);
            }
            board.inputs.system = static_cast<uint8_t>(~((at(0) || at(40) ? 1 : 0) | (at(80) ? 0x10 : 0) | (second && (at(120) || at(160)) ? 2 : 0) | (second && at(200) ? 0x20 : 0)));
        }
        for (const Hold &h : holds) {
            if (f >= h.first && f <= h.last) {
                (h.port == 's' ? board.inputs.system : board.inputs.player[h.port == '2']) &= static_cast<uint8_t>(~h.mask);
            }
        }
        const bool shot = shotStep && f % shotStep == 0;
        board.draw = pictures || shot;
        board.soundOut.clear();
        const auto began = std::chrono::steady_clock::now();
#ifdef MARE_COMPARE_SHARP
        const auto inputs = board.inputs;
#endif
        board.RunFrame();
#ifdef MARE_COMPARE_SHARP
        if (!check.Frame(board, inputs, f, f >= compareFrom)) {
            return 3;
        }
#endif
        times.push_back(std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - began).count());
        if (perFrame) {
            fprintf(perFrame, "%llu %.3f %08x %llu %u", static_cast<unsigned long long>(f), static_cast<double>(times.back()), board.cpu.ip,
                    static_cast<unsigned long long>(board.cpu.native + board.cpu.interpreted), board.video.PolygonCount());
            for (const Look &l : looks) {
                uint32_t now = 0;
                memcpy(&now, &board.workRam[l.at - 0x500000], static_cast<size_t>(l.bytes));
                fprintf(perFrame, " %u", now);
            }
            fputc('\n', perFrame);
        }
        if (lookCheck) {
            std::vector<uint8_t> state[2];
            for (std::vector<uint8_t> &s : state) {
                if (&s != state) {
                    board.DrawPicture();
                }
                Archive out(s, true);
                board.Serialize(out);
                board.SerializeHeld(out);
            }
            if (state[0] != state[1]) {
                size_t at = 0;
                while (state[0][at] == state[1][at]) {
                    at++;
                }
                return fprintf(stderr, "frame %llu: the look ahead left a trace, at byte %zu of %zu\n", static_cast<unsigned long long>(f), at, state[0].size()), 1;
            }
        }
        for (const Keep &k : keeps) {
            if (f > k.until) {
                continue;
            }
            uint32_t now = 0;
            uint8_t *at = &board.workRam[k.at - 0x500000];
            memcpy(&now, at, static_cast<size_t>(k.bytes));
            if (k.most ? now > k.value : now < k.value) {
                memcpy(at, &k.value, static_cast<size_t>(k.bytes));
            }
        }
        for (Look &l : looks) {
            uint32_t now = 0;
            memcpy(&now, &board.workRam[l.at - 0x500000], static_cast<size_t>(l.bytes));
            if (l.last != now) {
                printf("%llu: %08X is %u\n", static_cast<unsigned long long>(f), l.at, now);
                l.last = now;
            }
        }
        for (const Shot &s : saves) {
            if (s.frame == f) {
                // (as the front end's cabinet has it: the board, and its free play at rest)
                std::vector<uint8_t> state;
                Archive out(state, true);
                const auto ram = board.workRam;
                for (const Keep &k : savedWith) {
                    memcpy(&board.workRam[k.at - 0x500000], &k.value, static_cast<size_t>(k.bytes));
                }
                board.Serialize(out);
                board.workRam = ram;
                FreeStart rest;
                out.Pod(rest);
                uint64_t ran = f + 1;
                out.Pod(ran);
                board.SerializeHeld(out);
                FILE *file = fopen(s.file.c_str(), "wb");
                if (!file || fwrite(state.data(), 1, state.size(), file) != state.size()) {
                    return fprintf(stderr, "cannot write %s\n", s.file.c_str()), 1;
                }
                fclose(file);
            }
        }
        if (pcLog && f % pcLog == 0) {
            printf("%llu: i960 %08X, TGP %03X%s, 68000 %06X, %u polygons\n", static_cast<unsigned long long>(f), board.cpu.ip, board.tgp.pc, !board.tgp.running ? " (off)" : board.tgp.waiting ? " (waiting)" : "",
                   board.soundCpu.pc, board.video.PolygonCount());
        }
        if (small) {
            uint8_t row[Machine::kHeight / 8][Machine::kWidth / 8][3];
            for (int y = 0; y < Machine::kHeight / 8; y++) {
                for (int x = 0; x < Machine::kWidth / 8; x++) {
                    for (int c = 0; c < 3; c++) {
                        uint32_t sum = 0;
                        for (int i = 0; i < 64; i++) {
                            sum += board.picture[static_cast<size_t>((y * 8 + i / 8) * Machine::kWidth + x * 8 + i % 8)] >> c * 8 & 0xFF;
                        }
                        row[y][x][c] = static_cast<uint8_t>(sum / 64);
                    }
                }
            }
            fwrite(row, sizeof row, 1, small);
        }
        if (!wav.empty()) {
            sound.insert(sound.end(), board.soundOut.begin(), board.soundOut.end());
        }
        if (hashes) {
            const auto crc = [](const void *p, size_t n) { return static_cast<unsigned>(crc32(0, static_cast<const Bytef *>(p), static_cast<uInt>(n))); };
            fprintf(hashes, "%llu ram %08x list %08x picture %08x sound %08x pc %08x tgp %03x clock %llu\n", static_cast<unsigned long long>(f), crc(board.workRam.data(), board.workRam.size()),
                    crc(board.bufferRam.data(), board.bufferRam.size() * 4), crc(board.picture.data(), board.picture.size() * 4), crc(board.soundOut.data(), board.soundOut.size() * 2), board.cpu.ip,
                    board.tgp.pc, static_cast<unsigned long long>(board.cpu.cycles));
        }
        const std::vector<uint32_t> &large = board.video.SharpPicture();
        if (sharp == 3 && !large.empty()) {
            for (int y = 0; y < Machine::kHeight; y++) {
                for (int x = 0; x < Machine::kWidth; x++) {
                    const uint32_t mine = large[static_cast<size_t>(y * 3 + 1) * Machine::kWidth * 3 + static_cast<size_t>(x) * 3 + 1], its = board.picture[static_cast<size_t>(y * Machine::kWidth + x)];
                    compared++;
                    differ += (mine & 0xFFFFFF) != (its & 0xFFFFFF);
                    int most = 0;
                    for (int c = 0; c < 24; c += 8) {
                        most = std::max(most, std::abs(static_cast<int>(mine >> c & 0xFF) - static_cast<int>(its >> c & 0xFF)));
                    }
                    far += most > 48;
                }
            }
        }
        const auto write = [&](const std::string &file) {
            large.empty() ? WritePng(file.c_str(), board.picture.data(), Machine::kWidth, Machine::kHeight) : WritePng(file.c_str(), large.data(), Machine::kWidth * sharp, Machine::kHeight * sharp);
        };
        for (const Shot &s : shots) {
            if (s.frame == f) {
                write(s.file);
            }
        }
        if (shot) {
            char number[16];
            snprintf(number, sizeof number, "%05llu.png", static_cast<unsigned long long>(f));
            write(prefix + number);
        }
    }
    if (small) {
        fclose(small);
    }
    if (perFrame) {
        fclose(perFrame);
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    printf("%llu frames in %.2f s: %.0f a second\n", static_cast<unsigned long long>(frames), seconds, static_cast<double>(frames) / seconds);
    if (!times.empty()) {
        std::sort(times.begin(), times.end());
        if (!(kI960Program.count != 0)) {
            printf("NOT TRANSLATED, this program is an interpreter; don't time it\n");
        }
        printf("a frame: %.1f ms median, %.1f p95, %.1f p99, %.1f most\n", static_cast<double>(times[times.size() / 2]), static_cast<double>(times[times.size() * 95 / 100]), static_cast<double>(times[times.size() * 99 / 100]), static_cast<double>(times.back()));
    }
    if (compared) {
        printf("the larger picture's middle pixels: %.3f %% not the board's, %.3f %% by more than 48 of 255\n", 100.0 * static_cast<double>(differ) / static_cast<double>(compared), 100.0 * static_cast<double>(far) / static_cast<double>(compared));
    }
    const auto share = [](const char *name, uint64_t native, uint64_t interpreted, const char *what) {
        printf("%s: %.4f %% translated (%llu of %llu %s interpreted)\n", name, 100.0 * static_cast<double>(native) / std::max(1.0, static_cast<double>(native + interpreted)),
               static_cast<unsigned long long>(interpreted), static_cast<unsigned long long>(native + interpreted), what);
    };
    share("i960", held->cpu.native, held->cpu.interpreted, "instructions");
    share("TGP", held->tgp.native, held->tgp.interpreted, "instructions");
    // (taking an interrupt, and stopped until one: no instruction's, so neither)
    share("sound 68000", held->soundCpu.translated, held->soundCpu.interpreted, "clocks");
    printf("sound 68000: %llu instructions interpreted\n", static_cast<unsigned long long>(held->soundCpu.steps));
    if (held->cpu.unknown || held->tgp.unknown) {
        printf("not known here: i960 %08X at %08X, TGP %08X at %03X\n", held->cpu.unknown, held->cpu.unknownAt, held->tgp.unknown, held->tgp.unknownAt);
    }
#ifdef R3000_WATCH
    if (!explored.empty() && !explorer.Write(explored)) {
        return fprintf(stderr, "cannot write %s\n", explored.c_str()), 1;
    }
#endif
    if (hashes) {
        fclose(hashes);
    }
    if (!wav.empty()) {
        const uint32_t bytes = static_cast<uint32_t>(sound.size() * 2);
        const uint32_t header[11] = {0x46464952, 36 + bytes, 0x45564157, 0x20746D66, 16, 0x00020001, 44100, 176400, 0x00100004, 0x61746164, bytes};
        if (FILE *f = fopen(wav.c_str(), "wb")) {
            fwrite(header, 1, 44, f);
            fwrite(sound.data(), 1, bytes, f);
            fclose(f);
        }
    }
#ifdef MARE_COMPARE_SHARP
    return check.Report() ? 0 : 4;
#else
    return 0;
#endif
}
