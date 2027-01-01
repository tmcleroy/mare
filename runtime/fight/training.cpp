// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE; the parts from cps2recomp's fight/ (the same author's).
#include "training.h"

#include "../hit_boxes.h"
#include "../inputs.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <type_traits>

namespace mare::fight {

namespace {
    constexpr const char *kDummyPage = "Dummy";
    constexpr uint32_t kSticks = kInUp | kInDown | kInLeft | kInRight;
    constexpr int kMeterCells = 60, kSlots = 3, kInputLines = 7;
    constexpr int kRefillAfter = 90, kShownFor = 240, kReplayPause = 60, kTapWindow = 15;
    constexpr size_t kRecordingMost = 20 * 60;

    Description d;

    // --- the features, by name ---
    const std::vector<int> *g_values = nullptr;
    int Value(const char *name) {
        const size_t at = FeatureIndex(std::string(name));
        return g_values && at < g_values->size() ? (*g_values)[at] : 0;
    }

    // --- frame data: what both players do at each step of the game; from that each move's startup, active and recovery steps,
    // and after a hit or a guarded one who can act first ---
    struct Track {
        Doing doing = Doing::Free;
        bool inMove = false, hadActive = false, wasHit = false;
        int total = 0, startup = 0, active = 0, lastActiveAt = 0, moveFrame = -1;
        int shownStartup = 0, shownActive = 0, shownRecovery = 0;
        uint32_t shownAt = 0, freeAt = 0;
    };
    struct Frames {
        Track track[2];
        uint32_t step = 0;
        bool pending = false, pendingGuarded = false;
        int pendingVictim = 0;
        uint32_t pendingAt = 0;
        int advantageFor = -1, advantage = 0;
        bool advantageGuarded = false;
        uint32_t advantageAt = 0;
        uint8_t meter[2][kMeterCells] = {};
        int meterLength = 0, idle = 0;

        static Doing Classify(Track &t, const Player &p, uint32_t step) {
            const bool stands = p.moveFrame < 0 || p.moveFrame == t.moveFrame;
            const bool frozen = p.control == Player::Own && p.frozen && stands;
            t.moveFrame = p.moveFrame;
            if (p.control != Player::Own) {
                t.inMove = false; // (a move hit out of is not told of)
                return p.control == Player::Held ? Doing::Held : p.control == Player::Guarding ? Doing::GuardStun : Doing::HitStun;
            }
            if (p.canAct) {
                if (t.inMove) {
                    t.inMove = false;
                    if (t.hadActive) {
                        t.shownStartup = t.startup;
                        t.shownActive = t.active;
                        t.shownRecovery = t.total - t.lastActiveAt;
                        t.shownAt = step;
                    }
                }
                return Doing::Free;
            }
            if (p.airborne && !t.inMove) {
                return Doing::Air;
            }
            if (!t.inMove) {
                t.inMove = true;
                t.hadActive = false;
                t.total = t.startup = t.active = t.lastActiveAt = 0;
            } else if (frozen) {
                return t.doing;
            }
            t.total++;
            if (p.attackOut) {
                if (!t.hadActive) {
                    t.hadActive = true;
                    t.startup = t.total;
                }
                t.active++;
                t.lastActiveAt = t.total;
                return Doing::Active;
            }
            return t.hadActive ? Doing::Recovery : Doing::Startup;
        }
        void Step(const Player players[2]) {
            step++;
            for (int n = 0; n < 2; n++) {
                Track &t = track[n];
                const Doing before = t.doing;
                t.doing = Classify(t, players[n], step);
                if (t.doing == Doing::GuardStun || t.doing == Doing::HitStun || t.doing == Doing::Held) {
                    t.wasHit = true;
                }
                if (t.doing == Doing::Free && before != Doing::Free) {
                    t.freeAt = step;
                    if (t.wasHit) {
                        // (over a hit: the advantage is the other player's, once that one is free too)
                        t.wasHit = false;
                        pending = true;
                        pendingVictim = n;
                        pendingAt = step;
                        pendingGuarded = before == Doing::GuardStun;
                    }
                }
            }
            const Doing doing[2] = {track[0].doing, track[1].doing};
            if (pending) {
                const int attacker = 1 - pendingVictim;
                if (doing[pendingVictim] != Doing::Free) {
                    pending = false; // (hit again before the other was free)
                } else if (doing[attacker] == Doing::Free) {
                    pending = false;
                    advantageFor = attacker;
                    advantage = static_cast<int>(pendingAt) - static_cast<int>(track[attacker].freeAt);
                    advantageGuarded = pendingGuarded;
                    advantageAt = step;
                }
            }
            // The meter stands still while both are free, and starts afresh after a while of that
            if (doing[0] == Doing::Free && doing[1] == Doing::Free) {
                idle = std::min(idle + 1, 30);
                return;
            }
            if (idle >= 30) {
                meterLength = 0;
            }
            idle = 0;
            if (meterLength == kMeterCells) {
                for (auto &row : meter) {
                    std::copy(row + 1, row + kMeterCells, row);
                }
                meterLength--;
            }
            for (int n = 0; n < 2; n++) {
                meter[n][meterLength] = static_cast<uint8_t>(doing[n]);
            }
            meterLength++;
        }
    };

    // --- what hits have done to a player ---
    struct Taken {
        int last = 0, combo = 0, hits = 0, best = 0, since = 1 << 20;
        int health = -1; // (as the last frame left it; -1: not seen yet)
        int reeling = 0; // frames it has reeled from hits without a break
        int calm = 0;    // frames since it last reeled, from a hit or a guarded one
    };

