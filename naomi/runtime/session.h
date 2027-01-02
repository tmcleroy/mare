// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp; its shape is cps2recomp's fight/session.
//
// A fighting game's training session (the in-game menu's Training mode page): "Start" resets the board and drives it
// unseen (as fast as the machine goes, no picture, no sound) through both players' coins and Starts to the first of
// the game's choice screens; there player 1's controls choose for both sides (player 1's own choices first, then, once
// the game has them, player 2's); then the fight, with the training features on (health and time always, the rest as
// the page's switches say). The round is kept as its fighting begins, for "Start over": the board put back to then,
// the players in the middle or a corner, sides swapped or not. The session ends with a reset, or a save state from
// outside one; its state is part of save states.
//
// A game's sources describe where the game keeps what this needs (Description) and hand it to the toolkit
// (Game::session, runtime/game.h).
#pragma once

#include "page_track.h"

#include <cstdint>
#include <string>
#include <vector>

namespace naomicomp {

class Naomi;
class Archive;
struct JvsInputs;

namespace session {

struct Description {
    // Bytes: the credits (kept topped up on the way; 0: the game does it itself, as with coins dropped in), and who is
    // in (bit 0 player 1, bit 1 player 2)
    uint32_t credits = 0, playersIn = 0;
    // (a game that keeps who is in some other way gives this instead of playersIn: the same two bits)
    uint8_t (*playersInNow)(Naomi &naomi) = nullptr;
    // The first choice screen is up with both players in: the way there is over
    bool (*choosing)(Naomi &naomi) = nullptr;
    // A choice screen is up, and whether a player has made its choice on it (then player 1's controls work player 2)
    bool (*selecting)(Naomi &naomi) = nullptr;
    bool (*chosen)(Naomi &naomi, int player) = nullptr;
    // A round is being fought (the players have their controls): its first frame is kept for Start over
    bool (*fighting)(Naomi &naomi) = nullptr;
    // Start over's places: the players put in the middle (where the round began; 0) or a corner (1 left, 2 right),
    // player 1 on the left unless swapped (none: the round as it began, whatever is asked)
    void (*place)(Naomi &naomi, int where, bool swapped) = nullptr;
    // Whether `place` can put the players in a corner (false: the middle only, sides swapped or not)
    bool corners = true;
    // The game's features always on in a session (by name): health and the clock
    std::vector<std::string> alwaysOn;
    // The stage (a byte the game reads as the fight is set up: kept at the one chosen from the choices until the round
    // is fought; 0: the game's sources put the row's stage in themselves), and the stages' names in its order (none: no Stage row)
    uint32_t stage = 0;
    std::vector<std::string> stageNames;
    // (the byte for each of stageNames, where the game's numbers have gaps; none: its place in stageNames)
    std::vector<uint8_t> stageNumbers;
};

// The menu's page, and its features' names
constexpr const char *kPage = "Training mode";
// The page under it for what player 2 does (the dummy's rows: a game gives them this category)
constexpr const char *kDummyPage = "Dummy";
// The page under it for the boxes drawn over the picture (runtime/dummy.h, AddBoxRows)
constexpr const char *kBoxPage = "Hit boxes";
constexpr const char *kStartOverAt = "start_over_at";
inline const std::vector<std::string> kStartOverChoices = {"Middle",          "Left corner",          "Right corner",
                                                           "Middle, swapped", "Left corner, swapped", "Right corner, swapped"};
inline const std::vector<std::string> kStartOverSidesOnly = {"Middle", "Middle, swapped"};
constexpr const char *kStage = "training_stage"; // (0 the game's choice, else the stage's place in stageNames + 1)

// The menu's "Start": the session on, and the board to be reset by the port (then driven unseen)
void Begin();
// The same for the model viewer (runtime/model.h): driven on past the choices, made for it, to its round. A choice of another
// character or stage takes the board back to the first choice screen, kept, and there again
void BeginViewer(bool editing = false);
bool Viewer();
// (checks: the session on where the board already is, not driven to the choices: a state loaded that was saved
// without one; its round's start is kept the next time a round is fought)
void Resume();
// The session is on; the board is on its way to the choices (run unseen)
bool On();
bool Driving();
// The session ends (a reset; a save state from outside one)
void End();

// Before a frame, with the controls as the player holds them: on the way, the coins and Starts; at the choices, player
// 1's controls on player 2 once player 1 has chosen; until the round is fought, the stage chosen (kStage's value)
void BeforeFrame(Naomi &naomi, JvsInputs &inputs, int stage);
// After a frame: the round's start kept
void AfterFrame(Naomi &naomi);
// The features' values a frame runs with (those always on in a session switched on)
void Values(std::vector<int> &values, const std::vector<std::string> &names);
// A feature's value as the menu shows it: On (1) while a session keeps it on, else `value`
int Shown(const std::string &name, int value);
// "Start over": the round as it began, with the players where `place` says (0-5, kStartOverChoices); the stick held
// (JVS bits) chooses another (left, right: a corner; down: sides swapped; up: the middle) and it is handed back to keep
// as the setting. False with no round kept.
bool StartOver(Naomi &naomi, uint16_t stick, int &place);
// How many times it has been: the readouts begin again when this changes (runtime/dummy.h RoundAgain)
unsigned StartOvers();

// The session's part of a save state
void State(Archive &ar);
// And what rollback's states keep beside it (after State): player 1's controls choosing for player 2, and what they held
// as they chose for player 1. A save state starts that afresh; a frame run again must not, or a button held across the
// frame rolled back to is kept from player 2 for longer than it was (DOA2's training session went another way there)
void RollbackState(Archive &ar);
// The round's start as rollback's states keep it, a page at a time (port/rollback.h): a whole board's state, the same
// frame after frame
void PageTracks(std::vector<PageTrack> &tracks);

} // namespace session
} // namespace naomicomp
