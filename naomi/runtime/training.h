// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Training mode pieces any NAOMI fighting game uses (from cps2recomp's fight/training): the input display, what each
// player held and for how many frames, in numpad notation relative to the way their character faces.
#pragma once

#include "game.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include <utility>

namespace naomicomp::training {

// A player's JVS bits (the I/O board's: the stick, then buttons 1 to 6)
constexpr uint16_t kUp = 0x2000, kDown = 0x1000, kLeft = 0x0800, kRight = 0x0400;
constexpr uint16_t kSticks = kUp | kDown | kLeft | kRight;
constexpr uint16_t kButton1 = 0x0200; // button n is kButton1 >> (n - 1)
constexpr uint16_t kButtons = 0x03F0;

// "6 LP HK": the stick as a numpad digit (6 = forward), then the buttons held, by the game's short names
inline std::string Notation(uint16_t held, bool facingLeft, const char *const names[6]) {
    bool left = held & kLeft, right = held & kRight;
    if (facingLeft) {
        std::swap(left, right);
    }
    const int column = left ? 0 : right ? 2 : 1;
    const int row = (held & kDown) ? 0 : (held & kUp) ? 2 : 1;
    std::string text(1, static_cast<char>('1' + row * 3 + column));
    for (int b = 0; b < 6; b++) {
        if (held & (kButton1 >> b)) {
            text += ' ';
            text += names[b];
        }
    }
    return text;
}

// The dummy: what player 2's stick holds for each choice of the dummy feature (kDummyChoices, the first off), or the
// last, the game's own computer player on player 2's side
inline const std::vector<std::string> kDummyChoices = {"Off", "Stand", "Crouch", "Jump", "Guard", "Crouch guard", "CPU"};
constexpr int kDummyComputer = 6;
// The computer's difficulty with the CPU choice: the game's own (as it rises through a fight), or held at one of eight
// levels, 1 the easiest; a game turns the level into its own scale
inline const std::vector<std::string> kComputerLevelChoices = {"The game's", "1", "2", "3", "4", "5", "6", "7", "8"};
inline constexpr const char *kComputerLevelWords =
    "For the Action row's CPU. 1 is easiest, 8 is hardest.";
inline uint16_t DummyStick(int choice, bool facingLeft) {
    const uint16_t back = facingLeft ? kRight : kLeft;
    switch (choice) {
    case 2: return kDown;
    case 3: return kUp;
    case 4: return back;
    case 5: return static_cast<uint16_t>(kDown | back);
    default: return 0;
    }
}

// The dummy's recording (as cps2recomp's ports have it): while Record is on, player 1's controls work player 2 and are
// kept; while Replay is on, player 2 plays them over and over, a second apart. Kept as if player 2 faced right, so a
// recording works from either side
class Recorder {
public:
    static constexpr size_t kMost = 20 * 60;
    static constexpr int kPause = 60;

