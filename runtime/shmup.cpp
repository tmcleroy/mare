// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from spelunkomp.
#include "shmup.h"

#include "arcade.h"
#include "hit_boxes.h"

#include <cstdio>
#include <cstdlib>

namespace mare::shmup {

namespace {
    // The stage a game beginning now is to start at (0: as the game would), and whether it is to be run on to its boss
    int g_stage = 0;
    // The hit boxes read at the game's hit test (Facts::hitTest), and the frame they are of (only drawn: no part of the
    // game's state)
    std::vector<HitBox> g_caught;
    uint64_t g_caughtFrame = ~0ull;
    const Facts *g_hitFacts = nullptr;
    const Board *g_hitBoard = nullptr;
    bool g_toBossWanted = false;
    // "Begin at the stage" (Game::beginNow): the board made anew is being driven, unseen, through its start-up, a coin
    // and Start to a new game, until the stage chosen begins (g_stageBegun: the drive ends there), or this long
    bool g_begin = false, g_stageBegun = false, g_sawNotFlown = false;
    uint32_t g_beginFrames = 0;
    constexpr uint32_t kBeginGivesUp = 20000;

    uint8_t &Byte(Board &board, uint32_t address) {
        return board.ram[address & (board.ram.size() - 1)];
    }
    // (the 386 keeps its words low byte first)
    uint32_t Read(Board &board, uint32_t address, int bytes) {
        uint32_t value = 0;
        for (int i = 0; i < bytes; i++) {
            value |= static_cast<uint32_t>(Byte(board, address + i)) << (i * 8);
        }
        return value;
    }
    void Write(Board &board, uint32_t address, uint32_t value, int bytes) {
        for (int i = 0; i < bytes; i++) {
            Byte(board, address + i) = static_cast<uint8_t>(value >> (i * 8));
        }
    }

    // (a CV1000's: kept here)
    bool g_toBoss = false, g_toBossPending = false;
    uint32_t g_toBossFrames = 0;
    // A real game (not the show's demonstration) is being begun: its routines' stage arguments are ours to set
    bool g_beginning = false;
    // (Facts::scriptStage's hook: one game a program)
    const Facts *g_scriptFacts = nullptr;
    Board *g_scriptBoard = nullptr;
    bool ToBossOn(Board &) {
        return g_toBoss;
    }

    // Whether the ship is flown now, by the game's own cue
    bool ShipFlown(Board &board, const Facts &facts) {
        return facts.shipFlown ? facts.shipFlown(board) : facts.shipState && Read(board, facts.shipState, 4) == facts.shipStateFlown;
    }

