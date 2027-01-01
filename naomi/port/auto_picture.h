// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// "Accuracy at 1x" left at Automatic (port/exact_picture.h): the exact picture, until this computer is seen not to keep the
// board's speed with it; then the graphics card's for the rest of the run, and from the start of the next (the settings
// file's [auto] picture, for this graphics card and build, for 30 days). Measured, not known by the computer's name: the port's own time for each
// frame shown (the board's frame, the picture's making and the wait for it; not the screen's or the board's pace) against the
// board's frame. The game's state has no part in it, so each side of an online match has its own.
//
// Frames go in blocks of 300, five seconds. A block is slow when one frame in five took longer than the board's: a scene
// loading or one long frame is a few in a block, while a scene too much for the computer is a third of them or more. Two
// slow blocks of the last four, after ten seconds that do not count, change the picture.
//
// The game's own play goes by a quicker rule first (../../frontend/auto_early.h's KeepsUp, in port/main.cpp): late in four half seconds of
// three seconds. In Dead or Alive 2 on a Steam Machine one frame in ten was late with Exact, all fight long, which one in five never
// caught. These blocks are for a replay watched, and Back.
//
// Back, once (Back): the card's can be the slower one. Marvel vs. Capcom 2 on an R9 380X had one frame in five late with the
// exact picture in its demo, and with the card's half of them in a fight (its driver took 0.8 ms to make a texture). So the
// card's frames are counted too, the same way: two slow blocks of the last four, each with more late frames than the exact
// picture's slow ones had, change it back, for the rest of the run and the 30 days. If the exact one is then slower yet
// (ExactWorse: the two were counted in different scenes), it is the card's for the rest of the run, and neither is remembered. The exact picture's count is kept
// beside the choice, for the runs that begin with the card's.
#pragma once

#include <cstdint>
#include <string>

namespace port {

class AutoPicture {
public:
    static constexpr int kSkipped = 600, kBlock = 300, kSlowFrames = kBlock / 5;

    // `slowFrames`: how many late ones of a block's 300 make it slow
    explicit AutoPicture(double frameMs, int slowFrames = kSlowFrames)
        : m_frameMs(frameMs), m_slowFrames(slowFrames) {}
    bool Fast() const { return m_fast; }
    // It was too slow in a run before, on this computer
    void Remembered() { m_fast = true; }
    // The same, with how many frames of a block were late with the exact picture then: Back can tell
    void Remembered(int exactLate) { m_fast = true, m_exactLate = exactLate; }
    // The card's picture was slower still in a run before: the exact one, for good
    void RememberedExact() { m_settled = true; }
    int ExactLate() const { return m_exactLate; }
    // Changed back once, the card's being slower: the exact one stays
    bool Settled() const { return m_settled; }
    // The exact picture is to be tried again: the resolution was changed
    void Forget() { *this = AutoPicture(m_frameMs, m_slowFrames); }
    // A frame made with the exact picture at the board's speed, and the port's time for it: true, once, when the picture changes
    bool Frame(double ms) {
        if (m_fast || m_settled || !Block(ms)) {
            return false;
        }
        if (Two()) {
            const int late = SlowLate();
            *this = AutoPicture(m_frameMs, m_slowFrames);
            m_fast = true, m_exactLate = late;
        }
        return m_fast;
    }
    // A frame made with the card's picture, as Frame's: true, once, when it is changed back
    bool Back(double ms) {
        if (!m_fast || m_exactLate < 0 || !Block(ms) || !Two()) {
            return false;
        }
        const int late = SlowLate(), exact = m_exactLate;
        *this = AutoPicture(m_frameMs, m_slowFrames);
        m_settled = true, m_exactLate = exact, m_fastLate = late;
        return true;
    }
    // A frame made with the exact picture after that: true, once, when it is slower yet than the card's was (the two were
    // counted in different scenes). The card's for the rest of this run, but not to be remembered: the next begins afresh
    bool ExactWorse(double ms) {
        if (!m_settled || m_fastLate < 0 || !Block(ms) || !Two()) {
            return false;
        }
        *this = AutoPicture(m_frameMs, m_slowFrames);
        m_fast = true; // (with no count of the exact one's: not back again)
        return true;
    }

    // What the settings file keeps: the day (since 1970) the exact picture was too slow here, then with which build of the
    // app, graphics card and processor, and at which Resolution (over 1x while a shader is on, which is drawn at 1x)
    static std::string Kept(int64_t day, const std::string &build, const std::string &card, int processors, int resolution, bool exact = false) {
        return std::to_string(day) + (exact ? " exact: build " : " fast: build ") + build + ", resolution " + std::to_string(resolution) + ", " + std::to_string(processors) + " processors, " + card;
    }
    // Whether what was kept still holds on `day`, `now` being what would be kept then: all but the day the same, and that not
    // over 30 days ago. A computer busy with something else for a while is so not taken for a slow one for good
    static bool Holds(const std::string &kept, const std::string &now, int64_t day) {
        const size_t a = kept.find(' '), b = now.find(' ');
        if (a == std::string::npos || b == std::string::npos || a == 0 || a > 9 || kept.compare(a, std::string::npos, now, b, std::string::npos) != 0) {
            return false;
        }
        int64_t then = 0;
        for (const char c : kept.substr(0, a)) {
            if (c < '0' || c > '9') {
                return false;
            }
            then = then * 10 + (c - '0');
        }
        return then <= day + 1 && day - then <= kDays; // (a day ahead: the clock set, or another time zone)
    }
    static constexpr int64_t kDays = 30;

private:
    // One more frame counted: true at a block's end, m_lates and m_blocks then with it
    bool Block(double ms) {
        if (m_skipped < kSkipped) {
            m_skipped++;
            return false;
        }
        m_over += ms > m_frameMs;
        if (++m_count < kBlock) {
            return false;
        }
        for (int i = 3; i > 0; i--) {
            m_lates[i] = m_lates[i - 1];
        }
        m_lates[0] = m_over;
        m_count = m_over = 0;
        return true;
    }
    // The late frames of the last four blocks' slow ones, at the mean
    int SlowLate() const {
        int sum = 0, slow = 0;
        for (int late : m_lates) {
            sum += late >= m_slowFrames ? late : 0, slow += late >= m_slowFrames;
        }
        return slow ? sum / slow : 0;
    }
    // Two of the last four blocks slow (and, after a change, slower than the other picture's were)
    bool Two() const {
        int slow = 0;
        for (int late : m_lates) {
            slow += late >= m_slowFrames && late > (m_fast ? m_exactLate : m_fastLate);
        }
        return slow >= 2;
    }

    double m_frameMs;
    int m_slowFrames;
    bool m_fast = false, m_settled = false;
    int m_exactLate = -1, m_fastLate = -1; // (of a block's 300, in the slow ones that changed it; under 0: not known)
    int m_skipped = 0, m_count = 0, m_over = 0;
    int m_lates[4] = {}; // (the last four blocks' late frames, the newest first)
};

// The frames after a jump, which do not count either: another moment put on the board (a replay's jump, rewind, a state, the
// practice point) has its textures and lists made again, and its first frames say nothing of the computer's speed
class AfterJump {
public:
    static constexpr int kRest = 120; // (frames: two seconds)
    void Jumped() { m_left = kRest; }
    // A frame at the board's speed: whether it counts
    bool Counts() {
        if (m_left > 0) {
            m_left--;
            return false;
        }
        return true;
    }

private:
    int m_left = 0;
};

} // namespace port
