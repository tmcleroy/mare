// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The game's file reads in C++ (machine/files.h, docs/FILES.md).
#include "naomi.h"

#include <zlib.h>

#include <cstdarg>
#include <cstdlib>
#include <cstring>

namespace naomicomp {

namespace {
    enum : uint32_t {
        kGdstar = 0x005F7404,
        kGdlen = 0x005F7408,
        kGddir = 0x005F740C,
        kGden = 0x005F7414,
        kGdst = 0x005F7418,
    };

    bool ParseKey(const std::map<std::string, std::string> &config, const char *key, uint32_t &address, uint32_t &bytes, uint32_t &crc) {
        const auto it = config.find(key);
        unsigned long a = 0, n = 0, c = 0;
        if (it == config.end() || sscanf(it->second.c_str(), "%lx:%lx:%lx", &a, &n, &c) != 3 || !n || n > 0x10000) {
            return false;
        }
        address = static_cast<uint32_t>(a);
        bytes = static_cast<uint32_t>(n);
        crc = static_cast<uint32_t>(c);
        return SH4::IsRam(address) && (address & (SH4::kRamSize - 1)) + bytes <= SH4::kRamSize;
    }

    // The library's cart DMA routine (the same in both games, the literal pool apart), as offsets from its start:
    //   +00 push r14, r15 -= 8; r6 == 0: return; r4 &= ~31
    //   +0C wait for the G1 DMA to be idle (SB_GDST)
    //   +14 ROM_OFFSET = board word << 16; DMA_COUNT = r6 / 32; DMA_OFFSET = r4 | board word << 16 | 0xA000 << 16
    //       (the M1 variant: | 0x8000 << 16, then bit 29 cleared: the board decodes); SB_GDSTAR = r5, SB_GDLEN = r6,
    //       SB_GDDIR = 1, SB_GDEN = 1; r7 == 0: SB_GDST = 1 and wait for it to clear, then DMA_OFFSET's high half =
    //       0xC000; else SB_GDST = 1 and return (the game polls)
    struct Shape {
        uint32_t setup;       // instructions from +14 to the test of r7, its branch apart (one cycle each)
        uint32_t wait;        // where the wait for the end is (the sync path's hand-back)
        uint32_t boardWord;   // the literal: the address of the board word (the high half of the board's addresses)
        uint32_t highBits;    // the literal or'ed into DMA_OFFSET's high half
        uint32_t maskLiteral; // (M1) the 16-bit literal and'ed into it
    };
    constexpr Shape kPlain{36, 0x60, 0xB0, 0xCC, 0};
    constexpr Shape kM1{38, 0x64, 0x84, 0x98, 0x78};
    // The PIO routine, read(offset r4, destination r5, bytes r6): ROM_OFFSET = r4 | (board word | 0x8000) << 16 (bit 31:
    // the address moves on), then r6 / 2 halfwords from ROM_DATA stored at r5 (14 instructions and the branch to the
    // loop: 17 cycles; the loop's test 3; each halfword 4, and 2 back to the next; the last 1, the return 4)
    constexpr Shape kPio{0, 0, 0xE0, 0xE4, 0};
} // namespace

void Naomi::FileReport(const char *fmt, ...) {
    if (files.stats.reported >= 20) {
        return;
    }
    files.stats.reported++;
    va_list args;
    va_start(args, fmt);
    fprintf(stderr, "files shadow (frame %llu, cycle %llu): ", static_cast<unsigned long long>(frame), static_cast<unsigned long long>(cpu.cycles));
    vfprintf(stderr, fmt, args);
    fputc('\n', stderr);
    va_end(args);
}

void Naomi::FilesSummary() const {
    const FileReads::Stats &s = files.stats;
    auto u = [](uint64_t v) { return static_cast<unsigned long long>(v); };
    fprintf(stderr,
            "files: %s; %llu reads in C++ (%llu compressed, %llu by PIO, %llu bytes), %llu by the board's registers; shadow: %llu compared, %llu differ, "
            "%llu not checkable; the game's code ran because the CPU stops inside the routine %llu times, a DMA was running %llu, "
            "a compressed file not decoded at load %llu, other %llu; %llu PIO reads (ROM_DATA)\n",
            files.registers ? "register path (NAOMICOMP_FILES_REGISTERS)" : !files.installed ? "register path (no routines recognised)"
            : files.shadow ? "shadow" : "native",
            u(s.native), u(s.nativeCompressed), u(s.nativePio), u(s.nativeBytes), u(s.guest), u(s.compared), u(s.differ), u(s.uncheckable), u(s.atStop),
            u(s.busy), u(s.noFile), u(s.other), u(s.pioReads));
}

bool Naomi::InstallFiles() {
    if (files.installed) {
        return true;
    }
    files.installTried = true;
    if (files.config.empty() || getenv("NAOMICOMP_FILES_REGISTERS")) {
        files.registers = getenv("NAOMICOMP_FILES_REGISTERS") != nullptr;
        return false;
    }
    files.routines.clear();
    for (const char *key : {"files_dma", "files_dma_m1", "files_pio"}) {
        FileReads::Routine r;
        if (!ParseKey(files.config, key, r.address, r.bytes, r.crc)) {
            continue;
        }
        const uint8_t *code = ram.data() + (r.address & (SH4::kRamSize - 1));
        if (static_cast<uint32_t>(crc32(0, code, r.bytes)) != r.crc) {
            continue; // (not the game's code yet, or another build: the register path)
        }
        r.m1 = std::strcmp(key, "files_dma_m1") == 0;
        r.pio = std::strcmp(key, "files_pio") == 0;
        const Shape &shape = r.pio ? kPio : r.m1 ? kM1 : kPlain;
        if (r.bytes < shape.boardWord + 4 || r.bytes < shape.highBits + 4) {
            continue;
        }
        r.code.assign(code, code + r.bytes);
        files.routines.push_back(std::move(r));
    }
    if (files.routines.empty()) {
        return false;
    }
    // The M1 board's compressed files, decoded now from the game's file table (offset, size pairs; bit 31 of the
    // offset marks a compressed file; ended by 0xFFFFFFFF)
    uint32_t table = 0, tableBytes = 0, tableCrc = 0;
    if (cart.kind == Cartridge::Kind::M1 && ParseKey(files.config, "files_table", table, tableBytes, tableCrc) &&
        static_cast<uint32_t>(crc32(0, ram.data() + (table & (SH4::kRamSize - 1)), tableBytes)) == tableCrc) {
        std::vector<uint8_t> chunk(0x4000);
        for (uint32_t at = 0; at + 8 <= tableBytes; at += 8) {
            const uint32_t offset = cpu.Read32(table + at);
            if (offset == 0xFFFFFFFFu) {
                break;
            }
            const uint32_t from = offset & 0x1FFFFFFFu;
            if (!(offset & 0x80000000u) || files.decoded.count(from) || from >= cart.rom.size()) {
                continue;
            }
            M1Decoder decoder;
            decoder.Start(cart.rom, from, cart.m1Key);
            std::vector<uint8_t> &out = files.decoded[from];
            while (!decoder.Ended() && out.size() < 0x1000000) {
                decoder.Read(chunk.data(), static_cast<uint32_t>(chunk.size()));
                out.insert(out.end(), chunk.begin(), chunk.end());
            }
            out.resize(static_cast<size_t>(decoder.produced < out.size() ? decoder.produced : out.size()));
        }
    }
    files.shadow = getenv("NAOMICOMP_FILES_SHADOW") != nullptr;
    for (const FileReads::Routine &r : files.routines) {
        cpu.SetNativeCall(r.address, FileRead, this);
        if (files.shadow && !r.pio) {
            cpu.SetNativeCall(r.address + (r.m1 ? kM1 : kPlain).wait, FileReadEnd, this);
        }
    }
    files.installed = true;
    if (getenv("NAOMICOMP_FILES_STATS") || files.shadow) {
        size_t bytes = 0;
        for (const auto &[from, data] : files.decoded) {
            bytes += data.size();
        }
        fprintf(stderr, "files: %zu cart read routines in C++; %zu M1 files decoded at load (%zu bytes)\n", files.routines.size(),
                files.decoded.size(), bytes);
    }
    return true;
}

// What the routine leaves when it hands back, worked out from the registers at its start; false where the C++ does not
// stand in (the routine's empty path, a DMA still running, a hand-back past the point where the CPU stops to take an
// event or interrupt, a destination other than RAM or sound RAM, a compressed file not decoded at load)
bool Naomi::PlanFileRead(const FileReads::Routine &routine, FileReads::Expected &e) {
    SH4 &c = cpu;
    e.pio = routine.pio;
    if (routine.pio) {
        const uint32_t r4 = c.R[4], r5 = c.R[5], n = c.R[6] >> 1;
        const uint64_t start = c.cycles;
        // (blocks at +00, +26 (the loop's test), +20 (the loop, which goes round itself while the CPU need not stop), the
        // return; the last must start before the CPU's stop)
        const uint64_t lastBlock = start + 19 + 6ull * n;
        if (lastBlock >= c.blockStop || c.interruptReady) {
            files.stats.atStop++;
            return false;
        }
        if (!SH4::IsRam(r5) || !SH4::IsRam(r5 + 2 * n) || n > 0x100000) {
            files.stats.other++;
            return false;
        }
        const uint32_t board = c.Read32(c.Read32(routine.address + kPio.boardWord));
        const uint32_t high = (r4 >> 16) | board | c.Read32(routine.address + kPio.highBits);
        e.routine = routine.address;
        e.romOffset = (static_cast<uint32_t>(static_cast<uint16_t>(high)) << 16) | static_cast<uint16_t>(r4);
        if (Ciphered(e.romOffset)) { // (an M4 board's deciphered reads: the board's own path has them)
            files.stats.other++;
            return false;
        }
        e.destination = r5;
        e.data.resize(2 * n);
        uint32_t at = e.romOffset;
        uint32_t last = 0;
        for (uint32_t i = 0; i < n; i++) {
            uint32_t a = at & 0x1FFFFFFFu;
            if (cart.kind == Cartridge::Kind::Dimm && !cart.rom.empty()) {
                a &= static_cast<uint32_t>(cart.rom.size() - 1);
            }
            const uint16_t v = a + 1 < cart.rom.size() ? static_cast<uint16_t>(cart.rom[a] | (cart.rom[a + 1] << 8)) : 0xFFFF;
            e.data[2 * i] = static_cast<uint8_t>(v);
            e.data[2 * i + 1] = static_cast<uint8_t>(v >> 8);
            last = v;
            if (e.romOffset & 0x80000000u) {
                at += 2;
            }
        }
        e.pioAddress = at;
        for (int i = 0; i < 16; i++) {
            e.regs[i] = c.R[i];
        }
        e.regs[0] = board;
        e.regs[1] = 0xFFFF0000u;
        e.regs[2] = n ? last : c.Read32(routine.address + kPio.highBits);
        e.regs[3] = 0xA05F7000u;
        e.regs[4] = 0xA05F7008u;
        e.regs[5] = r5 + 2 * n;
        e.regs[6] = 0xFFFFFFFFu;
        e.t = true;
        e.stackWords = 0;
        e.endPc = c.PR;
        e.cycles = start + 23 + 6ull * n;
        return true;
    }
    const Shape &shape = routine.m1 ? kM1 : kPlain;
    const uint32_t r4 = c.R[4], r5 = c.R[5], r6 = c.R[6], r7 = c.R[7], r14 = c.R[14], r15 = c.R[15];
    if (!r6) {
        files.stats.other++;
        return false;
    }
    if (SB(kGdst) & 1) {
        files.stats.busy++;
        return false;
    }
    const bool sync = r7 == 0;
    const uint64_t start = c.cycles;
    // (the blocks the routine runs as: +00 (5 cycles), +0A (5), +14 (setup, then 1 more to the sync path's block or 2
    // to the return), the sync path's last block (5) or the return (4); each must start before the CPU's stop)
    const uint64_t write = start + 10 + shape.setup + (sync ? 1 : 0);
    const uint64_t lastBlock = start + 10 + shape.setup + (sync ? 1 : 2);
    if (lastBlock >= c.blockStop || c.interruptReady) {
        files.stats.atStop++;
        return false;
    }
    if (!SH4::IsRam(r15 - 8)) {
        files.stats.other++;
        return false;
    }
    const uint32_t board = c.Read32(c.Read32(routine.address + shape.boardWord));
    const uint32_t aligned = r4 & 0xFFFFFFE0u;
    uint32_t high = (aligned >> 16) | board | c.Read32(routine.address + shape.highBits);
    if (routine.m1) {
        high &= static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(c.Read16(routine.address + shape.maskLiteral))));
    }
    e.routine = routine.address;
    e.romOffset = static_cast<uint32_t>(static_cast<uint16_t>(board)) << 16;
    e.pioAddress = e.romOffset;
    e.dmaCount = static_cast<uint16_t>(r6 >> 5);
    e.dmaOffset = (static_cast<uint32_t>(static_cast<uint16_t>(high)) << 16) | static_cast<uint16_t>(aligned);
    e.gdstar = r5;
    e.gdlen = r6;
    e.gddir = 1;
    e.gden = 1;
    e.gdst = 1;
    const uint32_t from = e.dmaOffset & 0x1FFFFFFFu;
    const uint32_t length = (r6 + 31) & ~31u;
    const uint32_t area = (r5 & 0x1FFFFFFFu) >> 26, low = r5 & 0x03FFFFFFu;
    if (area != 3 && !(area == 0 && low >= 0x00800000u && low < 0x01000000u && (low & 0x7FFFFF) + length <= 0x800000u)) {
        files.stats.other++;
        return false;
    }
    e.destination = r5;
    e.data.resize(length);
    e.dmaReady = true;
    if (cart.kind == Cartridge::Kind::M1 && !(e.dmaOffset & 0x20000000u)) {
        const auto it = files.decoded.find(from);
        if (it == files.decoded.end()) {
            files.stats.noFile++;
            return false;
        }
        const size_t have = std::min<size_t>(length, it->second.size());
        std::memcpy(e.data.data(), it->second.data(), have);
        std::memset(e.data.data() + have, 0, length - have);
        e.dmaCursor = m_dmaCursor;
    } else {
        const uint32_t ciphered = Ciphered(e.romOffset) ? kM4Ciphered : 0;
        if (ciphered) {
            cart.m4.Read(cart.rom, from & ~1u, 0, e.data.data(), length);
        } else {
            ReadCart(from, e.data.data(), length);
        }
        e.dmaCursor = (from + ((e.dmaOffset & 0x80000000u) ? length : 0)) | ciphered;
    }
    e.eventAt = write + length / 4 + 1000;
    // The CPU's registers at the hand-back
    for (int i = 0; i < 16; i++) {
        e.regs[i] = c.R[i];
    }
    e.regs[0] = 0xFFFF0000u;
    e.regs[1] = kGddir | 0xA0000000u;
    e.regs[4] = 1;
    e.regs[routine.m1 ? 2 : 3] = kGdlen | 0xA0000000u;
    e.regs[routine.m1 ? 3 : 2] = kGden | 0xA0000000u;
    e.t = false;
    e.stackAt = r15 - 4;
    e.stack[0] = r14;
    e.stackWords = 1;
    if (sync) {
        e.regs[3] = 1; // (SB_GDST as the wait first reads it)
        e.regs[14] = kGdst | 0xA0000000u;
        e.regs[15] = r15 - 8;
        e.stack[1] = 1;
        e.stackWords = 2;
        e.endPc = routine.address + shape.wait;
    } else {
        e.endPc = c.PR;
    }
    e.cycles = start + 16 + shape.setup;
    return true;
}

