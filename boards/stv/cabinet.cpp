// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "cabinet.h"
#include "../../cpus/sh2/native_code.h"

#include "romset.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

namespace mare::stv {

bool Cabinet::Translated() {
    return machine::NativeCode::Any(); // (the two SH-2s' code; the sound 68000's is told apart in the checks)
}


namespace {
    struct PartTime {
        uint64_t &total;
        std::chrono::steady_clock::time_point from = std::chrono::steady_clock::now();
        explicit PartTime(uint64_t &total, uint64_t *count = nullptr)
            : total(total) {
            if (count) {
                ++*count;
            }
        }
        ~PartTime() { total += static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - from).count()); }
    };
} // namespace

bool Cabinet::Load(const std::string &where, const GameConfig &config, std::string &error) {
    Roms roms;
    if (!LoadRoms(config, where, roms, error)) {
        return false;
    }
    if (const auto at = config.find("credits"); at != config.end()) {
        unsigned address = 0;
        int cost = 1;
        if (sscanf(at->second.c_str(), "%x %d", &address, &cost) < 1 || (address >> 20 != 0x60 && address >> 20 != 0x02)) {
            error = "game.cfg: credits is an address in work RAM, in hex, and what a start costs";
            return false;
        }
        m_credits = address;
        m_startCosts = cost;
    }
    if (const auto at = config.find("six_buttons"); at != config.end()) {
        m_sixButtons = at->second == "1";
    }
    if (const auto at = config.find("controls_kept"); at != config.end()) {
        unsigned read = 0, next = 0;
        if (sscanf(at->second.c_str(), "%x %x", &read, &next) != 2 || read >> 20 != 0x60 || next >> 20 != 0x60) {
            error = "game.cfg: controls_kept is two addresses in work RAM, in hex";
            return false;
        }
        m_controlsRead = read;
        m_controlsNext = next;
    }
    uint32_t musicControl = 0; // (sound_driver.h)
    if (const auto at = config.find("music_control"); at != config.end()) {
        if (at->second.size() != 1 || at->second[0] < '0' || at->second[0] > '7') {
            error = "game.cfg: music_control is a sound control, 0 to 7";
            return false;
        }
        musicControl = static_cast<uint32_t>(at->second[0] - '0');
    }
    m_clockStart = 852076800; // (1 January 1997)
    if (playersClock) {
        // (MARE_CLOCK: another, seconds since 1970, for the tests)
        const char *const told = std::getenv("MARE_CLOCK");
        const std::time_t now = std::time(nullptr);
        std::tm here = {};
#ifdef _WIN32
        localtime_s(&here, &now);
        m_clockStart = told ? std::atoll(told) : static_cast<int64_t>(_mkgmtime(&here));
#else
        localtime_r(&now, &here);
        m_clockStart = told ? std::atoll(told) : static_cast<int64_t>(timegm(&here));
#endif
    }
    m = std::make_unique<machine::Machine>();
    m->LoadRom(roms.bios.data(), roms.bios.size());
    m->SetCartridge(roms.cart);
    m->musicControl = musicControl;
    if (roms.cipher) {
        m->SetCipher(*roms.cipher);
    }
    NewEeprom(roms, m->eeprom.bytes);
    m->readClock = [this] { return m_clockStart + static_cast<int64_t>(static_cast<double>(frame) / kFrameRate); };
    m->Video().SetMode(video::Renderer::Mode::Software, [this](uint32_t *pixels, uint32_t w, uint32_t h) {
        if (!noPicture) {
            m_picture.assign(pixels, pixels + static_cast<size_t>(w) * h);
            m_pictureWidth = w;
            m_pictureHeight = h;
        }
    });
    m->onInputs = [this] {
        if (onInputRead) {
            onInputRead(onInputReadContext);
            SetControls();
        }
    };
    m->Reset(true);
    return true;
}

void Cabinet::SetControls() {
    // A player's port: buttons 1 to 4 (the lowest first), down, up, right, left. A low bit is held
    auto stick = [](uint32_t bits) {
        return static_cast<uint8_t>(~((bits >> 4 & 0xF) | (bits & kInDown ? 0x10u : 0) | (bits & kInUp ? 0x20u : 0) | (bits & kInRight ? 0x40u : 0) | (bits & kInLeft ? 0x80u : 0)));
    };
    uint32_t held[2] = {inputs[0], inputs[1]};
    m->inputs.f = 0xFF;
    if (m_sixButtons) { // (the kicks are on port F, both players')
        m->inputs.f = static_cast<uint8_t>(~((held[0] >> 7 & 7) | (held[1] >> 7 & 7) << 4));
        held[0] &= 0x7F;
        held[1] &= 0x7F;
    }
    m->inputs.a = stick(held[0]);
    m->inputs.b = stick(held[1]);
    const uint32_t switches = m_free.Switches(system);
    uint8_t c = 0xFF;
    const std::pair<uint32_t, uint8_t> wires[] = {{kSysCoin1, 1}, {kSysCoin2, 2}, {kSysTest | kSysTestButton, 4}, {kSysService, 8}, {kSysStart1, 0x10}, {kSysStart2, 0x20}};
    for (const auto &[bits, wire] : wires) {
        if (switches & bits) {
            c &= static_cast<uint8_t>(~wire);
        }
    }
    m->inputs.c = c;
}

