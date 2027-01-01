// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp; cps2recomp's fight/training and fight/session (the dummy, the
// Hit boxes page), for the NAOMI's fighting games.
//
// The dummy (player 2 in a training session): what it does left alone, its three recordings, guarding and what it does
// while guarding, the answer with a recording, throw techs, getting up, recovering in the air, mashing out of a stun and
// counter hits. The rows have the names, the choices and the words of cps2recomp's (docs/TRAINING.md has the two side by
// side); a game says which of them it has and what is pressed for each (DummyOptions), and each frame what the dummy is
// doing (DummyView).
#pragma once

#include "carried.h"
#include "frame_ring.h"
#include "game.h"
#include "session.h"
#include "training.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace naomicomp::training {

// A feature of the game's by its name: its value among the frame's (0 where the game has no such feature)
class Row {
public:
    explicit Row(const char *name)
        : m_name(name) {}
    int operator()(const std::vector<int> &on) const {
        if (m_at == kUnread) {
            m_at = FeatureIndex(m_name);
        }
        return m_at < on.size() ? on[m_at] : 0;
    }
    void Set(std::vector<int> &on, int value) const {
        (*this)(on); // (its place looked up)
        if (m_at < on.size()) {
            on[m_at] = value;
        }
    }

private:
    static constexpr size_t kUnread = SIZE_MAX;
    const char *m_name;
    mutable size_t m_at = kUnread;
};

// "Dummy does": its ways, in the row's order
enum DummyWay : int { kOwnControls, kStands, kCrouches, kJumps, kRecord, kReplay, kReplayAny, kPlayedByGame };
// "Guards": the ways every game has, in the row's order (a game's own come after them)
enum DummyGuard : int { kGuardsOff, kGuardsAlways, kGuardsAfterHit, kGuardsAtRandom, kGuardsFirstHit, kGuardsStanding, kGuardsCrouching, kGuardsOwn };

struct DummyOptions {
    // Something it presses: a name, and what is held at each frame (from 1) of being where it is pressed, given the
    // stick's way towards player 1 and away
    struct Action {
        const char *name;
        uint16_t (*held)(int frame, uint16_t towards, uint16_t away);
    };
    // While guarding a hit (none: no "While guarding" row)
    std::vector<Action> guardActions;
    const char *guardActionsWords = "";
    // While being thrown (none: no "Throw techs" row)
    uint16_t (*throwTech)(int frame, uint16_t towards, uint16_t away) = nullptr;
    const char *throwTechWords = "";
    // Hit into the air: ways to recover there (none: no "Air recovery" row)
    std::vector<Action> airRecovery;
    const char *airRecoveryWords = "How player 2 recovers when hit into the air.";
    // "Gets up": the choices and their words, worked by the game itself (none: no row)
    std::vector<std::string> getUp;
    const char *getUpWords = "";
    // "Guards": the game's own choices after the shared ones, and the row's words with them ("": the shared ones)
    std::vector<std::string> ownGuards;
    const char *ownGuardsWords = "";
    // The game guards by itself when told to (its own training settings): the stick is held back only for "Standing
    // only" and "Crouching only", and GuardsNow() says when the rest are to
    bool guardedByGame = false;
    bool counterHits = false;
    // The game has a stun to mash out of (false: no "Mashes out of stun" row)
    bool stuns = true;
    // "Dummy does": a way the game calls something else, or has not (an empty name: left out of the row, and a way set
    // to it, from an older setting or online, stands). Each way keeps its number (DummyWay), whatever is shown.
    struct WayName {
        DummyWay way;
        const char *name;
    };
    std::vector<WayName> wayNames;
    // What Jumps presses (none: up, held): given the frames since it last pressed anything and whether the dummy is free
    // to act (a game whose up held is not a jump: Virtua Fighter 4, whose up tapped is an evade)
    uint16_t (*jumpHeld)(int since, bool free) = nullptr;
    // The game has guarding of its own to ask for (false: no "Guards" or "While guarding" row)
    bool guards = true;

    // The row's name of a way ("": left out)
    const char *WayShown(int way, const char *name) const {
        for (const auto &w : wayNames) {
            if (w.way == way) {
                return w.name ? w.name : "";
            }
        }
        return name;
    }
};

// What the dummy needs to know of the fight each frame, from the game's sources
struct DummyView {
    bool fighting = false;             // a round is being fought (the dummy does nothing otherwise)
    Frames::Doing doing = Frames::kFree; // what the dummy is doing
    bool onRight = true;               // the dummy stands right of player 1
    bool attackInRange = false;        // something of player 1's may be there to guard
    bool guardStanding = false;        //   and it is to be guarded standing
    bool juggled = false;              // hit into the air, where the game lets a player recover
    bool stunned = false;              // dizzy
    uint64_t frame = 0;                // the board's frame (a frame run again starts from where the first run did)
    float x = 0, y = 0;                // (checks only: where the dummy is, for NAOMICOMP_DUMMY_LOG)
    float oneX = NAN;                  // (checks only: where player 1 is, across; not a number where a game does not say)
    int move = -1;                     // (checks only: the game's number of what it is doing, where known; -1 none)
};