void Naomi::ApplyFileRead(const FileReads::Expected &e) {
    SH4 &c = cpu;
    if (e.pio) {
        m_romOffset = e.romOffset;
        m_pioAddress = e.pioAddress;
        for (size_t i = 0; i + 1 < e.data.size(); i += 2) {
            c.Write16(e.destination + static_cast<uint32_t>(i), static_cast<uint16_t>(e.data[i] | (e.data[i + 1] << 8)));
        }
        for (int i = 0; i < 16; i++) {
            c.R[i] = e.regs[i];
        }
        c.T = e.t ? 1 : 0;
        c.PC = e.endPc;
        c.cycles = e.cycles - 4;
        return;
    }
    c.Write32(e.stackAt, e.stack[0]);
    if (e.stackWords > 1) {
        c.Write32(e.stackAt - 4, e.stack[1]);
    }
    m_romOffset = e.romOffset;
    m_pioAddress = e.pioAddress;
    m_dmaCount = e.dmaCount;
    m_dmaOffset = e.dmaOffset;
    m_dmaReady = e.dmaReady;
    m_dmaCursor = e.dmaCursor;
    SB(kGdstar) = e.gdstar;
    SB(kGdlen) = e.gdlen;
    SB(kGddir) = e.gddir;
    SB(kGden) = e.gden;
    SB(kGdst) = e.gdst;
    static const bool trace = getenv("NAOMICOMP_TRACE_CART");
    if (trace) {
        fprintf(stderr, "cart: f%llu DMA %08X -> %08X, %X bytes (pc %08X pr %08X) [C++]\n", static_cast<unsigned long long>(frame), e.dmaOffset,
                e.destination, static_cast<uint32_t>(e.data.size()), e.routine, c.PR);
    }
    G1Store(e.destination, e.data.data(), static_cast<uint32_t>(e.data.size()));
    m_events.push_back({e.eventAt, kG1Done});
    for (int i = 0; i < 16; i++) {
        c.R[i] = e.regs[i];
    }
    c.T = e.t ? 1 : 0;
    c.PC = e.endPc;
    c.cycles = e.cycles - 4; // (RunNativeCall counts 4)
}

