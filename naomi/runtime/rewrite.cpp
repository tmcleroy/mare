// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The rewrites' running, stepping aside and checking (runtime/rewrite.h, docs/READABLE.md)
#include "rewrite.h"

#include "../machine/sh4.h"
#include "blocks.h"

#include <zlib.h>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>

namespace naomicomp::rewrite {

namespace {
    struct Installed {
        Rewrite r;
        Counts counts;
        unsigned reported = 0;
        bool warnedHardware = false;
    };
    std::vector<std::unique_ptr<Installed>> g_installed;
    bool g_check = false;
    unsigned g_checking = 0; // (the game's code of a rewrite being checked is running: the rewrites it calls are not checked again)
    bool g_printAtExit = false;

    // The CPU's registers and count, kept to put back
    struct Kept {
        std::array<uint32, 16> R;
        std::array<uint32, 8> bank;
        uint32 PC, PR, GBR, VBR, SSR, SPC, SGR, DBR, MACH, MACL, sr, T, FPSCR, FPUL;
        std::array<uint32, 16> fr, xf;
        uint64 cycles;
    };
    Kept Keep(const SH4 &c) {
        return {c.R, c.bank, c.PC, c.PR, c.GBR, c.VBR, c.SSR, c.SPC, c.SGR, c.DBR, c.MACH, c.MACL, c.sr, c.T, c.FPSCR, c.FPUL, c.fr, c.xf, c.cycles};
    }
    void PutBack(SH4 &c, const Kept &k) {
        c.R = k.R;
        c.bank = k.bank;
        c.PC = k.PC, c.PR = k.PR, c.GBR = k.GBR, c.VBR = k.VBR, c.SSR = k.SSR, c.SPC = k.SPC, c.SGR = k.SGR, c.DBR = k.DBR;
        c.MACH = k.MACH, c.MACL = k.MACL, c.sr = k.sr, c.T = k.T, c.FPSCR = k.FPSCR, c.FPUL = k.FPUL;
        c.fr = k.fr;
        c.xf = k.xf;
        c.cycles = k.cycles;
    }

    // RAM as it was before the writes noted, the last first
    void Undo(SH4 &c, const std::vector<SH4::Written> &journal, Installed &in) {
        for (size_t i = journal.size(); i-- > 0;) {
            const SH4::Written &w = journal[i];
            if (w.hardware) {
                if (!in.warnedHardware) {
                    fprintf(stderr, "rewrite %s (%08X): a write outside RAM (%08X) cannot be undone\n", in.r.name, in.r.address, w.address);
                    in.warnedHardware = true;
                }
                continue;
            }
            std::memcpy(c.ram + (w.address & (SH4::kRamSize - w.size)), &w.old, w.size);
            c.NoteCodeWrite(w.address);
        }
    }

    // A conditional branch (bt, bf, bt/s, bf/s)
    bool Conditional(uint16 op) {
        return (op & 0xF900) == 0x8900;
    }

    // The cycles the block at `address` takes, as the dispatcher's rule cuts it (runtime/blocks.h), but for what a
    // conditional branch at its end adds when taken (bt and bf: 1; bt/s and bf/s: their delay slot), which waits for
    // where the rewrite goes next. `end` is left at the block's last instruction
    uint64 BlockCost(SH4 &c, uint32 address, uint32 &end) {
        uint64 cost = 0;
        uint32 a = address;
        for (unsigned n = 0; n < kMaxBlockInstructions; n++, a += 2) {
            const uint16 op = c.Fetch(a);
            cost += SH4::s_cycles[op];
            const BlockEnd e = EndsBlock(op);
            if (e != BlockEnd::No) {
                if (e == BlockEnd::Branch && !Conditional(op)) {
                    cost += SH4::s_cycles[c.Fetch(a + 2)]; // (the delay slot)
                }
                break;
            }
        }
        end = a;
        return cost;
    }

    __attribute__((format(printf, 2, 3))) void Report(Installed &in, const char *format, ...) {
        if (in.reported >= 40) {
            if (in.reported++ == 40) {
                fprintf(stderr, "rewrite %s: more differences not shown\n", in.r.name);
            }
            return;
        }
        in.reported++;
        fprintf(stderr, "rewrite %s (%08X), call %llu, differs: ", in.r.name, in.r.address, static_cast<unsigned long long>(in.counts.calls));
        va_list args;
        va_start(args, format);
        vfprintf(stderr, format, args);
        va_end(args);
        fputc('\n', stderr);
    }

