// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp; from cps2recomp's (sf3comp's copy).
//
// Recording what is played as a video (cps2recomp's issue #376): the game's pictures and its sound, the custom soundtrack's with
// it, in an MP4 file that plays anywhere (H.264 and AAC). The pictures are made larger, each of the board's pixels a
// sharp block, in the picture's shape as the Display page has it; the file's time is the game's, a frame of it for
// each of the board's frames run (stopped, nothing is recorded; slowed or sped up, it plays at the board's speed).
//
// All of it is done on threads of the recorder's own, below the game's in the system's eyes, so the game goes on as it
// does: one has the pixels (waiting for the GPU to hand them over), fits them in the video and makes them the colours
// the H.264 takes, the other encodes and writes. Should they fall behind (a slow machine at a large size), pictures are
// left out, each one before shown for longer, and the sound is all kept: the video is then less smooth, not late.
//
// minih264 makes the H.264 (third_party/minih264e.h), FAAC the AAC (downloaded at build time: CMakeLists.txt), and
// minimp4 writes the file (third_party/minimp4.h).
#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct SDL_AudioStream;

namespace port {

class VideoRecorder {
public:
    VideoRecorder();
    VideoRecorder(const VideoRecorder &) = delete;
    VideoRecorder &operator=(const VideoRecorder &) = delete;
    ~VideoRecorder(); // (finishes the file being written)

    // Starts writing `path`: pictures `width` x `height` (even numbers), at `fps` of the board's frames a second;
    // false, with why in `error`, if it cannot be written
    bool Start(const std::string &path, int width, int height, double fps, std::string &error);
    bool Recording() const {
        return m_running && !m_ending;
    }
    // What gives a picture's pixels (`columns` x `rows`, 0xAABBGGRR as the board's are): called on a thread of the recorder's,
    // once for each given to Picture, in order; false if it could not be had
    using Maker = std::function<bool(std::vector<uint32_t> &pixels, int &columns, int &rows)>;
    // One of the game's pictures, shown for `frames` of its frames (it is fitted in the video's size in its own shape, black
    // round it if that is not the video's). The game never waits here: all that takes time is done on the recorder's
    // threads. None (an empty `make`): the game had to leave this one out, and the one before is shown for longer
    void Picture(Maker make, int frames);
    // As many given as it takes for now: the next one is to be left out
    bool Full();
    // The sound made since the last picture: the game's, two channels of 16 bits at `rate`; and the custom
    // soundtrack's, two channels of floats at its own rate (both mixed, as they are heard)
    void Sound(const int16_t *samples, size_t frames, int rate);
    void Music(const float *samples, size_t frames, int rate);
    // Ends the recording; what is still waiting is encoded and the file finished while the game goes on (Ended: true once,
    // when it is, `saved` false if it could not all be written). Stop waits for it there
    void End();
    bool Ended(bool &saved);
    bool Finishing() const {
        return m_running && m_ending;
    }
    bool Stop();
    // The video's length so far, in seconds
    double Seconds() const {
        return m_fps > 0 ? m_framesIn / m_fps : 0;
    }
    const std::string &Path() const {
        return m_path;
    }
    // Not playing in real time (headless, a movie made into a video): the game waits for the encoder rather than
    // pictures being left out
    void SetWaiting(bool waiting) {
        m_waiting = waiting;
    }
    bool Waiting() const {
        return m_waiting;
    }
    // Pictures left out because encoding fell behind
    uint64_t Dropped() const {
        return m_dropped;
    }

    // The video's size for a picture of this shape (width over height): `lines` tall, as wide as the shape asks
    // (made even)
    static void SizeFor(float shape, int lines, int &width, int &height);

private:
    struct Job {
        Maker make; // (none: the picture before, for longer)
        int frames = 0;
        std::vector<int16_t> sound; // (at kRate, two channels)
    };
    // (a picture as the H.264 takes it: three planes, one after the other)
    struct Planes {
        std::vector<uint8_t> y, u, v;
        bool made = false; // (none: as Job's)
        int frames = 0;
        std::vector<int16_t> sound;
    };
    static constexpr int kRate = 48000;
    void Convert();           // (the first thread: the pictures had, fitted and made into planes)
    void Run();               // (the second: encoded and written)
    bool Fit(Job &job, Planes &to);
    void Encode(Planes &planes);
    bool WriteHeld();
    void Mix(std::vector<int16_t> &out, size_t frames);
    bool Finish();

    std::string m_path;
    int m_width = 0, m_height = 0;
    double m_fps = 0;
    bool m_running = false;
    uint64_t m_framesIn = 0;   // (the board's frames handed over)
    uint64_t m_soundOut = 0;   // (the sound's frames handed over, at kRate)
    uint64_t m_dropped = 0;
    size_t m_trim = 0;         // (the sound's frames still to leave out at the start: the AAC encoder's delay)
    // The sound, at kRate: the game's and the soundtrack's, each through a converter from its own rate
    SDL_AudioStream *m_game = nullptr, *m_music = nullptr;
    int m_gameRate = 0, m_musicRate = 0;
    std::vector<float> m_gameBuffer, m_musicBuffer;

    // (the two threads': m_jobs from the game to the first, m_planes from it to the second, m_spare's memory used again)
    std::thread m_converter, m_thread;
    std::mutex m_lock;
    std::condition_variable m_wake, m_taken;
    std::deque<Job> m_jobs;
    std::deque<Planes> m_planes;
    std::vector<Planes> m_spare;
    bool m_converted = false, m_waiting = false, m_saved = false;
    std::atomic<bool> m_ending{false}, m_failed{false}, m_done{false};
    struct State;
    std::unique_ptr<State> m_state;
};

} // namespace port
