// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// A ZN game with no window, for checks: runs frames, presses buttons, writes pictures, sound and a hash a frame.
//
//   mare-zn-headless --game games/<id>/game.cfg --roms FOLDER [--frames N] [--shot FRAME:FILE.png]...
//       [--hold PORT:FIRST:LAST:MASK]...   (PORT p1, p2, system, service; MASK the bits pressed)
//       [--hash-log FILE] [--wav FILE] [--eeprom FILE] [--flash FILE] [--first yes] [--ram FILE] [--log]
//       [--sound-log FIRST:FRAMES:PREFIX] (the same for the PlayStation's sound unit: tools/reference/zn-spu)
//       [--gpu-log FIRST:FRAMES:PREFIX]   (what the GPU is sent in those frames, PREFIX.txt, and its memory before them,
//                              PREFIX.vram: for tools/reference/zn-gpu)
//       [--time FIRST]        (from that frame on: what a frame takes, on average and at worst, and keeping the board and putting
//                              it back, which online play's rollback pays)
//       [--keep-lists yes]    (Board::keepsLists, for a game with `stacks`)
//       [--free-play yes]     (a --hold of Start puts the coins in itself: runtime/free_play.h)
//       [--slowdown-off yes]  (Slowdown: Off, set before every frame as the front end does: docs/SLOWDOWN.md)
//       [--slowdown-every N]  (Off and back every N frames: the board's times moved to the other rate and back)
//       [--moment PC:CLOCK:FILE] (mare-zn-explore: the board just then, for tools/reference/zn-board/moment.sh)
//       [--restore-every N]   (every N frames the board is saved and a fresh one takes over from what was saved: the
//                              hash log must be the same as without)
#include "../boards/zn/romset.h"
#include "../boards/zn/sharp.h"
#include "../runtime/free_play.h"
#include "../runtime/read_file.h"
#include "png_write.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <sstream>
#include <zlib.h>

#ifdef MARE_COMPARE_SHARP
#include "../tests/sharp_play.h"
#endif
using namespace mare;

#ifdef R3000_WATCH // (mare-zn-explore: --explore FILE, what of the program was found)
#include "../boards/zn/checks/found.h"

// (--moment PC:CLOCK:FILE: the RAM, the scratchpad and the registers before the first instruction at PC from that clock on, for
// tools/reference/zn-board/moment.py)
namespace {
    uint32_t momentAt = 0;
    int64_t momentFrom = 0;
    std::string momentFile;
    zn::Board *momentOf = nullptr;

    void Moment(char kind, uint32_t address, uint32_t, int, const R3000 &cpu) {
        if (kind != 'x' || address != (momentAt & 0x1FFFFFFF) || cpu.clock < momentFrom) {
            return;
        }
        std::vector<uint32_t> words(cpu.r, cpu.r + 32);
        words.insert(words.end(), {cpu.hi, cpu.lo, cpu.status, cpu.cause, momentAt, cpu.cacheControl});
        for (uint32_t at = 0x1F801000; at < 0x1F801024; at += 4) {
            words.push_back(momentOf->Read(at, 4));
        }
        for (const uint32_t at : {0x1F801060u, 0x1F801070u, 0x1F801074u, 0x1F8010A0u, 0x1F8010A4u, 0x1F8010F0u, 0x1F8010F4u, 0x1F801814u}) {
            words.push_back(momentOf->Read(at, 4));
        }
        if (FILE *f = fopen(momentFile.c_str(), "wb")) {
            fwrite(momentOf->ram.data(), 1, momentOf->ram.size(), f);
            fwrite(cpu.scratch, 1, sizeof cpu.scratch, f);
            fwrite(words.data(), 4, words.size(), f);
            fclose(f);
        }
        exit(0);
    }
} // namespace
#endif