    // --- what a player held, and for how many frames, newest first ---
    struct Held {
        uint32_t bits = 0;
        int frames = 0;
        bool facingLeft = false;
    };

    // --- the dummy ---
    enum Way { kOwn, kStands, kCrouches, kJumps, kRecord, kReplay, kReplayAny };
    constexpr int kAlone = 600; // frames with player 2's own controls untouched after which nobody is there
    struct Dummy {
        std::vector<uint16_t> slots[kSlots]; // (as they are with the dummy on the right)
        // The board's frame, in fours, each recording began on: a pass of a replay starts on the same beat, for some games take
        // a step only every other frame, and a move begun off it goes another way than it was recorded
        uint32_t phases[kSlots] = {};
        bool begins = false; // (the pass is yet to begin)
        bool pressedOnRight = true; // (where it stood as the frame recorded began: a replay turns a frame's presses by that too)
        bool recording = false, replaying = false, answering = false;
        int recordSlot = 0, replaySlot = 0, countdown = 0, pause = 0;
        size_t at = 0;
        Doing was = Doing::Free;
        int stun = 0, sinceGuarded = 1 << 20, sinceHurt = 1 << 20;
        bool attackerWas = false, guardPick = false, escapePick = false, lyingWas = false, hurryPick = false;
        uint32_t random = 0x2545F491;
        // (the coin keys: the way they chose, until the menu's own changes)
        int chosen = -1, menuWas = -1, before = kOwn;
        int taps = 0, sinceTap = 0;
        bool coinWas = false;
        // What it does in the frame to come: its own controls, player 1's, these, or these unless its own are used
        enum { Own, FromPlayer1, These, TheseIfAlone } plan = Own;
        int alone = kAlone; // (frames since anyone used its own controls)
        uint32_t held = 0;
        bool guard = false;
        int guardAfter = 0; // (frames until it holds a guard button: put in its place it may have to turn round first)
        uint32_t guardHeld = 0; // (what guards against what player 1 is doing now)
    };

    struct Session {
        bool on = false, booting = false, touched = false;
        int bootFrames = 0, choosingFrames = 0;
        bool fighting = false;
        bool planned = false; // (the dummy's plan is for the frame after the last kept one: also for frames run ahead of it)
        uint64_t frame = 0;   // the board's, as last seen
        std::vector<uint8_t> chooseStart, roundStart;
        const std::vector<uint8_t> *jump = nullptr;
        int place = -1; // (the jump's: where the players are put; -1 as they were)
        uint32_t heldOver = 0;
        bool choosingTwo = false;
        // (as the game was given them this frame)
        uint32_t player1 = 0, given[2] = {0, 0};
        bool start = false, startWas = false, coin = false;
        uint32_t step = 0;
        Player players[2];
        Frames frames;
        Taken taken[2];
        Held history[2][kInputLines];
        Dummy dummy;
    } s;
    // A replay watched (Game::watch): which readouts, 0 for none watched; the player's own session waits meanwhile
    int g_watch = 0;
    Session g_waits;
    // (a readout: the player's own choice in a session, the replay viewer's while one is watched)
    bool Shown(const char *name, int watched) {
        return g_watch ? (g_watch & watched) != 0 : Value(name) != 0;
    }
    // What the readouts have counted, as a moment of a replay keeps it
    struct Counted {
        uint64_t frame;
        bool fighting;
        uint32_t step;
        Frames frames;
        Taken taken[2];
        Held history[2][kInputLines];
    };

    uint32_t Random() {
        uint32_t &r = s.dummy.random;
        r ^= r << 13;
        r ^= r >> 17;
        r ^= r << 5;
        return r;
    }
    uint32_t Turned(uint32_t held, bool onRight) {
        const uint32_t sides = held & (kInLeft | kInRight);
        return !onRight && (sides == kInLeft || sides == kInRight) ? held ^ (kInLeft | kInRight) : held;
    }
    bool OnRight() {
        return s.players[1].x >= s.players[0].x;
    }

    void Afresh() {
        s.frames = Frames();
        for (Taken &t : s.taken) {
            t = Taken();
        }
        for (auto &row : s.history) {
            std::fill(std::begin(row), std::end(row), Held());
        }
        Dummy &dummy = s.dummy;
        dummy.at = 0;
        dummy.pause = dummy.stun = 0;
        dummy.answering = false;
        dummy.replaying = false; // (a replay going on begins again as one does: at its first press, or as recorded)
        dummy.was = Doing::Free;
        dummy.sinceGuarded = dummy.sinceHurt = 1 << 20;
    }

    int WayNow() {
        const int menu = Value("dummy_does");
        if (menu != s.dummy.menuWas) {
            s.dummy.menuWas = menu;
            s.dummy.chosen = -1;
        }
        return s.dummy.chosen >= 0 ? s.dummy.chosen : menu;
    }
    int Slot() {
        return std::clamp(Value("dummy_slot"), 0, kSlots - 1);
    }
    bool StartReplay(bool any) {
        Dummy &dummy = s.dummy;
        dummy.replaySlot = Slot();
        if (any) {
            int filled[kSlots], count = 0;
            for (int n = 0; n < kSlots; n++) {
                if (!dummy.slots[n].empty()) {
                    filled[count++] = n;
                }
            }
            if (count) {
                dummy.replaySlot = filled[Random() % static_cast<uint32_t>(count)];
            }
        }
        const std::vector<uint16_t> &recording = dummy.slots[dummy.replaySlot];
        dummy.at = 0;
        dummy.begins = true;
        if (Value("dummy_replay_start") == 0) {
            while (dummy.at < recording.size() && !recording[dummy.at]) {
                dummy.at++;
            }
            dummy.at = dummy.at < recording.size() ? dummy.at : 0;
        }
        return !recording.empty();
    }