    // Before a frame: the switches, whether a round is being fought, what the players hold, which way player 2 faces
    // (frame: the board's, for a pass of the replay to start on the parity its first press was recorded on, as
    // runtime/dummy.h's Dummy does)
    void BeforeFrame(bool record, bool replay, bool fighting, uint16_t &one, uint16_t &two, bool twoFacingLeft, uint64_t frame) {
        if (record && !m_recording) {
            m_kept.clear();
        }
        if (!record && m_recording) {
            // (without the standing about before the first press and after the last: the time the menu took)
            while (!m_kept.empty() && m_kept.back() == 0) {
                m_kept.pop_back();
            }
            size_t lead = 0;
            while (lead < m_kept.size() && m_kept[lead] == 0) {
                lead++;
            }
            m_kept.erase(m_kept.begin(), m_kept.begin() + static_cast<std::ptrdiff_t>(lead));
            m_lead = static_cast<uint8_t>(lead & 3);
        }
        if (replay && !m_replaying) {
            m_at = 0;
            m_pause = 0;
        }
        m_recording = record;
        m_replaying = replay && !record;
        if (!fighting) {
            return;
        }
        constexpr uint16_t kHeld = kSticks | kButtons;
        if (record) {
            if (m_kept.empty()) {
                m_parity = static_cast<uint8_t>(frame & 3);
            }
            if (m_kept.size() < kMost) {
                m_kept.push_back(Turned(one & kHeld, twoFacingLeft));
            }
            two = static_cast<uint16_t>((two & ~kHeld) | (one & kHeld));
            one &= static_cast<uint16_t>(~kHeld);
        } else if (m_replaying && !m_kept.empty()) {
            uint16_t held = 0;
            if (m_pause > 0) {
                m_pause--;
            } else if (m_at == 0 && ((frame - m_parity - m_lead) & 3)) {
                // (on the phase, in fours, the first press had: a game that takes the stick every other frame, or on a
                // four-frame beat, answers it a frame sooner or later by the frame it comes on)
            } else {
                held = Turned(m_kept[m_at], twoFacingLeft);
                if (++m_at >= m_kept.size()) {
                    m_at = 0;
                    m_pause = kPause;
                }
            }
            two = static_cast<uint16_t>((two & ~kHeld) | held);
        }
    }
    // (NAOMICOMP_DUMMY_LOG=1, checks: after BeforeFrame, a fight's frame as runtime/dummy.h's Dummy logs it: what player 1
    // held before it, what player 2 was given, and where player 2 is)
    void Log(uint64_t frame, bool fighting, int does, uint16_t one, uint16_t two, float x, float y) const {
        static const bool log = getenv("NAOMICOMP_DUMMY_LOG") != nullptr;
        if (log && (fighting || m_recording || m_replaying)) {
            fprintf(stderr, "dummy %llu fight %d does %d rec %d play %d slot 0 at %zu len %zu one %04x two %04x x %.2f y %.2f\n",
                    static_cast<unsigned long long>(frame), fighting ? 1 : 0, does, m_recording ? 1 : 0, m_replaying ? 1 : 0,
                    m_at, m_kept.size(), one, two, static_cast<double>(x), static_cast<double>(y));
        }
    }
    // A line saying what is going on, if anything (cps2recomp's: in the middle, under the health bars)
    void Hud(std::vector<HudLine> &lines, float y = 0.19f) const {
        char text[64];
        if (m_recording) {
            snprintf(text, sizeof(text), "REC  %.1f s", static_cast<double>(m_kept.size()) / 60.0);
        } else if (m_replaying && m_kept.empty()) {
            snprintf(text, sizeof(text), "nothing recorded");
        } else if (m_replaying) {
            snprintf(text, sizeof(text), "PLAY  %.1f / %.1f s", static_cast<double>(m_at) / 60.0, static_cast<double>(m_kept.size()) / 60.0);
        } else {
            return;
        }
        lines.push_back({0.5f, y, 0, text});
    }

private:
    std::vector<uint16_t> m_kept;
    size_t m_at = 0;
    int m_pause = 0;
    uint8_t m_parity = 0, m_lead = 0; // (the frame's phase in fours as the recording began, and the standing about cut from its start, in fours)
    bool m_recording = false, m_replaying = false;

    static uint16_t Turned(uint16_t held, bool facingLeft) {
        if (!facingLeft || !(held & (kLeft | kRight)) || (held & kLeft && held & kRight)) {
            return held;
        }
        return static_cast<uint16_t>(held ^ (kLeft | kRight));
    }
};

// Frame data and the frame meter (cps2recomp's fight/frames): what both sides do each frame, from the game's own states
// (in a move or not, its attack box out or not, held in hit or guard stun), and from that, for each move, its startup
// (the frame it can first hit on), active (the frames it can hit on) and recovery (the frames after, before the side can
// act); after a hit or a guarded one, who can act first and by how many frames (+: the attacker). The meter shows the
// same, a cell a frame: green before a move can hit, red while it can, blue after; yellow reeling from a hit, light
// blue from a guarded one; and, in a game that says so, grey in the air and purple while thrown.
class Frames {
public:
    static constexpr int kMeterCells = 60;
    static constexpr int kMeterIdle = 30;   // frames with both sides free after which the meter starts afresh
    static constexpr uint32_t kShownFor = 300; // frames a move's numbers stay up
    enum Doing : uint8_t { kFree, kStartup, kActive, kRecovery, kHitStun, kGuardStun, kAir, kHeld };
    // What can hit besides a side's character (a game that knows it): how many things it has thrown that can hit, and the
    // assist it has called, if any: on the stage, its own attack box out, held by a hit's freeze, the things it threw, and
    // taken out of what it was doing (hit, or played now: its numbers are not shown)
    struct Others {
        int shots[2] = {};
        bool assist[2] = {}, assistActive[2] = {}, assistFrozen[2] = {}, assistStopped[2] = {};
        int assistShots[2] = {};
    };

