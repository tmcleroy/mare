// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// An ST-V game for Python (tools/probe/probe_stv.py): run it, hold buttons, read and write its memory, keep and put back
// moments, and be told what code reads and writes an address. For finding where a game keeps things.
#include "../../boards/stv/machine.h"
#include "../../boards/stv/romset.h"
#include "../../boards/stv/sound_chip.h"
#include "../../boards/stv/video_renderer.h"
#include "../../runtime/state.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>

using namespace mare;
using stv::machine::Machine;
using stv::machine::SH2;

namespace {
struct Probe {
    std::unique_ptr<Machine> board;
    std::vector<uint32_t> pixels;
    uint32_t width = 0, height = 0;
    uint64_t frame = 0;
};
struct Hit {
    uint32_t kind, pc, address, value, pr, size, frame, second, r4;
};
uint32_t g_first = 1, g_last = 0, g_codeFirst = 1, g_codeLast = 0, g_frame = 0;
bool g_reads = false;
std::vector<Hit> g_hits;
size_t g_most = 0;

// Where an instruction is about to read or write; false if it does neither
struct Access {
    uint32_t at, size, value;
    bool write, read;
};
bool Decode(const SH2 &c, uint16_t op, Access &a) {
    const auto &R = c.R;
    const uint32_t n = op >> 8 & 15, m = op >> 4 & 15, d = op & 15, low = op & 15;
    const auto store = [&](uint32_t at, uint32_t size, uint32_t v) { a = {at, size, size == 4 ? v : v & ((1u << 8 * size) - 1), true, false}; return true; };
    const auto load = [&](uint32_t at, uint32_t size) { a = {at, size, 0, false, true}; return true; };
    switch (op >> 12) {
    case 0:
        if (low >= 4 && low <= 6) return store(R[0] + R[n], 1u << (low - 4), R[m]);
        if (low >= 12 && low <= 14) return load(R[0] + R[m], 1u << (low - 12));
        return false;
    case 1: return store(R[n] + d * 4, 4, R[m]);
    case 2:
        if (low <= 2) return store(R[n], 1u << low, R[m]);
        if (low >= 4 && low <= 6) return store(R[n] - (1u << (low - 4)), 1u << (low - 4), R[m]);
        return false;
    case 5: return load(R[m] + d * 4, 4);
    case 6:
        if (low <= 2) return load(R[m], 1u << low);
        if (low >= 4 && low <= 6) return load(R[m], 1u << (low - 4));
        return false;
    case 8:
        if (n <= 1) return store(R[m] + (d << n), 1u << n, R[0]);
        if (n == 4 || n == 5) return load(R[m] + (d << (n - 4)), 1u << (n - 4));
        return false;
    case 12:
        if (n <= 2) return store(c.GBR + ((op & 0xFFu) << n), 1u << n, R[0]);
        if (n >= 4 && n <= 6) return load(c.GBR + ((op & 0xFFu) << (n - 4)), 1u << (n - 4));
        if (n >= 12) { a = {c.GBR + R[0], 1, op & 0xFFu, n != 12, true}; return true; }
        return false;
    default: return false;
    }
}
void Watch(const SH2 &c, uint16_t op) {
    if (g_hits.size() >= g_most) {
        return;
    }
    const uint32_t second = c.IsMaster() ? 0 : 1;
    const uint32_t pc = c.PC & 0x07FFFFFF;
    if (pc >= g_codeFirst && pc <= g_codeLast) {
        g_hits.push_back({'x', pc, pc, op, c.PR, 2, g_frame, second, c.R[4]});
    }
    Access a;
    if (g_first > g_last || !Decode(c, op, a) || !(a.write || g_reads)) {
        return;
    }
    const uint32_t at = a.at & 0x07FFFFFF;
    if (at + a.size > g_first && at <= g_last && (a.at >> 29 != 6)) {
        g_hits.push_back({static_cast<uint32_t>(a.write ? 'w' : 'r'), pc, at, a.value, c.PR, a.size, g_frame, second, c.R[4]});
    }
}
uint8_t *At(Probe *p, uint32_t address) {
    address &= 0x07FFFFFF;
    return address >> 20 == 0x60 ? p->board->ramHigh + (address & 0xFFFFF) : address >> 20 == 0x02 ? p->board->ramLow + (address & 0xFFFFF) : nullptr;
}
} // namespace