    // Player 1's Coin while fighting: tapped twice, record (or stop); once, replay (or stop)
    void CoinKeys() {
        Dummy &dummy = s.dummy;
        const bool pressed = s.coin && !dummy.coinWas;
        dummy.coinWas = s.coin;
        if (!Value("dummy_coin_keys")) {
            return;
        }
        if (pressed) {
            dummy.taps++;
            dummy.sinceTap = 0;
        } else if (dummy.taps) {
            dummy.sinceTap++;
        }
        const int way = WayNow();
        const bool working = way == kRecord || way == kReplay || way == kReplayAny;
        if (!working) {
            dummy.before = way;
        }
        if (dummy.taps >= 2) {
            dummy.taps = 0;
            dummy.chosen = way == kRecord ? dummy.before : kRecord;
        } else if (dummy.taps == 1 && dummy.sinceTap > kTapWindow) {
            dummy.taps = 0;
            // (with nothing recorded there is nothing to replay, and the dummy would only stand there)
            if (way == kReplay || way == kReplayAny) {
                dummy.chosen = dummy.before;
            } else if (way == kRecord || !dummy.slots[Slot()].empty()) {
                dummy.chosen = kReplay;
            }
        }
    }

    // The menu opens by Start and Select together, and Select is the coin: it goes down a moment before Start, and was taken for
    // a tap, which began or ended a replay just after the menu closed. And what the taps chose is put in the menu's own row, or
    // choosing there what the row already said would change nothing
    void MenuOpens(std::vector<int> &values) {
        Dummy &dummy = s.dummy;
        dummy.taps = 0;
        dummy.coinWas = true; // (one not yet seen, or still going on, is no tap either)
        const size_t at = FeatureIndex(std::string("dummy_does"));
        if (s.on && dummy.chosen >= 0 && at < values.size()) {
            values[at] = dummy.menuWas = dummy.chosen;
            dummy.chosen = -1;
        }
    }

    // What the dummy does in the frame to come, from what the last one left
    void PlanDummy(const Board &board) {
        Dummy &dummy = s.dummy;
        CoinKeys();
        const int way = WayNow();
        const bool replay = way == kReplay || way == kReplayAny;
        if (way == kRecord && !dummy.recording) {
            static constexpr int kCounts[] = {0, 60, 180};
            dummy.recordSlot = Slot();
            dummy.slots[dummy.recordSlot].clear();
            dummy.countdown = kCounts[std::clamp(Value("dummy_record_start"), 0, 2)];
        } else if (way != kRecord && dummy.recording) {
            std::vector<uint16_t> &made = dummy.slots[dummy.recordSlot];
            while (!made.empty() && !made.back()) {
                made.pop_back(); // (the time it took to work the menu)
            }
        }
        if (replay && !dummy.replaying) {
            StartReplay(way == kReplayAny);
            dummy.pause = 0;
        }
        dummy.recording = way == kRecord;
        dummy.replaying = replay;
        dummy.guard = false;
        dummy.held = 0;
        if (dummy.recording) {
            dummy.plan = Dummy::FromPlayer1;
            dummy.pressedOnRight = OnRight();
            return;
        }
        dummy.plan = way == kOwn ? Dummy::Own : Dummy::These;

        const Doing doing = s.frames.track[1].doing;
        const bool reeling = doing == Doing::HitStun || doing == Doing::GuardStun || doing == Doing::Held;
        dummy.stun = reeling ? dummy.stun + 1 : 0;
        const int answers = Value("dummy_reversal"); // 1 after guarding, 2 after being hit, 3 either
        if (doing == Doing::Free && dummy.was != Doing::Free && !dummy.answering) {
            const bool guarded = dummy.was == Doing::GuardStun, hit = dummy.was == Doing::HitStun || dummy.was == Doing::Held;
            const bool sometimes = Value("dummy_reversal_random") != 0;
            if (((guarded && (answers & 1)) || (hit && (answers & 2))) && (!sometimes || (Random() & 0x100))) {
                dummy.answering = StartReplay(way == kReplayAny || sometimes);
            }
        }
        dummy.was = doing;
        bool busy = false;
        const std::vector<uint16_t> &recording = dummy.slots[dummy.replaySlot];
        if (dummy.answering) {
            dummy.plan = Dummy::These;
            dummy.held = Turned(recording[dummy.at], OnRight());
            busy = true;
            if (++dummy.at >= recording.size()) {
                dummy.answering = false;
                dummy.pause = kReplayPause;
                dummy.at = 0;
            }
        } else if (replay && !recording.empty()) {
            if (dummy.pause > 0) {
                if (--dummy.pause == 0) {
                    StartReplay(way == kReplayAny);
                }
            } else if (dummy.begins && ((static_cast<uint32_t>(board.frame) - dummy.phases[dummy.replaySlot] - dummy.at) & 3)) {
                busy = true; // (three frames at most, for the beat; an answer cannot wait)
            } else {
                dummy.begins = false;
                dummy.held = Turned(recording[dummy.at], OnRight());
                busy = true;
                if (++dummy.at >= recording.size()) {
                    dummy.pause = kReplayPause;
                    dummy.at = 0;
                }
            }
        } else if (replay) {
            StartReplay(way == kReplayAny);
        } else if (way == kCrouches) {
            dummy.held = kInDown;
        } else if (way == kJumps) {
            dummy.held = kInUp;
        }

        dummy.alone = std::min(dummy.alone + 1, kAlone);
        if (d.rise && !busy && (way != kOwn || dummy.alone == kAlone)) {
            if (const uint32_t up = d.rise(board, 1)) {
                dummy.held = up;
                dummy.plan = way == kOwn ? Dummy::TheseIfAlone : Dummy::These;
            }
        }

        bool hurries = false; // (nothing else is pressed then: a button held is no pressing)
        if (d.hurryUp) {
            uint32_t press = 0;
            const bool lies = d.hurryUp(board, 1, press);
            if (lies && !dummy.lyingWas) {
                dummy.hurryPick = (Random() & 0x100) != 0;
            }
            dummy.lyingWas = lies;
            const int hurry = Value("dummy_recovery");
            if (lies && !busy && (hurry == 1 || (hurry == 2 && dummy.hurryPick))) {
                hurries = true;
                dummy.plan = Dummy::These;
                dummy.held = press;
            }
        }

        // Guarding: 1 always, 2 for a moment after a hit, 3 one attack in two, 4 only the first of those that follow each other
        dummy.sinceHurt = doing == Doing::HitStun || doing == Doing::Held ? 0 : std::min(dummy.sinceHurt + 1, 1 << 20);
        dummy.sinceGuarded = doing == Doing::GuardStun ? 0 : std::min(dummy.sinceGuarded + 1, 1 << 20);
        const Doing one = s.frames.track[0].doing;
        const bool attacking = one == Doing::Startup || one == Doing::Active;
        if (attacking && !dummy.attackerWas) {
            dummy.guardPick = (Random() & 0x100) != 0;
        }
        dummy.attackerWas = attacking;
        if (!busy && !hurries) {
            switch (Value("dummy_guard")) {
            case 1: dummy.guard = true; break;
            case 2: dummy.guard = dummy.sinceHurt < 90 || dummy.sinceGuarded < 5; break;
            case 3: dummy.guard = dummy.guardPick; break;
            case 4: dummy.guard = dummy.sinceGuarded > 60 && dummy.sinceHurt > 60; break;
            default: break;
            }
        }
        // Thrown
        if (d.throwEscape && doing == Doing::Held) {
            if (dummy.stun == 1) {
                dummy.escapePick = (Random() & 0x100) != 0;
            }
            const int escape = Value("dummy_tech");
            if (escape == 1 || (escape == 2 && dummy.escapePick)) {
                const uint32_t away = OnRight() ? kInRight : kInLeft, towards = OnRight() ? kInLeft : kInRight;
                dummy.plan = Dummy::These;
                dummy.held = d.throwEscape(board, dummy.stun - 1, towards, away);
            }
        }
    }

