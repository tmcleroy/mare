// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Virtua Fighter 2: what the game adds to the front end, its training session (runtime/fight/training.h). Where the game keeps things was
// found by running it: the same moves from one state, and what differs. docs/MODEL2.md says what was seen and what is taken for granted.
#include "../../../runtime/fight/training.h"
#include "../../../runtime/hit_boxes.h"
#include "../../../runtime/inputs.h"
#include "../../../runtime/practice.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <iterator>

namespace mare {

namespace {
    using practice::Get;
    using practice::Put;
    using P = fight::Description::Phase;

    constexpr uint32_t kCredits = 0x0059C380;
    constexpr uint32_t kSteps = 0x00500020;                   // goes on by one with each step
    constexpr uint32_t kClock = 0x00500028;                   // 16 bits: 64 a second, down
    constexpr uint32_t kScreen = 0x0050002A, kPart = 0x00500030; // bytes: the screen on, and the part of a round
    enum Screen : uint32_t { kShow = 3, kChoice = 7, kFight = 9 };
    enum Part : uint32_t { kFought = 9, kShowFight = 10 };    // (in a match 4 to 8 before it, 10 to 17 after; in the show, its fight with bars)
    constexpr uint32_t kFullHealth = 0x005000A0;              // 16 bits: what each round of the match on starts with
    constexpr uint32_t kTwo = 0x00500056;                     // a byte: 1 while two people play
    constexpr uint32_t kWins[2] = {0x0050004F, 0x00500051};   // bytes: the rounds each has won
    constexpr uint32_t kChosen = 0x00515C00, kChosenNext = 0x80; // a byte each: 9 once a character is chosen
    constexpr uint32_t kSteered = 0x00515C00, kSteeredNext = 0x80, kByPerson = 0x208; // who steers each: 208 a person (bit 3: its controls are read), 40 the computer
    constexpr uint32_t kHeld = 0x00500700;                    // a byte of the buttons held: 10 player 1's Start, 20 player 2's
    // Two of the bytes at work, and the battery RAM's they are copies of: the test menu's settings (40: version 2.1), and a count
    constexpr uint32_t kVersion = 0x0059C351, kVersionKept = 0x01D03351, kCount = 0x0059C001, kCountKept = 0x01D03001;
    // From the stage to the camera, as the TGP is given it: the three axes, then the place; and the lens
    constexpr uint32_t kCamera = 0x00900B28, kPiece = 0x48, kPieceFar = 0x68; // one of the stage's pieces', and how far on the next one's is
    constexpr float kLens = 600, kMiddleX = 248, kMiddleY = 192;

    constexpr uint32_t kPlayer1 = 0x00510000, kPlayerSize = 0x2000;
    // A player's record
    constexpr uint32_t kState = 0xB1F; // a byte
    enum State : uint32_t { kMoves = 0, kStands = 1, kCrouches = 2, kWalks = 3, kWalksBack = 4, kJumps = 9, kGuards = 0xA, kGuardsLow = 0xB, kFalls = 0xC, kDown = 0xD, kGuarded = 0xE, kReels = 0xF, kThrown = 0x11 };
    constexpr uint32_t kDoes = 0xB1C;                         // 16 bits: the move it makes, 0 none. (kMoves without one is what is left of the state before:)
    constexpr uint32_t kPhase = 0xB25;                        // a byte
    enum : uint32_t { kPhaseGuard = 0x20, kPhaseRises = 0x80 };
    constexpr uint32_t kMotions = 0xB26;                      // a byte: the set its motion is of, 0 its own (1 lying, 2 reeling, 4 throwing, 8 thrown)
    constexpr uint32_t kMoveFrame = 0xB2A;                    // 16 bits: the frame of its motion (+B28)
    constexpr uint32_t kHealth = 0xB2C;                      // 16 bits
    constexpr uint32_t kPlace = 0xB74;                        // three numbers, in metres: across, up, and into the picture
    constexpr uint32_t kPlaceKept = 0x998;                    // the place it is worked out from at each step (the same three)
    constexpr uint32_t kTurned = 0x9A6, kToRight = 0xC000, kToLeft = 0x4000; // 16 bits: which way it faces, a whole turn in 65536
    constexpr uint32_t kStage = 0x1380;                       // a byte of a move: 1 before it can hit, 2 while, 3 after
    constexpr uint32_t kLimb = 0x11A0, kHeight = 0x11A1, kDamage = 0x11A2; // of the attack it makes: what hits, how high (0 high, 1 middle, 2 low), and how much
    constexpr uint32_t kBalls = 0x1680, kBall = 16, kBallCount = 30; // its body: a place and a radius each
    constexpr int kFullest = 220;                             // (between two people; 176 against the computer)

