// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Psychic Force: what the game adds to the front end, its training session (runtime/fight/training.h). Where the game
// keeps things was found by running it (tools/probe).
#include "../../../runtime/fight/training.h"

#include "../../../runtime/inputs.h"

#include <cstring>
#include <utility>
#include <vector>

namespace mare {

namespace {
    // (RAM's addresses, without the segment's bits)
    constexpr uint32_t kWon = 0xF1; // the rounds won
    constexpr uint32_t kPart = 0x127478;    // 30 a round, 40 after one
    constexpr uint32_t kStep = 0x1277F8;    // 1 while a round is fought, the demo's too, whose ranking and title come over a fight that stands still
    constexpr uint32_t kGo = 0x127758;      // 1 from a round's "GO" to its end
    constexpr uint32_t kStarts = 0x1279EC;  // not 0 from the first coin's screen to the end of the character choice
    constexpr uint32_t kClock = 0x127894;   // 16 bits: seconds left
    constexpr uint32_t kCredits = 0x1276E8;
    constexpr uint32_t kSteps = 0x1278B4;   // goes on by one with each step, of two frames
    constexpr uint32_t kChoiceTime = 0x1C0154; // 16 bits, shared countdown for character and guard choice
    constexpr uint32_t kChosen = 0x1B8BEC, kChosenSize = 0x3C0; // 3 once the character and the way to guard are chosen
    constexpr uint32_t kPlayer1 = 0x18EE00, kPlayerSize = 0x140;
    // A player's record
    constexpr uint32_t kRecord = 0x78;  // (where the game's own code has it begin)
    constexpr uint32_t kFlags = 0x80;
    constexpr uint32_t kPlace = 0x84;   // where its place is kept: from 0x18 there, 32 bits each across and down
    constexpr uint32_t kHealth = 0xD8;  // 16 bits: 1000 full
    constexpr uint32_t kGauge = 0xDA;   // 16 bits: the psychic power, 400 as a round starts
    constexpr uint32_t kIn = 0xF3;      // a person plays it: which match it is on, 1 the first and all through two people's; 0 the computer
    constexpr uint32_t kDoing = 0xE2;   // up to 0x0B flying about, 0x0C guarding, then its attacks
    constexpr uint32_t kPad = 0xF0;     // 1: its stick's last moves are kept, for its special moves
    // What the game runs side by side: a block each, with a place for a call it makes once when its turn comes. One of them is a
    // player's pad or the computer in its place, which is chosen as the fight begins
    constexpr uint32_t kTasks = 0x1A6150, kTaskSize = 0x600, kTaskCount = 24;
    constexpr uint32_t kTaskFlags = 0x00, kTaskStack = 0x0C, kTaskCall = 0x10, kTaskFor = 0x14; // (flags: bit 4, there is a call)
    constexpr uint32_t kTaskTop = 0x580, kTaskFrame = 56;                    // (where a call has the whole stack to itself; what a task keeps on it while it waits)
    constexpr uint32_t kTaskBegan = 0x5D8, kTaskBeganFor = 0x5E4;            // (left at its stack's top: what it began as, and for which record)
    constexpr uint32_t kByPad = 0x80020260, kByComputer = 0x8008067C;
    enum Flags : uint32_t { kGuards = 0x00080000, kCanHit = 0x00100000, kIsHit = 0x01000000, kStopped = 0xC0000000 };
    enum Doing : uint8_t { kGuarding = 0x0C, kThrowing = 0x1C };

