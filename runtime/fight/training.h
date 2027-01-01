// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE; the parts from cps2recomp's fight/ (the same author's).
//
// A fighting game's training session, for every fighting game here: "Start" runs the game unseen to the character choice
// with two players in, player 1's controls choose for both, and the fight has no clock and no knock-out. With it the aids:
// a dummy that stands, crouches, jumps, guards, escapes throws, records, replays and answers; damage and combos, what is
// held, frame data and its meter; health that comes back, a full gauge; and the round started over, in the middle or a corner.
//
// A game's sources say where the game keeps what this needs (Description) and add it to their Game (AddTraining). Nothing here
// knows a game's memory. Outside a session nothing is read or written, and none of it runs online.
#pragma once

#include "../game.h"

#include <cstdint>
#include <string>
#include <vector>

namespace mare::fight {

enum class Doing : uint8_t {
    Free,      // can do anything
    Startup,   // in a move, before it can hit
    Active,    // in a move that can hit now
    Recovery,  // in a move, after it could hit
    HitStun,   // reeling from a hit
    GuardStun, // reeling from a guarded one
    Air,       // jumping (and not attacking)
    Held,      // being thrown
};

// What the game's memory says of a player after a frame
struct Player {
    enum Control : uint8_t { Own, Hit, Guarding, Held } control = Own;
    bool canAct = true;     // free to start anything
    bool airborne = false;  // jumping (from leaving the ground's first frame to landing's last), and not attacking
    bool attackOut = false; // its attack can hit
    bool frozen = false;    // stopped by a hit landing: for a step in which `moveFrame` stood still, too
    int moveFrame = -1;     // its move's own count of frames (-1: the game has none; `frozen` alone says)
    bool facingLeft = false;
    int x = 0;
    int health = 0;
};

struct Description {
    // Where the game is
    enum class Phase : uint8_t { Elsewhere, Choosing, Round, Fighting }; // (Round: before and after the fighting)
    Phase (*phase)(const Board &board) = nullptr;
    // The same while one person plays the computer, where `phase` sees only two people's fights (none: it sees both): for the matches
    // kept as replays (Game::fighting), and boards/zn/checks/playthrough.cpp
    Phase (*alone)(const Board &board) = nullptr;
    // On the way to the character choice: the credits there are, and whether each player may still press Start
    int (*credits)(const Board &board) = nullptr;
    bool (*chosen)(const Board &board, int player) = nullptr;
    // A shared countdown must not pick the second fighter while the player chooses the first.
    void (*holdChoice)(Board &board) = nullptr;
    // Frames into the character choice at which player 2's Start counts, and at which both are in
    int secondIn = 20, bothIn = 60;
    Player (*player)(const Board &board, int n) = nullptr;
    // A number that goes on by one with each step of the game (a late frame is no step)
    uint32_t (*step)(const Board &board) = nullptr;
    int healthFull = 0;
    // The least health a session leaves a player with, so that no hit is the last
    int healthLeast = 0;
    void (*setHealth)(Board &board, int player, int health) = nullptr;
    void (*setClock)(Board &board, int seconds) = nullptr; // (each frame, the full clock)
    int clockFull = 99;
    void (*fillGauge)(Board &board, int player) = nullptr; // (none: no such feature)
    const char *gaugeName = "super gauge";
    // The players put at these places of the stage, across; where a round begins; the stage's ends and how far apart in a
    // corner; or, on a stage without corners (`corners` false), how far apart close together and far apart are
    void (*setX)(Board &board, int player, int x) = nullptr;
    int startX[2] = {0, 0};
    bool corners = true;
    int stageLeft = 0, stageRight = 0, cornerApart = 0;
    int closeApart = 0, farApart = 0;
    // Player 2 guards all it can from now on, each attack at the height it needs, or not (each frame of a session; and once
    // with `session` false after one, for what was changed in the game's memory to be put back)
    void (*guard)(Board &board, bool on, bool session) = nullptr;
    // Or, where a button guards everything: that button (kInButton1 to 6), held for player 2 then
    uint32_t guardButton = 0;
    // Or, where what guards depends on the attack: what player 2 is to hold now
    uint32_t (*guardHolds)(const Board &board) = nullptr;
    // What else comes back with the health once a player has been left alone for a moment (none: nothing)
    void (*restore)(Board &board, int player) = nullptr;
    // What escapes a throw (none: no such feature): held for each frame since it was caught
    uint32_t (*throwEscape)(const Board &board, int frame, uint32_t towards, uint32_t away) = nullptr;
    // Where someone on the floor stays there until they press something (none: they get up by themselves): what the dummy is to
    // hold now to get up, 0 while it is not lying there. (With its own controls too, once nobody has used them for a while)
    uint32_t (*rise)(const Board &board, int player) = nullptr;
    // Where someone on the floor gets up by themselves, but sooner for pressing (none: no such feature): whether they lie there now, and what
    // to hold this frame to get up the soonest without attacking
    bool (*hurryUp)(const Board &board, int player, uint32_t &press) = nullptr;
    // The buttons of a throw that does harm, pressed close to someone standing still (0: not known; for boards/zn/checks/dummy.cpp)
    uint32_t throwButtons = 0;
    // What can hit whom (none: not known): the fighters (HitBox::Hurt) and the attacks (HitBox::Strike), drawn in every fight; and how many
    // frames after the boxes were so the picture they belong to is on show. `fights`: whether a round is being fought now, whoever plays
    // it, the computer too (none: as the phases say, which in many games know only two people's fights)
    bool (*fights)(const Board &board) = nullptr;
    void (*hitBoxes)(const Board &board, std::vector<HitBox> &out) = nullptr;
    int pictureLag = 0;
    // The rounds a player has won in the match on (none: not known, so no sets online). `people`: where the phases don't say it, whether
    // people play both fighters (none: as the phases say, a round only with two)
    int (*roundsWon)(const Board &board, int player) = nullptr;
    bool (*people)(const Board &board) = nullptr;
    // The computer's fighter given to its controls (Game::person; none: not known how)
    void (*person)(Board &board, int player) = nullptr;
    void (*computer)(Board &board, int player) = nullptr; // (Game::computer)
    bool roundsAlways = false; // (roundsWon can be asked at any time, not only in the phases it plays in)
    // The buttons' short names, first to sixth
    const char *buttons[6] = {"LP", "MP", "HP", "LK", "MK", "HK"};
};

// The session's features, commands and hooks put into the game's own
void AddTraining(Game &game, const Description &description);
// What AddTraining was given (for boards/zn/checks/dummy.cpp)
const Description &Described();

} // namespace mare::fight
