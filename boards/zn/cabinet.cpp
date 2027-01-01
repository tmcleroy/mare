// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "cabinet.h"
#include "../../cpus/r3000/r3000.h"

#include "romset.h"

#include <chrono>
#include <cstdlib>
#include <ctime>
#include <cstring>

namespace mare::zn {

bool Cabinet::Translated() {
    return R3000::HasNative();
}


bool Cabinet::Load(const std::string &where, const GameConfig &config, std::string &error) {
    Config board;
    Roms roms;
    static Roms filled; // (a G-Net's, from its first time here on)
    if (!BoardConfig(config, board, error)) {
        return false;
    }
    if (!filled.card.empty()) {
        roms = filled;
    } else if (!LoadRoms(config, where, roms, error) ||
               !FillFlashes(roms, board, flashFile, filling ? filling : [](zn::Board &) { return true; }, error)) {
        return false;
    } else if (!roms.card.empty()) {
        filled = roms;
    }
    if (playersClock) {
        // (MARE_CLOCK: another, seconds since 1970, for the tests)
        const char *const told = std::getenv("MARE_CLOCK");
        const std::time_t now = std::time(nullptr);
        std::tm here = {};
#ifdef _WIN32
        localtime_s(&here, &now);
        board.clock = told ? std::atoll(told) : static_cast<int64_t>(_mkgmtime(&here));
#else
        localtime_r(&now, &here);
        board.clock = told ? std::atoll(told) : static_cast<int64_t>(timegm(&here));
#endif
    }
    z = std::make_unique<zn::Board>(std::move(roms), board);
    error = z->problem;
    return error.empty();
}

void Cabinet::SetControls() {
    // The ports have the stick in the same order, then the first buttons. On Capcom's board the rest come by the board's own
    // connector, and by players 3's and 4's ports, for a cabinet wired so
    const int own = z->Made().portButtons;
    auto player = [own](uint32_t bits) { return static_cast<uint8_t>(~(bits & ((0x10u << own) - 1))); };
    auto rest = [own](uint32_t bits) { return bits >> (4 + own) & 7; };
    uint32_t held[2]; // (the buttons in the order of the board's wires)
    for (int n = 0; n < 2; n++) {
        const auto &wires = z->Made().wires;
        held[n] = inputs[n] & 0xF;
        for (size_t w = 0; w < wires.size(); w++) {
            held[n] |= (inputs[n] >> (4 + wires[w]) & 1) << (4 + w);
        }
    }
    z->inputs.p1 = player(held[0]);
    z->inputs.p2 = player(held[1]);
    if (z->Made().cart == Cart::kCapcom || z->Made().cart == Cart::kNamco12 || z->Made().cart == Cart::kNamco11) {
        z->inputs.kick1 = static_cast<uint8_t>(~rest(held[0]));
        z->inputs.kick2 = static_cast<uint8_t>(~rest(held[1]));
        z->inputs.p3 = static_cast<uint8_t>(~(rest(held[0]) << 4));
        z->inputs.p4 = static_cast<uint8_t>(~(rest(held[1]) << 4));
    }
    if (z->Made().cart == Cart::kRaizing) { // (button 4, both players')
        z->inputs.p3 = static_cast<uint8_t>(~((rest(held[0]) & 1) << 4 | (rest(held[1]) & 1) << 5));
    }
    const uint32_t system = m_free.Switches(this->system);
    uint8_t service = 0xFF, starts = 0xFF;
    if (system & (kSysTest | kSysTestButton)) {
        service &= ~1;
    }
    if (system & kSysService) {
        service &= ~2;
    }
    if (system & kSysStart1) {
        starts &= ~1;
    }
    if (system & kSysStart2) {
        starts &= ~2;
    }
    if (system & kSysCoin1) {
        starts &= ~0x10;
    }
    if (system & kSysCoin2) {
        starts &= ~0x20;
    }
    z->inputs.service = service;
    z->inputs.system = starts;
}

void Cabinet::FreePlay() {
    const uint32_t at = z->Made().credits;
    m_free.Step(system, freePlay && at, z->ram[at & (z->ram.size() - 1)], z->Made().startCosts);
}

void Cabinet::RunFrame() {
    SetControls();
    z->onInputs = [](void *context) {
        Cabinet &self = *static_cast<Cabinet *>(context);
        if (self.onInputRead) {
            self.onInputRead(self.onInputReadContext);
            self.SetControls();
        }
    };
    z->onInputsContext = this;
    z->controlsLate = controlsWait;
    if (Sharp()) {
        m_sharp->Begin(z->gpu);
    }
    z->SetSlowdownOff(slowdownOff);
    z->RunFrame();
    if (Sharp()) {
        m_sharp->End(z->gpu);
    }
    FreePlay();
    frame = z->frame;
    soundOut.insert(soundOut.end(), z->sound.begin(), z->sound.end());
}

void Cabinet::SetSharp(int scale, bool onCard) {
    onCard = onCard && scale > 1;
    if (m_looking || (bool(sharpList) == onCard && (m_sharp ? m_sharp->Scale() : 1) == std::max(1, scale))) {
        return;
    }
    sharpPicture.clear();
    m_sharp.reset();
    sharpList = onCard ? std::make_unique<SharpList>() : nullptr;
    if (scale > 1) {
        m_sharp = std::make_unique<SharpPicture>(scale, std::clamp(static_cast<int>(std::thread::hardware_concurrency()) / 2, 1, 4), sharpList.get());
    }
}

void Cabinet::Look(bool on) {
    if (m_sharp && on != m_looking) {
        on ? m_sharp->Leave(z->gpu) : m_sharp->Back(z->gpu);
    }
    m_looking = on;
}

void Cabinet::TakeSharp() {
    if (Sharp() && sharpWanted) {
        const auto from = std::chrono::steady_clock::now();
        m_sharp->Show(z->gpu, sharpPicture, sharpWidth, sharpHeight);
        sharpNs += static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - from).count());
    } else {
        sharpPicture.clear();
    }
}