    uint32_t At(int player) {
        return kPlayer1 + static_cast<uint32_t>(player) * kPlayerSize;
    }
    float Number(const Board &b, uint32_t at) {
        return std::bit_cast<float>(Get(b, at, 4));
    }
    bool Two(const Board &b) {
        return Get(b, kTwo, 1) == 1;
    }
    P PhaseOf(const Board &b, bool two) {
        const uint32_t screen = Get(b, kScreen, 1);
        if (screen == kChoice) {
            return P::Choosing;
        }
        if (screen != kFight || !two) {
            return P::Elsewhere;
        }
        return Get(b, kPart, 1) == kFought && Get(b, At(0) + kHealth, 2) && Get(b, At(1) + kHealth, 2) ? P::Fighting : P::Round;
    }
    P Phase(const Board &b) {
        return PhaseOf(b, Two(b));
    }

    struct Seen {
        float x, y, away;
    };
    // The camera of what the fighters stand on: the last of the stage's pieces in the list, one matrix each. On most stages all have the
    // same; the raft goes along the river, and rocks
    uint32_t Camera(const Board &b) {
        const auto matrix = [&](uint32_t at) {
            for (uint32_t axis = 0; axis < 3; axis++) {
                const float x = Number(b, at + 12 * axis), y = Number(b, at + 12 * axis + 4), z = Number(b, at + 12 * axis + 8), length = x * x + y * y + z * z;
                if (!(length > 0.98f && length < 1.02f)) {
                    return false;
                }
            }
            return true;
        };
        uint32_t at = kCamera; // (where the list's first matrix is goes by the stage)
        while (at < kCamera + kPiece && !matrix(at)) {
            at += 4;
        }
        for (int pieces = 0; pieces < 40; pieces++) {
            const uint32_t next = matrix(at + kPiece) ? kPiece : matrix(at + kPieceFar) ? kPieceFar : 0;
            if (!next) {
                break;
            }
            at += next;
        }
        return at;
    }
    Seen Look(const Board &b, float x, float y, float z) {
        const uint32_t camera = Camera(b);
        float to[3];
        for (uint32_t i = 0; i < 3; i++) {
            to[i] = x * Number(b, camera + 4 * i) + y * Number(b, camera + 12 + 4 * i) + z * Number(b, camera + 24 + 4 * i) + Number(b, camera + 36 + 4 * i);
        }
        return {to[0], to[1], to[2]};
    }
    float Across(const Board &b, int n) { // (as the camera sees it: they can walk round each other)
        const uint32_t at = At(n) + kPlace;
        return Look(b, Number(b, at), Number(b, at + 4), Number(b, at + 8)).x;
    }

    fight::Player Player(const Board &b, int n) {
        const uint32_t at = At(n), state = Get(b, at + kState, 1);
        fight::Player p;
        const uint32_t phase = Get(b, at + kPhase, 1);
        const bool ends = state == kMoves && !Get(b, at + kDoes, 2); // (the last frame of a reel or a guarded hit, and getting up)
        if (state == kReels || state == kFalls || state == kDown || (ends && (Get(b, at + kMotions, 1) || phase == kPhaseRises))) {
            p.control = fight::Player::Hit;
        } else if (state == kGuarded || (ends && phase == kPhaseGuard)) {
            p.control = fight::Player::Guarding;
        } else if (state == kThrown) {
            p.control = fight::Player::Held;
        }
        // (from the first frame it says one of these, a button pressed starts a move)
        p.canAct = state == kStands || state == kCrouches || state == kWalks || state == kWalksBack || state == kGuards || state == kGuardsLow;
        p.airborne = state == kJumps;
        p.attackOut = p.control == fight::Player::Own && !p.canAct && Get(b, at + kStage, 1) == 2 && Get(b, at + kDamage, 2);
        p.moveFrame = static_cast<int>(Get(b, at + kMoveFrame, 2));
        p.facingLeft = Across(b, n) > Across(b, 1 - n);
        p.x = static_cast<int>(std::lround(Number(b, at + kPlace) * 1000));
        p.health = static_cast<int>(Get(b, at + kHealth, 2));
        return p;
    }

    // What player 2 holds to guard what player 1 does now: Guard, and down with it for a low one
    uint32_t GuardHolds(const Board &b) {
        const uint32_t at = At(0);
        const bool low = Get(b, at + kState, 1) == kMoves && Get(b, at + kDamage, 2) && Get(b, at + kHeight, 1) == 2;
        return kInButton3 | (low ? kInDown : 0);
    }

