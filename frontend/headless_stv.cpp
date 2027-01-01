// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// An ST-V game with no window, for checks: runs frames, presses buttons, writes pictures, sound and a hash a frame.
//
//   mare-stv-headless --game games/<id>/game.cfg --roms FOLDER [--frames N] [--shot FRAME:FILE.png]...
//       [--hold PORT:FIRST:LAST:MASK]...   (PORT a, b, c, e, f; MASK the bits pressed)
//       [--hash-log FILE] [--wav FILE] [--restore-every N] [--log]
//       [--ram FILE]          (at the end: the high work RAM, the low, the sound RAM, the VDP2's, the VDP1's)
//       [--ram-each FROM:STEP:FILE]   (the high work RAM after every STEP frames, one after another)
//       [--poke FIRST:LAST:HEX:BYTES:HEX[:HEX:BYTES:HEX]]...   (work RAM written before each of those frames: address, how many bytes,
//                             value; and only while another place holds this value)
//       [--regs FRAME]        (the VDP2's registers after that frame)
//       [--bios FILE]         (a program of one's own in place of the BIOS)
//       [--pc-log N]          (every N frames: where the two CPUs are)
//       [--play SEED:FRAME]   (coins, start and buttons at random from that frame on, the same ones for the same seed)
//       [--rest FIRST:LAST]   (... but none in those frames: an ending's story, which a button would skip)
//       [--explore FILE] [--opcodes FILE]   (in mare-stv-explore: what of the program was found; the instruction set, and nothing else)
#include "../boards/stv/machine.h"
#include "../boards/stv/romset.h"
#include "../boards/stv/sound_chip.h"
#include "../boards/stv/video_renderer.h"
#include "../runtime/state.h"
#include "png_write.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <sstream>
#include <unordered_map>
#include <utility>
#include <zlib.h>

#ifdef SH2_EXPLORE
#include "../boards/stv/sound_explore.h"
#include "../cpus/sh2/explore.h"
#endif

using namespace mare;
using stv::machine::Machine;