    bool HasStageStart(const Facts &facts) {
        return !facts.stageArguments.empty() || (facts.scriptStage && facts.toStage) ||
               (facts.newGame && facts.stageWord && facts.beginStage && (facts.newGameStage || (facts.readyWord && facts.nextStage)));
    }
    bool HasBossCue(const Facts &facts) {
        return facts.bossOn && (facts.shipState || facts.shipFlown);
    }
    bool HasToBoss(const Facts &facts) {
        return HasBossCue(facts) && facts.OutOfHarm() && HasStageStart(facts);
    }
} // namespace

std::vector<recomp::FeatureInfo> Features(const Facts &facts) {
    std::vector<recomp::FeatureInfo> features;
    if (HasStageStart(facts)) {
        std::vector<std::string> stages{"Off"};
        for (size_t i = 1; i < facts.stages.size(); i++) {
            stages.push_back(facts.stages[i]);
        }
        features.push_back({"start_stage", kTrainingPage, "Start at stage",
                            "New games start at this stage.",
                            0, stages});
    }
    if (HasToBoss(facts)) {
        features.push_back({"to_boss", kTrainingPage, "Straight to the boss",
                            "New games skip to this stage's boss, in 10 to 30 seconds. Practice point is set there if it's on.",
                            0, {}});
    }
    if (facts.OutOfHarm()) {
        features.push_back({"out_of_harm", kTrainingPage, "Out of harm",
                            "Nothing can hit the ship.",
                            0, {}});
    }
    if (facts.bombs || !facts.gauges.empty()) {
        features.push_back({"endless_bombs", kTrainingPage, facts.bombsTitle, facts.bombsWords, 0, {}});
    }
    if (facts.ships) {
        features.push_back({"endless_ships", kTrainingPage, facts.shipsTitle, facts.shipsWords, 0, {}});
    }
    for (const Facts::FullGauge &g : facts.fullGauges) {
        features.push_back({g.name, kTrainingPage, g.title, g.words, 0, {}});
    }
    if (facts.hitBoxes) {
        // (the page of their own, under Training: runtime/hit_boxes.h)
        const std::vector<recomp::FeatureInfo> boxes = hitboxes::Features(facts.hitKinds);
        features.insert(features.end(), boxes.begin(), boxes.end());
    }
    return features;
}


void Install(Board &board, const Facts &facts) {
    g_toBoss = g_toBossPending = g_beginning = false;
    board.cpu.ClearHooks();
    if (facts.scriptStage && facts.toStage) {
        g_scriptFacts = &facts;
        g_scriptBoard = &board;
        board.cpu.SetHook(facts.scriptStage, [](auto &, void *) {
            // (with the stage start off and no trip to the boss wanted, the game is not touched)
            if ((g_stage > 0 || g_toBossWanted || g_begin) && g_scriptFacts->toStage(*g_scriptBoard, g_stage)) {
                g_toBossPending = g_toBossWanted; // (it begins when the ship is first flown)
                StageBegun();
            }
        }, nullptr);
    }
    if (facts.hitTest && facts.hitBoxes) {
        g_hitFacts = &facts;
        g_hitBoard = &board;
        board.cpu.SetHook(facts.hitTest, [](auto &, void *) {
            // (once a frame: the boxes as the game's collision tests are about to see them; what the tests take away
            // (a bullet that hit) is not gone from them)
            g_caught.clear();
            g_caughtFrame = g_hitBoard->frame;
            g_hitFacts->hitBoxes(*g_hitBoard, g_caught);
        }, nullptr);
    }
}


void BeforeFrame(Board &board, const Facts &facts, const int *values) {
    // (the values are in the order Features gives the features in)
    int at = 0;
    const int startStage = HasStageStart(facts) ? values[at++] : 0;
    const bool toBoss = HasToBoss(facts) && values[at++];
    bool outOfHarm = (facts.OutOfHarm() && values[at++]) || ToBossOn(board);
    g_toBossWanted = toBoss;
    const bool endlessBombs = (facts.bombs || !facts.gauges.empty()) && values[at++];
    const bool endlessShips = facts.ships && values[at++];
    std::vector<bool> gaugesFull;
    for (size_t i = 0; i < facts.fullGauges.size(); i++) {
        gaugesFull.push_back(values[at++] != 0);
    }
    g_stage = startStage;
    constexpr uint64_t kStartUp = 60; // (the 386's program clears RAM and has the game's records by the frame after 20)
    if (board.frame < kStartUp) {
        return; // (the board's start-up owns RAM)
    }
    if (facts.safeSwitch) {
        facts.safeSwitch(board, outOfHarm);
    } else if (outOfHarm) {
        Write(board, facts.safeFrames, facts.safeFramesHeld, facts.safeFramesBytes);
    }
    // (a game that says when its ship is flown (Facts::shipFlown) is touched only then: not in the attract show's records)
    const bool inPlay = !facts.shipFlown || ShipFlown(board, facts);
    if (endlessBombs && inPlay) {
        const bool tally = facts.bombsTally && (Byte(board, facts.bombsTally) & facts.bombsTallyBits);
        if (facts.bombs && !tally) {
            uint8_t &bombs = Byte(board, facts.bombs);
            const int full = facts.bombsMax ? Byte(board, facts.bombsMax) : facts.bombsHeld;
            if (bombs < full) {
                bombs = static_cast<uint8_t>(full);
            }
        }
        for (const Facts::Gauge &g : facts.gauges) {
            Write(board, g.address, g.full, g.bytes);
        }
    }
    for (size_t i = 0; i < facts.fullGauges.size(); i++) {
        if (gaugesFull[i]) {
            const Facts::FullGauge &g = facts.fullGauges[i];
            Write(board, g.address, g.fullNow ? g.fullNow(board) : g.full, g.bytes);
        }
    }
    if (endlessShips && inPlay) {
        const uint32_t count = Read(board, facts.ships, facts.shipsBytes), mask = facts.shipsMask ? facts.shipsMask : ~0u;
        const uint32_t ships = count & mask;
        if (ships < static_cast<uint32_t>(facts.shipsKept)) {
            Write(board, facts.ships, (count & ~mask) | static_cast<uint32_t>(facts.shipsKept), facts.shipsBytes);
            if (facts.shipsAlso) {
                const uint32_t also = Read(board, facts.shipsAlso, facts.shipsBytes);
                Write(board, facts.shipsAlso, also + (static_cast<uint32_t>(facts.shipsKept) - ships), facts.shipsBytes);
            }
        }
    }
}

bool Beginning() {
    return g_begin;
}

void StageBegun() {
    g_stageBegun = g_stageBegun || g_begin;
}

namespace {
    // Begin at the stage: the presses that take a board just made to a new game (none through its start-up, then a
    // coin, Start and the shot, over and over: through the attract show, the press-start screen and any choice of
    // ship or mode, its first one), until the stage chosen begins
    int BeginDrive(Board &board, const Facts &facts) {
        if (!g_begin) {
            return -1;
        }
        // (a game whose stage is set before its ship is chosen, or that goes on to a map of stages (Deathsmiles): the shot
        // pressed on until its ship is flown, by the game's word for that; a word that may still say so from the attract
        // show's game as the stage is set, so it must be seen not flown first)
        const bool word = facts.flownWord || (facts.beginWaitsFlown && (facts.shipState || facts.shipFlown));
        const bool flown = facts.flownWord ? (Read(board, facts.flownWord, 2) & 0x8000) != 0 : ShipFlown(board, facts);
        g_sawNotFlown = g_sawNotFlown || (g_stageBegun && !flown);
        const bool there = g_stageBegun && (!word || (flown && g_sawNotFlown));
        if (there || ++g_beginFrames > kBeginGivesUp) {
            if (getenv("MARE_TRACE_MODES")) {
                fprintf(stderr, "begin now: %s at frame %llu\n", there ? "the stage begins" : "given up",
                        static_cast<unsigned long long>(board.frame));
            }
            g_begin = false;
            return -1;
        }
        if (board.frame < 60) {
            return 0; // (the board's start-up)
        }
        const uint64_t phase = board.frame % 90;
        if (g_stageBegun) {
            return phase >= 60 && phase < 68 ? static_cast<int>(kInButton1) : 0;
        }
        return phase < 6 ? kUnseenCoin : phase >= 30 && phase < 38 ? kUnseenStart : phase >= 60 && phase < 68 ? static_cast<int>(kInButton1) : 0;
    }
} // namespace

int Unseen(Board &board, const Facts &facts, const int *values) {
    (void)values;
    if (const int drive = BeginDrive(board, facts); drive >= 0) {
        return drive;
    }
    // (a game begun by its script, Facts::scriptStage, is past its ship's arrival as its first stage begins)
    if (g_toBossPending && (!(facts.shipState || facts.shipFlown) || ShipFlown(board, facts))) {
        g_toBossPending = false;
        g_toBoss = true;
        g_toBossFrames = 0;
    }
    if (!g_toBoss) {
        return -1;
    }
    // (there, or it has taken longer than any stage is: something is not as expected, and the game is the player's)
    const int tune = facts.tuneByte ? Byte(board, facts.tuneByte) : -1;
    bool there = false;
    for (int boss : facts.bossTunes) {
        there = there || tune == boss;
    }
    there = there || (facts.bossWord && (Read(board, facts.bossWord, 2) & facts.bossBits) != 0);
    there = there || (facts.bossOn && facts.bossOn(board));
    if (getenv("MARE_TRACE_MODES") && (there || g_toBossFrames % 2000 == 0)) {
        fprintf(stderr, "to boss: frame %llu, %u on the way, tune %d\n", static_cast<unsigned long long>(board.frame), g_toBossFrames, tune);
    }
    if (there || ++g_toBossFrames > 30000) {
        g_toBoss = false;
        return -1;
    }
    return board.frame % 10 < 5 ? static_cast<int>(kInButton1) : 0; // (tapped: held, the shot is charged and few are fired)
}

namespace {
    // Game::hitBoxes where the boxes are read at the game's hit test: those of the frame just run (none if it ran no
    // test: no ship, or the game not in play)
    void CaughtHitBoxes(const Board &board, std::vector<HitBox> &out) {
        if (g_caughtFrame + 1 == board.frame) {
            out.insert(out.end(), g_caught.begin(), g_caught.end());
        }
    }
} // namespace

Game MakeGame(uint32_t creditsAddress, const Facts &facts) {
    static Facts kept;
    static uint32_t credits;
    kept = facts;
    credits = creditsAddress;
    Game g;
    g.features = {arcade::FreePlayFeature()};
    for (const Facts::FullGauge &gauge : kept.fullGauges) {
        g.easier.push_back(gauge.name);
    }
    // (the hidden content, beside free play on the Game page: online, the host's choice is the match's)
    static size_t first;
    first = 1;
    if (!kept.unlocks.empty()) {
        g.features.push_back({"unlock_hidden", "Game", "Unlock hidden content",
                              "Unlocked without the board's secret code: " + kept.unlockWords + ". Off: as the board, where the "
                              "code unlocks it.",
                              0, {}});
        first = 2;
    }
    const std::vector<recomp::FeatureInfo> training = Features(kept);
    g.features.insert(g.features.end(), training.begin(), training.end());
    g.beforeFrame = [](Board &board, const std::vector<int> &values) {
        if (credits) { // (none: the game has its own free play setting, kept by its facts' own code)
            arcade::KeepCredit(board, credits, values[0] != 0);
        }
        // (as the code would have set them; not through the board's start-up, whose memory check owns RAM)
        if (first == 2 && values[1] && board.frame >= 1200) {
            for (const Facts::Unlock &u : kept.unlocks) {
                Write(board, u.address, u.value, 1);
            }
        }
        BeforeFrame(board, kept, &values[first]);
    };
    g.start = [](Board &board) { Install(board, kept); };
    g.unseen = [](Board &board, const std::vector<int> &values) { return Unseen(board, kept, &values[first]); };
    g.beginNow = [] {
        g_begin = true;
        g_stageBegun = g_sawNotFlown = false;
        g_beginFrames = 0;
    };
    g.hitBoxes = kept.hitTest ? CaughtHitBoxes : kept.hitBoxes;
    // (in play: the ship flown (a CV1000's word), or the game's mode one of play's (a 68000 board's))
    if (kept.shipState || kept.shipFlown) {
        g.playing = [](Board &board) { return ShipFlown(board, kept); };
    } else if (kept.modeWord && !kept.playModes.empty()) {
        g.playing = [](Board &board) { return Read(board, kept.modeWord, 2) == kept.playModes[0]; };
    }
    return g;
}

} // namespace mare::shmup