    // The game's code for the call, run from the routine's start (the CPU put back there) to where the rewrite handed
    // back; compared with what the rewrite left. The game goes on from what its own code did.
    void Check(SH4 &c, Installed &in, const Kept &before, const Kept &after, const std::vector<SH4::Written> &mine, bool crossed) {
        // (what the rewrite left in the bytes it wrote)
        std::map<uint32, uint8> left;
        for (const SH4::Written &w : mine) {
            if (w.hardware) {
                continue;
            }
            for (unsigned b = 0; b < w.size; b++) {
                const uint32 a = (w.address & 0x1FFFFFFFu) + b;
                left[a] = c.ram[a & (SH4::kRamSize - 1)];
            }
        }
        Undo(c, mine, in);
        PutBack(c, before);
        std::vector<SH4::Written> theirs;
        std::vector<SH4::Written> *outer = c.journal;
        c.SetJournal(&theirs);
        g_checking++;
        bool stopped = false;
        uint64 blocks = 0;
        c.RunOneBlock(false);
        while (!(c.PC == after.PC && c.R[15] == after.R[15]) && blocks < 50'000'000) {
            if (c.cycles >= c.blockStop || c.interruptReady) {
                stopped = true;
            }
            c.RunOneBlock();
            blocks++;
        }
        g_checking--;
        c.SetJournal(outer);
        if (outer) {
            outer->insert(outer->end(), theirs.begin(), theirs.end());
        }
        in.counts.checked++;
        const unsigned reportedBefore = in.reported;
        bool differs = false;
        auto differ = [&](const char *what, uint64 game, uint64 rewrite) {
            if (game != rewrite) {
                differs = true;
                Report(in, "%s %llX (the game's: %llX)", what, static_cast<unsigned long long>(rewrite), static_cast<unsigned long long>(game));
            }
        };
        if (blocks >= 50'000'000) {
            differs = true;
            Report(in, "the game's code never came to where the rewrite handed back (pc %08X sp %08X)", after.PC, after.R[15]);
        }
        if (stopped != crossed) {
            differs = true;
            Report(in, stopped ? "the game's code would have stopped for the board on the way, the rewrite not"
                               : "the rewrite would have stopped for the board on the way, the game's code not");
        }
        const uint32 free = in.r.free;
        for (int i = 0; i < 16; i++) {
            if (!(free & FreeR(i))) {
                char name[8];
                snprintf(name, sizeof(name), "r%d", i);
                differ(name, c.R[i], after.R[i]);
            }
        }
        differ("pc", c.PC, after.PC);
        if (!(free & kFreePr)) {
            differ("pr", c.PR, after.PR);
        }
        if (!(free & kFreeT)) {
            differ("T", c.T, after.T);
        }
        differ("sr", c.sr, after.sr);
        if (!(free & kFreeMac)) {
            differ("mach", c.MACH, after.MACH);
            differ("macl", c.MACL, after.MACL);
        }
        differ("gbr", c.GBR, after.GBR);
        differ("fpscr", c.FPSCR, after.FPSCR);
        differ("fpul", c.FPUL, after.FPUL);
        for (int i = 0; i < 16; i++) {
            differ("fr", c.fr[i], after.fr[i]);
            differ("xf", c.xf[i], after.xf[i]);
        }
        for (int i = 0; i < 8; i++) {
            differ("bank", c.bank[i], after.bank[i]);
        }
        differ("cycles", c.cycles, after.cycles);
        for (const auto &[a, v] : left) {
            const uint8 game = c.ram[a & (SH4::kRamSize - 1)];
            if (game != v) {
                differs = true;
                Report(in, "[%08X] %02X (the game's: %02X)", a, v, game);
            }
        }
        // (bytes the game's code wrote and the rewrite did not: their value before the call is what the rewrite left)
        std::map<uint32, uint8> was;
        for (const SH4::Written &w : theirs) {
            if (w.hardware) {
                continue;
            }
            for (unsigned b = 0; b < w.size; b++) {
                const uint32 a = (w.address & 0x1FFFFFFFu) + b;
                if (!left.count(a) && !was.count(a)) {
                    was[a] = static_cast<uint8>(w.old >> (8 * b));
                }
            }
        }
        for (const auto &[a, v] : was) {
            const uint8 game = c.ram[a & (SH4::kRamSize - 1)];
            if (game != v) {
                differs = true;
                Report(in, "[%08X] %02X, not written (the game's: %02X)", a, v, game);
            }
        }
        if (differs) {
            in.counts.differed++;
            (void)reportedBefore;
        }
    }