    uint8_t Ram8(const Board &b, uint32_t at) {
        return b.Ram()[at];
    }
    uint16_t Ram16(const Board &b, uint32_t at) {
        uint16_t v;
        std::memcpy(&v, &b.Ram()[at], 2);
        return v;
    }
    uint32_t Ram32(const Board &b, uint32_t at) {
        uint32_t v;
        std::memcpy(&v, &b.Ram()[at], 4);
        return v;
    }
    void SetRam16(Board &b, uint32_t at, int v) {
        const uint16_t w = static_cast<uint16_t>(v);
        std::memcpy(&b.Ram()[at], &w, 2);
    }
    void SetRam32(Board &b, uint32_t at, int32_t v) {
        std::memcpy(&b.Ram()[at], &v, 4);
    }
    uint32_t At(int player) {
        return kPlayer1 + static_cast<uint32_t>(player) * kPlayerSize;
    }
    // Who steers a player's fighter from now on: its pad or the computer
    void Steer(Board &b, int player, bool pad) {
        const uint32_t record = 0x80000000 + At(player) + kRecord, from = pad ? kByComputer : kByPad, to = pad ? kByPad : kByComputer;
        for (uint32_t task = kTasks; task < kTasks + kTaskCount * kTaskSize; task += kTaskSize) {
            // (one that began as a player's pad says nothing of its record there: only one changed here does, and the computer's own)
            if (Ram32(b, task + kTaskBegan) != from || Ram32(b, task + kTaskBeganFor) != record) {
                continue;
            }
            std::memmove(&b.Ram()[task + kTaskTop], &b.Ram()[Ram32(b, task + kTaskStack) & 0x3FFFFC], kTaskFrame);
            SetRam32(b, task + kTaskStack, static_cast<int32_t>(0x80000000 | (task + kTaskTop)));
            SetRam32(b, task + kTaskCall, static_cast<int32_t>(to));
            SetRam32(b, task + kTaskFor, static_cast<int32_t>(record));
            b.Ram()[task + kTaskFlags] |= 0x10;
            SetRam32(b, task + kTaskBegan, static_cast<int32_t>(to));
            b.Ram()[At(player) + kPad] = pad ? 1 : 0;
        }
    }
    // Where a player's place is kept (0: nowhere)
    uint32_t Place(const Board &b, int player) {
        const uint32_t at = Ram32(b, At(player) + kPlace);
        return (at >> 24) == 0x80 && (at & 0x7FFFFF) < 0x3FFFE0 ? (at & 0x3FFFFE) + 0x18 : 0;
    }
    int X(const Board &b, int player) {
        const uint32_t at = Place(b, player);
        return at ? static_cast<int16_t>(Ram16(b, at)) : 0;
    }

    fight::Description::Phase Phase(const Board &b) {
        using P = fight::Description::Phase;
        if (Ram8(b, At(0) + kIn) != 1) {
            return P::Elsewhere;
        }
        switch (Ram8(b, kPart)) {
            case 30: return Ram8(b, kGo) == 1 && Ram8(b, At(1) + kIn) == 1 && Place(b, 0) && Place(b, 1) ? P::Fighting : P::Round;
            case 40: return P::Round;
            // (what it holds before a game's first round depends on what the show was doing)
            default: return Ram8(b, kStarts) ? P::Choosing : P::Elsewhere;
        }
    }

    // What can be hit and what hits are circles in the plane the fight is in, put on two lists in each step of two frames and tested at its
    // end (0xC3CDC): 16 bytes for each, its first circle at +4; a circle is the next one's address, x, y and the radius, 16 bits each. The
    // lists are empty again after the test, but the routine that tests keeps where they ended on its stack while it sleeps
    constexpr uint32_t kBodies = 0x141700, kAttacks = 0x141A00;
    constexpr uint32_t kBodiesEnd = 0x70, kAttacksEnd = 0x7C, kAsleep = 0x6C; // (below the routine's record; the last holds kBodies while it sleeps there)
    constexpr uint32_t kTesters = 0x1AA950, kTesterCount = 8; // the routines that sleep: which it is differs from fight to fight
    constexpr uint32_t kTester = 0x7F000032; // (at +4 of the record) the one that tests, and still runs
    constexpr uint32_t kListed = 0x127534; // how many bodies are on the list: 0 when a step has just been tested
    constexpr uint32_t kCamera = 0x18E568; // nine 16-bit numbers, 4096 one, then where the world's middle is
    // A projectile is on the same strike list as a fist. Its record names the fighter
    // who sent it at +0x48. The fighter's own kCanHit flag only covers close attacks.
    bool Projectile(const Board &b, int n) {
        const uint32_t owner = 0x80000000 + At(n) + kRecord;
        for (uint32_t task = kTesters; task < kTesters + kTesterCount * kTaskSize; task += kTaskSize) {
            if (Ram32(b, task + 4) != kTester || Ram32(b, task - kAsleep) != (0x80000000 | kBodies)) {
                continue;
            }
            const uint32_t end = Ram32(b, task - kAttacksEnd) & 0x3FFFFF;
            for (uint32_t entry = kAttacks; entry < end && entry < kAttacks + 48 * 16; entry += 16) {
                const uint32_t source = Ram32(b, entry);
                if (source >= 0x80000000 && source <= 0x803FFFB4 && Ram32(b, source - 0x80000000 + 0x48) == owner) {
                    return true;
                }
            }
        }
        return false;
    }