    // What a frame of the fight is told (Frame, below), kept until it is counted
    struct Seen {
        bool busy[2] = {}, active[2] = {}, stunned[2] = {}, hit[2] = {}, frozen[2] = {}, air[2] = {}, held[2] = {};
        Others others;
    };
    void Frame(const Seen &s) {
        Frame(s.busy, s.active, s.stunned, s.hit, s.frozen, s.air, s.held, &s.others);
    }

    // Each frame: for each side, in a move of its own (not reeling), that move's attack box out, held in hit or guard
    // stun, and whether that stun is from a hit (not guarded); and (a game that knows it) whether the side is held by
    // a hit's freeze, whose frames a move does not count (cps2recomp's: the animation stands still through them), is in
    // the air, and is being thrown
    void Frame(const bool busy[2], const bool active[2], const bool stunned[2], const bool hit[2], const bool *frozen = nullptr,
               const bool *air = nullptr, const bool *held = nullptr, const Others *others = nullptr) {
        m_g.frame++;
        const Others none;
        const Others &o = others ? *others : none;
        for (int n = 0; n < 2; n++) {
            Track &t = m_g.assist[n];
            if (!(o.assistFrozen[n] && t.inMove && !o.assistStopped[n])) {
                t.doing = Classify(t, o.assist[n], o.assistActive[n], o.assistStopped[n], true, o.assistShots[n]);
            }
            t.shots = static_cast<uint8_t>(std::min(o.assistShots[n], 255));
        }
        for (int n = 0; n < 2; n++) {
            Track &t = m_g.track[n];
            const Doing before = t.doing;
            if (held && held[n]) {
                t.inMove = false;
                t.doing = kHeld;
            } else if (frozen && frozen[n] && t.inMove && !stunned[n]) {
                t.doing = active[n] ? kActive : t.doing; // (held by the freeze: shown, not counted)
            } else {
                t.doing = Classify(t, busy[n], active[n], stunned[n], hit[n], o.shots[n]);
                if (t.doing == kFree && air && air[n]) {
                    t.doing = kAir;
                }
            }
            t.shots = static_cast<uint8_t>(std::min(o.shots[n], 255));
            if (Reeled(t.doing) && !Reeled(before)) {
                t.reeledAt = m_g.frame;
            }
            // (a hit into the air: what it was is kept until the side is free on the ground)
            t.out = Reeled(before) ? before : before == kAir ? t.out : kFree;
            if (t.doing == kFree && before != kFree) {
                t.freeAt = m_g.frame;
                if (Reeled(t.out)) {
                    // Out of a hit or a guarded one: the advantage is the other side's, once that one is free too
                    m_g.pending = true;
                    m_g.pendingVictim = static_cast<uint8_t>(n);
                    m_g.pendingAt = m_g.frame;
                    m_g.pendingGuarded = t.out == kGuardStun;
                }
            }
        }
        const Doing doing[2] = {m_g.track[0].doing, m_g.track[1].doing};
        if (m_g.pending) {
            const int victim = m_g.pendingVictim, attacker = 1 - victim;
            if (doing[victim] != kFree) {
                m_g.pending = false; // (hit again before the other was free)
            } else if (doing[attacker] == kFree) {
                m_g.pending = false;
                if (m_g.pendingGuarded && !blockAdvantageKnown) {
                    m_g.advantageAt = 0;
                } else {
                    m_g.advantageFor = static_cast<uint8_t>(attacker);
                    // (free all along, its assist or something thrown before having hit: counted from the hit)
                    m_g.advantage = static_cast<int32_t>(m_g.pendingAt) - static_cast<int32_t>(std::max(m_g.track[attacker].freeAt, m_g.track[victim].reeledAt));
                    m_g.advantageGuarded = m_g.pendingGuarded;
                    m_g.advantageAt = m_g.frame;
                }
            }
        }
        // The meter stands still while both sides are free (and no assist is out), and starts afresh after a while of that
        if (doing[0] == kFree && doing[1] == kFree && !m_g.assist[0].inMove && !m_g.assist[1].inMove) {
            if (m_g.idle < kMeterIdle) {
                m_g.idle++;
            }
            return;
        }
        if (m_g.idle >= kMeterIdle) {
            m_g.meterLength = 0;
        }
        m_g.idle = 0;
        if (m_g.meterLength == kMeterCells) {
            for (int n = 0; n < 2; n++) {
                std::copy(m_g.meter[n] + 1, m_g.meter[n] + kMeterCells, m_g.meter[n]);
                std::copy(m_g.meterOther[n] + 1, m_g.meterOther[n] + kMeterCells, m_g.meterOther[n]);
            }
            m_g.meterLength--;
        }
        for (int n = 0; n < 2; n++) {
            m_g.meter[n][m_g.meterLength] = doing[n];
            // (the strip along a cell: something thrown that can hit, else what the assist is doing)
            m_g.meterOther[n][m_g.meterLength] = o.shots[n] || o.assistShots[n] ? static_cast<uint8_t>(kShotOut)
                                                 : m_g.assist[n].inMove         ? static_cast<uint8_t>(m_g.assist[n].doing)
                                                                                : static_cast<uint8_t>(kFree);
        }
        m_g.meterLength++;
    }
    // Where the numbers' lines go ("": none). With both sides' moves the two are too wide to be beside each other in most sizes of
    // the Overlay text, and the second goes up a row (port/hud.cpp, the small lines); the advantage is then a
    // small line after them, which goes up over that one in its turn
    static void PutNumbers(const std::string (&moves)[2], const std::string (&assists)[2], const std::string (&advantage)[2],
                           std::vector<HudLine> &lines, float y) {
        const bool both = !moves[0].empty() && !moves[1].empty();
        const auto put = [&](int n, float at, const std::string &text, bool small) {
            if (!text.empty()) {
                lines.push_back({n == 0 ? 0.03f : 0.97f, at, n == 0 ? -1 : 1, text});
                lines.back().small = small;
            }
        };
        for (int n = 0; n < 2; n++) {
            put(n, both ? y + 0.053f : y + 0.065f, moves[n], both); // (the largest letters clear of the frame meter)
        }
        for (int n = 0; n < 2; n++) {
            put(n, both ? y + 0.02f : y, advantage[n], both);
        }
        for (int n = 0; n < 2; n++) {
            put(n, y - 0.045f, assists[n], true);
        }
    }
    // The numbers (each side's, under its input display: the advantage, then the move's frames) and the meter (two rows
    // of cells, in the middle near the foot of the picture), as fractions of the picture
    void Hud(bool numbers, bool meter, std::vector<HudLine> &lines, std::vector<HudBox> &boxes, float y = 0.72f, float top = 0.862f) const {
        if (numbers) {
            const auto shown = [&](const Track &t) { return t.shownAt && m_g.frame - t.shownAt < kShownFor; };
            // (both players' moves at once: in the smaller letters, as the two do not fit beside each other in the usual ones)
            const bool both = shown(m_g.track[0]) && shown(m_g.track[1]);
            // (a move that hits by what it throws alone has no frames of its own that hit)
            const auto numbersOf = [](char *text, size_t size, const char *who, const Track &t, const char *gap) {
                if (t.shownActive) {
                    snprintf(text, size, "%sstartup %u%sactive %u%srecovery %u", who, t.shownStartup, gap, t.shownActive, gap, t.shownRecovery);
                } else {
                    snprintf(text, size, "%sstartup %u%sprojectile%srecovery %u", who, t.shownStartup, gap, gap, t.shownRecovery);
                }
            };
            std::string moves[2], assists[2], advantage[2];
            char text[64];
            for (int n = 0; n < 2; n++) {
                if (const Track &t = m_g.track[n]; shown(t)) {
                    numbersOf(text, sizeof(text), "", t, both ? " " : "  ");
                    moves[n] = text;
                }
                if (const Track &a = m_g.assist[n]; shown(a)) {
                    numbersOf(text, sizeof(text), "assist: ", a, " ");
                    assists[n] = text;
                }
                if (m_g.advantageAt && m_g.advantageFor == n && m_g.frame - m_g.advantageAt < kShownFor) {
                    snprintf(text, sizeof(text), "%+d on %s", static_cast<int>(m_g.advantage), m_g.advantageGuarded ? "guard" : "hit");
                    advantage[n] = text;
                }
            }
            PutNumbers(moves, assists, advantage, lines, y);
        }
        if (meter && m_g.meterLength) {
            // (a cell 6 x 6 of a 384 x 224 picture, as cps2recomp's, with a dot between cells)
            constexpr float kCellWidth = 6.0f / 384.0f, kCellHeight = 6.0f / 224.0f;
            constexpr float kGapX = kCellWidth / 6.0f, kGapY = kCellHeight / 6.0f;
            const float left = 0.5f - kMeterCells * kCellWidth / 2.0f;
            static constexpr struct {
                uint8_t r, g, b;
            } kColours[] = {{40, 44, 56}, {60, 200, 110}, {240, 60, 60}, {70, 120, 250}, {250, 210, 60}, {90, 220, 230}, {150, 150, 160}, {200, 110, 230}, {255, 150, 40}};
            boxes.push_back({left - 2 * kGapX, top - 2 * kGapY, left + kMeterCells * kCellWidth + kGapX, top + 2 * kCellHeight + kGapY, 10, 12, 18, 255});
            for (int n = 0; n < 2; n++) {
                for (int i = 0; i < m_g.meterLength; i++) {
                    const auto &c = kColours[m_g.meter[n][i]];
                    const float x = left + static_cast<float>(i) * kCellWidth, cy = top + static_cast<float>(n) * kCellHeight;
                    boxes.push_back({x, cy, x + kCellWidth - kGapX, cy + kCellHeight - kGapY, c.r, c.g, c.b, 255});
                    if (const uint8_t other = m_g.meterOther[n][i]) {
                        const auto &strip = kColours[other];
                        boxes.push_back({x, cy + kCellHeight * 0.55f, x + kCellWidth - kGapX, cy + kCellHeight - kGapY, strip.r, strip.g, strip.b, 255});
                    }
                }
            }
        }
    }
    void Clear() {
        const bool known = blockAdvantageKnown;
        *this = {};
        blockAdvantageKnown = known;
    }
    // What a side is doing now, the last move of a side and the last advantage, with the frame each came on (0: none yet)
    Doing Now(int side) const {
        return m_g.track[side].doing;
    }
    uint64_t Count() const {
        return m_g.frame;
    }
    struct Move {
        unsigned startup, active, recovery;
        uint64_t at;
    };
    Move LastMove(int side) const {
        const Track &t = m_g.track[side];
        return {t.shownStartup, t.shownActive, t.shownRecovery, t.shownAt}; // (active 0: it hit by what it threw)
    }
    Move LastAssist(int side) const {
        const Track &t = m_g.assist[side];
        return {t.shownStartup, t.shownActive, t.shownRecovery, t.shownAt};
    }
    struct Advantage {
        int side, frames;
        bool guarded;
        uint64_t at;
    };
    Advantage LastAdvantage() const {
        return {m_g.advantageFor, m_g.advantage, m_g.advantageGuarded, m_g.advantageAt};
    }
    template <typename A>
    void Serialize(A &ar) {
        ar.Pod(m_g);
    }
    // False for a game whose end of guard stun is not known yet: a guarded attack shows no advantage
    bool blockAdvantageKnown = true;

private:
    static constexpr uint8_t kShotOut = kHeld + 1; // (the meter's strip and its colour)
    struct Track {
        uint8_t shots = 0; // (the frame before's)
        Doing doing = kFree, out = kFree; // (and what it reeled from last, in the air since)
        bool inMove = false, hadActive = false;
        uint16_t total = 0, startup = 0, active = 0, lastActiveAt = 0;
        uint16_t shownStartup = 0, shownActive = 0, shownRecovery = 0;
        uint64_t shownAt = 0, freeAt = 0, reeledAt = 0;
    };
    struct State {
        uint64_t frame = 0;
        Track track[2], assist[2];
        bool pending = false, advantageGuarded = false, pendingGuarded = false;
        uint8_t pendingVictim = 0, advantageFor = 0;
        uint64_t pendingAt = 0, advantageAt = 0;
        int32_t advantage = 0;
        uint8_t meter[2][kMeterCells] = {}, meterOther[2][kMeterCells] = {};
        int meterLength = 0, idle = kMeterIdle;
    } m_g;

