// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The VDPs' drawing, on a thread beside the machine's. The machine says what happens to them in the order it happens: a write to
// their memory or registers, a line to show, a command to draw. The thread does the same to memory of its own, so what it draws is
// what would be drawn at once. How long the chips take is counted by the machine (vdp.cpp) and never by this.
//
// The machine waits for the thread where it needs what was drawn: at a picture's end (it is handed over at the time it always was,
// so nothing is shown later), when a program reads the framebuffer, and to save or load a state.
#pragma once

#include "video_renderer.h"

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace mare::stv::machine {

class Drawing {
public:
    // (`memory`: the machine's. The framebuffers are the thread's from here on, but behind a Wait)
    explicit Drawing(const video::Memory &memory);
    ~Drawing();
    Drawing(const Drawing &) = delete;
    Drawing &operator=(const Drawing &) = delete;

    // Everything asked for is done
    void Wait() {
        if (m_beside) {
            WaitDone();
        }
    }
    // The renderer itself, at rest: to set it up, to save it
    video::Renderer &Renderer() {
        Wait();
        return m_renderer;
    }
    // The machine's memory and the renderer were changed as a whole (a reset, a state)
    void Renew();

    // What the machine has to know at once
    uint32_t Shown() const { return m_shown; }                  // the framebuffer on display; the other is drawn to
    bool SplitColours() const { return m_colourMode >= 2; }     // colour RAM's halves 0x800 apart

    // Memory: `size` bytes at `address`, which the machine has written to its own copy already
    void Vram1(uint32_t address, uint16_t value, bool word) { Memory(word ? kVram1Word : kVram1, address, value); }
    void Vram2(uint32_t address, uint16_t value, bool word) { Memory(word ? kVram2Word : kVram2, address, value); }
    void Colour(uint32_t address, uint16_t value, bool word) { Memory(word ? kColourWord : kColour, address, value); }
    // The framebuffer being drawn to, which has no copy
    void Framebuffer(uint32_t address, uint16_t value, bool word) { Give(word ? kPictureWord : kPicture, address, value); }

    void Reset(bool hard);
    void Vdp1Register(uint32_t address, uint16_t value) { Give(kRegister1, address, value); }
    void Vdp2Register(uint32_t address, uint16_t value) {
        if ((address & 0x1FE) == 0x0E) {
            m_colourMode = (value >> 12) & 3;
        }
        Give(kRegister2, address, value);
    }
    void SetResolution(uint32_t width, uint32_t height, bool exclusive) { Give(kResolution, width, height | (exclusive ? 0x10000u : 0)); }
    void SetField(bool odd) { Give(kField, 0, odd); }
    void LatchDisplayMode() { Give(kLatch); }
    void Erase(uint64_t cycles) { Give(kErase, static_cast<uint32_t>(cycles >> 32), static_cast<uint32_t>(cycles)); }
    void Swap() {
        m_shown ^= 1;
        Give(kSwap);
    }
    void BeginDrawing() { Give(kBeginDrawing); }
    void Command(uint32_t address) { Give(kCommand, address); }
    void EndDrawing() {
        Give(kEndDrawing);
        Hand();
    }
    // (`unseen`: a frame run for what comes after it, its picture never shown: Renderer::BeginFrame)
    void BeginFrame(bool unseen) { Give(kBeginFrame, 0, unseen); }
    void Line(uint32_t y) {
        Give(kLine, y);
        if (y % 8 == 7) { // (a wake for a few lines at once)
            Hand();
        }
    }
    void EndFrame() {
        Give(kEndFrame);
        Wait();
    }

private:
    enum What : uint32_t {
        kVram1, kVram1Word, kVram2, kVram2Word, kColour, kColourWord, kPicture, kPictureWord, kRegister1, kRegister2, kResolution, kField,
        kLatch, kErase, kSwap, kBeginDrawing, kCommand, kEndDrawing, kBeginFrame, kLine, kEndFrame,
    };
    struct Said {
        uint32_t what : 8, address : 24;
        uint32_t value;
    };
    static constexpr uint64_t kRoom = 1u << 16;

    void Memory(What what, uint32_t address, uint32_t value) {
        if (m_beside) { // (else the renderer reads the machine's own)
            Give(what, address, value);
        }
    }
    void Give(What what, uint32_t address = 0, uint32_t value = 0) {
        const Said said{what, address & 0xFFFFFF, value};
        if (!m_beside) {
            Do(said);
            return;
        }
        if (m_said - m_room >= kRoom) [[unlikely]] {
            Room();
        }
        m_ring[m_said++ & (kRoom - 1)] = said;
        if (m_said - m_handed >= kRoom / 16) [[unlikely]] {
            Hand();
        }
    }
    void Hand();
    void Room();
    void WaitDone();
    void Run();
    void Do(const Said &said);

    const video::Memory m_machine;
    bool m_beside;
    std::vector<uint8_t> m_vram1, m_vram2, m_colours; // the thread's own
    video::Renderer m_renderer;
    uint32_t m_shown = 1, m_colourMode = 0;

    std::vector<Said> m_ring;
    uint64_t m_said = 0, m_handed = 0, m_room = 0; // (the machine's side alone: written, given to the thread, known to be done)
    std::atomic<uint64_t> m_given{0}, m_done{0};
    std::atomic<bool> m_asleep{false}, m_awaited{false};
    bool m_over = false;
    std::mutex m_mutex;
    std::condition_variable m_more, m_less;
    std::thread m_thread; // (last: it uses the rest)
};

} // namespace mare::stv::machine
