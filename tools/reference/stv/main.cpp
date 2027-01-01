// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// Runs the ST-V core on a set's images (mare-stv-headless --dump) and writes, a line a frame, the clocks it took and the words
// of work RAM asked for; pictures; and states to go on from (of the same build only).
//   sim --dir IMAGES --frames N [--cipher N] [--watch HEX,HEX] [--hold a|b|c:FIRST:LAST:MASK (as the headless's)] [--shot F:FILE.ppm]
//       [--trace FIRST:LAST:FILE (16 bytes a CPU clock: the PCs, the bus, the lines)] [--log FILE] [--save F:FILE] [--load FILE]
#include "Vbench.h"
#include "Vbench___024root.h"
#include "verilated.h"
#include "verilated_save.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <map>
#include <vector>

namespace {
std::vector<unsigned char> Load(const std::string &file) {
    std::vector<unsigned char> data;
    if (FILE *f = fopen(file.c_str(), "rb")) {
        unsigned char part[65536];
        for (size_t n; (n = fread(part, 1, sizeof part, f)) > 0;) {
            data.insert(data.end(), part, part + n);
        }
        fclose(f);
    } else {
        fprintf(stderr, "cannot read %s\n", file.c_str());
        exit(1);
    }
    return data;
}
struct Hold {
    char port;
    long first, last;
    unsigned mask;
};
struct At {
    long frame;
    std::string file;
};
} // namespace

