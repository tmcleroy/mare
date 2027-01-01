// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Waiting, passed over. A program with nothing to do goes round a few instructions until an interrupt changes a word they
// read, for half of the time and more in most games. Such a loop is learnt as it runs: the whole state at its branch back
// (the registers, and how far every time is from now), all that a round reads, and how long one takes. Whenever the CPU is
// at that branch in that state, and what the loop reads is as it was, what comes next is known: whole rounds are passed over
// by moving the clock, up to the last that ends before the board next does something. What is left is, to the clock, what
// running them would have left.
//
// While DMA has the bus, no two rounds take the same. What a round does is still known, so only its times are worked out: when it
// asks for the bus and which load it waits for (Round).
//
// A chip's register may be among what a round reads, if the board says that reading it changes nothing and until when it stays as
// it is (Steady): the graphics chip's status, which games ask for an odd line.
//
// The RAM's refresh falls somewhere else in a round each time, and the rounds it falls in are longer. How much longer is kept
// for each place, timed the first time it is met.
#include "r3000.h"

#include <algorithm>

namespace mare {
namespace {
inline uint32_t Physical(uint32_t address) {
    return address < 0xC0000000 ? address & 0x1FFFFFFF : address;
}
inline uint32_t Signed(uint32_t half) {
    return static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(half)));
}
inline uint32_t Word(const uint8_t *from) {
    uint32_t v;
    memcpy(&v, from, 4);
    return v;
}
} // namespace

// Sony's library waits for the vertical blank with a count of its own beside the word it looks at, to give up by:
//   again: lw v0, n(sp); nop; addiu v0, -1; sw v0, n(sp); lw v0, n(sp); nop; bne v0, v1, on; nop; (giving up)
//   on:    lui v0; lw v0, word(v0); nop; slt v0, v0, a0; bnez v0, again; nop
// Where that count is, + 1, if the branch just taken is that one; 0 if not
uint32_t R3000::CountsDown() const {
    const uint32_t top = Physical(next), end = Physical(m_current);
    if (end - top > 96 || end >= ramWindow || (top | end) & 3) {
        return 0;
    }
    auto word = [&](uint32_t at) {
        uint32_t v;
        memcpy(&v, ram + (at & ramMask), 4);
        return v;
    };
    if (word(top + 8) != 0x2442FFFF || word(end - 4) != 0x0044102A || word(end) >> 16 != 0x1440) {
        return 0;
    }
    const uint32_t n = word(top) & 0xFFFF, give = word(top + 24), on = top + 28 + ((give & 0xFFFF) << 2);
    if (word(top) != (0x8FA20000 | n) || word(top + 4) || word(top + 12) != (0xAFA20000 | n) || word(top + 16) != (0x8FA20000 | n) || word(top + 20) ||
        give >> 16 != 0x1443 || word(top + 28) || on != end - 16 || word(on) >> 16 != 0x3C02 || word(on + 4) >> 16 != 0x8C42 || word(on + 8) || word(end + 4)) {
        return 0;
    }
    const uint32_t count = Physical(r[29] + Signed(n));
    const uint32_t looked = Physical((word(on) << 16) + Signed(word(on + 4)));
    const uint8_t *const counted = const_cast<R3000 *>(this)->Memory(count);
    if ((count | looked) & 3 || !counted || counted == const_cast<R3000 *>(this)->Memory(looked) || r[3] != 0xFFFFFFFF) {
        return 0;
    }
    return count + 1;
}