    // --- the way to the character choice ---
    int Unseen(Board &board, const std::vector<int> &) {
        if (!s.booting) {
            return -1;
        }
        constexpr int kBootMost = 6000, kCoinsMost = 3000;
        const bool press = s.bootFrames % 16 < 5;
        if (++s.bootFrames > kBootMost) {
            s.booting = s.on = false; // (it did not get there: the game is the player's)
            return -1;
        }
        if (d.phase(board) == Description::Phase::Choosing) {
            const int n = s.choosingFrames++;
            if (n >= d.bothIn) {
                s.booting = false;
                s.chooseStart.clear();
                board.Save(s.chooseStart);
                return -1;
            }
            return n >= d.secondIn && n < d.secondIn + 5 ? kUnseenStart2 : 0;
        }
        s.choosingFrames = 0;
        // (coins until there is one for each player; or, none counted for long, free play)
        if (d.credits(board) < 2 && s.bootFrames < kCoinsMost) {
            return press ? kUnseenCoin : 0;
        }
        return press ? kUnseenStart : 0;
    }

    void End() {
        s.on = s.booting = false;
        s.jump = nullptr;
        s.chooseStart = {};
        s.roundStart = {};
    }

    void Command(int which) {
        End();
        if (which == 0) {
            s.on = s.booting = true;
            s.bootFrames = s.choosingFrames = 0;
            s.fighting = s.choosingTwo = false;
            s.heldOver = 0;
            Afresh();
        }
    }

    void StartOver(int stick) {
        if (s.roundStart.empty()) {
            return;
        }
        int place = Value("restart_at");
        if (stick) {
            place = (stick & kInLeft ? 1 : stick & kInRight ? 2 : 0) + (stick & kInDown ? 3 : 0);
        }
        s.jump = &s.roundStart;
        s.place = place;
    }

    bool CommandInPlace(Board &, int which) {
        if (which == 0) {
            // (a session's Start again: back to the character choice, at once)
            if (s.on && !s.booting && !s.chooseStart.empty()) {
                s.jump = &s.chooseStart;
                s.place = -1;
                return true;
            }
            return false;
        }
        StartOver(0);
        return true;
    }