int main(int argc, char **argv) {
    setvbuf(stdout, nullptr, _IOLBF, 0);
    std::vector<uint32_t> watch;
    std::string cfg, where, hashLog, wav, ramOut, dump, bios;
    unsigned off[3] = {600, 25, 0}; // (--slowdown-off)
    bool flat = false;
    uint32_t moreTime = 0;
    uint64_t frames = 600, restoreEvery = 0, pcLog = 0, regsAt = UINT64_MAX;
    bool log = false;
    struct Shot {
        uint64_t frame;
        std::string file;
    };
    struct Hold {
        std::string port;
        uint64_t first, last;
        uint8_t mask;
    };
    bool videoReport = false;
    uint64_t eachFrom = 0, eachStep = 0;
    FILE *each = nullptr;
    struct Poke {
        unsigned long long first, last;
        unsigned at, bytes, value, ifAt, ifBytes, ifValue;
    };
    std::vector<Poke> pokes;
    std::vector<Shot> shots;
    std::vector<Hold> holds;
    uint32_t by = 0;
    uint64_t profileFirst = 0, profileLast = 0;
    std::string profileFile;
    std::map<uint32_t, uint64_t> profile[2];
    unsigned loops[4] = {};
    uint64_t playSeed = 0, playFrom = UINT64_MAX, restFirst = UINT64_MAX, restLast = 0;
    std::string explored;
    for (int i = 1; i < argc; i++) {
        const std::string a = argv[i];
        if (a == "--log") {
            log = true;
            continue;
        }
        if (a == "--video-report") {
            videoReport = true;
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
        } else if (a == "--hash-log") {
            hashLog = v;
        } else if (a == "--slowdown-off") { // (TURN:SPRITES:MORE, or 1: as Slowdown: Off has it)
            flat = v != "0";
            sscanf(v == "1" ? "" : v.c_str(), "%u:%u:%u", &off[0], &off[1], &off[2]);
        } else if (a == "--more-time") { // (in hundredths of a frame)
            moreTime = static_cast<uint32_t>(strtoul(v.c_str(), nullptr, 0));
        } else if (a == "--wav") {
            wav = v;
        } else if (a == "--restore-every") {
            restoreEvery = strtoull(v.c_str(), nullptr, 0);
        } else if (a == "--ram") {
            ramOut = v;
        } else if (a == "--ram-each") {
            const size_t one = v.find(':'), two = v.find(':', one + 1);
            eachFrom = strtoull(v.c_str(), nullptr, 0);
            eachStep = one == std::string::npos ? 0 : strtoull(v.c_str() + one + 1, nullptr, 0);
            each = two == std::string::npos || !eachStep ? nullptr : fopen(v.c_str() + two + 1, "wb");
            if (!each) {
                return fprintf(stderr, "--ram-each needs FROM:STEP:FILE\n"), 2;
            }
        } else if (a == "--poke") {
            Poke k{};
            const int read = sscanf(v.c_str(), "%llu:%llu:%x:%u:%x:%x:%u:%x", &k.first, &k.last, &k.at, &k.bytes, &k.value, &k.ifAt, &k.ifBytes, &k.ifValue);
            if ((read != 5 && read != 8) || k.bytes < 1 || k.bytes > 4 || k.ifBytes > 4) {
                return fprintf(stderr, "--poke needs FIRST:LAST:ADDRESS:BYTES:VALUE[:ADDRESS:BYTES:VALUE]\n"), 2;
            }
            pokes.push_back(k);
        } else if (a == "--regs") {
            regsAt = strtoull(v.c_str(), nullptr, 0);
        } else if (a == "--watch") { // (words of work RAM, a line a frame: tools/reference/stv's sim writes the same)
            for (const char *p = v.c_str(); *p;) {
                char *end;
                watch.push_back(static_cast<uint32_t>(strtoul(p, &end, 16)));
                p = *end ? end + 1 : end;
            }
        } else if (a == "--waits") { // (the first and last address of the master's waiting loop and the slave's, in hex: clocks spent there, after the watched words)
            if (sscanf(v.c_str(), "%x:%x:%x:%x", &loops[0], &loops[1], &loops[2], &loops[3]) != 4) {
                return fprintf(stderr, "--waits needs four addresses\n"), 2;
            }
        } else if (a == "--profile") { // (FIRST:LAST:FILE: clocks by instruction over those frames, a CPU, an address and a count a line)
            profileFirst = strtoull(v.c_str(), nullptr, 0);
            profileLast = strtoull(v.c_str() + v.find(':') + 1, nullptr, 0);
            profileFile = v.substr(v.rfind(':') + 1);
        } else if (a == "--by") { // (a word of work RAM the holds go by instead of the frame: the game's own count, so that the core gets the same inputs)
            by = static_cast<uint32_t>(strtoul(v.c_str(), nullptr, 16));
        } else if (a == "--bios") { // (a program in place of the BIOS: tools/reference/stv/timing_rom.py)
            bios = v;
        } else if (a == "--rest" && v.find(':') != std::string::npos) {
            restFirst = strtoull(v.c_str(), nullptr, 0);
            restLast = strtoull(v.c_str() + v.find(':') + 1, nullptr, 0);
        } else if (a == "--play") {
            const size_t colon = v.find(':');
            playSeed = strtoull(v.c_str(), nullptr, 0);
            playFrom = colon == std::string::npos ? 0 : strtoull(v.c_str() + colon + 1, nullptr, 0);
#ifdef SH2_EXPLORE
        } else if (a == "--explore") {
            explored = v;
        } else if (a == "--opcodes") {
            return stv::machine::SH2Explorer::WriteOpcodes(v.c_str()) ? 0 : 1;
#endif
        } else if (a == "--dump") {
            dump = v;
        } else if (a == "--pc-log") {
            pcLog = strtoull(v.c_str(), nullptr, 0);
        } else {
            fprintf(stderr, "unknown option %s\n", a.c_str());
            return 2;
        }
    }
    GameConfig game;
    std::string error;
    stv::Roms roms;
    if (!ReadGameConfig(cfg, game, error) || !stv::LoadRoms(game, where, roms, error)) {
        fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    if (!bios.empty()) {
        std::ifstream in(bios, std::ios::binary);
        roms.bios.assign(std::istreambuf_iterator<char>(in), {});
        if (roms.bios.empty()) {
            fprintf(stderr, "cannot read %s\n", bios.c_str());
            return 1;
        }
    }
    if (!dump.empty()) { // the set as the board's buses have it (for tools/reference/stv)
        const std::pair<const char *, const std::vector<uint8_t> *> parts[] = {{"/bios.bin", &roms.bios}, {"/cart.bin", roms.cart.get()}, {"/eeprom.bin", &roms.eeprom}};
        for (const auto &[name, data] : parts) {
            FILE *f = fopen((dump + name).c_str(), "wb");
            if (!f || fwrite(data->data(), 1, data->size(), f) != data->size() || fclose(f) != 0) {
                fprintf(stderr, "cannot write %s%s\n", dump.c_str(), name);
                return 1;
            }
        }
        return 0;
    }
    std::vector<uint32_t> picture;
    uint32_t width = 0, height = 0;
    auto make = [&] {
        auto m = std::make_unique<Machine>();
        m->LoadRom(roms.bios.data(), roms.bios.size());
        m->SetCartridge(roms.cart);
        if (roms.cipher) {
            m->SetCipher(*roms.cipher);
        }
        stv::NewEeprom(roms, m->eeprom.bytes);
        m->Video().SetMode(stv::video::Renderer::Mode::Software, [&](uint32_t *pixels, uint32_t w, uint32_t h) {
            picture.assign(pixels, pixels + static_cast<size_t>(w) * h);
            width = w;
            height = h;
        });
        m->logUnknown = log;
        m->Reset(true);
        m->moreTime = moreTime;
        if (flat) {
            m->flatTurn = off[0];
            m->flatSprites = off[1];
            m->flatMore = off[2];
            m->SetFlat(true);
        }
        return m;
    };
    auto held = make();
#ifdef SH2_EXPLORE
    stv::machine::SH2Explorer explorer;
    std::unordered_map<uint64_t, uint64_t> interpreted[2]; // (how often each instruction was, by its address and itself)
    held->masterSH2.explore = held->slaveSH2.explore = [&](const stv::machine::SH2 &cpu, uint16_t op) {
        explorer.Ran(cpu, op);
        interpreted[&cpu == &held->slaveSH2][static_cast<uint64_t>(cpu.PC) << 16 | op]++;
    };
    stv::sound::SoundExplorer soundExplorer(held->SoundRam());
    held->SoundCpu().explore = [&](uint32_t at, uint16_t op) { soundExplorer.Ran(at, op, held->SoundCpu()); };
#endif
    FILE *hashes = hashLog.empty() ? nullptr : fopen(hashLog.c_str(), "w");
    std::vector<int16_t> sound;
    std::vector<uint8_t> state;
    const auto start = std::chrono::steady_clock::now();
    for (uint64_t f = 0; f < frames; f++) {
        if (restoreEvery && f && f % restoreEvery == 0) {
            state.clear();
            Archive out(state, true);
            held->Serialize(out);
            held = make();
            const std::vector<uint32_t> before = std::exchange(picture, {});
            Archive in(state, false);
            held->Serialize(in);
            if (!in.Ok()) {
                fprintf(stderr, "the state did not read back\n");
                return 1;
            }
            if (held->PictureWhole() && picture != before) {
                fprintf(stderr, "frame %llu: the picture did not come back with the state\n", static_cast<unsigned long long>(f));
                return 1;
            }
        }
        Machine &board = *held;
        board.inputs = {};
        uint64_t when = f;
        if (by) {
            const uint8_t *p = ((by & 0x06000000) == 0x06000000 ? board.ramHigh : board.ramLow) + (by & 0xFFFFC);
            when = static_cast<uint32_t>(p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]);
        }
        for (const Hold &h : holds) {
            if (when >= h.first && when <= h.last) {
                uint8_t &port = h.port == "a" ? board.inputs.a : h.port == "b" ? board.inputs.b : h.port == "e" ? board.inputs.e : h.port == "f" ? board.inputs.f : board.inputs.c;
                port &= static_cast<uint8_t>(~h.mask);
            }
        }
        if (f >= playFrom && !(f >= restFirst && f <= restLast)) {
            // (each hand holds one thing for a few frames; one player alone with an even seed, and a second who joins with an odd one)
            const auto random = [&](uint64_t what, uint64_t span) {
                uint64_t x = playSeed * 0x9E3779B97F4A7C15ull + what * 0xBF58476D1CE4E5B9ull + f / span;
                x = (x ^ x >> 30) * 0xBF58476D1CE4E5B9ull;
                x = (x ^ x >> 27) * 0x94D049BB133111EBull;
                return x ^ x >> 31;
            };
            const auto hand = [&](uint64_t who) { // (up 20, down 10, left 80, right 40; the buttons below)
                const uint64_t way = random(who, 11), press = random(who + 1, 5);
                const uint8_t ways[8] = {0, 0x20, 0x10, 0x80, 0x40, 0x40, 0x60, 0x90};
                return static_cast<uint8_t>(~(ways[way & 7] | ((press & 3) ? (press >> 2 & press >> 6 & 15) : 0)));
            };
            const uint64_t turn = (f - playFrom) % 420;
            const bool second = playSeed & 1;
            const auto at = [turn](uint64_t from) { return turn >= from && turn < from + 6; };
            board.inputs.a = hand(10);
            if (second) {
                board.inputs.b = hand(20);
            }
            board.inputs.c = static_cast<uint8_t>(~((at(0) || at(40) ? 1 : 0) | (at(80) ? 0x10 : 0) | (second && (at(120) || at(160)) ? 2 : 0) | (second && at(200) ? 0x20 : 0)));
        }
        board.soundOut.clear();
        for (const Poke &k : pokes) {
            const auto place = [&](uint32_t at) -> uint8_t & { return ((at & 0x06000000) == 0x06000000 ? board.ramHigh : board.ramLow)[at & 0xFFFFF]; };
            uint32_t is = 0;
            for (uint32_t i = 0; i < k.ifBytes; i++) {
                is = is << 8 | place(k.ifAt + i);
            }
            for (uint32_t i = 0; f >= k.first && f <= k.last && is == k.ifValue && i < k.bytes; i++) {
                place(k.at + i) = static_cast<uint8_t>(k.value >> (8 * (k.bytes - 1 - i)));
            }
        }
        for (int i = 0; i < 2; i++) {
            board.waits[i] = {loops[i * 2], loops[i * 2 + 1], 0};
        }
        board.profile = !profileFile.empty() && f >= profileFirst && f <= profileLast ? profile : nullptr;
        board.RunFrame();
        if (each && f >= eachFrom && (f - eachFrom) % eachStep == 0) {
            fwrite(board.ramHigh, 1, Machine::kRamSize, each);
        }
        if (!watch.empty()) {
            printf("%llu", static_cast<unsigned long long>(f));
            for (uint32_t at : watch) {
                const uint8_t *p = ((at & 0x06000000) == 0x06000000 ? board.ramHigh : board.ramLow) + (at & 0xFFFFC);
                printf(" %02X%02X%02X%02X", p[0], p[1], p[2], p[3]);
            }
            if (loops[1]) {
                printf(" %llu %llu", static_cast<unsigned long long>(board.waits[0].cycles), static_cast<unsigned long long>(board.waits[1].cycles));
            }
            printf(" %u", board.swaps); // (how often a picture of the sprites was put on show)
            printf("\n");
        }
        if (pcLog && f % pcLog == 0) {
            printf("%llu: master %08X slave %08X%s, picture %ux%u\n", static_cast<unsigned long long>(f), board.masterSH2.PC, board.slaveSH2.PC, board.slaveEnabled ? "" : " (off)", width, height);
        }
        if (!wav.empty()) {
            sound.insert(sound.end(), board.soundOut.begin(), board.soundOut.end());
        }
        if (hashes) {
            const auto crc = [](const void *p, size_t n) { return static_cast<unsigned>(crc32(0, static_cast<const Bytef *>(p), static_cast<uInt>(n))); };
            fprintf(hashes, "%llu ram %08x low %08x picture %08x sound %08x pc %08x %08x clock %llu\n", static_cast<unsigned long long>(f), crc(board.ramHigh, Machine::kRamSize), crc(board.ramLow, Machine::kRamSize),
                    crc(picture.data(), picture.size() * 4), crc(board.soundOut.data(), board.soundOut.size() * 2), board.masterSH2.PC, board.slaveSH2.PC, static_cast<unsigned long long>(board.Now()));
        }
        if (f == regsAt) {
            for (int i = 0; i < 0x90; i++) {
                printf("%s%04X", i % 16 ? " " : i ? "\n" : "", board.Vdp2Registers()[i]);
            }
            printf("\n");
        }
        for (const Shot &s : shots) {
            if (s.frame == f && !picture.empty()) {
                WritePng(s.file.c_str(), picture.data(), static_cast<int>(width), static_cast<int>(height));
            }
        }
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    printf("%llu frames in %.2f s: %.0f a second\n", static_cast<unsigned long long>(frames), seconds, static_cast<double>(frames) / seconds);
    for (const auto *cpu : {&held->masterSH2, &held->slaveSH2}) { // (the instructions each has run)
        const auto &s = cpu->shares;
        printf("%s CPU: %.4f %% translated (%llu of %llu instructions interpreted)\n", cpu->IsMaster() ? "first" : "second", 100.0 * static_cast<double>(s.native) / std::max<double>(1, static_cast<double>(s.native + s.interpreted)),
               static_cast<unsigned long long>(s.interpreted), static_cast<unsigned long long>(s.native + s.interpreted));
    }
    {
        const auto &cpu = held->SoundCpu();
        printf("sound CPU: %.4f %% translated (%llu of %llu instructions interpreted)\n", 100.0 * static_cast<double>(cpu.native) / std::max<double>(1, static_cast<double>(cpu.native + cpu.interpreted)),
               static_cast<unsigned long long>(cpu.interpreted), static_cast<unsigned long long>(cpu.native + cpu.interpreted));
    }
#ifdef SH2_EXPLORE
    if (!explored.empty()) {
        printf("%zu instructions found, %zu of the sound driver\n", explorer.Found(), soundExplorer.Found());
        for (const auto &one : interpreted) { // (what a translated program still leaves to the interpreter most)
            std::vector<std::pair<uint64_t, uint64_t>> most;
            for (const auto &[at, times] : one) {
                most.push_back({times, at});
            }
            std::sort(most.rbegin(), most.rend());
            for (size_t i = 0; i < std::min<size_t>(most.size(), 24); i++) {
                printf("%s CPU: %08X %04X interpreted %llu times\n", &one == interpreted ? "first" : "second", static_cast<unsigned>(most[i].second >> 16), static_cast<unsigned>(most[i].second & 0xFFFF), static_cast<unsigned long long>(most[i].first));
            }
        }
        if (!explorer.Write(explored.c_str()) || !soundExplorer.Write((explored + ".sound").c_str())) {
            return fprintf(stderr, "cannot write %s\n", explored.c_str()), 1;
        }
    }
#endif
    if (hashes) {
        fclose(hashes);
    }
    if (FILE *f = profileFile.empty() ? nullptr : fopen(profileFile.c_str(), "w")) {
        for (int i = 0; i < 2; i++) {
            for (const auto &[pc, n] : profile[i]) {
                fprintf(f, "%d %08X %llu\n", i, pc, static_cast<unsigned long long>(n));
            }
        }
        fclose(f);
    }
    if (each) {
        fclose(each);
    }
    if (!ramOut.empty()) {
        if (FILE *f = fopen(ramOut.c_str(), "wb")) {
            fwrite(held->ramHigh, 1, Machine::kRamSize, f);
            fwrite(held->ramLow, 1, Machine::kRamSize, f);
            fwrite(held->SoundRam(), 1, 0x80000, f);
            fwrite(held->Vdp2Ram().data(), 1, 0x80000, f);
            fwrite(held->Vdp1Ram().data(), 1, 0x80000, f);
            fclose(f);
        }
    }
    if (videoReport) { // (what was drawn without something it asked for)
        held->Video().Report();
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
    return 0;
}