// Whether the CPU is at the loop's branch, with all but the times as when it was learnt
bool R3000::At(const Loop &loop) {
    if (memcmp(r, loop.r, sizeof r) || hi != loop.hi || lo != loop.lo || status != loop.status || cacheControl != loop.cacheControl ||
        m_load.reg != loop.pendingReg || m_load.value != loop.pendingValue || ((cause & status & 0xFF00) && (status & 1))) {
        return false;
    }
    for (int i = 0; i < loop.codes; i++) {
        const uint32_t address = loop.codeAt[i], line = m_line[address >> 4 & 0xFF];
        if ((line & ~0xFu) != (address & ~0xFu) || !(line >> (address >> 2 & 3) & 1) || Word(ram + (address & ramMask)) != loop.code[i]) {
            return false;
        }
    }
    m_steady = INT64_MAX;
    for (int i = 0; i < loop.reads; i++) {
        const uint8_t *const word = Memory(loop.readAt[i]);
        uint32_t value = 0;
        if (word) {
            value = Word(word);
        } else if (int64_t end = INT64_MAX; m_bus.Steady(loop.readAt[i], value, end)) {
            m_steady = std::min(m_steady, end);
        } else {
            return false;
        }
        if (value != loop.read[i]) {
            return false;
        }
    }
    return !loop.counter || loop.counter == CountsDown();
}

// And every time as far from now as it was then, so that its rounds take what they did
bool R3000::InStep(const Loop &loop) {
    if (!loop.takes || m_page != loop.page || m_loadReg != loop.loadReg || m_loadAge != loop.loadAge || m_loadChained != loop.loadChained ||
        m_busRam != loop.busRam || m_refreshPeriod != loop.period || m_taken.end > clock - kLongPast) {
        return false;
    }
    int64_t *at[kTimes];
    Times(at);
    for (int i = 0; i < kTimes; i++) {
        // (the four stores': one that is over holds up nothing, whenever it was)
        const bool stores = i >= kStores && i < kStores + 4;
        if (stores ? std::max<int64_t>(*at[i] - clock, -1) != std::max<int64_t>(loop.times[i], -1)
                   : loop.moves >> i & 1 ? *at[i] - clock != loop.times[i]
                                         : *at[i] > clock - kLongPast) {
            return false;
        }
    }
    return true;
}

// A branch back has just been taken
void R3000::LoopedBack() {
#ifdef R3000_NO_WAITING // (to compare with: every round is run)
    return;
#endif
    Loop &loop = m_loops[(pc >> 2 ^ pc >> 6) % kLoops];
    if (loop.pc == pc && At(loop)) {
        if (!loop.takes && m_taken.end <= clock - kLongPast) {
            Learn(); // (it was learnt while DMA had the bus: now for what a round takes without)
        } else {
            Wait(loop);
        }
        return;
    }
    // (twice in a row with the same registers: perhaps one that waits)
    if (pc != m_lastBack) {
        m_lastBack = pc;
        m_lastR[0] = 1; // (r0 is 0: no registers yet)
    } else if (memcmp(r, m_lastR, sizeof r)) {
        memcpy(m_lastR, r, sizeof r);
    } else {
        auto &idle = m_idle[(pc >> 2 ^ pc >> 6) % kLoops];
        const uint32_t back = pc;
        if (idle.pc == back && idle.rest > 0) {
            idle.rest--;
        } else if (!Learn()) {
            idle.pc = back;
            idle.rest = kLoopRest;
        }
    }
}

void R3000::Wait(Loop &loop) {
    do {
        if (InStep(loop)) {
            Pass(loop);
        }
    } while (Round(loop));
}

// One round's times, and no more than its times. False, with nothing changed, if it does not end before the board has something to do
bool R3000::Round(const Loop &loop) {
    if (loop.chips) {
        return false; // (its times are not worked out: it is run)
    }
    uint8_t *const counter = loop.counter ? Memory(loop.counter - 1) : nullptr;
    uint32_t count = counter ? Word(counter) : 0;
    if (counter && static_cast<int32_t>(count) < 0x100) {
        return false;
    }
    int64_t *at[kTimes], before[kTimes];
    Times(at);
    for (int i = 0; i < kTimes; i++) {
        before[i] = *at[i];
    }
    const int64_t refresh = m_refresh;
    const uint32_t page = m_page;
    const bool chained = m_loadChained, busRam = m_busRam;
    int64_t now = clock;
    int waits = m_loadReg, age = m_loadAge;
    for (int i = 0; i < loop.codes;) {
        const Loop::Beat &beat = loop.beats[i];
        if (!waits && beat.plain) {
            now += beat.plain;
            i += beat.plain;
            continue;
        }
        if (waits) {
            WaitFor(now, waits, age, beat.rs, beat.rt, beat.reads);
        }
        now++;
        i++;
        switch (beat.kind) {
        case Loop::Beat::kPlain:
            if (waits && waits == beat.sets) {
                waits = 0;
            }
            break;
        case Loop::Beat::kLoad:
            RamLoad(now, waits, age, beat.rt, beat.to);
            [[fallthrough]];
        case Loop::Beat::kLoadScratch:
            waits = beat.rt;
            break;
        case Loop::Beat::kStore:
            RamStore(now, waits, beat.to);
            break;
        }
    }
    if (now >= until) {
        for (int i = 0; i < kTimes; i++) {
            *at[i] = before[i];
        }
        m_refresh = refresh;
        m_page = page;
        m_loadChained = chained;
        m_busRam = busRam;
        return false;
    }
    clock = now;
    m_loadReg = waits;
    m_loadAge = age;
    if (counter) {
        count--;
        memcpy(counter, &count, 4);
    }
    return true;
}