    // Blocking a shot leaves the guard button held but does not freeze the fighter. Its
    // guard reaction sleeps at this return address until control comes back.
    bool GuardStun(const Board &b, int n) {
        for (uint32_t task = kTasks; task < kTasks + kTaskCount * kTaskSize; task += kTaskSize) {
            const uint32_t stack = Ram32(b, task + kTaskStack) & 0x3FFFFF;
            if ((Ram32(b, task) & 1) && stack >= task && stack + kTaskFrame <= task + kTaskSize &&
                Ram32(b, stack + 8) == 0x80000000 + At(n) + kRecord && Ram32(b, stack + 0x34) == 0x8002DD14) {
                return true;
            }
        }
        return false;
    }

    fight::Player Player(const Board &b, int n) {
        const uint32_t flags = Ram32(b, At(n) + kFlags);
        const uint8_t doing = Ram8(b, At(n) + kDoing);
        const bool hit = (flags & kIsHit) != 0;
        fight::Player p;
        p.frozen = (flags & kStopped) != 0;
        if (hit) {
            p.control = Ram8(b, At(1 - n) + kDoing) == kThrowing ? fight::Player::Held : fight::Player::Hit;
        } else if ((flags & kGuards) && (p.frozen || GuardStun(b, n))) {
            p.control = fight::Player::Guarding;
        }
        p.canAct = doing <= kGuarding;
        p.attackOut = doing > kGuarding && ((flags & kCanHit) || Projectile(b, n));
        p.x = X(b, n);
        p.facingLeft = p.x > X(b, 1 - n);
        const uint16_t health = Ram16(b, At(n) + kHealth);
        p.health = health > 1000 ? 0 : health;
        return p;
    }

    struct Step {
        uint64_t frame = 0;
        std::vector<HitBox> boxes;
    };
    void List(const Board &b, uint32_t list, uint32_t end, HitBox::Kind kind, std::vector<HitBox> &out) {
        constexpr float kFar = 240, kMiddleX = 160, kMiddleY = 120;
        const auto half = [&](uint32_t at) { return static_cast<float>(static_cast<int16_t>(Ram16(b, at))); };
        end = Ram32(b, end) & 0x3FFFFF;
        for (uint32_t entry = list; entry < end && entry < list + 48 * 16; entry += 16) {
            uint32_t at = Ram32(b, entry + 4) & 0x3FFFFC;
            for (int circles = 0; at && at < 0x3FFFF0 && circles < 32; circles++, at = Ram32(b, at) & 0x3FFFFC) {
                float seen[3];
                for (uint32_t row = 0; row < 3; row++) {
                    seen[row] = static_cast<float>(static_cast<int32_t>(Ram32(b, kCamera + 20 + 4 * row))) +
                                (half(kCamera + 6 * row) * half(at + 4) + half(kCamera + 6 * row + 2) * half(at + 6)) / 4096;
                }
                const float radius = half(at + 8);
                if (radius <= 0 || seen[2] < 50) {
                    continue;
                }
                const float scale = kFar / seen[2], x = kMiddleX + seen[0] * scale, y = kMiddleY + seen[1] * scale, r = radius * scale;
                out.push_back({x - r, y - r, x + r, y + r, kind, true});
            }
        }
    }
    void HitBoxes(const Board &b, std::vector<HitBox> &out) {
        static Step last; // (kept for the frames in the middle of the next step, and for a test that ran before anyone was listed)
        for (uint32_t task = kTesters; task < kTesters + kTesterCount * kTaskSize; task += kTaskSize) {
            if (Ram16(b, kListed) != 0 || Ram32(b, task + 4) != kTester || Ram32(b, task - kAsleep) != (0x80000000 | kBodies)) {
                continue;
            }
            std::vector<HitBox> now;
            List(b, kBodies, task - kBodiesEnd, HitBox::Hurt, now);
            List(b, kAttacks, task - kAttacksEnd, HitBox::Strike, now);
            if (!now.empty()) {
                last = {b.frame, std::move(now)};
            }
        }
        if (b.frame - last.frame > 6) {
            return;
        }
        out.insert(out.end(), last.boxes.begin(), last.boxes.end());
    }