    const std::vector<uint8_t> *Jump() {
        const std::vector<uint8_t> *to = s.jump;
        s.jump = nullptr;
        return to;
    }
    bool KeepsMore() {
        return s.on;
    }
    void Watch(int shown) {
        if (shown && !g_watch) {
            g_waits = std::move(s);
            s = Session();
        } else if (!shown && g_watch) {
            s = std::move(g_waits);
            g_waits = Session();
        }
        g_watch = shown;
    }
    void Watched(Board &board, std::vector<uint8_t> &counted, bool putBack) {
        static_assert(std::is_trivially_copyable_v<Counted>);
        if (!putBack) {
            counted.assign(sizeof(Counted), 0); // (the padding too: the same moment, the same bytes)
            Counted &c = *reinterpret_cast<Counted *>(counted.data());
            c.frame = s.frame;
            c.fighting = s.fighting;
            c.step = s.step;
            c.frames = s.frames;
            for (int n = 0; n < 2; n++) {
                c.taken[n] = s.taken[n];
                std::copy(std::begin(s.history[n]), std::end(s.history[n]), c.history[n]);
            }
            return;
        }
        Counted c;
        if (counted.size() != sizeof c) {
            s.fighting = false;
            s.frame = board.frame;
            Afresh();
            return;
        }
        std::memcpy(&c, counted.data(), sizeof c);
        s.frame = c.frame;
        s.fighting = c.fighting;
        s.step = c.step;
        s.frames = c.frames;
        for (int n = 0; n < 2; n++) {
            s.taken[n] = c.taken[n];
            std::copy(std::begin(c.history[n]), std::end(c.history[n]), s.history[n]);
        }
    }
    void Jumped(Board &board) {
        s.planned = false;
        const int place = s.place;
        s.place = -1;
        s.fighting = false;
        s.choosingTwo = false;
        s.heldOver = kSticks | kInButtonBits;
        s.frame = board.frame; // (not another jump of the board, as AfterFrame would take it: a replay begins only once)
        Afresh();
        if (place < 0) {
            return;
        }
        s.fighting = true;
        s.dummy.guardAfter = 30;
        s.step = d.step(board);
        int x[2] = {d.startX[0], d.startX[1]};
        if (!d.corners) {
            if (place % 3) {
                const int middle = (x[0] + x[1]) / 2, apart = place % 3 == 1 ? d.closeApart : d.farApart;
                x[0] = middle - apart / 2;
                x[1] = middle + apart / 2;
            }
        } else if (place % 3 == 1) {
            x[0] = d.stageLeft;
            x[1] = d.stageLeft + d.cornerApart;
        } else if (place % 3 == 2) {
            x[0] = d.stageRight - d.cornerApart;
            x[1] = d.stageRight;
        }
        if (place >= 3) {
            std::swap(x[0], x[1]);
        }
        for (int n = 0; n < 2; n++) {
            d.setX(board, n, x[n]);
        }
    }

    void BeforeFrame(Board &board, const std::vector<int> &values) {
        g_values = &values;
        if (!s.on || s.booting) {
            return;
        }
        if (!s.planned) {
            s.planned = true;
            s.dummy.plan = Dummy::Own;
            s.dummy.guard = false;
            if (s.fighting) {
                PlanDummy(board);
            }
        }
        if (d.guard) {
            d.guard(board, s.dummy.guard, true);
            s.touched = true;
        }
    }

    // The controls as the game is about to be given them (each time it asks: only the frame's own values are kept)
    void Controls(Board &board, uint32_t inputs[2], uint32_t &system) {
        if (!s.on || s.booting) {
            return;
        }
        s.start = (system & kSysStart1) != 0;
        s.coin = (system & (kSysCoin1 | kSysCoin2)) != 0;
        s.player1 = inputs[0];
        system &= ~static_cast<uint32_t>(kSysStart1 | kSysCoin1 | kSysCoin2 | (s.fighting ? kSysStart2 : 0)); // (the session's own keys)
        if (s.choosingTwo) {
            // Player 1 has chosen: its controls choose for player 2; what it held as it chose, only once let go
            inputs[1] |= inputs[0] & ~s.heldOver;
            inputs[0] = 0;
        } else if (s.fighting) {
            const uint32_t all = kInPlayerBits;
            if (inputs[1] & all) {
                s.dummy.alone = 0;
            }
            if (s.dummy.plan == Dummy::FromPlayer1) {
                inputs[1] = (inputs[1] & ~all) | (inputs[0] & all);
                inputs[0] &= ~all;
            } else if (s.dummy.plan == Dummy::These || (s.dummy.plan == Dummy::TheseIfAlone && !(inputs[1] & all))) {
                inputs[1] = (inputs[1] & ~all) | s.dummy.held;
            }
            if (s.dummy.guard && !s.dummy.guardAfter) {
                inputs[1] |= d.guardButton | s.dummy.guardHeld;
            }
        }
        s.given[0] = inputs[0];
        s.given[1] = inputs[1];
    }