void R3000::Pass(Loop &loop) {
    int64_t *at[kTimes];
    Times(at);
    uint8_t *const counter = loop.counter ? Memory(loop.counter - 1) : nullptr;
    uint32_t count = counter ? Word(counter) : 0;
    if (m_timing.loop == &loop && m_refresh == m_timing.refresh + m_refreshPeriod) { // (the first time back since a refresh)
        const int64_t took = clock - m_timing.clock;
        const uint32_t rounds = m_timing.count - count;
        if (took < 0x10000 && rounds < 256) {
            loop.refreshTakes[m_timing.due] = static_cast<uint16_t>(took);
            loop.refreshRounds[m_timing.due] = static_cast<uint8_t>(rounds);
        }
    }
    m_timing.loop = nullptr;
    const bool usesRam = loop.moves >> (kTimes - 1) & 1;
    const int64_t last = std::min(until, m_steady) - 1; // (the last round must begin before `until`)
    int64_t now = clock, asked = m_ramAsked;
    for (;;) {
        int64_t rounds = (last - now) / loop.takes;
        if (usesRam) { // (and ask nothing of the RAM from its next refresh on)
            rounds = std::min(rounds, (m_refresh - 1 - asked) / loop.takes);
        }
        if (counter) {
            rounds = std::min<int64_t>(rounds, static_cast<int32_t>(count) - 1);
        }
        if (rounds > 0) {
            now += rounds * loop.takes;
            asked += rounds * loop.takes;
            count -= static_cast<uint32_t>(rounds);
        }
        const int64_t due = m_refresh - 1 - asked;
        if (!usesRam || due < 0 || due >= loop.takes || (counter && static_cast<int32_t>(count) < 0x100)) {
            break;
        }
        const int64_t took = loop.refreshTakes[due];
        if (!took) {
            m_timing.loop = &loop;
            m_timing.clock = now;
            m_timing.refresh = m_refresh;
            m_timing.count = count;
            m_timing.due = static_cast<int>(due);
            break;
        }
        if (now + took > last) {
            break;
        }
        now += took;
        asked += took;
        count -= loop.refreshRounds[due];
        m_refresh += m_refreshPeriod;
    }
    if (now == clock) {
        return;
    }
    for (int i = 0; i < kTimes; i++) {
        if (loop.moves >> i & 1) {
            *at[i] += now - clock;
        }
    }
    clock = now;
    if (counter) {
        memcpy(counter, &count, 4);
    }
}