// The dummy's rows, on the Dummy page
inline void AddDummyRows(std::vector<recomp::FeatureInfo> &features, const DummyOptions &options) {
    const char *page = session::kDummyPage;
    // (for one run of the game: a recording is not kept, so neither is a Replay of it. Its choices are in DummyWay's
    // order whatever the game shows: a way left out is still there, by its number, named as what it does and not offered: game.h HiddenChoices)
    std::vector<std::string> ways = {"Own controls", "Stands", "Crouches", "Jumps", "Record", "Replay", "Replay any slot", "Played by the game"};
    for (int way : {kStands, kCrouches, kJumps}) {
        const std::string shown = options.WayShown(way, ways[static_cast<size_t>(way)].c_str());
        ways[static_cast<size_t>(way)] = shown;
        if (ways[static_cast<size_t>(way)].empty()) {
            ways[static_cast<size_t>(way)] = ways[kStands]; // (what it does: its number kept, not offered)
            HiddenChoices().push_back({"dummy", way});
        }
    }
    features.push_back({"dummy", page, "Dummy does",
                        "Record: you control player 2, for up to 20 seconds. Replay: repeats the recording.",
                        recomp::kFeatureSession, ways});
    features.push_back({"dummy_cpu_level", page, "CPU difficulty",
                        "For Played by the game. 1 is easiest, 8 is hardest.",
                        0, kComputerLevelChoices});
    features.push_back({"dummy_coin_keys", page, "Coin records and replays",
                        "Player 1's Coin: twice starts or stops Record; once starts or stops Replay.",
                        recomp::kFeatureEnhanced, {}});
    features.push_back({"dummy_slot", page, "Recording slot", "Which of three recordings Record makes and Replay plays.", 0, {"1", "2", "3"}});
    features.push_back({"dummy_record_start", page, "Recording starts",
                        "At once, or after a countdown in which your controls already work player 2.",
                        0, {"At once", "After 1 second", "After 3 seconds"}});
    features.push_back({"dummy_replay_start", page, "Replays start",
                        "At the first press, or with the recorded wait before it.",
                        0, {"At the first press", "As recorded"}});
    std::vector<std::string> guards = {"Off", "Always", "After a hit", "At random", "First hit only", "Standing only", "Crouching only"};
    guards.insert(guards.end(), options.ownGuards.begin(), options.ownGuards.end());
    std::vector<std::string> guardIds = {"off", "always", "after_hit", "random", "first_hit", "standing", "crouching"};
    for (size_t n = 0; n < options.ownGuards.size(); n++) {
        guardIds.push_back("own" + std::to_string(n + 1));
    }
    // (what its numbers meant before it had these choices: Off, All, After a hit, Standing, Crouching, At random, the
    // game's own)
    std::vector<std::string> guardNumbers = {"off", "always", "after_hit", "standing", "crouching", "random"};
    guardNumbers.insert(guardNumbers.end(), guardIds.begin() + kGuardsOwn, guardIds.end());
    if (options.guards) {
        features.push_back({"dummy_guard", page, "Guards",
                            *options.ownGuardsWords ? options.ownGuardsWords : "When player 2 guards.",
                            0, guards, guardIds, guardNumbers});
        if (!options.guardActions.empty()) {
            std::vector<std::string> names = {"Nothing"};
            for (const auto &action : options.guardActions) {
                names.push_back(action.name);
            }
            names.push_back("At random");
            features.push_back({"dummy_guard_action", page, "While guarding", options.guardActionsWords, 0, names});
        }
    }
    features.push_back({"dummy_reversal", page, "Answers with the recording",
                        "Player 2 plays the recording once it can act after guarding, being hit, or either.",
                        0, {"Off", "After guarding", "After being hit", "After either"}});
    features.push_back({"dummy_reversal_random", page, "Answers now and then",
                        "Player 2 answers only half the time, with any slot that has a recording.",
                        0, {}});
    // (this port's own, from before the recordings: one button, with nothing to record)
    features.push_back({"reversal", page, "Answers with a button",
                        "Player 2 does this as soon as it can act after hit or guard stun; no recording needed.", 0,
                        kReversalChoices});
    if (options.throwTech) {
        features.push_back({"dummy_tech", page, "Throw techs", options.throwTechWords, 0, {"Off", "Always", "At random"}});
    }
    if (!options.getUp.empty()) {
        features.push_back({"dummy_recovery", page, "Gets up", options.getUpWords, 0, options.getUp});
    }
    if (!options.airRecovery.empty()) {
        std::vector<std::string> names = {"Off"};
        for (const auto &action : options.airRecovery) {
            names.push_back(action.name);
        }
        names.push_back("At random");
        features.push_back({"dummy_air_recovery", page, "Air recovery", options.airRecoveryWords, 0, names});
    }
    if (options.stuns) {
        features.push_back({"dummy_stun_mash", page, "Mashes out of stun",
                            "When stunned, player 2 mashes to recover sooner.", 0, {}});
    }
    if (options.counterHits) {
        features.push_back({"dummy_counter_hit", page, "Counter hits",
                            "Makes hits on player 2 counter hits: always, or half the time at random.",
                            0, {"Off", "Always", "At random"}});
    }
}