int main(int argc, char **argv) {
    bool slow = false;
    std::string cfg, where, hashLog, wav, eeprom, flash, ramOut, explored;
    uint64_t frames = 600;
    bool log = false, keepLists = false, freePlay = false, slowdownOff = false;
    FreeStart free;
    uint64_t restoreEvery = 0, slowdownEvery = 0, gpuFirst = UINT64_MAX, gpuFrames = 0;
    std::string gpuLog, soundLog;
    std::vector<uint64_t> soundWords;
    uint64_t timeFrom = UINT64_MAX, astray = 0, kept = 0;
    std::vector<double> times;
    uint64_t soundFirst = ~0ull, soundFrames = 0;
    std::vector<uint64_t> gpuWords;
    struct Shot {
        uint64_t frame;
        std::string file;
    };
    struct Hold {
        std::string port;
        uint64_t first, last;
        uint8_t mask;
    };
    uint64_t playSeed = 0, playFrom = UINT64_MAX;
    int sharpScale = 0;
    double sharpTime = 0;
    std::unique_ptr<zn::SharpPicture> sharp;
    std::vector<uint32_t> sharpPixels;
    int sharpW = 0, sharpH = 0;
    std::vector<Shot> shots;
    std::vector<Hold> holds;
    for (int i = 1; i < argc; i++) {
        const std::string a = argv[i];
        if (a == "--log") {
            log = true;
            continue;
        }
        if (i + 1 == argc) {
            fprintf(stderr, "%s needs a value\n", a.c_str());
            return 2;
        }
        const std::string v = argv[++i];
        if (a == "--game") {
            cfg = v;
        } else if (a == "--roms") {
            where = v;
        } else if (a == "--frames") {
            frames = strtoull(v.c_str(), nullptr, 0);
        } else if (a == "--shot") {
            const size_t colon = v.find(':');
            shots.push_back({strtoull(v.c_str(), nullptr, 0), colon == std::string::npos ? "shot.png" : v.substr(colon + 1)});
        } else if (a == "--hold") {
            std::istringstream in(v);
            std::string port, first, last, mask;
            std::getline(in, port, ':');
            std::getline(in, first, ':');
            std::getline(in, last, ':');
            std::getline(in, mask, ':');
            holds.push_back({port, strtoull(first.c_str(), nullptr, 0), strtoull(last.c_str(), nullptr, 0), static_cast<uint8_t>(strtoul(mask.c_str(), nullptr, 0))});
        } else if (a == "--play") { // SEED:FRAME: coins, start and buttons at random from that frame on, the same ones for the same seed
            const size_t colon = v.find(':');
            playSeed = strtoull(v.c_str(), nullptr, 0);
            playFrom = colon == std::string::npos ? 0 : strtoull(v.c_str() + colon + 1, nullptr, 0);
        } else if (a == "--sharp") { // (every frame drawn larger as well, and the --shot pictures of that)
            sharpScale = atoi(v.c_str());
        } else if (a == "--hash-log") {
            hashLog = v;
        } else if (a == "--wav") {
            wav = v;
        } else if (a == "--eeprom") {
            eeprom = v;
        } else if (a == "--first") { // (a G-Net: its first start, the card copied in as slowly as it is)
            slow = v != "no";
        } else if (a == "--keep-lists") {
            keepLists = v != "no";
        } else if (a == "--free-play") {
            freePlay = v != "no";
        } else if (a == "--slowdown-every") {
            slowdownEvery = strtoull(v.c_str(), nullptr, 0);
        } else if (a == "--slowdown-off") {
            slowdownOff = v != "no";
        } else if (a == "--flash") {
            flash = v;
        } else if (a == "--restore-every") {
            restoreEvery = strtoull(v.c_str(), nullptr, 0);
        } else if (a == "--gpu-log") {
            std::istringstream in(v);
            std::string first, count;
            std::getline(in, first, ':');
            std::getline(in, count, ':');
            std::getline(in, gpuLog);
            gpuFirst = strtoull(first.c_str(), nullptr, 0);
            gpuFrames = strtoull(count.c_str(), nullptr, 0);
        } else if (a == "--sound-log") {
            std::istringstream in(v);
            std::string first, count;
            std::getline(in, first, ':');
            std::getline(in, count, ':');
            std::getline(in, soundLog);
            soundFirst = strtoull(first.c_str(), nullptr, 0);
            soundFrames = strtoull(count.c_str(), nullptr, 0);
        } else if (a == "--time") {
            timeFrom = strtoull(v.c_str(), nullptr, 0);
#ifdef R3000_WATCH
        } else if (a == "--explore") {
            explored = v;
            found::Watch();
        } else if (a == "--moment") {
            char *rest = nullptr;
            momentAt = static_cast<uint32_t>(strtoul(v.c_str(), &rest, 16));
            momentFrom = *rest ? strtoll(rest + 1, &rest, 10) : 0;
            momentFile = *rest ? rest + 1 : "moment.bin";
            r3000Watch = Moment;
#endif
        } else if (a == "--ram") {
            ramOut = v;
        } else {
            fprintf(stderr, "unknown option %s\n", a.c_str());
            return 2;
        }
    }
    GameConfig game;
    std::string error;
    if (!ReadGameConfig(cfg, game, error)) {
        fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    zn::Config config;
    zn::Roms roms;
    if (!zn::BoardConfig(game, config, error) || !zn::LoadRoms(game, where, roms, error) || (!slow && !zn::FillFlashes(roms, config, flash, [](zn::Board &) { return true; }, error))) {
        fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    auto held = std::make_unique<zn::Board>(roms, config);
    held->logUnknown = log;
    std::vector<uint8_t> saved;
    std::vector<uint8_t> state;
    if (!eeprom.empty() && ReadWholeFile(eeprom, saved) && saved.size() == held->eeprom.size()) {
        held->eeprom = saved;
    }
    if (!held->problem.empty()) {
        fprintf(stderr, "%s\n", held->problem.c_str());
        return 1;
    }
#ifdef MARE_COMPARE_SHARP
    SharpCheck check;
    const auto compareFrom = timeFrom == UINT64_MAX ? 0 : timeFrom;
    if (compareFrom >= frames) return 2;
    if (!check.Start(sharpScale)) {
        return 2;
    }
#endif
    FILE *hashes = hashLog.empty() ? nullptr : fopen(hashLog.c_str(), "w");
    std::vector<int16_t> sound;
    const auto start = std::chrono::steady_clock::now();
    for (uint64_t f = 0; f < frames; f++) {
        if (restoreEvery && f && f % restoreEvery == 0) {
            state.clear();
            Archive out(state, true);
            held->Serialize(out);
            held->SerializeCard(out);
            held = std::make_unique<zn::Board>(roms, config);
            Archive in(state, false);
            held->Serialize(in);
            held->SerializeCard(in);
            if (!in.Ok()) {
                fprintf(stderr, "the state did not read back\n");
                return 1;
            }
        }
        zn::Board &board = *held;
        board.inputs = {};
        for (const Hold &h : holds) {
            if (f >= h.first && f <= h.last) {
                uint8_t &port = h.port == "p1" ? board.inputs.p1 : h.port == "p2" ? board.inputs.p2 : h.port == "service" ? board.inputs.service : h.port == "kick1" ? board.inputs.kick1 :
                                h.port == "kick2" ? board.inputs.kick2 : h.port == "p3" ? board.inputs.p3 : h.port == "p4" ? board.inputs.p4 : board.inputs.system;
                port &= static_cast<uint8_t>(~h.mask);
            }
        }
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
                const uint8_t ways[8] = {0, 1, 2, 4, 8, 8, 5, 10};
                return static_cast<uint8_t>(~(ways[way & 7] | ((press & 3) ? (press >> 2 & press >> 6 & 15) << 4 : 0)));
            };
            const uint64_t turn = (f - playFrom) % 420;
            const bool second = playSeed & 1;
            board.inputs.p1 = hand(10);
            board.inputs.kick1 = static_cast<uint8_t>(~(random(12, 7) & random(13, 7)));
            if (second) {
                board.inputs.p2 = hand(20);
                board.inputs.kick2 = static_cast<uint8_t>(~(random(22, 7) & random(23, 7)));
            }
            board.inputs.system = static_cast<uint8_t>(~(turn < 6 || (turn >= 40 && turn < 46) ? 0x10 : turn >= 80 && turn < 86 ? 1 : second && turn >= 120 && turn < 126 ? 0x20 : second && turn >= 160 && turn < 166 ? 0x20 : second && turn >= 200 && turn < 206 ? 2 : 0));
        }
        if (f == gpuFirst) {
            gpuWords = board.gpu.Registers();
            board.gpu.record = &gpuWords;
            if (FILE *out = fopen((gpuLog + ".vram").c_str(), "wb")) {
                fwrite(board.gpu.vram.data(), 2, board.gpu.vram.size(), out);
                fclose(out);
            }
        }
        if (f == soundFirst) {
            std::vector<uint8_t> memory;
            board.spu.StartRecord(soundWords, memory);
            if (FILE *out = fopen((soundLog + ".ram").c_str(), "wb")) {
                fwrite(memory.data(), 1, memory.size(), out);
                fclose(out);
            }
        }
#ifdef R3000_WATCH
        if (!explored.empty() && f % 60 == 0) {
            found::explorer.Sweep(board.cpu);
        }
#endif
        const auto frameStart = std::chrono::steady_clock::now();
#ifdef MARE_COMPARE_SHARP
        if (sharpScale>1 && f>=compareFrom) {
#else
        if (sharpScale) {
#endif
            if (!sharp) {
                sharp = std::make_unique<zn::SharpPicture>(sharpScale, 4);
            }
            sharp->Begin(board.gpu);
#ifdef MARE_COMPARE_SHARP
            check.Begin(board.gpu);
#endif
        }
        const uint32_t start = board.inputs.system & 1 ? 0u : kSysStart1;
        if (freePlay) {
            const uint32_t now = free.Switches(start);
            board.inputs.system = static_cast<uint8_t>((board.inputs.system | 0x11) & ~((now & kSysStart1 ? 1 : 0) | (now & kSysCoin1 ? 0x10 : 0)));
        }
        board.keepsLists = keepLists;
#ifdef R3000_WATCH
        momentOf = &board;
#endif
        board.SetSlowdownOff(slowdownEvery ? f / slowdownEvery % 2 == 1 : slowdownOff);
        board.RunFrame();
        free.Step(start, freePlay && config.credits, board.ram[config.credits & (board.ram.size() - 1)], config.startCosts);
        astray += board.listsAstray, kept += board.keptDrawn;
        board.listsAstray = board.keptDrawn = 0;
        if (sharp) {
            sharp->End(board.gpu);
            const auto from = std::chrono::steady_clock::now();
            sharp->Show(board.gpu, sharpPixels, sharpW, sharpH);
#ifdef MARE_COMPARE_SHARP
            if (!check.Check(board.gpu, sharpPixels, sharpW, sharpH, f)) {
                return 3;
            }
#endif
            sharpTime += f >= timeFrom ? std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count() : 0;
        }
#ifdef MARE_COMPARE_SHARP
        if (sharpScale==1 && f>=compareFrom && !check.Native(board.gpu, f)) return 3;
#endif
        if (f >= timeFrom) {
            times.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - frameStart).count());
        }
        if (board.spu.record && f + 1 == soundFirst + soundFrames) {
            board.spu.record = nullptr;
            if (FILE *out = fopen((soundLog + ".txt").c_str(), "w")) {
                for (const uint64_t w : soundWords) { // (0: a sample; 1 PLACE VALUE: a register; 2 PLACE VALUE: RAM)
                    const uint32_t kind = static_cast<uint32_t>(w >> 32);
                    fprintf(out, "%u %u %u\n", std::min(kind, 2u), static_cast<unsigned>(w >> 16 & 0xFFFF) | (kind > 2 ? (kind - 2) << 16 : 0), static_cast<unsigned>(w & 0xFFFF));
                }
                fclose(out);
            }
        }
        if (board.gpu.record && f + 1 == gpuFirst + gpuFrames) {
            board.gpu.record = nullptr;
            if (FILE *out = fopen((gpuLog + ".txt").c_str(), "w")) {
                for (const uint64_t w : gpuWords) {
                    fprintf(out, "%d %08X\n", static_cast<int>(w >> 32), static_cast<unsigned>(w));
                }
                fclose(out);
            }
        }
        if (!wav.empty()) {
            sound.insert(sound.end(), board.sound.begin(), board.sound.end());
        }
        if (hashes) {
            const auto crc = [](const auto &v) { return static_cast<unsigned>(crc32(0, reinterpret_cast<const Bytef *>(v.data()), static_cast<uInt>(v.size() * sizeof v[0]))); };
            fprintf(hashes, "%llu ram %08x vram %08x sound %08x pc %08x clock %lld\n", static_cast<unsigned long long>(f), crc(board.ram), crc(board.gpu.vram), crc(board.sound), board.cpu.pc,
                    static_cast<long long>(board.cpu.clock));
        }
        for (const Shot &s : shots) {
            if (s.frame == f && sharp) {
                WritePng(s.file.c_str(), sharpPixels.data(), sharpW, sharpH);
            } else if (s.frame == f) {
                std::vector<uint32_t> pixels;
                int w, h;
                board.gpu.Show(pixels, w, h);
                WritePng(s.file.c_str(), pixels.data(), w, h);
            }
        }
    }