int main(int argc, char **argv) {
    std::string dir, logFile, load, traceFile;
    FILE *soundLog = nullptr;
    long traceFirst = -1, traceLast = -1;
    std::vector<unsigned> watch;
    std::vector<Hold> holds;
    std::vector<At> shots, saves;
    long frames = 10;
    int cipher = 0;
    // --profile FIRST:LAST:FILE: how many clocks each instruction of each CPU has, over those frames (as in the headless)
    long profileFirst = 0, profileLast = -1;
    std::string profileFile;
    std::map<unsigned, unsigned long long> profile[2];
    unsigned by = 0, loops[4] = {};
    unsigned long long waits[2] = {};
    for (int i = 1; i + 1 < argc; i += 2) {
        const std::string a = argv[i], v = argv[i + 1];
        const auto at = [&] { return At{atol(v.c_str()), v.substr(v.find(':') + 1)}; };
        if (a == "--dir") dir = v;
        else if (a == "--frames") frames = atol(v.c_str());
        else if (a == "--cipher") cipher = atoi(v.c_str());
        else if (a == "--log") logFile = v;
        else if (a == "--load") load = v;
        else if (a == "--sound-log") soundLog = fopen(v.c_str(), "w");
        else if (a == "--trace") {
            traceFirst = atol(v.c_str());
            traceLast = atol(v.c_str() + v.find(':') + 1);
            traceFile = v.substr(v.rfind(':') + 1);
        } else if (a == "--shot") shots.push_back(at());
        else if (a == "--save") saves.push_back(at());
        else if (a == "--watch") {
            for (const char *p = v.c_str(); *p;) {
                char *end;
                watch.push_back(static_cast<unsigned>(strtoul(p, &end, 16)));
                p = *end ? end + 1 : end;
            }
        } else if (a == "--by") by = static_cast<unsigned>(strtoul(v.c_str(), nullptr, 16)); // (a word of work RAM the holds go by, as in the headless)
        else if (a == "--profile") {
            profileFirst = atol(v.c_str());
            profileLast = atol(v.c_str() + v.find(':') + 1);
            profileFile = v.substr(v.rfind(':') + 1);
        } else if (a == "--waits") { // (as in the headless: how long each CPU sits in the game's waiting loop)
            if (sscanf(v.c_str(), "%x:%x:%x:%x", &loops[0], &loops[1], &loops[2], &loops[3]) != 4) return fprintf(stderr, "--waits needs four addresses\n"), 2;
        } else if (a == "--hold") {
            Hold h;
            if (sscanf(v.c_str(), "%c:%ld:%ld:%i", &h.port, &h.first, &h.last, reinterpret_cast<int *>(&h.mask)) == 4) holds.push_back(h);
        } else return fprintf(stderr, "unknown option %s\n", a.c_str()), 2;
    }
    auto context = std::make_unique<VerilatedContext>();
    auto top = std::make_unique<Vbench>(context.get());
    Vbench___024root *in = top->rootp;
    const auto bios = Load(dir + "/bios.bin"), cart = Load(dir + "/cart.bin"), eeprom = Load(dir + "/eeprom.bin");
    for (size_t i = 0; i + 1 < bios.size() && i < 0x80000; i += 2) in->bench__DOT__bios[i / 2] = static_cast<unsigned short>(bios[i] << 8 | bios[i + 1]);
    for (size_t i = 0; i + 1 < cart.size() && i < 0x4000000; i += 2) in->bench__DOT__cart[i / 2] = static_cast<unsigned short>(cart[i] << 8 | cart[i + 1]);
    top->cipher = cipher & 15;
    top->joy1 = top->joy2 = 0x3FFF;
    unsigned long long clocks = 0, frameAt = 0;
    long frame = 0;
    const auto tick = [&] {
        top->clk = 0;
        top->eval();
        top->clk = 1;
        top->eval();
        clocks++;
    };
    if (load.empty()) {
        top->rst_n = 0;
        for (int i = 0; i < 64; i++) {
            top->eep_we = 1;
            top->eep_a = i;
            top->eep_d = eeprom.size() >= 128 ? static_cast<unsigned short>(eeprom[i * 2] << 8 | eeprom[i * 2 + 1]) : 0xFFFF;
            tick();
        }
        top->eep_we = 0;
        for (int i = 0; i < 64; i++) tick();
        top->rst_n = 1;
    } else {
        VerilatedRestore is;
        is.open(load.c_str());
        is >> *top;
        top->cipher = cipher & 15; // (not the one of the run that was saved)
        is.read(&frame, sizeof frame);
        is.read(&clocks, sizeof clocks);
        frameAt = clocks;
    }
    FILE *trace = traceFile.empty() ? nullptr : fopen(traceFile.c_str(), "wb");
    FILE *log = logFile.empty() ? stdout : fopen(logFile.c_str(), "w");
    std::vector<unsigned char> picture;
    int width = 0, height = 0, x = 0;
    bool oldV = top->vbl_n, oldH = top->hbl_n;
    const auto start = std::chrono::steady_clock::now();
    const long first = frame;
    const auto word = [&](unsigned a) {
        return (a & 0x06000000) == 0x06000000 ? in->bench__DOT__ramh[(a & 0xFFFFF) / 4] : static_cast<unsigned>(in->bench__DOT__raml[(a & 0xFFFFC) / 2] << 16 | in->bench__DOT__raml[(a & 0xFFFFC) / 2 + 1]);
    };
    while (frame < frames) {
        tick();
        const bool v = top->vbl_n, h = top->hbl_n;
        if (trace && frame >= traceFirst && frame <= traceLast && in->bench__DOT__t_ce) {
            const unsigned record[4] = {in->bench__DOT__t_mpc, in->bench__DOT__t_spc, in->bench__DOT__t_bus, in->bench__DOT__t_flags};
            fwrite(record, 1, sizeof record, trace);
        }
        if (frame >= profileFirst && frame <= profileLast && in->bench__DOT__t_ce) {
            profile[0][in->bench__DOT__t_mpc]++;
            profile[1][in->bench__DOT__t_spc]++;
        }
        if (loops[1] && in->bench__DOT__t_ce) {
            const unsigned m = in->bench__DOT__t_mpc, l = in->bench__DOT__t_spc;
            waits[0] += m >= loops[0] && m <= loops[1];
            waits[1] += l >= loops[2] && l <= loops[3];
        }
        if (soundLog) { // who writes the start of the sound RAM, and when the sound CPU is held
            static bool wasOn = false, wasWriting = false;
            const bool on = in->bench__DOT__saturn__DOT__STV_SCPU_RES_N, writing = in->bench__DOT__saturn__DOT__SCSP__DOT__MEM_WE && in->bench__DOT__saturn__DOT__SCSP__DOT__MEM_CS;
            const unsigned at = in->bench__DOT__saturn__DOT__SCSP__DOT__MEM_A * 2u;
            if (on != wasOn) fprintf(soundLog, "%ld %llu sound CPU %s\n", frame, clocks - frameAt, on ? "runs" : "held");
            if (writing && !wasWriting && at < 0x1000)
                fprintf(soundLog, "%ld %llu %05X=%04X we %d by %d, 68000 at %08X\n", frame, clocks - frameAt, at, in->bench__DOT__saturn__DOT__SCSP__DOT__MEM_D, in->bench__DOT__saturn__DOT__SCSP__DOT__MEM_WE,
                        in->bench__DOT__saturn__DOT__SCSP__DOT__unnamedblk12__DOT__MEM_DEV, in->bench__DOT__saturn__DOT__M68K__DOT__excUnit__DOT__aob);
            wasOn = on;
            wasWriting = writing;
        }
        bool shot = false;
        for (const At &s : shots) shot = shot || s.frame == frame;
        if (shot && v && h && top->dclk) {
            picture.insert(picture.end(), {top->r, top->g, top->b});
            x++;
        }
        if (oldH && !h && x) {
            width = x;
            height++;
            x = 0;
        }
        if (oldV && !v) { // the picture is done
            fprintf(log, "%ld clocks %llu", frame, clocks - frameAt);
            for (unsigned a : watch) fprintf(log, " %08X", word(a));
            if (loops[1]) fprintf(log, " %llu %llu", waits[0], waits[1]);
            waits[0] = waits[1] = 0;
            fputc('\n', log);
            fflush(log);
            for (const At &s : shots) {
                if (s.frame == frame && width && height) {
                    if (FILE *f = fopen(s.file.c_str(), "wb")) {
                        fprintf(f, "P6 %d %d 255\n", width, height);
                        picture.resize(static_cast<size_t>(width) * height * 3);
                        fwrite(picture.data(), 1, picture.size(), f);
                        fclose(f);
                    }
                }
            }
            picture.clear();
            height = 0;
            frameAt = clocks;
            frame++;
            // Inputs, as the headless's ports have them: a and b are the players, c the cabinet's
            unsigned a = 0, b = 0, c = 0;
            const long when = by ? static_cast<long>(word(by)) : frame;
            for (const Hold &hold : holds) {
                if (when >= hold.first && when <= hold.last) (hold.port == 'a' ? a : hold.port == 'b' ? b : c) |= hold.mask;
            }
            const auto stick = [](unsigned p) { return (p & 0x20 ? 8u : 0) | (p & 0x10 ? 4u : 0) | (p & 0x80 ? 2u : 0) | (p & 0x40 ? 1u : 0) | (p & 7) << 4; };
            const unsigned one = stick(a) | (c & 0x10 ? 0x400 : 0) | (c & 1 ? 0x800 : 0) | (c & 8 ? 0x1000 : 0) | (c & 4 ? 0x2000 : 0);
            const unsigned two = stick(b) | (c & 0x20 ? 0x400 : 0) | (c & 2 ? 0x800 : 0);
            top->joy1 = 0x3FFF & ~one;
            top->joy2 = 0x3FFF & ~two;
            for (const At &s : saves) {
                if (s.frame == frame) {
                    VerilatedSave os;
                    os.open(s.file.c_str());
                    os << *top;
                    os.write(&frame, sizeof frame);
                    os.write(&clocks, sizeof clocks);
                }
            }
        }
        oldV = v;
        oldH = h;
    }
    if (FILE *f = profileFile.empty() ? nullptr : fopen(profileFile.c_str(), "w")) {
        for (int i = 0; i < 2; i++) {
            for (const auto &[pc, n] : profile[i]) fprintf(f, "%d %08X %llu\n", i, pc, n);
        }
        fclose(f);
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    fprintf(stderr, "%ld frames in %.1f s: %.2f s a frame\n", frame - first, seconds, seconds / static_cast<double>(frame - first));
}