    Game Make() {
        Game game;
        game.drawsNext = true;
        fight::Description d;
        d.phase = Phase;
        // (kGo alone stays 1 for good where a match ends in two draws: the game goes on to its next screen without putting it back)
        d.alone = [](const Board &b) {
            using P = fight::Description::Phase;
            const auto now = Phase(b);
            return Ram8(b, At(0) + kPad) == 1 && !Ram8(b, At(1) + kIn) && Ram8(b, kPart) == 30 && Ram8(b, kGo) == 1 && Ram8(b, kStep) == 1 && Place(b, 0) && Place(b, 1) ? P::Fighting : now;
        };
        d.credits = [](const Board &b) { return static_cast<int>(Ram8(b, kCredits)); };
        d.chosen = [](const Board &b, int n) { return Ram8(b, kChosen + static_cast<uint32_t>(n) * kChosenSize) == 3; };
        d.holdChoice = [](Board &b) {
            // Hold the countdown before either choice times out. Leave the transition to the next screen alone.
            if (Ram16(b, kChoiceTime) == 299) {
                SetRam16(b, kChoiceTime, 300);
            }
        };
        d.secondIn = 300; // (counted from the Start: the screen loads first)
        d.bothIn = 400;
        d.player = Player;
        d.step = [](const Board &b) { return Ram32(b, kSteps); };
        d.roundsWon = [](const Board &b, int n) -> int { return Ram8(b, At(n) + kWon); };
        d.person = [](Board &b, int n) { Steer(b, n, true); };
        d.computer = [](Board &b, int n) { Steer(b, n, false); };
        d.people = [](const Board &b) { return Ram8(b, At(0) + kIn) == 1 && Ram8(b, At(1) + kIn) == 1; };
        d.healthFull = 1000;
        d.healthLeast = 300;
        d.setHealth = [](Board &b, int n, int health) { SetRam16(b, At(n) + kHealth, health); };
        d.setClock = [](Board &b, int seconds) { SetRam16(b, kClock, seconds); };
        d.fillGauge = [](Board &b, int n) { SetRam16(b, At(n) + kGauge, 400); };
        d.gaugeName = "psychic power";
        d.setX = [](Board &b, int n, int x) {
            if (const uint32_t at = Place(b, n)) {
                SetRam32(b, at, x);
                SetRam32(b, at + 4, 0); // (and at the height a round starts at)
            }
        };
        d.stageLeft = -1790;
        d.stageRight = 1790;
        d.cornerApart = 300;
        d.startX[0] = -800;
        d.startX[1] = 800;
        d.guardButton = kInButton1;
        static const char *const kNames[] = {"G", "L", "H"};
        for (int i = 0; i < 3; i++) {
            d.buttons[i] = kNames[i];
        }
        d.hitBoxes = HitBoxes;
        d.fights = [](const Board &b) { return Ram8(b, kPart) == 30 && Ram8(b, kStep) == 1 && Place(b, 0) && Place(b, 1); };
        d.pictureLag = 3;
        fight::AddTraining(game, d);
        return game;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = Make();
    return game;
}

} // namespace mare