    // Only the throws of Punch and Guard alone can be broken, by the same two within 9 frames of being caught; the ones done with the stick
    // can't, whatever is pressed (docs/MODEL2.md)
    uint32_t ThrowEscape(const Board &, int frame, uint32_t, uint32_t) {
        return frame < 3 ? kInButton1 | kInButton3 : 0;
    }
    // Guard pressed again and again: up in 67 frames, not 96 to 146. (Punch and Kick get up as soon, but attack as they do)
    bool HurryUp(const Board &b, int n, uint32_t &press) {
        press = b.frame & 2 ? kInButton3 : 0;
        return Get(b, At(n) + kState, 1) == kDown;
    }

    // The balls of the limb an attack hits with, a bit each. From 355 hits by all ten characters: the limb named touched the other's body,
    // or was within 5 cm of it, in 99 of 100 (docs/MODEL2.md). Two rare codes, 34 and 39, are not known: nothing is shown for them
    constexpr uint32_t Balls(int from, int to) {
        return ((2u << to) - 1) & ~((1u << from) - 1);
    }
    uint32_t Strikes(uint32_t limb) {
        constexpr uint32_t arms[2] = {Balls(4, 8), Balls(9, 13)}, legs[2] = {Balls(15, 21), Balls(23, 29)};
        switch (limb) {
        case 3: return Balls(4, 7); // (an elbow)
        case 4: return Balls(9, 12);
        case 5: return arms[0];
        case 6: return arms[1];
        case 7: case 9: case 14: case 21: return legs[0];
        case 8: case 10: case 15: return legs[1];
        case 13: return arms[0] | arms[1];
        case 20: return Balls(3, 3) | Balls(14, 14) | Balls(22, 22); // (the hips)
        default: return 0;
        }
    }
    void HitBoxes(const Board &b, std::vector<HitBox> &out) {
        for (int n = 0; n < 2; n++) {
            const uint32_t strikes = Player(b, n).attackOut ? Strikes(Get(b, At(n) + kLimb, 1)) : 0;
            for (uint32_t i = 0; i < kBallCount; i++) {
                const uint32_t at = At(n) + kBalls + i * kBall;
                const Seen seen = Look(b, Number(b, at), Number(b, at + 4), Number(b, at + 8));
                if (!(seen.away > 0.5f)) { // (behind the camera, or no number)
                    continue;
                }
                const float size = kLens / seen.away, r = Number(b, at + 12) * size, x = kMiddleX + seen.x * size, y = kMiddleY - seen.y * size;
                HitBox box{x - r, y - r, x + r, y + r, strikes >> i & 1 ? HitBox::Strike : HitBox::Hurt};
                box.round = true;
                out.push_back(box);
            }
        }
    }

    // Dural. The board lets a player have her who holds Start as they choose, with VERSION at 2.1 in its test menu, one time in 16: when the
    // two halves of a count (0059C001, kept in the battery RAM) are alike (0000C8AC, 0000C9F0). With the option both are so while Start is
    // held on that screen, and as the battery RAM has them the rest of the time: the setting itself, and all else that goes by it, stays
    void Dural(Board &b, bool on) {
        if (!on || Get(b, kScreen, 1) != kChoice) {
            return;
        }
        const uint32_t held = Get(b, kHeld, 1);
        const auto chooses = [&](uint32_t n) { return (held >> (4 + n) & 1) && Get(b, kChosen + n * kChosenNext, 1) != 9; };
        const bool wanted = chooses(0) || chooses(1);
        const uint32_t version = Get(b, kVersionKept, 1);
        Put(b, kVersion, wanted ? version | 0x40 : version, 1);
        Put(b, kCount, wanted ? 0 : Get(b, kCountKept, 1), 1);
    }
    size_t g_dural = 0;
    void (*g_session)(Board &, const std::vector<int> &) = nullptr;