// "Health refills": its choices and words. After a moment: as cps2recomp's, once the side has not been hit for a second and a
// half (kRefillAfter), with no round lost meanwhile; at once: never below full
enum HealthRefill : int { kRefillOff, kRefillLater, kRefillNow };
inline const std::vector<std::string> kRefillChoices = {"Off", "After a moment", "At once"};
inline constexpr const char *kRefillWords =
    "Health comes back after a moment without being hit, or at once.";
inline constexpr int kRefillAfter = 90;

// Where the lines down each side go: under the bar what the readouts switched on need, then the input display, down to
// the frame data's numbers when those are on
struct Column {
    static constexpr float kStep = 0.062f;
    float y;
    float Take(int lines) {
        const float at = y;
        y += kStep * static_cast<float>(lines);
        return at;
    }
    int Left(bool numbers) const {
        return std::clamp(static_cast<int>(((numbers ? 0.69f : 0.86f) - y) / kStep), 1, InputHistory::kLines);
    }
};

// Reeling, guarding, being thrown: not in charge of itself
inline bool Reeling(Frames::Doing doing) {
    return doing == Frames::kHitStun || doing == Frames::kGuardStun || doing == Frames::kHeld;
}

class Dummy {
public:
    explicit Dummy(DummyOptions options)
        : m_options(std::move(options)) {
        s_the = this;
    }
    Dummy(const Dummy &) = delete;
    Dummy &operator=(const Dummy &) = delete;

    // The in-game menu is about to open, `frame` the board's next: the way the coin's taps chose is put in the menu's own row (it
    // showed the way chosen there before, and choosing that again changed nothing), and a tap still waiting for a second, or a
    // coin the board has yet to count, is forgotten (it began or ended a replay just after the menu closed)
    static void MenuOpens(uint64_t frame, std::vector<int> &values) {
        if (!s_the || !session::On()) {
            return;
        }
        // (with run-ahead the board has gone on and been put back: what is so is what the next frame begins with)
        const State *before = s_the->m_before.Before(frame);
        const State &now = before ? *before : s_the->m_g;
        if (now.coinWay >= 0 && s_does(values) == now.coinOver) {
            s_does.Set(values, now.coinWay);
        }
        s_the->m_menuOpened = true;
    }

    static constexpr int kSlots = 3;
    static constexpr size_t kMost = 20 * 60;
    static constexpr int kPause = 60;
    static constexpr int kAfterHit = 90;   // ("After a hit": the frames it goes on guarding for)
    static constexpr int kQuiet = 60;      // ("First hit only": a second of nothing before it guards again)

    const DummyOptions &Options() const {
        return m_options;
    }
    // What it does now: the row's way, or the one player 1's Coin has put in its place
    int Does(const std::vector<int> &on) const {
        int row = s_does(on);
        // (a way the game has not: stands)
        if ((row == kStands || row == kCrouches || row == kJumps) && !*m_options.WayShown(row, "x")) {
            row = kStands;
        }
        return m_g.coinWay >= 0 && row == m_g.coinOver ? m_g.coinWay : row;
    }
    bool Recording() const {
        return m_g.recording;
    }
    // (a game that guards by itself: whether what is coming is to be guarded, the "Standing only" and "Crouching only"
    // rows apart)
    bool GuardsNow() const {
        return m_g.guardsNow;
    }
    // ("At random" of "Counter hits": a hit in two, asked as each lands)
    bool OneInTwo() {
        return (Random() & 0x100) != 0;
    }

