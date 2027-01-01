// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// naomicomp's AICA behind the caique test cases' interface (caique-rtl's model/cases/aica_io.h, MIT, Stefanos Kornilios
// Mitsis Poiitidis): each case, built against this, does to machine/aica.cpp what it did to a Dreamcast, and its
// files can be set beside the console's. Time as caique's own model back-end keeps it (host/io_model.cpp): every
// access costs the G2 bus's 2.4 us, a wait its length, and the chip runs every sample whose start has passed.
// The ARM is held in reset, as the cases have it.
#include "../../machine/aica.h"
#include "../../third_party/caique_aica_model.h"

extern "C" {
#include "aica_io.h"
}

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

using naomicomp::Aica;

static std::vector<uint8_t> g_ram(2u << 20); // (a Dreamcast's 2 MB, which the cases' addresses wrap in)
static Aica *g_aica;
static uint64_t g_ns;
static const char *g_outdir = ".";
static constexpr uint64_t kAccessNs = 2400;

// CAIQUE_REPLAY=<replay.txt>: at the preamble's sync point the chip takes the console run's sample counter, noise
// generator and envelope clock (as caique's io_model.cpp does), so its envelopes keep that run's time
static bool g_replay, g_replayPending, g_replayDone;
static uint32_t g_mdec, g_lfsr, g_k, g_parity, g_syncMdec;
static void ReplayApply() {
    caique::AicaModel &m = g_aica->Core();
    const uint32_t d = ((g_syncMdec - 1) - m.MDEC_CT) & 0xFFFF;
    uint32_t l = g_lfsr;
    for (uint32_t i = 0; i < 64 * d; i++) {
        l = (l >> 1) | ((((l >> 0) ^ (l >> 5)) & 1) << 16);
    }
    m.MDEC_CT = (g_mdec - 1 - d) & 0xFFFF;
    m.lfsr = l;
    m.eg_K = g_k;
    m.eg_par = g_parity;
    g_replayPending = false;
}

static void Advance(uint64_t ns) {
    g_ns += ns;
    const uint64_t target = g_ns * 44100 / 1000000000ull;
    while (target > g_aica->samples) {
        if (g_replayPending) {
            ReplayApply();
        }
        g_aica->Run(g_replayPending || g_replay ? g_aica->samples + 1 : target);
    }
}

extern "C" {
const char *io_platform = "naomicomp";

uint32_t io_r(uint32_t off) {
    Advance(kAccessNs);
    return g_aica->ReadRegister(off, 4);
}
void io_w(uint32_t off, uint32_t v) {
    Advance(kAccessNs);
    g_aica->WriteRegister(off, v, 4);
}
static void Align(uint32_t off) {
    if (off & 3) {
        fprintf(stderr, "misaligned 32-bit wave RAM access at %08x\n", off);
        exit(3);
    }
}
uint32_t io_ram_r32(uint32_t off) {
    Align(off);
    Advance(kAccessNs);
    off &= static_cast<uint32_t>(g_ram.size() - 4);
    uint32_t v;
    std::memcpy(&v, &g_ram[off], 4);
    g_aica->CpuRead(off, 4);
    return v;
}
void io_ram_w32(uint32_t off, uint32_t v) {
    Align(off);
    Advance(kAccessNs);
    off &= static_cast<uint32_t>(g_ram.size() - 4);
    std::memcpy(&g_ram[off], &v, 4);
}
void io_wn(int n, const uint32_t *off, const uint32_t *v) {
    for (int i = 0; i < n; i++) {
        if (off[i] >= IO_RAM) {
            io_ram_w32(off[i] - IO_RAM, v[i]);
        } else {
            io_w(off[i], v[i]);
        }
    }
}
void io_ram_fill(uint32_t off, uint32_t v, uint32_t bytes) {
    for (uint32_t i = 0; i < bytes / 4; i++) {
        io_ram_w32(off + 4 * i, v);
    }
}
void io_ram_write(uint32_t off, const void *src, uint32_t bytes) {
    const uint8_t *s = static_cast<const uint8_t *>(src);
    for (uint32_t i = 0; i < (bytes + 3) / 4; i++) {
        uint32_t w = 0;
        std::memcpy(&w, s + 4 * i, std::min<uint32_t>(4, bytes - 4 * i));
        io_ram_w32(off + 4 * i, w);
    }
}
uint64_t io_now_us(void) {
    Advance(200);
    return g_ns / 1000;
}
void io_wait_us(uint32_t us) {
    Advance(static_cast<uint64_t>(us) * 1000);
}
int io_write_file(const char *name, const void *data, uint32_t bytes) {
    char p[512];
    snprintf(p, sizeof p, "%s/%s", g_outdir, name);
    FILE *f = fopen(p, "wb");
    if (!f) {
        fprintf(stderr, "cannot open %s\n", p);
        return -1;
    }
    fwrite(data, 1, bytes, f);
    fclose(f);
    return 0;
}
void io_print(const char *s) {
    fputs(s, stdout);
}
uint32_t io_sh4_irq(void) {
    Advance(kAccessNs);
    return g_aica->MainInterrupt() ? 1 : 0;
}
void io_anchor_point(uint32_t) {}
void io_replay_point(uint32_t syncMdec) {
    if (!g_replay || g_replayDone) {
        return;
    }
    g_replayDone = true;
    g_syncMdec = syncMdec;
    g_replayPending = true;
}
}

int main(int argc, char **argv) {
    g_outdir = argc > 1 ? argv[1] : ".";
    g_aica = new Aica(g_ram);
    g_aica->Reset();
    if (const char *path = getenv("CAIQUE_REPLAY"); path && *path) {
        FILE *f = fopen(path, "r");
        char line[256];
        while (f && fgets(line, sizeof line, f)) {
            if (sscanf(line, "mdec %x lfsr %x K %u", &g_mdec, &g_lfsr, &g_k) == 3) {
                g_replay = true;
                const char *q = strstr(line, " par ");
                g_parity = q ? static_cast<uint32_t>(atoi(q + 5)) & 1 : 0;
            }
        }
        if (f) {
            fclose(f);
        }
        if (!g_replay) {
            fprintf(stderr, "%s: no replay line\n", path);
            return 2;
        }
    }
    if (!getenv("CAIQUE_NO_PREAMBLE")) {
        replay_preamble();
    }
    const int rc = test_main();
    delete g_aica;
    return rc;
}
