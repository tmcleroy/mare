// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE; from naomicomp's port/match_replay.h.
// The replay viewer, one for every board: a replay played with a bar at the bottom of the picture (where it is, its rounds, its
// controls), stopped, a frame on and back, rewound, fast, slowed, looped, sought by round and by the mouse, its readouts switched,
// and a side taken over to play on from any moment, and tried again.
//
// The board is the program's: the viewer asks it to keep the game, to put it back and to run the replay's frame n (Host). The
// controls are the viewer's own (Act), the same in every game however it is bound: frontend/replay_controls.h makes them of the
// gamepad and the keyboard and says what they are called. No SDL here.
//
// The states gone back to are kept as the pages that differ from the replay's first, packed on a thread of their own: one every
// kKeepEvery frames for good, and the frames lately (kDenseBytes of them) for a frame back and rewind.
#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace port {

class ReplayViewer {
public:
    // What the player does, held or pressed (Tick's `held`)
    enum Act : uint32_t {
        kPlay = 1u << 0,   // stop, and go on
        kBack = 1u << 1,   // rewind; stopped, a frame back
        kOn = 1u << 2,     // fast forward; stopped, a frame on
        kPrevious = 1u << 3, kNext = 1u << 4, // the round before (or this one's start) and after (a game without: nothing)
        kSlow = 1u << 5, kLoop = 1u << 6,
        kBoxes = 1u << 7, kInputs = 1u << 8, kData = 1u << 9, // the readouts on and off
        // Playing on as player 1 or 2, by the first player's controls or the second's (a player's Start and Select). While that
        // player plays, Start again is watching again, and Select trying again
        kTake1 = 1u << 10, kTake2 = 1u << 11, kTake1By2 = 1u << 12, kTake2By2 = 1u << 13,
        kRetry = 1u << 14, // (a side taken: back to where it was)
        kFaster = 1u << 15, // held with back or on, stopped or not: seeks, kSeekFrames a tick
    };
    // What each is called on what the player holds ("LB", "Q"; "cross", "circle", "square", "triangle" are drawn as signs)
    struct Names {
        std::string play, back, on, previous, next, slow, loop, boxes, inputs, data, take1, take2, retry, menu, faster;
    };
    enum class Readout { Boxes, Inputs, Data };

    struct Host {
        std::function<void(std::vector<uint8_t> &)> keep;
        std::function<bool(const std::vector<uint8_t> &)> putBack;
        // The replay's frame `at` run (past its end: with nothing held); a side taken over (TakenBy) with its player's own
        // controls. `drawn` false: on the way to a place, not shown
        std::function<void(uint32_t at, bool drawn)> run;
        std::function<bool(uint32_t frames)> inStep; // after so many frames: the game is as it was (where nothing says: true)
        std::function<void()> differs;               // the first time it isn't, of a replay opened: the player is told
        std::function<bool()> fighting;              // a round is fought (none: a game without rounds)
        std::function<void()> dropSound;
        // Why a side can't be taken over now, as it is said to the player (nobody plays it, or the computer does and the game can't
        // give it to a player); null: it can. None: always
        std::function<const char *(int side)> refuses;
        // The readouts: whether the game has one, whether it is on, and switching it
        std::function<bool(Readout)> has, on;
        std::function<void(Readout, bool)> set;
        // A board too large to be copied whole each frame shown (NAOMI's 73 MB: a fifth of a Steam Machine's frame) keeps the
        // moments lately itself, each as what it changed. Without one they are kept with `keep`
        struct Lately {
            virtual ~Lately() = default;
            virtual void Clear() = 0;
            virtual void Keep(uint32_t frame) = 0; // (the board as it is now, before that frame)
            virtual bool Nearest(uint32_t most, uint32_t &frame) const = 0; // (the latest at or before `most`; false: none)
            virtual bool PutBack(uint32_t frame) = 0; // (one Nearest gave; those after it may be let go)
            virtual size_t Count() const = 0;
        };
        std::shared_ptr<Lately> lately;
        // ... and copies what changed of a moment kept for good now, and gives what writes all of it, `keep`'s bytes, on another
        // thread. Not called again before that is done
        std::function<std::function<void(std::vector<uint8_t> &)>()> keepSoon;
    };
    Host host;

