// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "cabinet.h"
#include "../../cpus/ops.h"
#include "native.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <sstream>

namespace mare::kaneko {

bool Cabinet::Translated() {
    return kMainProgram && kSubProgram && kSoundProgram && kMcs51Program.count;
}

bool Cabinet::Load(const std::string &where, const GameConfig &config, std::string &error) {
    auto roms = std::make_shared<Roms>();
    if (!LoadRoms(config, where, *roms, error)) {
        return false;
    }
    if (const auto at = config.find("credits"); at != config.end()) {
        unsigned address = 0;
        int cost = 1;
        if (sscanf(at->second.c_str(), "%x %d", &address, &cost) < 1 || !Machine::IsRam(address)) {
            error = "game.cfg: credits is an address in RAM, in hex, and what a start costs";
            return false;
        }
        m_credits = address;
        m_startCosts = cost;
    }
    m = std::make_unique<Machine>(std::move(roms));
    if (const auto at = config.find("music_parts"); at != config.end()) {
        std::istringstream numbers(at->second);
        for (int32_t n; numbers >> n;) {
            m->musicParts.push_back(n);
        }
    }
    m->onInputs = [this] {
        if (onInputRead) {
            onInputRead(onInputReadContext);
            SetControls();
        }
    };
    return true;
}

void Cabinet::SetControls() {
    for (int i = 0; i < 2; i++) { // (up, down, left, right, buttons 1 and 2: in the order the front end has them)
        m->inputs.player[i] = static_cast<uint8_t>(~(inputs[i] & 0x3F));
    }
    const uint32_t switches = m_free.Switches(system);
    uint8_t pressed = 0;
    const std::pair<uint32_t, uint8_t> wires[] = {{kSysStart1, 1}, {kSysStart2, 2}, {kSysCoin1, 4}, {kSysCoin2, 8}, {kSysService, 0x40}};
    for (const auto &[bits, wire] : wires) {
        if (switches & bits) {
            pressed |= wire;
        }
    }
    m->inputs.system = static_cast<uint8_t>(~pressed);
    m->inputs.switches[0] = static_cast<uint8_t>(m_switches[0] & (switches & kSysTest ? ~4 : ~0)); // (the test mode's switch)
    m->inputs.switches[1] = m_switches[1];
}

void Cabinet::RunFrame() {
    SetControls();
    m->chip.out.clear();
    m->RunFrame();
    m_drawn = false; // (made when it is asked for)
    frame++;
    m_free.Step(system, freePlay && m_credits, static_cast<int>(Read(m_credits, 1)), m_startCosts);
    for (const int16_t s : m->chip.out) {
        soundOut.insert(soundOut.end(), {s, s});
    }
}

void Cabinet::Picture(uint32_t *out) {
    if (!m_drawn) {
        m->DrawPicture();
        m_drawn = true;
    }
    std::copy(m->picture.begin(), m->picture.end(), out);
}

void Cabinet::Serialize(Archive &ar) {
    m->Serialize(ar);
    ar.Pod(m_free);
    ar.Pod(frame);
    for (uint8_t &row : m_switches) {
        ar.Pod(row);
    }
    m_drawn &= ar.Saving();
}

void Cabinet::Save(std::vector<uint8_t> &into) {
    into.clear();
    Archive ar(into, true);
    Serialize(ar);
}

void Cabinet::Load(std::vector<uint8_t> &from) {
    Archive ar(from, false);
    Serialize(ar);
}

uint64_t Cabinet::StateHashPart(uint32_t part, uint32_t parts) const {
    uint64_t h = 0xCBF29CE484222325;
    const auto take = [&h](uint64_t v) { h = (h ^ v) * 0x100000001B3; };
    const auto memory = [&](const uint8_t *p, size_t bytes) {
        const size_t words = bytes / 8;
        for (size_t i = words * part / parts; i < words * (part + 1) / parts; i++) {
            uint64_t v;
            memcpy(&v, p + i * 8, 8);
            take(v);
        }
    };
    for (const auto &[bytes, size] : RamParts()) {
        memory(bytes, size);
    }
    memory(m->soundRam, sizeof m->soundRam);
    if (part == 0) {
        for (const Z80 *cpu : {&m->mainCpu, &m->subCpu, &m->soundCpu}) {
            for (const uint32_t v : {cpu->BC(), cpu->DE(), cpu->HL(), cpu->AF(), cpu->ix, cpu->iy, cpu->sp, cpu->pc}) {
                take(v);
            }
            take(cpu->cycles);
        }
        take(m->mermaid.Pc());
        take(m->mermaid.cycles);
    }
    return h;
}

} // namespace mare::kaneko