// Newest controls, for the games of Success: each step of the game works on the second of two places a reading goes through (controls_kept),
// fills that from the first, and only then has the first read anew: so a press waits two steps. Both are given what is held now, before
// the frame; both, as a frame that has two steps to catch up takes the second's from the first. Start, and what else is there, stays as
// it was. Each place is known by the marks before it, so nothing is written before the game has made them.
void Cabinet::FreshControls() {
    if (!controlsWait || !m_controlsRead || Read(m_controlsRead - 2, 2) != 0x0402 || Read(m_controlsNext - 2, 2) != 0x0200) {
        return;
    }
    if (onInputRead) {
        onInputRead(onInputReadContext);
        SetControls();
    }
    for (uint32_t player = 0; player < 2; player++) {
        const uint32_t held = player ? m->inputs.b : m->inputs.a; // (a low bit is held, there as here)
        constexpr std::pair<uint32_t, uint32_t> kBits[] = {{0x80, 0x4000}, {0x40, 0x8000}, {0x20, 0x1000}, {0x10, 0x2000}, {1, 0x0400}, {2, 0x0100}, {4, 0x0200}};
        uint32_t word = 0, all = 0;
        for (const auto &[ours, theirs] : kBits) {
            all |= theirs;
            word |= held & ours ? theirs : 0;
        }
        // (the first has the players' 3 bytes apart, the second 24)
        for (const uint32_t at : {m_controlsRead + 3 * player, m_controlsNext + 24 * player}) {
            Write(at, (Read(at, 2) & ~all) | word, 2);
        }
    }
}

void Cabinet::RunFrame() {
    SetControls();
    FreshControls();
    m->soundOut.clear();
    m->unseen = noPicture;
    const PartTime time(parts.run, &parts.runs);
    m->musicFrame = frame; // (for a custom soundtrack: the frame a song is asked for in)
    m->SetFlat(slowdownOff);
    m->RunFrame();
    frame++;
    m->HeardAfterFrame(frame); // (a custom soundtrack's heard DSP, kept for this frame)
    m->backupChanged |= m->eeprom.changed;
    m->eeprom.changed = false;
    m_free.Step(system, freePlay && m_credits, static_cast<int>(Read(m_credits, 1)), m_startCosts);
    soundOut.insert(soundOut.end(), m->soundOut.begin(), m->soundOut.end());
}

void Cabinet::Picture(uint32_t *out) const {
    const size_t w = m_pictureWidth, h = m_pictureHeight;
    if (w == kWidth && h == kHeight) {
        memcpy(out, m_picture.data(), w * h * 4);
        return;
    }
    for (size_t y = 0; y < kHeight; y++) {
        for (size_t x = 0; x < kWidth; x++) {
            *out++ = w && h ? m_picture[y * h / kHeight * w + x * w / kWidth] : 0xFF000000;
        }
    }
}

void Cabinet::Serialize(Archive &ar) {
    m->Serialize(ar);
    ar.Pod(m_free);
    ar.Pod(frame);
    ar.Pod(m_clockStart);
    // (after all else, so a state from before the custom soundtrack ends here: it has the music as no song asked for)
    if (ar.Saving() || !ar.AtEnd()) {
        ar.Pod(m->music);
        ar.Pod(m->musicVoices);
    } else {
        m->music = {};
        m->musicVoices = 0;
    }
    if (!ar.Saving()) {
        m->HeardAfterLoad(frame); // (the heard DSP as it was at this frame, if kept; not part of the state)
    }
}

void Cabinet::Save(std::vector<uint8_t> &into) {
    const PartTime time(parts.save);
    into.clear();
    Archive ar(into, true);
    Serialize(ar);
}

void Cabinet::Load(std::vector<uint8_t> &from) {
    const PartTime time(parts.load);
    Archive ar(from, false);
    Serialize(ar);
}

uint64_t Cabinet::StateHashPart(uint32_t part, uint32_t parts) const {
    uint64_t h = 0xCBF29CE484222325;
    for (const uint8_t *ram : {m->ramHigh, m->ramLow}) {
        constexpr size_t kWords = machine::Machine::kRamSize / 8;
        for (size_t i = kWords * part / parts * 8; i < kWords * (part + 1) / parts * 8; i += 8) {
            uint64_t v;
            memcpy(&v, &ram[i], 8);
            h = (h ^ v) * 0x100000001B3;
        }
    }
    if (part == 0) {
        for (const auto *cpu : {&m->masterSH2, &m->slaveSH2}) {
            for (uint32_t r : cpu->R) {
                h = (h ^ r) * 0x100000001B3;
            }
            h = (h ^ cpu->PC) * 0x100000001B3;
        }
        h = (h ^ m->Now()) * 0x100000001B3;
    }
    return h;
}

} // namespace mare::stv