    // Before a frame: what the game is told the players hold (player 1's controls work player 2 while recording), and
    // player 1's coins (taken from the game while they are the dummy's keys)
    void BeforeFrame(uint16_t &one, uint16_t &two, uint16_t &coins, const DummyView &view, const std::vector<int> &on) {
        const uint16_t heldOne = one;
        Frame(one, two, coins, view, on);
        // (NAOMICOMP_DUMMY_LOG=1, checks: each frame of a fight, what player 1 held, what player 2 was given, the dummy's
        // way and where it is)
        static const bool log = getenv("NAOMICOMP_DUMMY_LOG") != nullptr;
        if (log && (view.fighting || m_g.recording || m_g.replaying)) {
            fprintf(stderr, "dummy %llu fight %d does %d rec %d play %d slot %d at %u len %u one %04x two %04x x %.2f y %.2f move %d",
                    static_cast<unsigned long long>(view.frame), view.fighting ? 1 : 0, Does(on), m_g.recording ? 1 : 0,
                    m_g.replaying || m_g.reversal ? 1 : 0, m_g.recording ? m_g.recordSlot : m_g.replaySlot, m_g.replayAt,
                    m_g.length[m_g.recording ? m_g.recordSlot : m_g.replaySlot], heldOne, two, static_cast<double>(view.x),
                    static_cast<double>(view.y), view.move);
            if (!std::isnan(view.oneX)) {
                fprintf(stderr, " p1 %.2f", static_cast<double>(view.oneX));
            }
            fputc('\n', stderr);
        }
    }

private:
    void Frame(uint16_t &one, uint16_t &two, uint16_t &coins, const DummyView &view, const std::vector<int> &on) {
        m_before.Frame(view.frame, m_g); // (a frame run again starts from what the frame before it left)
        const bool menuOpened = std::exchange(m_menuOpened, false);
        if (menuOpened) {
            m_g.taps = m_g.sinceTap = 0;
            m_g.coinWay = -1; // (it is the row's now)
            if (m_g.fighting) {
                coins = m_g.coins; // (one that went in as the menu opened: no tap, and the board hears nothing of it)
            }
            m_before.Begins(m_g);
        }
        CoinKeys(coins, view.fighting, on);
        const int does = Does(on), slot = std::clamp(s_slot(on), 0, kSlots - 1);
        const bool record = does == training::kRecord, replayAny = does == training::kReplayAny,
                   replay = does == training::kReplay || replayAny;
        m_g.fromFirst = s_replayStart(on) == 0;
        if (record && !m_g.recording) {
            m_g.recordSlot = slot; // (switched on: a new recording, after the count down chosen)
            m_g.length[slot] = 0;
            static constexpr int kCounts[] = {0, 60, 180};
            m_g.countdown = kCounts[std::clamp(s_recordStart(on), 0, 2)];
        }
        if (!record && m_g.recording) {
            // (switched off: without the standing about after the last press, the time it took to work the menu)
            uint32_t &length = m_g.length[m_g.recordSlot];
            while (length && m_kept[m_g.recordSlot][length - 1] == 0) {
                length--;
            }
            m_g.countdown = 0;
        }
        if (replay && !m_g.replaying) {
            StartReplay(slot, replayAny);
            m_g.replayPause = 0;
        }
        m_g.recording = record;
        m_g.replaying = replay;
        m_g.guardsNow = false;
        if (!view.fighting) {
            m_g.was = Frames::kFree;
            m_g.stunFrames = m_g.juggledFrames = 0;
            m_g.reversal = false;
            return;
        }
        constexpr uint16_t kHeld = kSticks | kButtons;
        const uint16_t keep = static_cast<uint16_t>(two & ~kHeld);
        if (record) {
            // Player 1's controls work player 2, and are kept (once the count down is over)
            std::vector<uint16_t> &kept = m_kept[m_g.recordSlot];
            uint32_t &length = m_g.length[m_g.recordSlot];
            if (m_g.countdown > 0) {
                m_g.countdown--;
            } else if (length < kMost) {
                kept.resize(std::max<size_t>(kept.size(), length + 1));
                if (length == 0) {
                    m_g.parity[m_g.recordSlot] = static_cast<uint8_t>(view.frame & 3);
                }
                kept[length++] = Turned(one & kHeld, view.onRight);
            }
            two = static_cast<uint16_t>(keep | (one & kHeld));
            one &= static_cast<uint16_t>(~kHeld);
            return;
        }
        const uint16_t away = view.onRight ? kRight : kLeft, towards = view.onRight ? kLeft : kRight;

        // What the dummy has just come out of
        const Frames::Doing doing = view.doing;
        m_g.stunFrames = Reeling(doing) ? m_g.stunFrames + 1 : 0;
        const int answers = s_answers(on); // 1 after guarding, 2 after being hit, 3 either
        if (doing == Frames::kFree && m_g.was != Frames::kFree && !m_g.reversal) {
            const bool guarded = m_g.was == Frames::kGuardStun;
            const bool hit = m_g.was == Frames::kHitStun || m_g.was == Frames::kHeld;
            const bool sometimes = s_answersSometimes(on) != 0;
            if (((guarded && (answers & 1)) || (hit && (answers & 2))) && (!sometimes || OneInTwo()) &&
                StartReplay(slot, replayAny || sometimes)) {
                m_g.reversal = true;
            }
        }
        // (in the air after it: what it came out of is kept until it lands, its first frame to act)
        if (doing != Frames::kAir) {
            m_g.was = doing;
        }

        // What it does left alone
        uint16_t held = two & kHeld; // (nothing chosen: player 2's own controls)
        bool busy = false;           // doing something of a recording's
        if (m_g.reversal) {
            held = Played(view.onRight);
            busy = true;
            if (m_g.replayAt >= m_g.length[m_g.replaySlot]) {
                m_g.reversal = false;
                m_g.replayAt = First(m_g.replaySlot);
                m_g.replayPause = kPause;
            }
        } else if (replay) {
            held = 0;
            if (!m_g.length[m_g.replaySlot]) {
                StartReplay(slot, replayAny);
            } else if (m_g.replayPause > 0) {
                m_g.replayPause--;
            } else if (m_g.replayAt == First(m_g.replaySlot) && ((view.frame - m_g.parity[m_g.replaySlot] - m_g.replayAt) & 3)) {
                // (a pass starts on a frame of the phase its press had as it was recorded, the board's frame counted in
                // fours: a game that takes the stick every other frame, as Capcom vs. SNK 2 does its jumps, or on a
                // four-frame beat, as Marvel vs. Capcom 2 does, answers a press a frame sooner or later by the frame it
                // comes on, and the pass would not be the recording)
            } else {
                held = Played(view.onRight);
                busy = true;
                if (m_g.replayAt >= m_g.length[m_g.replaySlot]) {
                    StartReplay(slot, replayAny);
                    m_g.replayPause = kPause;
                }
            }
        } else if (does == training::kCrouches) {
            held = kDown;
        } else if (does == training::kJumps) {
            held = m_options.jumpHeld ? m_options.jumpHeld(m_g.sinceJumpPress, doing == Frames::kFree) : kUp;
        } else if (does == training::kStands) {
            held = 0;
        }
        m_g.sinceJumpPress = does == training::kJumps && held ? 0 : std::min(m_g.sinceJumpPress + 1, kLong);

        // Guarding: away from player 1 while something may be there to guard, standing or crouching as the attack needs
        // (holding away all the time would walk it into the corner)
        const int guard = s_guards(on);
        const bool inRange = guard && !busy && view.attackInRange;
        // (frames since it last reeled from a hit that landed, and from a guarded one: "after a hit" goes by hits that
        // landed only, so a guarded string does not keep it guarding)
        m_g.sinceHurt = doing == Frames::kHitStun || doing == Frames::kHeld ? 0 : std::min(m_g.sinceHurt + 1, kLong);
        m_g.sinceGuarded = doing == Frames::kGuardStun ? 0 : std::min(m_g.sinceGuarded + 1, kLong);
        if (inRange && !m_g.inRange) {
            m_g.guardThis = guard == kGuardsAlways || guard == kGuardsStanding || guard == kGuardsCrouching ||
                            (guard == kGuardsAfterHit && m_g.sinceHurt < kAfterHit) || (guard == kGuardsAtRandom && OneInTwo()) ||
                            (guard == kGuardsFirstHit && m_g.sinceGuarded > kQuiet && m_g.sinceHurt > kQuiet);
        }
        m_g.inRange = inRange;
        if (inRange && guard == kGuardsAfterHit && m_g.sinceHurt < kAfterHit) {
            m_g.guardThis = true; // (hit by it: the moves it is cancelled into are to be guarded)
        }
        if (guard == kGuardsFirstHit && doing == Frames::kGuardStun) {
            m_g.guardThis = false; // (the first one guarded: what follows it is let through, until a quiet moment)
        }
        if (inRange && (m_g.guardThis || (doing == Frames::kGuardStun && guard != kGuardsFirstHit && guard < kGuardsOwn))) {
            const bool standing = guard == kGuardsStanding || (guard != kGuardsCrouching && view.guardStanding);
            m_g.guardsNow = true;
            if (!m_options.guardedByGame || guard == kGuardsStanding || guard == kGuardsCrouching) {
                held = static_cast<uint16_t>(away | (standing ? 0 : kDown));
            }
        }
        // While guarding a hit
        if (doing == Frames::kGuardStun) {
            held = Act(m_options.guardActions, s_guardAction(on), m_g.guardPick, m_g.stunFrames, towards, away, held);
        }
        // Being thrown
        if (doing == Frames::kHeld && m_options.throwTech) {
            if (m_g.stunFrames == 1) {
                m_g.techPick = OneInTwo(); // (at random: decided as each throw begins)
            }
            const int tech = s_tech(on);
            if (tech == 1 || (tech == 2 && m_g.techPick)) {
                held = m_options.throwTech(m_g.stunFrames, towards, away);
            }
        }
        // Hit into the air: recovering there
        m_g.juggledFrames = view.juggled ? m_g.juggledFrames + 1 : 0;
        if (view.juggled) {
            held = Act(m_options.airRecovery, s_airRecovery(on), m_g.airPick, m_g.juggledFrames, towards, away, held);
        }
        if (view.stunned && s_mash(on)) {
            held = (view.frame & 1) ? static_cast<uint16_t>(kLeft | kButton1) : static_cast<uint16_t>(kRight | (kButton1 >> 3));
        }
        two = static_cast<uint16_t>(keep | held);
    }

public:
    // A round starting, or started over: a recording being replayed starts from its beginning
    void Afresh() {
        const State old = m_g;
        m_g = State();
        m_g.random = old.random;
        m_g.recording = old.recording, m_g.replaying = old.replaying;
        m_g.recordSlot = old.recordSlot, m_g.replaySlot = old.replaySlot;
        std::copy_n(old.length, kSlots, m_g.length);
        std::copy_n(old.parity, kSlots, m_g.parity);
        m_g.countdown = old.countdown;
        m_g.coinWay = old.coinWay, m_g.coinOver = old.coinOver;
        m_g.fromFirst = old.fromFirst;
        m_g.replayAt = First(m_g.replaySlot);
    }
    // A line saying what is going on, if anything (in the middle, under the health bars)
    void Hud(std::vector<HudLine> &lines, float y = 0.19f) const {
        if (!m_g.recording && !m_g.replaying) {
            return;
        }
        char text[64];
        const int slot = m_g.recording ? m_g.recordSlot : m_g.replaySlot;
        const double seconds = m_g.length[slot] / 60.0;
        if (m_g.recording && m_g.countdown > 0) {
            snprintf(text, sizeof(text), "REC %d  in %d", slot + 1, (m_g.countdown + 59) / 60);
        } else if (m_g.recording) {
            snprintf(text, sizeof(text), "REC %d  %.1f s", slot + 1, seconds);
        } else if (!m_g.length[slot]) {
            snprintf(text, sizeof(text), "nothing recorded");
        } else {
            snprintf(text, sizeof(text), "PLAY %d  %.1f / %.1f s", slot + 1, m_g.replayAt / 60.0, seconds);
        }
        lines.push_back({0.5f, y, 0, text});
    }

private:
    static constexpr int kLong = 1 << 20;
    static constexpr int kTapWindow = 15; // frames a second tap of Coin may follow the first in
    struct State {
        bool recording = false, replaying = false, reversal = false, fromFirst = true;
        int recordSlot = 0, replaySlot = 0, countdown = 0, replayPause = 0;
        uint32_t replayAt = 0, length[kSlots] = {};
        uint8_t parity[kSlots] = {}; // (the board's frame's phase, in fours, as each recording began)
        Frames::Doing was = Frames::kFree;
        int stunFrames = 0, juggledFrames = 0;
        bool inRange = false, guardThis = false, guardsNow = false, techPick = false;
        int sinceGuarded = kLong, sinceHurt = kLong; // frames since it last reeled from a guarded hit, a hit
        uint32_t random = 0x2545F491u;
        int guardPick = 0, airPick = 0; // (what "at random" chose, while this guarding or this juggle lasts)
        // Player 1's Coin as the dummy's keys: the taps, and the way they chose over the row's (-1 none)
        uint16_t coins = 0;
        int taps = 0, sinceTap = 0, coinWay = -1, coinOver = 0;
        bool fighting = false;
        int sinceJumpPress = kLong; // (Jumps with the game's own presses: frames since the last)
    } m_g;
    FrameRing<State> m_before;
    bool m_menuOpened = false; // (since the last frame: MenuOpens)
    static inline Dummy *s_the = nullptr; // (the game's one)
    std::vector<uint16_t> m_kept[kSlots]; // (kept as if the dummy stood on the right, so a recording works from either side)
    DummyOptions m_options;