    static bool Reeled(Doing doing) {
        return doing == kHitStun || doing == kGuardStun;
    }
    // (`shots`: how many things it threw can hit now. One more than the frame before, with nothing of the move's out yet, is
    // the move's: the frame it can first hit on, and it recovers from there)
    Doing Classify(Track &t, bool busy, bool active, bool stunned, bool hit, int shots) {
        if (stunned) {
            t.inMove = false; // (a move hit out of is not reported)
            return hit ? kHitStun : kGuardStun;
        }
        if (!busy) {
            if (t.inMove) {
                t.inMove = false;
                if (t.hadActive) {
                    t.shownStartup = t.startup;
                    t.shownActive = t.active;
                    t.shownRecovery = static_cast<uint16_t>(t.total - t.lastActiveAt);
                    t.shownAt = m_g.frame;
                }
            }
            return kFree;
        }
        if (!t.inMove) {
            t.inMove = true;
            t.hadActive = false;
            t.total = t.startup = t.active = t.lastActiveAt = 0;
        }
        t.total++;
        if (active) {
            if (!t.hadActive) {
                t.hadActive = true;
                t.startup = t.total;
            }
            t.active++;
            t.lastActiveAt = t.total;
            return kActive;
        }
        if (!t.hadActive && shots > t.shots) {
            t.hadActive = true;
            t.startup = t.lastActiveAt = t.total;
        }
        return t.hadActive ? kRecovery : kStartup;
    }
};

// A game whose board speed runs some frames of the fight twice in one of the board's (Capcom's turbo: every fourth, the
// fight a quarter faster). A move is so many of the FIGHT's frames, as published tables have it; counted once a frame of
// the board it comes out short, and by one more or less as the doubled frames fall. So the end of a frame's first step is
// looked at too: Step is called as each of the fight's steps begins (from the game's routine for it: SetNativeCall,
// the game's own code then running as it is), Take before each frame of the board, with the frame before's end
class FightSteps {
public:
    // `look`: what both sides are doing now; `frame`: the board's frame running (another than Take's next is not the
    // match's: one of run-ahead's or Draw at once's, run and then taken back)
    template <typename Look>
    void Step(uint64_t frame, Look &&look) {
        if (frame == m_s.next && m_s.steps < 255 && ++m_s.steps == 2) {
            m_s.between = look();
        }
    }
    template <typename Look>
    void Take(Frames &frames, uint64_t next, Look &&look) {
        m_s.next = next;
        m_s.live = m_s.live || m_s.steps;
        if (m_s.steps >= 2) {
            frames.Frame(m_s.between);
        }
        if (m_s.steps || !m_s.live) { // (no step: the game was still at the last, slowed down; where the steps are not told, a frame each)
            frames.Frame(look());
        }
        m_s.steps = 0;
    }
    void Clear() {
        m_s = {};
    }

private:
    struct State {
        uint64_t next = 0; // (the frame about to run)
        uint8_t steps = 0;
        bool live = false;
        Frames::Seen between;
    } m_s; // (carried with the rest of a game's, for a rollback)
};

// The frame data log (cps2recomp's): every move's numbers written to frame_data.csv, beside the settings file
// (frameLogPath, game.h): the character, what was held as it began, startup, active, recovery and the advantage after a
// hit or a guarded one
class MoveLog {
public:
    struct Start {
        std::string character, input;
        bool air = false;
        uint32_t id = 0; // (the move, by the game's own number or address)
    };
    ~MoveLog() {
        if (m_file) {
            std::fclose(m_file);
        }
    }
    // After Frames::Frame, for each side: `start` says what a move begun now is (called as one begins)
    template <typename StartOf>
    void Step(int side, const Frames &frames, StartOf &&start) {
        Pending &p = m_pending[side];
        const Frames::Doing now = frames.Now(side);
        const bool inMove = now == Frames::kStartup || now == Frames::kActive || now == Frames::kRecovery;
        if (inMove && !p.open) {
            if (p.finished) {
                Write(side, nullptr);
            }
            p.open = true;
            p.start = start(side);
        }
        const Frames::Move move = frames.LastMove(side);
        // (a frame of the board can be two of the fight's, FightSteps: what came since the last look)
        uint64_t &seen = m_seen[side];
        seen = seen > frames.Count() ? 0 : seen;
        if (p.open && move.at > seen) {
            p.finished = true;
            p.move = move;
            p.waited = 0;
        }
        if (!inMove) {
            p.open = false;
        }
        const Frames::Advantage advantage = frames.LastAdvantage();
        if (advantage.at > seen && advantage.side == side && p.finished) {
            Write(side, &advantage);
        }
        seen = frames.Count();
        if (p.finished && ++p.waited > kAdvantageWait) {
            Write(side, nullptr);
        }
    }

private:
    static constexpr int kAdvantageWait = 60; // frames after a move ends that its advantage may still come in
    struct Pending {
        bool open = false, finished = false;
        int waited = 0;
        Start start;
        Frames::Move move{};
    } m_pending[2];
    uint64_t m_seen[2] = {}; // (Frames::Count at the last Step)
    std::FILE *m_file = nullptr;
    bool m_tried = false;