    bool Run(SH4 &c, void *context) {
        Installed &in = *static_cast<Installed *>(context);
        if (c.mode == SH4::Mode::Interpreter || c.boardTime) {
            return false; // (the reference mode runs the game's code; so does the board's time, which counts each load)
        }
        const Rewrite &r = in.r;
        if (static_cast<uint32_t>(crc32(0, c.ram + (r.address & (SH4::kRamSize - 1)), r.length)) != r.crc) {
            in.counts.otherCode++;
            return false;
        }
        if (r.when && !r.when(c)) {
            in.counts.notNow++;
            return false;
        }
        in.counts.calls++;
        const Kept before = Keep(c);
        std::vector<SH4::Written> mine;
        std::vector<SH4::Written> *outer = c.journal;
        c.SetJournal(&mine);
        const bool checking = g_check && !g_checking;
        bool crossed = false;
        try {
            Guest g(c);
            g.through = checking;
            r.fn(g);
            crossed = g.crossed != 0;
            in.counts.through += crossed;
            if (g.late) {
                in.counts.late++;
                Report(in, "went on late past %u block starts where the CPU would have stopped (after a write outside RAM)", g.late);
            }
        } catch (const Guest::StepAside &) {
            c.SetJournal(outer);
            Undo(c, mine, in);
            PutBack(c, before);
            in.counts.aside++;
            return false;
        }
        c.SetJournal(outer);
        if (checking) {
            const Kept after = Keep(c);
            Check(c, in, before, after, mine, crossed);
        } else if (outer) {
            outer->insert(outer->end(), mine.begin(), mine.end());
        }
        c.cycles -= 4; // (RunNativeCall counts 4)
        return true;
    }
} // namespace

void Guest::Settle(uint32_t next) {
    if (!m_conditional) {
        return;
    }
    if (next != m_conditional + 2) {
        // (taken: bt and bf take a cycle more, bt/s and bf/s run their delay slot)
        const uint16 op = c.Fetch(m_conditional);
        c.cycles += (op & 0xFD00) == 0x8900 ? 1 : SH4::s_cycles[c.Fetch(m_conditional + 2)];
    }
    m_conditional = 0;
}

void Guest::AtBlock() {
    if (c.cycles < c.blockStop && !c.interruptReady) {
        return;
    }
    if (through) {
        crossed++;
        return;
    }
    // (the CPU would stop here for the board: unless something outside RAM has been written, which cannot be undone,
    // the rewrite steps aside; else it goes on, late, and says so)
    for (; c.journal && m_scanned < c.journal->size(); m_scanned++) {
        m_committed = m_committed || (*c.journal)[m_scanned].hardware;
    }
    if (!m_committed) {
        throw StepAside{};
    }
    late++;
}

void Guest::Block(uint32_t address) {
    Settle(address);
    AtBlock();
    uint32 end = 0;
    c.cycles += BlockCost(c, address, end);
    if (Conditional(c.Fetch(end))) {
        m_conditional = end;
    }
}

void Guest::Call(uint32_t address, uint32_t returnTo) {
    Settle(address);
    c.PR = returnTo;
    c.PC = address;
    const uint32 sp = c.R[15];
    do {
        AtBlock();
        c.RunOneBlock();
    } while (!(c.PC == returnTo && c.R[15] == sp));
    Block(returnTo);
}

void Guest::Push(uint32_t value) {
    c.R[15] -= 4;
    c.Write32(c.R[15], value);
}

uint32_t Guest::Pop() {
    const uint32_t v = c.Read32(c.R[15]);
    c.R[15] += 4;
    return v;
}

void Guest::Return() {
    Settle(c.PR);
    c.PC = c.PR;
}

void Guest::GoTo(uint32_t address) {
    Settle(address);
    c.PC = address;
}

void Install(SH4 &cpu, const std::vector<Rewrite> &rewrites) {
    const char *off = getenv("NAOMICOMP_REWRITES");
    if (off && std::strcmp(off, "0") == 0) {
        return;
    }
    const std::string skip = getenv("NAOMICOMP_SKIP_REWRITES") ? getenv("NAOMICOMP_SKIP_REWRITES") : "";
    g_check = getenv("NAOMICOMP_REWRITE_CHECK") != nullptr;
    for (const Rewrite &r : rewrites) {
        if (!skip.empty() && ("," + skip + ",").find("," + std::string(r.name) + ",") != std::string::npos) {
            continue;
        }
        // (a board started again: the same rewrite's counts go on)
        Installed *in = nullptr;
        for (const auto &i : g_installed) {
            if (i->r.address == r.address && i->r.fn == r.fn) {
                in = i.get();
            }
        }
        if (!in) {
            g_installed.push_back(std::make_unique<Installed>());
            in = g_installed.back().get();
            in->r = r;
            in->counts.name = r.name;
        }
        cpu.SetNativeCall(r.address, Run, in);
    }
    if ((g_check || getenv("NAOMICOMP_REWRITE_STATS")) && !g_printAtExit) {
        g_printAtExit = true;
        atexit(PrintTotals);
    }
}

std::vector<Counts> Totals() {
    std::vector<Counts> out;
    for (const auto &i : g_installed) {
        out.push_back(i->counts);
    }
    return out;
}

void PrintTotals() {
    for (const auto &i : g_installed) {
        const Counts &n = i->counts;
        fprintf(stderr, "rewrite %s (%08X): %llu calls, %llu stepped aside, %llu checked (%llu through the board's stops), %llu differ, %llu late; %llu left to the game's code%s\n",
                n.name.c_str(), i->r.address, static_cast<unsigned long long>(n.calls), static_cast<unsigned long long>(n.aside),
                static_cast<unsigned long long>(n.checked), static_cast<unsigned long long>(n.through), static_cast<unsigned long long>(n.differed), static_cast<unsigned long long>(n.late),
                static_cast<unsigned long long>(n.notNow), n.otherCode ? " (other code there at times)" : "");
    }
}

} // namespace naomicomp::rewrite