    static inline const Row s_does{"dummy"}, s_coinKeys{"dummy_coin_keys"}, s_slot{"dummy_slot"}, s_recordStart{"dummy_record_start"},
        s_replayStart{"dummy_replay_start"}, s_guards{"dummy_guard"}, s_guardAction{"dummy_guard_action"}, s_answers{"dummy_reversal"},
        s_answersSometimes{"dummy_reversal_random"}, s_tech{"dummy_tech"}, s_airRecovery{"dummy_air_recovery"}, s_mash{"dummy_stun_mash"};

    uint32_t Random() {
        m_g.random ^= m_g.random << 13;
        m_g.random ^= m_g.random >> 17;
        m_g.random ^= m_g.random << 5;
        return m_g.random;
    }
    static uint16_t Turned(uint16_t held, bool onRight) {
        const uint16_t sides = held & (kLeft | kRight);
        return !onRight && (sides == kLeft || sides == kRight) ? static_cast<uint16_t>(held ^ (kLeft | kRight)) : held;
    }
    // The recording's next frame
    uint16_t Played(bool onRight) {
        return Turned(m_kept[m_g.replaySlot][m_g.replayAt++], onRight);
    }
    // Where a replay starts: its first press ("Replays start": at the first press), or its beginning
    uint32_t First(int slot) const {
        uint32_t first = 0;
        while (m_g.fromFirst && first < m_g.length[slot] && m_kept[slot][first] == 0) {
            first++;
        }
        return first < m_g.length[slot] ? first : 0;
    }
    bool StartReplay(int slot, bool any) {
        m_g.replaySlot = slot;
        if (any) {
            int filled[kSlots], count = 0;
            for (int n = 0; n < kSlots; n++) {
                if (m_g.length[n]) {
                    filled[count++] = n;
                }
            }
            if (count) {
                m_g.replaySlot = filled[(Random() >> 8) % static_cast<uint32_t>(count)];
            }
        }
        m_g.replayAt = First(m_g.replaySlot);
        return m_g.length[m_g.replaySlot] != 0;
    }
    // A row of actions (0 none, the last one of them or none at random, picked on the first frame)
    uint16_t Act(const std::vector<DummyOptions::Action> &actions, int choice, int &pick, int frame, uint16_t towards, uint16_t away,
                 uint16_t held) {
        const int count = static_cast<int>(actions.size());
        if (frame == 1) {
            pick = static_cast<int>((Random() >> 8) % static_cast<uint32_t>(count + 1));
        }
        if (choice == count + 1) {
            choice = pick;
        }
        return choice >= 1 && choice <= count ? actions[static_cast<size_t>(choice) - 1].held(frame, towards, away) : held;
    }
    void CoinKeys(uint16_t &coins, bool fighting, const std::vector<int> &on) {
        const int row = s_does(on);
        if (m_g.coinWay >= 0 && row != m_g.coinOver) {
            m_g.coinWay = -1; // (the row changed since: it is what counts)
        }
        const bool keys = fighting && session::On() && s_coinKeys(on);
        if (!keys) {
            m_g.fighting = false;
            m_g.taps = 0;
            return;
        }
        if (!m_g.fighting) {
            m_g.fighting = true;
            m_g.coins = coins;
        }
        const bool pressed = coins != m_g.coins;
        coins = m_g.coins; // (the board hears nothing of it while fighting)
        if (pressed) {
            m_g.taps++;
            m_g.sinceTap = 0;
        } else if (m_g.taps) {
            m_g.sinceTap++;
        }
        const int does = Does(on);
        const bool recording = does == training::kRecord, replaying = does == training::kReplay || does == training::kReplayAny;
        if (m_g.taps >= 2) {
            // Twice: record (or, recording, stop: back to what it was doing)
            m_g.taps = 0;
            CoinWay(recording ? -1 : training::kRecord, row);
        } else if (m_g.taps == 1 && m_g.sinceTap > kTapWindow) {
            // Once: replay (while recording: what was just recorded); replaying, stop
            m_g.taps = 0;
            CoinWay(replaying ? -1 : training::kReplay, row);
        }
    }
    void CoinWay(int way, int row) {
        // (stopping what the row itself says: player 2's own controls)
        const bool rowPlays = row == training::kRecord || row == training::kReplay || row == training::kReplayAny;
        m_g.coinWay = way < 0 && rowPlays ? static_cast<int>(kOwnControls) : way;
        m_g.coinOver = row;
    }
};