    void Write(int side, const Frames::Advantage *advantage) {
        Pending &p = m_pending[side];
        if (!m_file && !m_tried) {
            m_tried = true;
            m_file = std::fopen(frameLogPath.c_str(), "a+");
            std::fprintf(stderr, m_file ? "frame data log: %s\n" : "frame data log: cannot write %s\n", frameLogPath.c_str());
            if (m_file) {
                std::fseek(m_file, 0, SEEK_END);
                if (std::ftell(m_file) == 0) {
                    std::fprintf(m_file, "character,input,air,move,startup,active,recovery,advantage,on\n");
                }
            }
        }
        if (m_file) {
            std::fprintf(m_file, "%s,%s,%s,%X,%u,%u,%u,", p.start.character.c_str(), p.start.input.empty() ? "-" : p.start.input.c_str(),
                         p.start.air ? "yes" : "no", p.start.id, p.move.startup, p.move.active, p.move.recovery);
            if (advantage) {
                std::fprintf(m_file, "%+d,%s\n", advantage->frames, advantage->guarded ? "guard" : "hit");
            } else {
                std::fprintf(m_file, ",\n");
            }
            std::fflush(m_file);
        }
        const bool open = p.open;
        const Start start = p.start;
        p = Pending();
        p.open = open, p.start = start;
    }
};

// The dummy's reversal: an action on the first frames it is free after being held in hit or guard stun (a button tapped
// every other frame for eight frames from the frame the stun ends, or a jump held). kReversalChoices: the first off, then a jump
// toward the other side, then four buttons the game names (`buttons`: JVS button numbers 1-6)
inline const std::vector<std::string> kReversalChoices = {"Off", "Jump", "Light punch", "Heavy punch", "Light kick", "Heavy kick"};
class Reversal {
public:
    uint16_t Frame(int choice, bool stunned, bool facingLeft, const int buttons[4]) {
        if (!choice) {
            m_was = false;
            m_left = 0;
            return 0;
        }
        if (m_was && !stunned) {
            m_left = 8;
        }
        m_was = stunned;
        if (!m_left) {
            return 0;
        }
        m_left--;
        if (choice == 1) {
            return static_cast<uint16_t>(kUp | (facingLeft ? kLeft : kRight));
        }
        // (pressed every other frame of the eight: a fresh press on whichever the game first takes one)
        return (m_left & 1) ? static_cast<uint16_t>(kButton1 >> (buttons[(choice - 2) & 3] - 1)) : uint16_t{0};
    }
    void Clear() {
        *this = {};
    }

private:
    bool m_was = false;
    int m_left = 0;
};

class InputHistory {
public:
    static constexpr int kLines = 7;