    static constexpr uint32_t kKeepEvery = 120;
    static constexpr size_t kDenseBytes = size_t{160} << 20;
    static constexpr double kSeekMs = 22;      // time a tick may spend running frames unseen, on the way to a place
    static constexpr int kFastForward = 4;     // frames a tick while fast forward is held
    static constexpr int kRewindFrames = 2;    // ... and back, while rewind is held
    // Seeking (kFaster): so many frames a tick, 32 times as fast as it plays. Back, and on where it has been before, it goes from
    // one state kept to another; on where it has not, the frames are run, as many as a tick has time for, so no faster than that
    static constexpr int kSeekFrames = 32;
    static constexpr double kSeekOnMs = 30;    // time a tick may spend on them (a picture 30 times a second)
    static constexpr int kHoldTicks = 16;      // a direction held this long, stopped, steps frame after frame
    static constexpr uint64_t kBarTicks = 240; // the bar stays this long after the last press, while it plays

    ReplayViewer();
    ~ReplayViewer();

    // A replay of so many frames, from this state (put on the board now). `rounds`: where they begin, as far as known.
    // `headless`: a check's, which plays on to its end and is not stopped there
    bool Open(std::vector<uint8_t> state, uint32_t frames, std::set<uint32_t> rounds, double rate, std::string label, bool headless = false);
    void Close();
    bool IsOpen() const {
        return m_open;
    }
    // A tick of the screen: what is held; how many frames ran (0: the picture is as it was)
    int Tick(uint32_t held);

    void Seek(int64_t to, bool afresh = false);
    void Settle(); // (the frames a seek or a frame back has still to run: run now)
    bool Back(int frames);
    int SeekBy(int frames); // (held kFaster: that much further, or back; how many frames ran)
    void Restart(); // (from its first frame, playing)
    void GoOn();    // (watching again, not stopped: the menu's Play)

    uint32_t At() const {
        return m_at;
    }
    uint32_t Frames() const {
        return m_frames;
    }
    bool OutOfStep() const {
        return m_outOfStep;
    }
    bool Over() const {
        return m_over;
    }
    bool Paused() const {
        return m_paused;
    }
    bool Fast() const {
        return m_fastHeld;
    }
    // Which player's controls play a side (-1: the replay's); a button that took it is held back until it is let go
    int TakenBy(int side) const {
        return m_takenBy[side];
    }
    bool AnyTaken() const {
        return m_takenBy[0] >= 0 || m_takenBy[1] >= 0;
    }
    bool Watching() const {
        return m_open && !AnyTaken();
    }
    bool HeldBack(int side) const {
        return m_heldBack[side];
    }
    // A jump under way: 0 none, 1 the last picture stays up, 2 long enough for the loading screen
    int Jumping() const;
    size_t KeptStates() const;
    // Of the last tick's time, the viewer's own: keeping moments to go back to, which the game played has not (ms)
    double KeepMs() const {
        return m_keepMs;
    }

