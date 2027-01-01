// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "cabinet.h"
#include "../../cpus/i960/native.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <thread>

namespace mare::model2 {

bool Cabinet::Translated() {
    return kI960Program.count != 0;
}


bool Cabinet::Load(const std::string &where, const GameConfig &config, std::string &error) {
    auto roms = std::make_shared<Roms>();
    if (!LoadRoms(config, where, *roms, error)) {
        return false;
    }
    if (const auto at = config.find("credits"); at != config.end()) {
        unsigned address = 0;
        int cost = 1;
        if (sscanf(at->second.c_str(), "%x %d", &address, &cost) < 1 || (address >> 20 != 0x005 && address >> 18 != 0x00200000 >> 18)) {
            error = "game.cfg: credits is an address in RAM, in hex, and what a start costs";
            return false;
        }
        m_credits = address;
        m_startCosts = cost;
    }
    m = std::make_unique<Machine>(std::move(roms));
    m->video.SetThreads(std::clamp(static_cast<int>(std::thread::hardware_concurrency()) / 2, 1, 4));
    m->onInputs = [this] {
        if (onInputRead) {
            onInputRead(onInputReadContext);
            SetControls();
        }
    };
    return true;
}

void Cabinet::SetControls() {
    // A player's port: buttons 1 to 4 (the lowest first), down, up, right, left. A low bit is held
    for (int i = 0; i < 2; i++) {
        const uint32_t bits = inputs[i];
        m->inputs.player[i] = static_cast<uint8_t>(~((bits >> 4 & 0xF) | (bits & kInDown ? 0x10u : 0) | (bits & kInUp ? 0x20u : 0) | (bits & kInRight ? 0x40u : 0) | (bits & kInLeft ? 0x80u : 0)));
    }
    const uint32_t switches = m_free.Switches(system);
    uint8_t pressed = 0;
    const std::pair<uint32_t, uint8_t> wires[] = {{kSysCoin1, 1}, {kSysCoin2, 2}, {kSysTest | kSysTestButton, 4}, {kSysService, 8}, {kSysStart1, 0x10}, {kSysStart2, 0x20}};
    for (const auto &[bits, wire] : wires) {
        if (switches & bits) {
            pressed |= wire;
        }
    }
    m->inputs.system = static_cast<uint8_t>(~pressed);
}

void Cabinet::RunFrame() {
    SetControls();
    m->soundOut.clear();
    m->draw = false; // (made when it is asked for)
    m->musicFrame = frame;
    m->RunFrame();
    m_sharpFrame = m_sharpTaken = UINT64_MAX;
    m_notDrawn = true;
    frame++;
    m->HeardAfterFrame(frame);
    m_keptChanged |= m->eeprom.changed;
    m->eeprom.changed = false;
    if (m_keptBefore.size() != Machine::kBackupUsed || memcmp(m_keptBefore.data(), m->kept.data(), Machine::kBackupUsed)) {
        m_keptChanged |= !m_keptBefore.empty();
        m_keptBefore.assign(m->kept.begin(), m->kept.begin() + Machine::kBackupUsed);
    }
    m_free.Step(system, freePlay && m_credits, static_cast<int>(Read(m_credits, 1)), m_startCosts);
    soundOut.insert(soundOut.end(), m->soundOut.begin(), m->soundOut.end());
}

void Cabinet::SetSharp(int scale, bool onCard) {
    if (std::max(1, scale) != m->video.Sharp() || cardSharp != onCard) {
        cardSharp = onCard;
        m_notDrawn = true;
        sharpPicture.clear();
        m_sharpFrame = UINT64_MAX;
        m->video.SetSharp(scale, onCard);
    }
}

void Cabinet::Picture(uint32_t *out) { Take(out, false); }

int Cabinet::PictureAhead(uint32_t *out, bool) {
    Take(out, true);
    return m->video.testMode ? 0 : Video::kHeld;
}

void Cabinet::Take(uint32_t *out, bool atOnce) {
    if (m_notDrawn || atOnce != m->atOnce) { // (only when asked for: a rollback puts back moments nobody sees)
        m->atOnce = atOnce;
        m->DrawPicture();
        m_sharpFrame = m->frame;
        m_sharpTaken = UINT64_MAX;
        m_notDrawn = false;
    }
    if (sharpWanted) {
        const int scale = m->video.Sharp();
        if (CardList()) {
            sharpNs = m->video.SharpNs();
        }
        if (scale > 1 && m_sharpFrame == m->frame && !m->video.SharpPicture().empty()) {
            if (m_sharpTaken != m_sharpFrame || sharpPicture.empty()) { // (12 MB at 4x: changed hands, not copied)
                std::swap(sharpPicture, m->video.SharpPicture());
                m_sharpTaken = m_sharpFrame;
            }
            sharpWidth = kWidth * scale;
            sharpHeight = kHeight * scale;
            sharpNs = m->video.SharpNs();
        } else {
            sharpPicture.clear();
        }
    }
    std::transform(m->picture.begin(), m->picture.end(), out, [](uint32_t c) { return c | 0xFF000000; });
}

void Cabinet::Serialize(Archive &ar) {
    m->Serialize(ar);
    ar.Pod(m_free);
    ar.Pod(frame);
    if (!ar.AtEnd()) { // (a state from before 2026-12-28 has no lists that wait: its last one is taken for them)
        m->SerializeHeld(ar);
    }
    if (ar.Saving() || !ar.AtEnd()) { // (a custom soundtrack's ask, after all else: older states have none)
        m->SerializeMusic(ar);
    } else {
        m->music = {};
        m->musicVoices = 0;
        m->midiIn = {};
    }
    if (!ar.Saving()) {
        m->HeardAfterLoad(frame);
    }
    m_notDrawn |= !ar.Saving();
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
    const auto memory = [&](const void *p, size_t bytes) {
        const size_t words = bytes / 8;
        for (size_t i = words * part / parts; i < words * (part + 1) / parts; i++) {
            uint64_t v;
            memcpy(&v, static_cast<const uint8_t *>(p) + i * 8, 8);
            take(v);
        }
    };
    memory(m->workRam.data(), m->workRam.size());
    memory(m->bufferRam.data(), m->bufferRam.size() * 4);
    memory(m->soundRam.data(), m->soundRam.size());
    if (part == 0) {
        for (const uint32_t r : m->cpu.r) {
            take(r);
        }
        take(m->cpu.ip);
        take(m->cpu.cycles);
        take(m->tgp.pc);
        take(m->soundCpu.pc);
    }
    return h;
}

} // namespace mare::model2