extern "C" {
Probe *probe_open(const char *cfg, const char *from) {
    GameConfig game;
    std::string error;
    stv::Roms roms;
    if (!ReadGameConfig(cfg, game, error) || !stv::LoadRoms(game, from, roms, error)) {
        fprintf(stderr, "%s\n", error.c_str());
        return nullptr;
    }
    auto *p = new Probe;
    p->board = std::make_unique<Machine>();
    p->board->LoadRom(roms.bios.data(), roms.bios.size());
    p->board->SetCartridge(roms.cart);
    if (roms.cipher) {
        p->board->SetCipher(*roms.cipher);
    }
    stv::NewEeprom(roms, p->board->eeprom.bytes);
    p->board->Video().SetMode(stv::video::Renderer::Mode::Software, [p](uint32_t *pixels, uint32_t w, uint32_t h) {
        p->pixels.assign(pixels, pixels + static_cast<size_t>(w) * h);
        p->width = w;
        p->height = h;
    });
    p->board->Reset(true);
    return p;
}
void probe_close(Probe *p) {
    delete p;
}
// (ports a, b, c, e, f, g: a 1 bit pressed)
void probe_hold(Probe *p, const uint8_t *ports) {
    auto &i = p->board->inputs;
    uint8_t *to[] = {&i.a, &i.b, &i.c, &i.e, &i.f, &i.g};
    for (int n = 0; n < 6; n++) {
        *to[n] = static_cast<uint8_t>(~ports[n]);
    }
}
void probe_run(Probe *p, int frames) {
    while (frames-- > 0) {
        g_frame = static_cast<uint32_t>(p->frame++);
        p->board->soundOut.clear();
        p->board->RunFrame();
    }
}
// ... and how many clocks each instruction of a CPU took meanwhile, by its address (`out`: address, clocks; the most first)
size_t probe_profile(Probe *p, int frames, int second, uint32_t *out, size_t most) {
    std::map<uint32_t, uint64_t> clocks[2];
    p->board->profile = clocks;
    probe_run(p, frames);
    p->board->profile = nullptr;
    std::vector<std::pair<uint64_t, uint32_t>> list;
    for (const auto &[pc, n] : clocks[second != 0]) {
        list.emplace_back(n, pc);
    }
    std::sort(list.rbegin(), list.rend());
    const size_t count = std::min(most, list.size());
    for (size_t i = 0; i < count; i++) {
        out[2 * i] = list[i].second;
        out[2 * i + 1] = static_cast<uint32_t>(list[i].first);
    }
    return count;
}
uint8_t *probe_ram(Probe *p, int low) {
    return low ? p->board->ramLow : p->board->ramHigh;
}
uint64_t probe_frame(Probe *p) {
    return p->frame;
}
// Program as the CPUs see it (the cartridge and the BIOS too)
uint32_t probe_half(Probe *p, uint32_t address) {
    const uint8_t *at = At(p, address);
    at = at ? at : p->board->Program(address, 2);
    return at ? static_cast<uint32_t>(at[0] << 8 | at[1]) : 0;
}
uint32_t probe_register(Probe *p, int second, int which) { // (0 to 15, then PC, PR, GBR)
    const SH2 &c = second ? p->board->slaveSH2 : p->board->masterSH2;
    return which < 16 ? c.R[static_cast<size_t>(which)] : which == 16 ? c.PC : which == 17 ? c.PR : c.GBR;
}
size_t probe_save(Probe *p, uint8_t *into, size_t room) {
    std::vector<uint8_t> state;
    Archive ar(state, true);
    p->board->Serialize(ar);
    ar.Pod(p->frame);
    if (into && state.size() <= room) {
        memcpy(into, state.data(), state.size());
    }
    return state.size();
}
int probe_load(Probe *p, const uint8_t *from, size_t size) {
    std::vector<uint8_t> state(from, from + size);
    Archive ar(state, false);
    p->board->Serialize(ar);
    ar.Pod(p->frame);
    return ar.Ok();
}
const uint32_t *probe_picture(Probe *p, int *w, int *h) {
    *w = static_cast<int>(p->width);
    *h = static_cast<int>(p->height);
    return p->pixels.data();
}
// What touches work RAM from `first` to `last` (writes; reads too), and what runs from codeFirst to codeLast, up to `most`
void probe_watch(Probe *p, uint32_t first, uint32_t last, int reads, uint32_t codeFirst, uint32_t codeLast, size_t most) {
    g_first = first & 0x07FFFFFF;
    g_last = last & 0x07FFFFFF;
    g_reads = reads != 0;
    g_codeFirst = codeFirst & 0x07FFFFFF;
    g_codeLast = codeLast & 0x07FFFFFF;
    g_most = most;
    g_hits.clear();
    if (most) {
        p->board->masterSH2.explore = p->board->slaveSH2.explore = Watch;
    } else {
        p->board->masterSH2.explore = p->board->slaveSH2.explore = nullptr;
    }
}
const Hit *probe_hits(size_t *count) {
    *count = g_hits.size();
    return g_hits.data();
}
}