// --- the Hit boxes page: each kind of box in its own colour, another, or hidden ---

enum BoxKind : unsigned { kBoxHurt = 1, kBoxAttack = 2, kBoxShot = 4, kBoxPush = 8, kBoxThrow = 16, kBoxOther = 32 };
struct BoxColour {
    const char *name;
    uint8_t r, g, b;
};
inline constexpr BoxColour kBoxColours[] = {{"Blue", 70, 130, 255}, {"Red", 255, 40, 40},   {"Orange", 255, 140, 40},
                                            {"Green", 60, 220, 90}, {"Yellow", 250, 230, 60}, {"Pink", 255, 90, 200},
                                            {"Cyan", 40, 220, 230}, {"Purple", 160, 90, 255}, {"White", 255, 255, 255}};
inline constexpr int kBoxColourCount = static_cast<int>(sizeof(kBoxColours) / sizeof(kBoxColours[0]));
struct BoxRow {
    unsigned kind;
    const char *name, *title, *words;
    int colour; // its own (the first choice): a place in kBoxColours
};
inline constexpr BoxRow kBoxRows[] = {
    {kBoxHurt, "hit_box_hurt", "Hurt boxes", "Where each player can be hit.", 0},
    {kBoxAttack, "hit_box_attack", "Attack boxes", "Each player's attacks, on the frames they can hit.", 1},
    {kBoxShot, "hit_box_shot", "Projectile attacks", "The attacks of what the players throw: fireballs and the like.", 2},
    {kBoxPush, "hit_box_push", "Push boxes", "The bodies that keep the players apart.", 3},
    {kBoxThrow, "hit_box_throw", "Throw boxes", "Where a throw reaches, and where each player can be thrown, as the game tests it.", 4},
    {kBoxOther, "hit_box_other", "Other boxes", "A third box the game puts on projectiles, such as Mamiya's arrow.", 4}, // (Fist of the North Star)
};
// A game's own first choice for a kind, where it drew it in another color before it had these rows: the place in kBoxColours it
// is a shade of, or -1 for one that is none of them, called `name`
struct BoxShade {
    unsigned kind;
    int colour;
    uint8_t r, g, b;
    const char *name = "";
};
inline std::vector<BoxShade> &BoxShades() {
    static std::vector<BoxShade> shades;
    return shades;
}
inline const BoxShade *ShadeOf(unsigned kind) {
    for (const BoxShade &shade : BoxShades()) {
        if (shade.kind == kind) {
            return &shade;
        }
    }
    return nullptr;
}
inline void AddBoxRows(std::vector<recomp::FeatureInfo> &features, unsigned kinds, const char *words, std::vector<BoxShade> shades = {}) {
    BoxShades() = std::move(shades);
    features.push_back({"boxes", session::kBoxPage, "Show hit boxes", words, 0, {}});
    for (const BoxRow &row : kBoxRows) {
        if (!(kinds & row.kind)) {
            continue;
        }
        const BoxShade *shade = ShadeOf(row.kind);
        const int own = shade ? shade->colour : row.colour;
        std::vector<std::string> choices{own < 0 ? shade->name : kBoxColours[own].name};
        for (int n = 0; n < kBoxColourCount; n++) {
            if (n != own) {
                choices.push_back(kBoxColours[n].name);
            }
        }
        choices.push_back("Hidden");
        features.push_back({row.name, session::kBoxPage, row.title, row.words, 0, choices});
    }
}
// How a fighter's box is drawn, whatever its colour, to be seen as easily as the other boards' (mare's runtime/hit_boxes.h,
// Style: the same tints): lines two of the board's 480 lines thick, and the inside tinted, a hurt box's faintly (many lie over each
// other), an attack's more. The boxes that only keep the players apart, and the throws', are lines alone, and so are the balls a
// fighter can be hit in: Virtua Fighter 4 has dozens over each other, whose tints together hid the fighter
inline void LookOfBox(unsigned kind, HudBox &box) {
    box.thick = 1.0f / 240;
    box.inside = kind == kBoxHurt || kind == kBoxOther ? (box.round ? 0 : 0x28) : kind == kBoxAttack || kind == kBoxShot ? 0x50 : 0;
}
// A box of a kind in the colour its row says: false where it is hidden
inline bool StyleBox(const std::vector<int> &on, unsigned kind, HudBox &box) {
    static const Row rows[] = {Row(kBoxRows[0].name), Row(kBoxRows[1].name), Row(kBoxRows[2].name),
                               Row(kBoxRows[3].name), Row(kBoxRows[4].name), Row(kBoxRows[5].name)};
    static_assert(std::size(rows) == std::size(kBoxRows));
    for (size_t n = 0; n < std::size(kBoxRows); n++) {
        if (kBoxRows[n].kind == kind) {
            const BoxShade *shade = ShadeOf(kind);
            const int choice = rows[n](on), own = shade ? shade->colour : kBoxRows[n].colour;
            if (choice >= kBoxColourCount + (own < 0 ? 1 : 0)) {
                return false;
            }
            if (choice == 0 && shade) {
                box.r = shade->r, box.g = shade->g, box.b = shade->b;
                LookOfBox(kind, box);
                return true;
            }
            const BoxColour &c = kBoxColours[choice == 0 ? own : own < 0 || choice - 1 < own ? choice - 1 : choice];
            box.r = c.r, box.g = c.g, box.b = c.b;
            LookOfBox(kind, box);
            return true;
        }
    }
    return true;
}

