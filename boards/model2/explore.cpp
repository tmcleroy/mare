// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "explore.h"

#include "../../cpus/ops.h"

#include <cstdio>

namespace mare::model2 {
namespace {
constexpr uint32_t kRom = 0x80000; // (what the program ROMs fill)
}

Explorer::Explorer(Machine &machine)
    : m_machine(machine) {
    machine.cpu.watcher = this;
    machine.cpu.watch = [](void *self, I960 &c, uint32_t, uint32_t) {
        Explorer &e = *static_cast<Explorer *>(self);
        if (c.ip < kRom) {
            e.m_ran[c.ip >> 2] = 1;
        } else {
            e.m_elsewhere[c.ip >> 12]++;
        }
    };
}

void Explorer::Follow() {
    std::vector<uint32_t> open;
    for (uint32_t i = 0; i < m_ran.size(); i++) {
        if (m_ran[i]) {
            open.push_back(i * 4);
        }
    }
    I960 &c = m_machine.cpu;
    while (!open.empty()) {
        uint32_t at = open.back();
        open.pop_back();
        while (at < kRom && !(at & 3) && m_code.insert(at).second) {
            const uint32_t op = c.Fetch(at), kind = op >> 24, extra = I960::HasExtra(op) ? c.Fetch(at + 4) : 0, next = at + (I960::HasExtra(op) ? 8 : 4);
            const bool known = (kind >= 0x08 && kind <= 0x0B) || (kind >= 0x10 && kind < 0x28) || (kind >= 0x30 && kind < 0x40) || (kind >= 0x58 && kind < 0x80) || (kind >= 0x80 && kind < 0xD0);
            if (!known) {
                m_code.erase(at);
                break;
            }
            const uint32_t far = at + static_cast<uint32_t>(static_cast<int32_t>(op << 8) >> 8), near = at + static_cast<uint32_t>(static_cast<int32_t>(op << 19) >> 19);
            if (kind == 0x08 || kind == 0x09 || kind == 0x0B || (kind >= 0x10 && kind < 0x18)) {
                open.push_back(far & ~3u);
            } else if (kind >= 0x30 && kind < 0x40) {
                open.push_back(near & ~3u);
            } else if (kind >= 0x84 && kind <= 0x86) {
                const uint32_t mode = op >> 10 & 15;
                if (!(op & 0x1000)) {
                    if (!(op & 0x2000)) {
                        open.push_back(op & 0x1FFC);
                    }
                } else if (mode == 12) {
                    open.push_back(extra);
                } else if (mode == 5) {
                    open.push_back(extra + next);
                }
            }
            if (kind == 0x08 || kind == 0x0A || kind == 0x84) {
                break;
            }
            at = next;
        }
    }
}

bool Explorer::Write(const std::string &prefix) {
    Follow();
    FILE *f = fopen((prefix + ".i960").c_str(), "w");
    if (!f) {
        return false;
    }
    size_t ran = 0;
    for (const uint32_t at : m_code) {
        const uint32_t op = m_machine.cpu.Fetch(at);
        fprintf(f, "%x %x %x\n", at, op, I960::HasExtra(op) ? m_machine.cpu.Fetch(at + 4) : 0);
        ran += m_ran[at >> 2];
    }
    fclose(f);
    printf("%zu instructions of the i960 ran, %zu found from them\n", ran, m_code.size() - ran);
    for (const auto &[page, n] : m_elsewhere) {
        printf("the i960 ran %llu instructions at %05X000, not ROM\n", static_cast<unsigned long long>(n), page);
    }
    f = fopen((prefix + ".tgp").c_str(), "w");
    if (!f) {
        return false;
    }
    uint32_t end = 0x1000;
    while (end && !m_machine.tgp.program[end - 1]) {
        end--;
    }
    for (uint32_t i = 0; i < end; i++) {
        fprintf(f, "%x\n", m_machine.tgp.program[i]);
    }
    fclose(f);
    return m68kFound.Write((prefix + ".m68k").c_str(), "m68k", [](uint32_t at) { return at >= 0x600000 && at < 0x680000; });
}
} // namespace mare::model2
