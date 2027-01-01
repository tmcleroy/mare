// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "drawing.h"

#include <algorithm>
#include <cstdlib>

namespace mare::stv::machine {

namespace {
    constexpr size_t kVram = 0x80000, kColours = 0x1000;

    // (a processor with a core to spare for it; MARE_DRAW_NOW: for checks)
    bool Beside() {
        return std::thread::hardware_concurrency() >= 3 && !getenv("MARE_DRAW_NOW");
    }
    video::Memory Own(const video::Memory &machine, bool beside, std::vector<uint8_t> &vram1, std::vector<uint8_t> &vram2, std::vector<uint8_t> &colours) {
        video::Memory memory = machine;
        if (beside) {
            vram1.resize(kVram);
            vram2.resize(kVram);
            colours.resize(kColours);
            memory.vram1 = vram1.data();
            memory.vram2 = vram2.data();
            memory.cram = colours.data();
        }
        return memory;
    }
    void Put16(uint8_t *at, uint32_t value) {
        at[0] = static_cast<uint8_t>(value >> 8);
        at[1] = static_cast<uint8_t>(value);
    }
} // namespace

Drawing::Drawing(const video::Memory &memory)
    : m_machine(memory)
    , m_beside(Beside())
    , m_renderer(Own(memory, m_beside, m_vram1, m_vram2, m_colours)) {
    if (m_beside) {
        m_ring.resize(kRoom);
        m_thread = std::thread([this] { Run(); });
    }
}

Drawing::~Drawing() {
    if (m_thread.joinable()) {
        WaitDone();
        {
            std::lock_guard lock(m_mutex);
            m_over = true;
        }
        m_more.notify_all();
        m_thread.join();
    }
}

void Drawing::Renew() {
    Wait();
    if (m_beside) {
        std::copy_n(m_machine.vram1, kVram, m_vram1.data());
        std::copy_n(m_machine.vram2, kVram, m_vram2.data());
        std::copy_n(m_machine.cram, kColours, m_colours.data());
    }
    m_shown = m_renderer.DisplayFramebuffer();
    m_colourMode = m_renderer.Regs2().vramControl.colorRAMMode;
}

void Drawing::Reset(bool hard) {
    Wait();
    m_renderer.Reset(hard);
    Renew();
}

// --- the machine's side ---

void Drawing::Hand() {
    if (m_handed == m_said) {
        return;
    }
    m_handed = m_said;
    m_given.store(m_said);
    if (m_asleep.load()) {
        std::lock_guard lock(m_mutex);
        m_more.notify_one();
    }
}

void Drawing::Room() {
    m_room = m_done.load();
    if (m_said - m_room >= kRoom) {
        WaitDone();
    }
}

void Drawing::WaitDone() {
    Hand();
    if (m_done.load() != m_said) {
        std::unique_lock lock(m_mutex);
        m_awaited.store(true);
        m_less.wait(lock, [&] { return m_done.load() == m_said; });
        m_awaited.store(false);
    }
    m_room = m_said;
}

// --- the thread's ---

void Drawing::Run() {
    uint64_t at = 0;
    for (;;) {
        const uint64_t given = m_given.load();
        if (at == given) {
            std::unique_lock lock(m_mutex);
            m_asleep.store(true);
            m_more.wait(lock, [&] { return m_over || m_given.load() != at; });
            m_asleep.store(false);
            if (m_over) {
                return;
            }
            continue;
        }
        const uint64_t to = std::min(given, at + 1024);
        while (at < to) {
            Do(m_ring[at++ & (kRoom - 1)]);
        }
        m_done.store(at);
        if (m_awaited.load()) {
            std::lock_guard lock(m_mutex);
            m_less.notify_one();
        }
    }
}

void Drawing::Do(const Said &said) {
    const uint32_t a = said.address, v = said.value;
    switch (static_cast<What>(said.what)) {
    case kVram1: m_vram1[a] = static_cast<uint8_t>(v); break;
    case kVram1Word: Put16(&m_vram1[a], v); break;
    case kVram2: m_vram2[a] = static_cast<uint8_t>(v); break;
    case kVram2Word: Put16(&m_vram2[a], v); break;
    case kColour: m_colours[a] = static_cast<uint8_t>(v); break;
    case kColourWord: Put16(&m_colours[a], v); break;
    case kPicture: m_machine.fb[m_renderer.DisplayFramebuffer() ^ 1][a] = static_cast<uint8_t>(v); break;
    case kPictureWord: Put16(&m_machine.fb[m_renderer.DisplayFramebuffer() ^ 1][a], v); break;
    case kRegister1: m_renderer.WriteVdp1Reg(a, static_cast<uint16_t>(v)); break;
    case kRegister2: m_renderer.WriteVdp2Reg(a, static_cast<uint16_t>(v)); break;
    case kResolution: m_renderer.SetResolution(a, v & 0xFFFF, v >> 16); break;
    case kField: m_renderer.SetField(v != 0); break;
    case kLatch: m_renderer.LatchDisplayMode(); break;
    case kErase: m_renderer.EraseFramebuffer(static_cast<uint64_t>(a) << 32 | v); break;
    case kSwap: m_renderer.SwapFramebuffer(); break;
    case kBeginDrawing: m_renderer.BeginDrawing(); break;
    case kCommand: m_renderer.DrawCommand(a); break;
    case kEndDrawing: m_renderer.EndDrawing(); break;
    case kBeginFrame: m_renderer.BeginFrame(v != 0); break;
    case kLine: m_renderer.RenderLine(a); break;
    case kEndFrame: m_renderer.EndFrame(); break;
    }
}

} // namespace mare::stv::machine