bool Naomi::FileRead(SH4 &cpu, void *self) {
    Naomi &n = *static_cast<Naomi *>(self);
    if (cpu.mode != SH4::Mode::Native || cpu.boardTime) {
        return false; // (the reference modes run the game's code, and so does the board's time: what it costs depends on
                      // the caches)
    }
    const uint32_t pc = cpu.PC & 0x1FFFFFFFu;
    const FileReads::Routine *routine = nullptr;
    for (const FileReads::Routine &r : n.files.routines) {
        if ((r.address & 0x1FFFFFFFu) == pc) {
            routine = &r;
        }
    }
    if (!routine || std::memcmp(n.ram.data() + (pc & (SH4::kRamSize - 1)), routine->code.data(), routine->code.size()) != 0) {
        return false;
    }
    FileReads::Expected &e = n.files.expected;
    e.pending = false;
    if (!n.PlanFileRead(*routine, e)) {
        n.files.stats.guest++;
        if (n.files.shadow) {
            n.files.stats.uncheckable++;
        }
        return false;
    }
    if (n.files.shadow) {
        // (the register path runs; what it leaves is compared where it hands back, if the CPU goes straight on there)
        n.files.stats.guest++;
        if (e.cycles >= cpu.blockStop) {
            n.files.stats.atStop++;
            n.files.stats.uncheckable++;
            return false;
        }
        if (!cpu.HasNativeCall(e.endPc)) {
            cpu.SetNativeCall(e.endPc, FileReadEnd, self);
        }
        e.pending = true;
        return false;
    }
    n.files.stats.native++;
    n.files.stats.nativeBytes += e.data.size();
    if (e.pio) {
        n.files.stats.nativePio++;
    } else if (n.cart.kind == Cartridge::Kind::M1 && !(e.dmaOffset & 0x20000000u)) {
        n.files.stats.nativeCompressed++;
    }
    n.ApplyFileRead(e);
    return true;
}