// What a game's features carry from one frame to the next outside the board's memory. Called before each frame with all of it: a
// frame run again (a rollback, a frame run early) starts from what the frame before left, as its first run did
// (Given to an online match's viewers too: plain things, or a vector of them)
template <class T> void PutCarried(std::vector<uint8_t> &out, const T &one) {
    static_assert(std::is_trivially_copyable_v<T>);
    const auto *at = reinterpret_cast<const uint8_t *>(&one);
    out.insert(out.end(), at, at + sizeof(T));
}
template <class T> void PutCarried(std::vector<uint8_t> &out, const std::vector<T> &all) {
    PutCarried(out, static_cast<uint32_t>(all.size()));
    for (const T &one : all) {
        PutCarried(out, one);
    }
}
template <class T> bool GetCarried(const std::vector<uint8_t> &in, size_t &at, T &one) {
    static_assert(std::is_trivially_copyable_v<T>);
    if (in.size() - at < sizeof(T)) {
        return false;
    }
    std::memcpy(static_cast<void *>(&one), in.data() + at, sizeof(T));
    at += sizeof(T);
    return true;
}
template <class T> bool GetCarried(const std::vector<uint8_t> &in, size_t &at, std::vector<T> &all) {
    uint32_t count = 0;
    if (!GetCarried(in, at, count) || count > (in.size() - at) / sizeof(T)) {
        return false;
    }
    all.resize(count);
    for (T &one : all) {
        GetCarried(in, at, one);
    }
    return true;
}