    // The custom soundtrack's songs: the sound program's pieces of music by number (31, its table at 0x8F24; the game asks with
    // MIDI controller 10 on channel 13: boards/model2/sound_driver.h). Named where it was seen what plays them: the stages
    // by the opponent in arcade mode (player select, then a button mashed through the fights), two seen only with one pair
    Game Make() {
        Game game;
        game.songs = {
            {0, "song_00", "Song 00"},
            {1, "opening", "The opening: the maker's logo and the show"},
            {2, "song_02", "Song 02"},
            {3, "sarah", "Sarah's stage, a temple"},
            {4, "song_04", "Song 04"},
            {5, "song_05", "Song 05"},
            {6, "match_end", "The match's end, won or lost (played once)"},
            {7, "player_select", "Player select"},
            {8, "song_08", "Song 08"},
            {9, "song_09", "Song 09"},
            {10, "lion", "Lion's stage, a wall with a red banner (Kage against Lion)"},
            {11, "lau", "Lau's stage, the Great Wall"},
            {12, "continue", "Continue? (after a match lost; the stage's song plays again after it)"},
            {13, "song_13", "Song 13"},
            {14, "song_14", "Song 14"},
            {15, "song_15", "Song 15"},
            {16, "shun", "Shun's stage, the river under a bridge"},
            {17, "pai", "Pai's stage, the palace roof"},
            {18, "song_18", "Song 18"},
            {19, "song_19", "Song 19"},
            {20, "song_20", "Song 20"},
            {21, "song_21", "Song 21"},
            {22, "song_22", "Song 22"},
            {23, "lau_and_pai", "Lau against Pai: the palace yard"},
            {24, "jacky_and_sarah", "Jacky against Sarah: a street"},
            {25, "song_25", "Song 25"},
            {26, "song_26", "Song 26"},
            {27, "song_27", "Song 27"},
            {28, "song_28", "Song 28"},
            {29, "song_29", "Song 29"},
            {30, "song_30", "Song 30"},
        };
        fight::Description d;
        d.phase = Phase;
        d.alone = [](const Board &b) { return PhaseOf(b, true); };
        d.credits = [](const Board &b) { return static_cast<int>(Get(b, kCredits, 1)) / 2; }; // (a start takes two coins)
        d.chosen = [](const Board &b, int n) { return Get(b, kChosen + static_cast<uint32_t>(n) * kChosenNext, 1) == 9; };
        d.player = Player;
        d.step = [](const Board &b) { return Get(b, kSteps, 4); };
        d.roundsWon = [](const Board &b, int n) { return static_cast<int>(Get(b, kWins[n], 1)); };
        d.people = Two;
        d.person = [](Board &b, int n) { Put(b, kSteered + static_cast<uint32_t>(n) * kSteeredNext, kByPerson, 4); };
        d.healthFull = kFullest;
        d.healthLeast = 120;
        d.setHealth = [](Board &b, int n, int health) { Put(b, At(n) + kHealth, std::min(static_cast<uint32_t>(health), Get(b, kFullHealth, 2)), 2); };
        d.setClock = [](Board &b, int seconds) { Put(b, kClock, static_cast<uint32_t>(seconds) * 64 - 1, 2); };
        d.clockFull = 30;
        d.setX = [](Board &b, int n, int x) {
            Put(b, At(n) + kPlaceKept, std::bit_cast<uint32_t>(static_cast<float>(x) / 1000), 4);
            Put(b, At(n) + kPlaceKept + 8, std::bit_cast<uint32_t>(0.0f), 4);
            const bool left = Number(b, At(0) + kPlaceKept) <= Number(b, At(1) + kPlaceKept); // (player 1 is)
            Put(b, At(0) + kTurned, left ? kToRight : kToLeft, 2);
            Put(b, At(1) + kTurned, left ? kToLeft : kToRight, 2);
        };
        d.startX[0] = -1000;
        d.startX[1] = 1000;
        d.corners = false; // (a square to be thrown out of, 8 m to each side)
        d.closeApart = 1000;
        d.farApart = 4000;
        d.guardHolds = GuardHolds;
        d.throwEscape = ThrowEscape;
        d.hurryUp = HurryUp;
        d.throwButtons = kInButton1 | kInButton3;
        const char *const names[6] = {"P", "K", "G", "", "", ""};
        std::copy(std::begin(names), std::end(names), std::begin(d.buttons));
        d.hitBoxes = HitBoxes;
        d.fights = [](const Board &b) { return ((Get(b, kScreen, 1) == kFight && Get(b, kPart, 1) == kFought) || (Get(b, kScreen, 1) == kShow && Get(b, kPart, 1) == kShowFight)) && Get(b, At(0) + kHealth, 2) && Get(b, At(1) + kHealth, 2); };
        d.pictureLag = 2; // (Machine::atOnce)
        game.drawsNext = true;
        fight::AddTraining(game, d);
        g_dural = game.features.size();
        game.features.push_back({"dural", "Game", "Play as Dural",
                                 "Hold Start as you choose a fighter to play as Dural.",
                                 0, {}});
        g_session = game.beforeFrame;
        game.beforeFrame = [](Board &board, const std::vector<int> &values) {
            Dural(board, values[g_dural] != 0);
            g_session(board, values);
        };
        return game;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = Make();
    return game;
}

} // namespace mare
