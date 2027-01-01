// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The picture with more pixels than the board draws (the Internal resolution setting): what the program sends the video chip in a
// frame is kept, and drawn a second time by a copy of the chip that draws every shape both as the board does and, beside it, with
// 2 or 4 pixels for each across and down, without the board's rounding of colours to 32 steps.
//
// The board knows nothing of it: its own video memory, and all that is timed, saved or sent online, stays as it is. Where the
// board's memory holds another picture than the copy's (a frame run back and again, one not drawn here), the board's
// pixels are shown, so the picture can lose sharpness for a moment but never show a wrong thing.
#pragma once

#include "gpu.h"
#include "sharp_list.h"

#include <array>
#include <barrier>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace mare::zn {

// The larger video memory: for each pixel of the board's scale x scale of its own, red in the low byte in steps of 8 but not cut to
// them (0-255), 1 << 24 the mask bit. Shared by the threads; each draws only the rows that are its own
struct SharpMemory {
    int scale = 1, threads = 1;
    std::vector<uint32_t> pixels;
    std::unique_ptr<std::barrier<>> barrier;
    std::vector<const Gpu *> chips; // (each thread's)

    size_t Width() const { return static_cast<size_t>(1024 * scale); }
    uint32_t *Row(int32_t y, int part) { // (a row of the board's, and which of its `scale` rows)
        return pixels.data() + (static_cast<size_t>(y) * static_cast<size_t>(scale) + static_cast<size_t>(part)) * Width();
    }
    static uint32_t Wide(uint32_t p) { return (p & 31) << 3 | (p >> 5 & 31) << 11 | (p >> 10 & 31) << 19 | (p >> 15 & 1) << 24; }
    void Wait() {
        if (threads > 1) {
            barrier->arrive_and_wait();
        }
    }
};
struct SharpHand {
    SharpMemory *memory;
    int thread;
    SharpList *list = nullptr;
    bool Mine(int32_t row) const { return (row >> 3) % memory->threads == thread; }
    // Each thread draws the board's own pixels in its rows only as well. Where a chip's others are behind, for each 8 rows a bit for
    // each 64 columns: the same in every thread, so that all come to trade rows at the same shape (Gpu::SharpReads)
    std::array<uint16_t, 128> behind{};
};

// For the list the graphics card draws from: the copy of the chip follows what the board is sent on a thread of its own, while the
// board runs, so that hardly any of it is left to do when the picture is shown. The list is the same as if all were drawn then: the
// frames in the same order, with the same ones left out (what is not sure to be shown waits until it is).
class SharpFollower {
public:
    SharpFollower(SharpMemory &memory, SharpList &list);
    ~SharpFollower();
    void Begin(Gpu &gpu, bool ahead);
    void Sure(); // (a look ahead's picture will be shown, whatever comes now)
    void End(Gpu &gpu);
    void Back(uint64_t left, uint64_t now);
    void Show(const Gpu &now);

private:
    struct Frame {
        std::unique_ptr<Gpu> start = std::make_unique<Gpu>();
        WordTape words;
        uint64_t from = 0, to = 0;
        bool ahead = false;
        std::atomic<bool> ended{false}, drawn{true}; // (all its words are there; the thread is done with it)
    };
    // In the board's order: a frame; `from` is now called `to` (a state put back: the same moment); the picture `now` shows; the end
    struct Event {
        enum { kFrame, kBack, kShow, kEnd } what;
        Frame *frame = nullptr;
        uint64_t from = 0, to = 0;
        const Gpu *now = nullptr;
    };
    static constexpr int kFrames = 4; // (as many as SharpPicture keeps)
    Frame *Free();
    void Send(const Event &event);
    void SendHeld();
    int HeldFrames() const;
    void Work();
    void Open(int rows);
    void Follow(Frame &f);

    SharpMemory &m_memory;
    SharpList &m_list;
    // The board's side
    std::vector<std::unique_ptr<Frame>> m_frames;
    Frame *m_frame = nullptr; // (being sent)
    std::vector<Event> m_held;
    int m_sent = kFrames; // (frames since the last picture; before the first they wait, as in fast forward)
    // Between them
    std::mutex m_lock;
    std::condition_variable m_go, m_done;
    std::deque<Event> m_events;
    uint64_t m_asked = 0, m_shown = 0;
    // The thread's: what the copy has drawn, as SharpPicture's m_at and m_more
    std::unique_ptr<Gpu> m_chip;
    uint64_t m_at = 0;
    std::vector<uint64_t> m_more;
    bool m_open = false;
    std::thread m_thread;
};

class SharpPicture {
public:
    SharpPicture(int scale, int threads, SharpList *list = nullptr);
    ~SharpPicture();
    int Scale() const { return m_memory.scale; }

    // Around each frame the board runs: what is sent to the chip is kept
    void Begin(Gpu &gpu, bool ahead = false);
    void End(Gpu &gpu);
    void Sure() { // (within a look ahead: what it draws will be shown)
        if (m_follower) {
            m_follower->Sure();
        }
    }
    // Around a look ahead: the board is as it will be put back, and is put back. What is drawn between (Begin's `ahead`) is not drawn
    // again when the board comes to it, as far as the same is sent
    void Leave(const Gpu &gpu);
    void Back(const Gpu &gpu);
    // The picture `now` shows, larger: the frames kept since the last time are drawn first (the last few: what came before is not
    // on show any more)
    void Show(const Gpu &now, std::vector<uint32_t> &pixels, int &width, int &height);

private:
    struct Frame {
        std::unique_ptr<Gpu> start;
        std::vector<uint64_t> words;
        uint64_t from = 0, to = 0; // (Gpu::run at its beginning and its end)
        bool ahead = false;
        bool starts = false; // (Show's: drawn from `start`; else on from what is drawn, without the first `drawn` words)
        size_t drawn = 0;
    };
    static constexpr int kFrames = 4;
    void Work(int thread);
    void Turn(int thread);
    SharpMemory m_memory;
    SharpList *m_list = nullptr;
    std::unique_ptr<SharpFollower> m_follower; // (with a list; MARE_SHARP_INLINE=1, a check's: without, all of it drawn in Show)
    std::vector<Frame> m_frames; // (a ring)
    int m_first = 0, m_count = 0;
    // What the copies have drawn: all the board was sent up to where it was in the run m_at, and then the words m_more
    uint64_t m_at = 0, m_leftAt = 0; // (m_leftAt: the run left for a look ahead)
    std::vector<uint64_t> m_more;
    void Plan();
    std::vector<std::unique_ptr<Gpu>> m_chips; // a thread's own
    std::vector<std::thread> m_threads;
    std::mutex m_lock;
    std::condition_variable m_go, m_done;
    uint64_t m_turn = 0;
    int m_left = 0;
    bool m_end = false;
    const Gpu *m_now = nullptr;
    std::vector<uint32_t> *m_out = nullptr;
};

} // namespace mare::zn