#ifdef MARE_COMPARE_SHARP
    check.Report();
#endif
    zn::Board &board = *held;
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    printf("%llu frames in %.2f s: %.0f a second; pc %08x\n", static_cast<unsigned long long>(frames), seconds, static_cast<double>(frames) / seconds, board.cpu.pc);
#ifdef R3000_WATCH
    if (!explored.empty()) {
        found::Write(explored, config, roms.sound);
    }
#endif
    {
        const auto &s = board.cpu.shares;
        const double all = std::max<double>(1, static_cast<double>(s.native + s.interpreted + s.stepped)) / 100;
        printf("clocks: %.3f %% translated, %.3f %% not: %.3f %% interpreted in stretches, %.3f %% in %lld single steps of the interpreter\n", static_cast<double>(s.native) / all,
               static_cast<double>(s.interpreted + s.stepped) / all, static_cast<double>(s.interpreted) / all, static_cast<double>(s.stepped) / all, static_cast<long long>(s.steps));
        uint64_t native = 0, interpreted = 0;
        board.SoundShares(native, interpreted);
        if (native + interpreted) {
            printf("sound clocks: %.3f %% translated\n", 100 * static_cast<double>(native) / static_cast<double>(native + interpreted));
        }
        native = interpreted = 0;
        board.EffectShares(native, interpreted);
        if (native + interpreted) {
            printf("effects: %.3f %% of the instructions translated\n", 100 * static_cast<double>(native) / static_cast<double>(native + interpreted));
        }
    }
    if (!times.empty()) {
        double sum = 0;
        for (const double t : times) {
            sum += t;
        }
        std::sort(times.begin(), times.end());
        if (sharp) {
            printf("drawn %d times as large: %.2f ms a frame of it\n", sharpScale, sharpTime / static_cast<double>(times.size()));
        }
        const auto keepStart = std::chrono::steady_clock::now();
        constexpr int kTurns = 50;
        for (int i = 0; i < kTurns; i++) {
            state.clear();
            Archive out(state, true);
            board.Serialize(out);
            board.SerializeCard(out);
        }
        const auto backStart = std::chrono::steady_clock::now();
        for (int i = 0; i < kTurns; i++) {
            Archive in(state, false);
            board.Serialize(in);
            board.SerializeCard(in);
        }
        const auto end = std::chrono::steady_clock::now();
        const auto ms = [](auto d) { return std::chrono::duration<double, std::milli>(d).count() / kTurns; };
        if (!(R3000::HasNative())) {
            printf("NOT TRANSLATED, this program is an interpreter; don't time it\n");
        }
        printf("a frame: %.2f ms, 99 in 100 under %.2f, at worst %.2f; kept in %.2f ms, back in %.2f, %zu KB\n", sum / static_cast<double>(times.size()), times[times.size() * 99 / 100], times.back(),
               ms(backStart - keepStart), ms(end - backStart), state.size() / 1024);
    }
    if (astray || kept) {
        printf("drawing lists led to address 0 %llu times; %llu words were drawn as they had been kept\n", static_cast<unsigned long long>(astray), static_cast<unsigned long long>(kept));
    }
    if (hashes) {
        fclose(hashes);
    }
    auto save = [](const std::string &file, const void *data, size_t size) {
        if (FILE *f = fopen(file.c_str(), "wb")) {
            fwrite(data, 1, size, f);
            fclose(f);
        }
    };
    if (!eeprom.empty()) {
        save(eeprom, board.eeprom.data(), board.eeprom.size());
    }
    if (!ramOut.empty()) {
        save(ramOut, board.ram.data(), board.ram.size());
    }
    if (!wav.empty()) {
        const uint32_t bytes = static_cast<uint32_t>(sound.size() * 2);
        const uint32_t header[11] = {0x46464952, 36 + bytes, 0x45564157, 0x20746D66, 16, 0x00020001, 44100, 176400, 0x00100004, 0x61746164, bytes};
        std::vector<uint8_t> out(44 + bytes);
        memcpy(out.data(), header, 44);
        memcpy(out.data() + 44, sound.data(), bytes);
        save(wav, out.data(), out.size());
    }
    return 0;
}