bool Naomi::FileReadEnd(SH4 &cpu, void *self) {
    Naomi &n = *static_cast<Naomi *>(self);
    if (n.files.expected.pending && (cpu.PC & 0x1FFFFFFFu) == (n.files.expected.endPc & 0x1FFFFFFFu)) {
        n.CheckFileRead();
    }
    return false;
}

void Naomi::CheckFileRead() {
    FileReads::Expected &e = files.expected;
    e.pending = false;
    files.stats.compared++;
    unsigned differences = 0;
    auto differ = [&](const char *what, uint64_t board, uint64_t native) {
        if (board != native) {
            differences++;
            FileReport("read at %08X (DMA %08X -> %08X): %s register path %llX, C++ %llX", e.routine, e.dmaOffset, e.destination, what,
                       static_cast<unsigned long long>(board), static_cast<unsigned long long>(native));
        }
    };
    differ("cycles", cpu.cycles, e.cycles);
    for (int i = 0; i < 16; i++) {
        char name[8];
        snprintf(name, sizeof(name), "r%d", i);
        differ(name, cpu.R[i], e.regs[i]);
    }
    differ("T", cpu.T, e.t ? 1 : 0);
    if (e.pio) {
        differ("ROM_OFFSET", m_romOffset, e.romOffset);
        differ("PIO address", m_pioAddress, e.pioAddress);
        for (size_t i = 0; i + 1 < e.data.size(); i += 2) {
            const uint16_t want = static_cast<uint16_t>(e.data[i] | (e.data[i + 1] << 8));
            if (cpu.Read16(e.destination + static_cast<uint32_t>(i)) != want) {
                differ("data (first differing halfword's offset)", i, e.data.size());
                break;
            }
        }
        if (differences) {
            files.stats.differ++;
        }
        return;
    }
    differ("stack", cpu.Read32(e.stackAt), e.stack[0]);
    if (e.stackWords > 1) {
        differ("stack-4", cpu.Read32(e.stackAt - 4), e.stack[1]);
    }
    differ("ROM_OFFSET", m_romOffset, e.romOffset);
    differ("PIO address", m_pioAddress, e.pioAddress);
    differ("DMA_COUNT", m_dmaCount, e.dmaCount);
    differ("DMA_OFFSET", m_dmaOffset, e.dmaOffset);
    differ("DMA ready", m_dmaReady, e.dmaReady);
    if (!(cart.kind == Cartridge::Kind::M1 && !(e.dmaOffset & 0x20000000u))) {
        differ("DMA cursor", m_dmaCursor, e.dmaCursor);
    }
    differ("SB_GDSTAR", SB(kGdstar), e.gdstar);
    differ("SB_GDLEN", SB(kGdlen), e.gdlen);
    differ("SB_GDDIR", SB(kGddir), e.gddir);
    differ("SB_GDEN", SB(kGden), e.gden);
    differ("SB_GDST", SB(kGdst), e.gdst);
    uint64_t eventAt = 0;
    for (const Event &ev : m_events) {
        if (ev.kind == kG1Done) {
            eventAt = ev.at;
        }
    }
    differ("completion", eventAt, e.eventAt);
    // The destination's bytes
    const uint32_t a = e.destination & 0x1FFFFFFFu;
    const uint8_t *now = (a >> 26) == 3 ? RamAt(a) : &soundRam[a & 0x7FFFFF];
    if (std::memcmp(now, e.data.data(), e.data.size()) != 0) {
        size_t first = 0;
        while (first < e.data.size() && now[first] == e.data[first]) {
            first++;
        }
        differ("data (first differing byte's offset)", first, e.data.size());
    }
    if (differences) {
        files.stats.differ++;
    }
}

} // namespace naomicomp