// One round is run with what it does written down; if it is one that waits, it is kept (true)
bool R3000::Learn() {
    Loop loop;
    int64_t *at[kTimes], before[kTimes];
    Times(at);
    for (int i = 0; i < kTimes; i++) {
        before[i] = *at[i];
    }
    loop.pc = pc;
    memcpy(loop.r, r, sizeof r);
    loop.hi = hi;
    loop.lo = lo;
    loop.page = m_page;
    loop.status = status;
    loop.cacheControl = cacheControl;
    loop.loadReg = m_loadReg;
    loop.loadAge = m_loadAge;
    loop.loadChained = m_loadChained;
    loop.busRam = m_busRam;
    loop.pendingReg = m_load.reg;
    loop.pendingValue = m_load.value;
    loop.period = m_refreshPeriod;
    loop.counter = CountsDown();
    const int64_t from = clock, refresh = m_refresh;
    const bool taken = m_taken.end > clock - kLongPast;
    do {
        const uint32_t address = Physical(pc);
        if (clock >= until || loop.codes == kLoopMost || loop.reads == kLoopMost || address >= ramWindow || pc >= 0xA0000000 || (pc & 3)) {
            return false;
        }
        const uint32_t op = Word(ram + (address & ramMask)), group = op >> 26, which = op & 63, to = Physical(r[op >> 21 & 31] + Signed(op));
        Loop::Beat &beat = loop.beats[loop.codes];
        beat.rs = op >> 21 & 31;
        beat.rt = op >> 16 & 31;
        beat.reads = kReads[group];
        loop.codeAt[loop.codes] = address;
        loop.code[loop.codes++] = op;
        if ((group >= 0x10 && group < 0x20) || group == 0x22 || group == 0x26 || group == 0x2A || group == 0x2E || group >= 0x30 ||
            (group == 0 && ((which >= 0x0C && which < 0x20) || which == 0x01 || which == 0x05))) {
            return false; // (the coprocessors, part-words, system calls, multiplying)
        }
        if (group >= 0x20) {
            uint8_t *const word = Memory(to & ~3u);
            if (!word) { // (a chip's: it may be read if that changes nothing, and what is read stays)
                int64_t end = INT64_MAX;
                uint32_t value = 0;
                if (group >= 0x28 || loop.reads == kLoopMost || !m_bus.Steady(to & ~3u, value, end)) {
                    return false;
                }
                loop.chips = true;
                loop.readAt[loop.reads] = to & ~3u;
                loop.read[loop.reads++] = value;
                m_back = false;
                Step();
                continue;
            }
            beat.to = to;
            beat.kind = group < 0x28 ? to < ramWindow ? Loop::Beat::kLoad : Loop::Beat::kLoadScratch : to < ramWindow ? Loop::Beat::kStore : Loop::Beat::kPlain;
            if ((to & ~3u) + 1 != loop.counter) {
                const uint32_t was = Word(word);
                loop.readAt[loop.reads] = to & ~3u;
                loop.read[loop.reads++] = was;
                if (group >= 0x28) { // (a store may only put back what was there)
                    const int size = group == 0x28 ? 1 : group == 0x29 ? 2 : 4;
                    if (memcmp(reinterpret_cast<const uint8_t *>(&was) + (to & 3), &r[op >> 16 & 31], static_cast<size_t>(size))) {
                        return false;
                    }
                }
            }
        } else if (group == 0) {
            beat.sets = which == 8 ? 0 : op >> 11 & 31;
        } else if (group == 3 || (group == 1 && (op >> 17 & 15) == 8)) {
            beat.sets = 31;
        } else if (group >= 8) {
            beat.sets = op >> 16 & 31;
        }
        m_back = false;
        Step();
    } while (!(m_back && pc == loop.pc));
    m_back = false;
    for (int i = loop.codes - 1; i >= 0; i--) {
        if (loop.beats[i].kind == Loop::Beat::kPlain) {
            loop.beats[i].plain = static_cast<uint8_t>(1 + (i + 1 < loop.codes ? loop.beats[i + 1].plain : 0));
        }
    }
    if (!At(loop)) {
        return false;
    }
    if (m_refresh == refresh && !taken && clock - from < kRoundMost) {
        loop.takes = clock - from;
        for (int i = 0; i < kTimes; i++) {
            loop.times[i] = *at[i] - clock;
            if (*at[i] == before[i] + loop.takes) {
                loop.moves |= 1u << i;
            }
        }
        if (!InStep(loop)) {
            loop.takes = 0;
            loop.moves = 0;
        }
    }
    m_loops[(pc >> 2 ^ pc >> 6) % kLoops] = loop;
    return true;
}

} // namespace mare