    // --- the bar ---
    Names names;
    enum class Bar { AsUsed, Always, Never } bar = Bar::AsUsed;
    bool high = false; // (up, out of the way of readouts along the bottom)
    // The bar and its notes for a picture of this size, in its pixels: pictures of their own to lay over it (red in the low byte,
    // alpha in the high). False: nothing is drawn
    struct Picture {
        std::vector<uint32_t> pixels;
        int x = 0, y = 0, width = 0, height = 0;
    };
    // The letters: the Overlay font (overlay_font.h), Retro's or Modern's, their capitals so tall, as the overlay's own lines are
    // (Overlay text)
    struct Type {
        float capital = 20;
        bool retro = true;
        // On an arcade monitor's picture, the capitals of letters a board pixel a dot: never smaller, and only whole steps of it,
        // or their dots fall between its pixels (0: as small as fits)
        float least = 0;
        float Smaller() const {
            return least > 0 ? std::max(least, capital - least) : std::floor(capital * 0.9f);
        }
        bool CanShrink() const {
            return capital > (least > 0 ? least : 7);
        }
    };
    bool Draw(std::vector<Picture> &out, int width, int height, Type type) const;
    // The mouse, at a place in that picture (fractions of it): true when the in-game menu is asked for
    enum class Mouse { Move, Down, Up, Wheel };
    bool MouseAt(Mouse what, float fx, float fy, int wheel = 0);

    std::string Length(uint32_t frames) const; // "1:35"

private:
    struct Keeper;
    enum class Click { None, Timeline, Previous, Back, Play, On, Next, Slow, Loop, Boxes, Inputs, Data, Take1, Take2, StopPlaying, Retry, Menu, Faster };
    struct Zone {
        float x, y, w, h;
        Click click;
    };
    void RunOne(bool drawn);
    void Controls(uint32_t held);
    void Toggle(Readout readout, const char *what);
    void Take(int side, int by);
    void Watch();
    void Retry();
    void PlayOrStop();
    void Say(std::string words, uint64_t ticks);
    std::set<uint32_t> Marks() const;
    Click Under(float x, float y) const;
    int64_t TimeAt(float x) const;
    void DropSound() const {
        if (host.dropSound) {
            host.dropSound();
        }
    }

    bool m_open = false, m_headless = false;
    double m_rate = 60;
    std::string m_label;
    uint32_t m_frames = 0, m_at = 0;
    std::set<uint32_t> m_rounds;
    std::shared_ptr<const std::vector<uint8_t>> m_base; // (its first state, shared with the thread that packs)
    std::unique_ptr<Keeper> m_keeper;
    std::vector<uint8_t> m_scratch, m_takenState;
    std::chrono::steady_clock::time_point m_jumpSince{};
    int m_takenBy[2] = {-1, -1};
    bool m_heldBack[2] = {false, false};
    uint32_t m_takenAt = 0;
    int m_retries = 0;
    int64_t m_skip = 0, m_pendingSeek = -1;
    bool m_toRound = false;
    uint32_t m_toRoundFrom = 0;
    int m_pendingBack = 0, m_pendingRun = 0;
    bool m_toldDiffers = false, m_outOfStep = false, m_over = false, m_paused = false, m_fightingNow = false;
    int m_slow = 1;
    bool m_fastHeld = false, m_rewindHeld = false;
    int m_heldTicks[2] = {};
    int64_t m_loopFrom = -1, m_loopTo = -1;
    bool m_fasterOn = false;  // (kFaster kept on by the mouse)
    int m_seeking = 0;        // (-1, 1: held, this tick)
    std::chrono::steady_clock::time_point m_seekTick{};
    int64_t m_seekAt = -1;    // (where the seeking has come to: the picture shown is of the nearest place it has)
    double m_keepMs = 0;
    bool m_keepAll = false; // (on the way back to a place just before: every frame gone by is kept, for the next step back)
    uint64_t m_tick = 0, m_barUntil = 0, m_noteUntil = 0;
    std::string m_note;
    uint32_t m_last = ~0u;
    mutable std::vector<Zone> m_zones;
    mutable float m_across = 320, m_down = 240, m_timelineLeft = 0, m_timelineAcross = 0;
    float m_mouseX = -1, m_mouseY = -1;
    uint64_t m_mouseUntil = 0;
    uint32_t m_mouseHeld = 0, m_mousePressed = 0;
    bool m_dragging = false, m_dragPaused = false;
    int64_t m_dragTo = -1, m_dragAt = -1;
};

} // namespace port