    // What the readouts tell of, from the frame just run: only looks
    void Count(Board &board) {
        for (int n = 0; n < 2; n++) {
            Held *history = s.history[n];
            const uint32_t held = s.given[n] & kInPlayerBits;
            if (history[0].frames && history[0].bits == held) {
                history[0].frames = std::min(history[0].frames + 1, 999);
            } else {
                std::copy_backward(history, history + kInputLines - 1, history + kInputLines);
                history[0] = {held, 1, s.players[n].facingLeft};
            }
        }
        const uint32_t step = d.step(board);
        const Doing before[2] = {s.frames.track[0].doing, s.frames.track[1].doing};
        if (step != s.step) {
            s.step = step;
            s.frames.Step(s.players);
        }
        for (int n = 0; n < 2; n++) {
            Taken &t = s.taken[n];
            t.since = std::min(t.since + 1, 1 << 20);
            const int health = s.players[n].health;
            if (t.health >= 0 && health < t.health) {
                // (in some games the health falls a frame after the hit is felt: that much reeling is this hit's own)
                const bool goesOn = t.hits && (before[n] == Doing::HitStun || before[n] == Doing::Held) && (t.reeling > 1 || t.since <= 2);
                if (!goesOn) {
                    t.combo = t.hits = 0;
                }
                t.last = t.health - health;
                t.combo += t.last;
                t.hits++;
                t.best = std::max(t.best, t.combo);
                t.since = 0;
            }
            t.health = health;
            const Doing doing = s.frames.track[n].doing;
            t.reeling = doing == Doing::HitStun || doing == Doing::Held ? std::min(t.reeling + 1, 1 << 20) : 0;
            t.calm = doing == Doing::HitStun || doing == Doing::GuardStun || doing == Doing::Held ? 0 : std::min(t.calm + 1, 1 << 20);
        }
    }
    // A replay's frame: counted as a session's, and nothing of the game touched
    void Look(Board &board) {
        if (board.frame != s.frame + 1) {
            s.fighting = false;
            Afresh();
        }
        s.frame = board.frame;
        const bool fighting = d.phase(board) == Description::Phase::Fighting || (d.alone && d.alone(board) == Description::Phase::Fighting);
        for (int n = 0; n < 2 && fighting; n++) {
            s.players[n] = d.player(board, n);
            s.given[n] = board.inputs[n];
        }
        if (fighting && !s.fighting) {
            Afresh();
            s.step = d.step(board);
        } else if (fighting) {
            Count(board);
        }
        s.fighting = fighting;
    }

    void AfterFrame(Board &board, const std::vector<int> &values) {
        g_values = &values;
        if (g_watch) {
            Look(board);
            return;
        }
        if (!s.on) {
            if (s.touched && d.guard) {
                d.guard(board, false, false);
                s.touched = false;
            }
            return;
        }
        if (s.booting) {
            return;
        }
        s.planned = false;
        if (board.frame != s.frame + 1) {
            Afresh(); // (a state loaded, rewound, a practice point: nothing seen before it counts)
            s.step = d.step(board);
        }
        s.frame = board.frame;
        s.heldOver &= s.player1;
        s.dummy.guardAfter = std::max(s.dummy.guardAfter - 1, 0);
        s.dummy.guardHeld = d.guardHolds ? d.guardHolds(board) : 0;
        const Description::Phase phase = d.phase(board);
        const bool pressed = s.start && !s.startWas;
        s.startWas = s.start;
        if (phase == Description::Phase::Choosing && d.holdChoice && !d.chosen(board, 1)) {
            d.holdChoice(board);
        }
        const bool two = phase == Description::Phase::Choosing && d.chosen(board, 0) && !d.chosen(board, 1);
        if (two && !s.choosingTwo) {
            s.heldOver = s.player1;
        }
        s.choosingTwo = two;
        if (phase == Description::Phase::Round || phase == Description::Phase::Fighting) {
            d.setClock(board, d.clockFull);
        }
        const bool fighting = phase == Description::Phase::Fighting;
        for (int n = 0; n < 2; n++) {
            s.players[n] = d.player(board, n);
        }
        if (!fighting) {
            s.fighting = false;
            return;
        }
        if (!s.fighting) {
            s.fighting = true;
            Afresh();
            s.step = d.step(board);
            s.roundStart.clear();
            board.Save(s.roundStart);
            return;
        }
        if (pressed) {
            StartOver(static_cast<int>(s.player1 & kSticks));
            return;
        }
        if (s.dummy.recording) {
            if (s.dummy.countdown > 0) {
                s.dummy.countdown--;
            } else if (std::vector<uint16_t> &made = s.dummy.slots[s.dummy.recordSlot]; made.size() < kRecordingMost) {
                if (made.empty()) {
                    s.dummy.phases[s.dummy.recordSlot] = static_cast<uint32_t>(board.frame - 1) & 3; // (the frame just run)
                }
                made.push_back(static_cast<uint16_t>(Turned(s.given[1] & kInPlayerBits, s.dummy.pressedOnRight)));
            }
        }
        Count(board);
        for (int n = 0; n < 2; n++) {
            Taken &t = s.taken[n];
            const int health = t.health;
            int now = health;
            const Doing doing = s.frames.track[n].doing;
            if (Value("health_refill") && t.since > kRefillAfter && doing != Doing::HitStun && doing != Doing::Held && now < d.healthFull) {
                now = d.healthFull;
            }
            now = std::max(now, d.healthLeast); // (nobody is knocked out)
            if (d.restore && Value("health_refill") && t.calm > kRefillAfter) {
                d.restore(board, n);
            }
            if (now != health) {
                d.setHealth(board, n, now);
            }
            t.health = now;
        }
        if (d.fillGauge) {
            const int full = Value("full_gauge");
            for (int n = 0; n < 2; n++) {
                if (full & (n + 1)) {
                    d.fillGauge(board, n);
                }
            }
        }
    }

    // --- what is shown ---
    std::string Notation(const Held &held) {
        bool left = held.bits & kInLeft, right = held.bits & kInRight;
        if (held.facingLeft) {
            std::swap(left, right);
        }
        const int column = left ? 0 : right ? 2 : 1, row = held.bits & kInDown ? 0 : held.bits & kInUp ? 2 : 1;
        std::string text;
        if (row != 1 || column != 1) {
            text += static_cast<char>('1' + row * 3 + column);
        }
        for (int b = 0; b < 6; b++) {
            if (held.bits & kInButton1 << b) {
                text += (text.empty() ? "" : " ") + std::string(d.buttons[b]);
            }
        }
        return text;
    }