    void Push(int player, uint16_t held, bool facingLeft) {
        Held *history = m_held[player];
        held &= kSticks | kButtons;
        if (history[0].frames && held == history[0].buttons) {
            if (history[0].frames < 999) {
                history[0].frames++;
            }
            return;
        }
        for (int i = kLines - 1; i > 0; i--) {
            history[i] = history[i - 1];
        }
        history[0] = {held, 1, facingLeft};
    }
    void Clear() {
        *this = {};
    }
    // Player 1's down the left edge, player 2's down the right, the newest at the top. The stick at rest (5) is not
    // shown: nothing held, no line; a button with the stick in the middle, the button alone (as cps2recomp's)
    void Hud(int player, const char *const names[6], std::vector<HudLine> &lines, float y = 0.30f, float spacing = 0.062f,
             int most = kLines) const {
        const Held *history = m_held[player];
        int row = 0;
        for (int i = 0; i < kLines && row < most && history[i].frames; i++) {
            if (!history[i].buttons) {
                continue;
            }
            std::string what = Notation(history[i].buttons, history[i].facingLeft, names);
            if (what.compare(0, 2, "5 ") == 0) {
                what.erase(0, 2);
            }
            char text[64];
            if (player == 0) {
                snprintf(text, sizeof(text), "%3u  %s", history[i].frames, what.c_str());
            } else {
                snprintf(text, sizeof(text), "%s  %3u", what.c_str(), history[i].frames);
            }
            lines.push_back({player == 0 ? 0.03f : 0.97f, y + spacing * static_cast<float>(row++), player == 0 ? -1 : 1, text});
        }
    }
    template <typename A>
    void Serialize(A &ar) {
        ar.Pod(m_held);
    }

private:
    struct Held {
        uint16_t buttons = 0;
        uint16_t frames = 0;
        bool facingLeft = false;
    };
    Held m_held[2][kLines];
};

// Damage taken by each side (cps2recomp's combo readout): each hit, and a combo's hits and total while the game keeps the
// side in its "being hit" state between them, under the side's health bar, with the round's best
class Combos {
public:
    static constexpr unsigned kShownFor = 180; // frames after the last hit

