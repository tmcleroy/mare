// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// A ZN game for Python (tools/probe/probe.py): run it, hold buttons, read and write its memory, keep and put back moments,
// and be told what code reads and writes an address. For finding where a game keeps things.
#include "../../boards/zn/romset.h"

#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <memory>

using namespace mare;

namespace mare {
// (cpus/r3000/r3000.cpp, built with R3000_WATCH)
extern void (*r3000Watch)(char kind, uint32_t address, uint32_t value, int size, const R3000 &cpu);
extern bool r3000WatchReads;
} // namespace mare

namespace {
struct Probe {
    std::unique_ptr<zn::Board> board;
    std::vector<uint32_t> pixels;
};
struct Hit {
    uint32_t kind, pc, address, value, ra, size, frame, a0, clock;
};
uint32_t g_first = 1, g_last = 0, g_codeFirst = 1, g_codeLast = 0;
std::vector<Hit> g_hits;
size_t g_most = 0;
uint32_t g_frame = 0;
// RAM's addresses below 0x400000, the CPU's scratch memory from there on, 1 more than all of it for anything else
uint32_t Place(uint32_t address) {
    address &= 0x1FFFFFFF;
    return address < 0x1000000 ? address & 0x3FFFFF : address - 0x1F800000 < 0x400 ? 0x400000 | (address & 0x3FF) : 0x400400;
}
void Watch(char kind, uint32_t address, uint32_t value, int size, const R3000 &cpu) {
    const uint32_t at = Place(address);
    if (at == 0x400400) {
        return;
    }
    if (kind == 'x' ? at < g_codeFirst || at > g_codeLast : at + static_cast<uint32_t>(size) <= g_first || at > g_last) {
        return;
    }
    if (g_hits.size() < g_most) {
        g_hits.push_back({static_cast<uint32_t>(kind), kind == 'x' ? address : cpu.pc, at, value, cpu.r[31], static_cast<uint32_t>(size), g_frame, cpu.r[4], static_cast<uint32_t>(cpu.clock)});
    }
}
} // namespace

extern "C" {
Probe *probe_open(const char *cfg, const char *roms) {
    GameConfig game;
    std::string error;
    zn::Config config;
    zn::Roms set;
    if (!ReadGameConfig(cfg, game, error) || !zn::BoardConfig(game, config, error) || !zn::LoadRoms(game, roms, set, error) ||
        !zn::FillFlashes(set, config, std::getenv("PROBE_FLASH") ? std::getenv("PROBE_FLASH") : "", [](zn::Board &) { return true; }, error)) {
        fprintf(stderr, "%s\n", error.c_str());
        return nullptr;
    }
    if (const char *at = std::getenv("PROBE_CLOCK")) { // (the board's own clock at power on, seconds since 1970)
        config.clock = std::atoll(at);
    }
    auto *p = new Probe;
    p->board = std::make_unique<zn::Board>(std::move(set), config);
    return p;
}
void probe_close(Probe *p) {
    delete p;
}
// (ports in the order of zn.h's Inputs, a 1 bit pressed)
void probe_hold(Probe *p, const uint8_t *ports) {
    uint8_t *to[] = {&p->board->inputs.p1, &p->board->inputs.p2, &p->board->inputs.service, &p->board->inputs.system,
                     &p->board->inputs.p3, &p->board->inputs.p4, &p->board->inputs.kick1, &p->board->inputs.kick2};
    for (int i = 0; i < 8; i++) {
        *to[i] = static_cast<uint8_t>(~ports[i]);
    }
}
void probe_run(Probe *p, int frames) {
    while (frames-- > 0) {
        g_frame = static_cast<uint32_t>(p->board->frame);
        p->board->RunFrame();
    }
}
uint8_t *probe_ram(Probe *p) {
    return p->board->ram.data();
}
uint8_t *probe_eeprom(Probe *p, int *size) {
    *size = static_cast<int>(p->board->eeprom.size());
    return p->board->eeprom.data();
}
uint8_t *probe_scratch(Probe *p) {
    return p->board->cpu.scratch;
}
uint64_t probe_frame(Probe *p) {
    return p->board->frame;
}
// A word as the program sees it (ROM too)
uint32_t probe_word(Probe *p, uint32_t address) {
    address &= 0x1FFFFFFF;
    if (address < 0x800000) {
        uint32_t v;
        memcpy(&v, &p->board->ram[address & 0x3FFFFC], 4);
        return v;
    }
    return p->board->Fetch(address);
}
size_t probe_save(Probe *p, uint8_t *into, size_t room) {
    std::vector<uint8_t> state;
    Archive ar(state, true);
    p->board->Serialize(ar);
    if (into && state.size() <= room) {
        memcpy(into, state.data(), state.size());
    }
    return state.size();
}
int probe_load(Probe *p, const uint8_t *from, size_t size) {
    std::vector<uint8_t> state(from, from + size);
    Archive ar(state, false);
    p->board->Serialize(ar);
    return ar.Ok();
}
const uint32_t *probe_picture(Probe *p, int *w, int *h) {
    p->board->gpu.Show(p->pixels, *w, *h);
    return p->pixels.data();
}
// What touches RAM, or the scratch memory (0x1F800000), from `first` to `last` (writes; reads too), and what runs from codeFirst to codeLast, up to `most`
void probe_watch(uint32_t first, uint32_t last, int reads, uint32_t codeFirst, uint32_t codeLast, size_t most) {
    g_first = Place(first);
    g_last = Place(last);
    g_codeFirst = codeFirst & 0x3FFFFF;
    g_codeLast = codeLast & 0x3FFFFF;
    g_most = most;
    g_hits.clear();
    r3000WatchReads = reads != 0;
    r3000Watch = most ? Watch : nullptr;
}
const Hit *probe_hits(size_t *count) {
    *count = g_hits.size();
    return g_hits.data();
}
}