    void Hud(const Board &, HudDrawing &out) {
        if ((!s.on && !g_watch) || !s.fighting) {
            return;
        }
        char text[80];
        const Frames &f = s.frames;
        for (int n = 0; n < 2; n++) {
            const float x = n == 0 ? 0.015f : 0.985f;
            const int align = n == 0 ? -1 : 1;
            const Taken &t = s.taken[n];
            if (Shown("damage_readout", Game::kWatchData) && t.hits && t.since < kShownFor) {
                if (t.hits > 1) {
                    snprintf(text, sizeof text, "%d HITS  %d   BEST %d", t.hits, t.combo, t.best);
                } else {
                    snprintf(text, sizeof text, "%d   BEST %d", t.last, t.best);
                }
                out.lines.push_back({x, 0.225f, align, text});
            }
            if (Shown("fight_inputs", Game::kWatchInputs)) {
                float y = 0.31f;
                for (const Held &held : s.history[n]) {
                    if (const std::string what = held.frames ? Notation(held) : ""; !what.empty()) {
                        if (n == 0) {
                            snprintf(text, sizeof text, "%3d  %s", held.frames, what.c_str());
                        } else {
                            snprintf(text, sizeof text, "%s  %3d", what.c_str(), held.frames);
                        }
                        out.lines.push_back({x, y, align, text});
                        y += 0.055f;
                    }
                }
            }
            const Track &m = f.track[n];
            if (Shown("frame_data", Game::kWatchData)) {
                if (f.advantageFor == n && f.step - f.advantageAt < 300) {
                    snprintf(text, sizeof text, "%+d ON %s", f.advantage, f.advantageGuarded ? "GUARD" : "HIT");
                    out.lines.push_back({x, 0.735f, align, text});
                }
                if (m.shownAt && f.step - m.shownAt < 300) {
                    snprintf(text, sizeof text, "STARTUP %d  ACTIVE %d  RECOVERY %d", m.shownStartup, m.shownActive, m.shownRecovery);
                    out.lines.push_back({x, 0.79f, align, text});
                }
            }
        }
        if (Shown("frame_meter", Game::kWatchData) && f.meterLength) {
            constexpr float kCell = 0.0118f, kRow = 0.028f, kTop = 0.86f, kLeft = 0.5f - kMeterCells * kCell / 2;
            // (red in the low byte: free, startup, active, recovery, hit, guarding, in the air, held)
            static constexpr uint32_t kColours[] = {0xFF382C28, 0xFF6EC83C, 0xFF3C3CF0, 0xFFFA7846, 0xFF3CD2FA, 0xFFE6DC5A, 0xFFA09696, 0xFFE66EC8};
            out.boxes.push_back({kLeft - 0.003f, kTop - 0.006f, kLeft + kMeterCells * kCell + 0.003f, kTop + 2 * kRow + 0.004f, 0xC8120C0A});
            for (int n = 0; n < 2; n++) {
                for (int i = 0; i < f.meterLength; i++) {
                    const float x0 = kLeft + static_cast<float>(i) * kCell, y0 = kTop + static_cast<float>(n) * kRow;
                    out.boxes.push_back({x0, y0, x0 + kCell * 0.84f, y0 + kRow * 0.86f, kColours[f.meter[n][i]]});
                }
            }
        }
        const Dummy &dummy = s.dummy;
        if (dummy.recording || dummy.replaying) {
            const std::vector<uint16_t> &recording = dummy.slots[dummy.recording ? dummy.recordSlot : dummy.replaySlot];
            const double seconds = static_cast<double>(recording.size()) / 60;
            if (dummy.recording && dummy.countdown > 0) {
                snprintf(text, sizeof text, "RECORDING %d IN %d", dummy.recordSlot + 1, (dummy.countdown + 59) / 60);
            } else if (dummy.recording) {
                snprintf(text, sizeof text, "RECORDING %d  %.1f S", dummy.recordSlot + 1, seconds);
            } else if (recording.empty()) {
                snprintf(text, sizeof text, "NOTHING RECORDED IN %d", dummy.replaySlot + 1);
            } else {
                snprintf(text, sizeof text, "REPLAY %d  %.1f / %.1f S", dummy.replaySlot + 1, static_cast<double>(dummy.at) / 60, seconds);
            }
            out.lines.push_back({0.5f, 0.225f, 0, text});
        }
    }
} // namespace

// The two-player game on, for the sets online: read from memory alone, so the same on every machine
Versus Playing(const Board &board) {
    const Description::Phase phase = d.phase(board);
    Versus v;
    v.fighting = phase == Description::Phase::Fighting;
    v.known = d.roundsAlways || v.fighting || phase == Description::Phase::Round || phase == Description::Phase::Choosing;
    v.people = d.people ? d.people(board) : true;
    for (int n = 0; n < 2; n++) {
        v.rounds[n] = d.roundsWon(board, n);
        v.known = v.known && v.rounds[n] >= 0 && v.rounds[n] <= 9;
    }
    return v;
}

void AddTraining(Game &game, const Description &description) {
    d = description;
    if (d.roundsWon) {
        game.versus = Playing;
    }
    game.person = d.person;
    game.computer = d.computer;
    game.fighting = [](const Board &board) {
        return d.phase(board) == Description::Phase::Fighting || (d.alone && d.alone(board) == Description::Phase::Fighting);
    };
    game.commands.push_back({kTrainingPage, "Start", "Practice with no clock and no KO. You choose both characters. Reset game ends it."});
    game.commands.push_back({kTrainingPage, "Start over",
                             d.corners ? "Puts the round back as it began. Player 1's Start does it too while fighting; hold the stick to "
                                         "choose: left or right a corner, down the sides swapped."
                                       : "Puts the round back as it began. Player 1's Start does it too while fighting; hold the stick to "
                                         "choose: left close together, right far apart, down the sides swapped."});
    std::vector<recomp::FeatureInfo> list = {
        {"restart_at", kTrainingPage, "Start over at",
         "Swapped: player 1 on the right.",
         0,
         d.corners ? std::vector<std::string>{"Middle", "Left corner", "Right corner", "Middle, swapped", "Left corner, swapped", "Right corner, swapped"}
                   : std::vector<std::string>{"As a round begins", "Close", "Far", "As a round begins, swapped", "Close, swapped", "Far, swapped"}},
        {"damage_readout", kTrainingPage, "Combo readout", "The combo's hits and damage, and the round's best.", recomp::kFeatureEnhanced, {}},
        {"fight_inputs", kTrainingPage, "Input history", "What each player presses, and for how long. Directions are numbers: 6 forward, 2 down.", recomp::kFeatureEnhanced, {}},
        {"frame_data", kTrainingPage, "Frame data", "A move's startup, active and recovery frames, and who acts first after a hit or guard.", 0, {}},
        {"frame_meter", kTrainingPage, "Frame meter", "One cell a frame. Green: startup. Red: active. Blue: recovery. Yellow: hit. Light blue: guarded. Grey: in the air.", 0, {}},
        {"health_refill", kTrainingPage, "Health refills", "Health comes back after a moment without being hit.", recomp::kFeatureEnhanced, {}},
    };
    if (d.fillGauge) {
        list.push_back({"full_gauge", kTrainingPage, std::string("Full ") + d.gaugeName, std::string("In a session: the ") + d.gaugeName + " is kept full.", 0,
                        {"Off", "Player 1", "Player 2", "Both"}});
    }
    list.push_back({"dummy_does", kDummyPage, "Dummy does", "Record: you control player 2, for up to 20 seconds. Replay: repeats the recording.", 0,
                    {"Own controls", "Stands", "Crouches", "Jumps", "Record", "Replay", "Replay any slot"}, {"own", "stand", "crouch", "jump", "record", "replay", "replay_any"}});
    list.push_back({"dummy_coin_keys", kDummyPage, "Coin records and replays", "Player 1's Coin: twice starts or stops Record; once starts or stops Replay.", recomp::kFeatureEnhanced, {}});
    list.push_back({"dummy_slot", kDummyPage, "Recording slot", "Which of three recordings Record makes and Replay plays.", 0, {"1", "2", "3"}});
    list.push_back({"dummy_record_start", kDummyPage, "Recording starts", "At once, or after a countdown in which your controls already work player 2.", 0, {"At once", "After 1 second", "After 3 seconds"}});
    list.push_back({"dummy_replay_start", kDummyPage, "Replays start", "At the first press, or with the recorded wait before it.", 0, {"At the first press", "As recorded"}});
    if (d.guard || d.guardButton || d.guardHolds) {
        list.push_back({"dummy_guard", kDummyPage, "Guards", "When player 2 guards.", 0,
                        {"Off", "Always", "After a hit", "At random", "First hit only"}});
    }
    list.push_back({"dummy_reversal", kDummyPage, "Answers with the recording", "Player 2 plays the recording once it can act after guarding, being hit, or either.", 0, {"Off", "After guarding", "After being hit", "After either"}});
    list.push_back({"dummy_reversal_random", kDummyPage, "Answers now and then", "Player 2 answers only half the time, with any slot that has a recording.", 0, {}});
    if (d.throwEscape) {
        list.push_back({"dummy_tech", kDummyPage, "Escapes throws", "Whether player 2 escapes your throws.", 0, {"Off", "Always", "At random"}});
    }
    if (d.hurryUp) {
        list.push_back({"dummy_recovery", kDummyPage, "Gets up quickly", "Whether player 2 gets up as soon as it can after a knockdown.", 0, {"Off", "Always", "At random"}});
    }
    game.features.insert(game.features.end(), list.begin(), list.end());
    if (d.hitBoxes) {
        auto boxes = hitboxes::Features(1u << HitBox::Hurt | 1u << HitBox::Strike);
        boxes.front().description = "Where fighters can be hit and where attacks land. Each kind has its color below.";
        game.features.insert(game.features.end(), boxes.begin(), boxes.end());
        game.pictureLag = d.pictureLag;
        game.hitBoxes = [](const Board &board, std::vector<HitBox> &out) {
            if (s.on || g_watch ? s.fighting : d.fights ? d.fights(board) : d.phase(board) == Description::Phase::Fighting) {
                d.hitBoxes(board, out);
                // (what an attack hits with over the bodies, whoever's they are)
                std::stable_partition(out.begin(), out.end(), [](const HitBox &box) { return box.kind != HitBox::Strike; });
            }
        };
    }
    game.command = Command;
    game.commandInPlace = CommandInPlace;
    game.unseen = Unseen;
    game.menuOpens = MenuOpens;
    game.beforeFrame = BeforeFrame;
    game.controls = Controls;
    game.afterFrame = AfterFrame;
    game.jump = Jump;
    game.jumped = Jumped;
    game.keepsMore = KeepsMore;
    game.watch = Watch;
    game.watched = Watched;
    game.hud = Hud;
}

const Description &Described() {
    return d;
}

} // namespace mare::fight