    // A side's health this frame, whether the game has it in its hit state now and had the frame before. Only a
    // fall in health with the hit state set counts (a hit sets both on the same frame; a character coming in or a
    // round starting changes the health without it). `ceiling`: how far the health can come back, in a game where part of
    // it can (its red health)
    void Frame(int side, unsigned health, bool hitNow, bool wasHit, int ceiling = -1) {
        Taken &t = m_t[side];
        if (t.known && health < t.health && hitNow) {
            const unsigned damage = t.health - health;
            if (!(wasHit && t.hits)) {
                t.hits = 0;
                t.combo = t.forGood = 0;
            }
            t.hits++;
            t.combo += damage;
            if (ceiling >= 0) {
                t.forGood += std::min(damage, static_cast<unsigned>(std::max(t.ceiling - ceiling, 0)));
            }
            t.last = damage;
            t.best = std::max(t.best, t.combo);
            t.since = 0;
        } else if (t.since < 1u << 20) {
            t.since++;
        }
        t.health = health;
        t.ceiling = ceiling;
        t.known = true;
    }
    // The side's health put back (a refill): the next hit is counted from here
    void Refilled(int side, unsigned health, int ceiling = -1) {
        m_t[side].health = health;
        m_t[side].ceiling = ceiling;
    }
    void Hud(int side, std::vector<HudLine> &lines, float y = 0.19f) const {
        const Taken &t = m_t[side];
        if (!t.hits || t.since >= kShownFor) {
            return;
        }
        const float x = side == 0 ? 0.03f : 0.97f;
        const int align = side == 0 ? -1 : 1;
        char text[64];
        if (t.hits > 1) {
            snprintf(text, sizeof(text), "%u hits  %u", t.hits, t.combo);
        } else {
            snprintf(text, sizeof(text), "%u", t.last);
        }
        // (no line longer than its half of a 4:3 picture: the other side's is on the same height)
        if (t.ceiling >= 0) {
            lines.push_back({x, y, align, std::string(text) + "   best " + std::to_string(t.best)});
            snprintf(text, sizeof(text), "%u for good, %u back", t.forGood, t.combo - t.forGood);
        } else {
            lines.push_back({x, y, align, text});
            snprintf(text, sizeof(text), "best %u", t.best);
        }
        lines.push_back({x, y + 0.06f, align, text});
    }
    void Clear() {
        *this = {};
    }

private:
    struct Taken {
        unsigned health = 0, hits = 0, combo = 0, forGood = 0, last = 0, best = 0, since = 0;
        int ceiling = -1;
        bool known = false;
    };
    Taken m_t[2];
};

} // namespace naomicomp::training