template <class... T> class Carried {
public:
    void Frame(uint64_t frame, T &...now) {
        std::tuple<T &...> tied(now...);
        CarriedLink &link = TheCarried();
        if (!link.take) {
            // (one of these a game, kept for as long as it runs, as what it carries is)
            link.take = [this, tied](uint64_t at) {
                const std::tuple<T...> *before = m_before.Before(at);
                return Bytes(before ? *before : std::tuple<T...>(tied));
            };
        }
        if (link.givenAt == frame) {
            std::tuple<T...> start;
            size_t from = 0;
            if (std::apply([&](T &...one) { return (GetCarried(link.given, from, one) && ...); }, start) && from == link.given.size()) {
                m_before.StartFrom(frame, start);
            }
            link.givenAt = ~uint64_t{0};
        }
        std::tuple<T...> copy = tied;
        m_before.Frame(frame, copy);
        tied = copy;
    }

private:
    static std::vector<uint8_t> Bytes(const std::tuple<T...> &all) {
        std::vector<uint8_t> out;
        std::apply([&](const T &...one) { (PutCarried(out, one), ...); }, all);
        return out;
    }
    FrameRing<std::tuple<T...>> m_before;
};

// The round started over since the last call (the training mode's Start over): the readouts and the dummy begin again
inline bool RoundAgain() {
    static unsigned seen = 0;
    const unsigned now = session::StartOvers();
    const bool again = now != seen;
    seen = now;
    return again;
}

} // namespace naomicomp::training