void Cabinet::Picture(uint32_t *out) {
    TakeSharp();
    int w = 0, h = 0;
    z->gpu.Show(m_shown, w, h);
    if (w == kWidth && h == kHeight) {
        memcpy(out, m_shown.data(), static_cast<size_t>(w) * static_cast<size_t>(h) * 4);
        return;
    }
    for (int y = 0; y < kHeight; y++) {
        for (int x = 0; x < kWidth; x++) {
            *out++ = w > 0 && h > 0 ? m_shown[static_cast<size_t>(y * h / kHeight) * static_cast<size_t>(w) + static_cast<size_t>(x * w / kWidth)] : 0xFF000000;
        }
    }
}

int Cabinet::PictureAhead(uint32_t *out, bool draw) {
    constexpr int kFlipLines = 60; // (the blank is 23 lines; Tekken 3 puts its pictures on show some lines after it)
    const auto before = [&](bool saving) {
        if (saving) {
            m_before.clear();
        }
        Archive ar(m_before, saving);
        ar.aside = &m_beforeMemory;
        Serialize(ar);
    };
    before(true);
    const uint32_t pictures = z->gpu.pictures, shown = z->gpu.shown;
    const bool eeprom = z->eepromChanged;
    const auto onInputs = z->onInputs;
    z->onInputs = nullptr; // (the player's controls are not read for this)
    const uint32_t hidden = z->gpu.Display(); // (on the screen until the flip, and drawn over after it)
    int early = 0;
    if (Sharp()) {
        m_sharp->Leave(z->gpu);
    }
    const auto sure = [&] { // (what is drawn now will be shown)
        if (Sharp() && sharpWanted) {
            m_sharp->Sure();
        }
    };
    const auto drawing = [&](const auto &run) {
        if (Sharp()) {
            m_sharp->Begin(z->gpu, true);
        }
        run();
        if (Sharp()) {
            m_sharp->End(z->gpu);
        }
    };
    if (onePicture) { // (none waits finished: the whole of the next frame is run for it)
        drawing([&] {
            sure();
            z->RunToBlank();
        });
        early = 1;
    } else if (draw) {
        drawing([&] { // (from here, not from the flip on: the real frame, later, is sent the same from its beginning)
            if (!z->RunToFlip(kFlipLines)) {
            } else if (drawLines < 0) { // (at the board's pace, until the picture after it is put on show)
                early = z->RunToFlip(300) ? 2 : 0;
            } else {
                sure();
                z->RunDrawing(drawLines);
                early = 2;
            }
        });
        if (early && drawLines >= 0) {
            z->gpu.SetDisplay(hidden);
        }
    } else if (z->RunToFlip(kFlipLines)) {
        // (a game that draws on the picture it shows, as Strider 2's fades do: what is there now is no finished picture)
        z->RunToPicture();
        early = z->gpu.DrawsOnScreen() ? 0 : 1;
    }
    if (early) {
        Picture(out);
    }
    before(false);
    if (Sharp()) {
        m_sharp->Back(z->gpu);
    }
    if (!early) {
        Picture(out);
    }
    z->onInputs = onInputs;
    z->eepromChanged = eeprom;
    z->gpu.pictures = pictures;
    z->gpu.shown = shown;
    return early;
}

void Cabinet::Serialize(Archive &ar) {
    z->Serialize(ar);
    if (ar.AtEnd()) {
        m_free = {}; // (a state from before free play)
    } else {
        ar.Pod(m_free);
    }
    z->SerializeCard(ar);
    z->SerializeMusic(ar);    // (a custom soundtrack's ask: always written by a board that has one)
    z->SerializeControls(ar); // (Newest controls': nothing where it is off, and all that is left is read as its own: so the last)
    frame = z->frame;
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
    const std::vector<uint8_t> &ram = z->ram;
    const size_t words = ram.size() / 8;
    for (size_t i = words * part / parts * 8; i < words * (part + 1) / parts * 8; i += 8) {
        uint64_t v;
        memcpy(&v, &ram[i], 8);
        h = (h ^ v) * 0x100000001B3;
    }
    if (part == 0) {
        for (uint32_t r : z->cpu.r) {
            h = (h ^ r) * 0x100000001B3;
        }
        h = (h ^ static_cast<uint64_t>(z->cpu.clock)) * 0x100000001B3;
    }
    return h;
}

} // namespace mare::zn
