// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Samurai Shodown VI: the game's features (games/samsptk/PROGRESS.md), from what samsptk.h knows of its RAM: free play,
// straight to the title, the hidden characters, and the training mode (a session of two players' match, the clock, the health, the
// rage and the weapon gauges kept, an input display, a combo readout, frame data, hit boxes, the dummy)
#include "samsptk.h"

#include "../../../machine/naomi.h"
#include "../../../runtime/dummy.h"
#include "../../../runtime/game.h"
#include "../../../runtime/session.h"
#include "../../../runtime/shown_boxes.h"
#include "../../../runtime/training.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace naomicomp {

namespace {
    namespace ss = samsptk;

    // (the features written here, in this order)
    enum Feature {
        kFreePlay, kStraightToTitle, kInfiniteTime, kClockRuns, kDamage, kInputDisplay, kInfiniteHealth, kRageRefills,
        kWeaponRefills, kFrameData, kFrameLog, kFrameMeter, kHidden, kBoardLanguage, kBoardVoice, kBoardLevel, kBoardPlayTime,
        kBoardCpuRounds, kBoardRounds, kBoardVersusLimit, kBoardOneCoin, kBoardContinue
    };

    training::DummyOptions Options() {
        training::DummyOptions o;
        // (nothing gets out of a throw once caught: the dummy reaches out as player 1 does, in DummyFrame)
        o.throwTech = [](int, uint16_t, uint16_t) { return uint16_t{0}; };
        o.throwTechWords = "Player 2 breaks your throws: always, never, or half the time at random.";
        o.getUp = {"As the game has it", "Recovers", "At random"};
        o.getUpWords = "How player 2 gets up. Recovers: gets up on landing, where the game allows it.";
        o.stuns = false; // (none seen)
        return o;
    }
    training::Dummy &Two() {
        static training::Dummy dummy(Options());
        return dummy;
    }

    training::InputHistory g_inputs;
    training::Combos g_combos;
    training::Reversal g_reversal;
    training::Frames g_frames;
    training::MoveLog g_moves;
    std::array<int, 2> g_healthBefore{}; // (the health the frame before: a drop is a hit)
    std::array<int, 2> g_sinceHurt{};    // (Health refills: frames since each side was last hit)
    std::array<bool, 2> g_wasHit{};
    bool g_wasFalling = false, g_recovers = false; // (the dummy knocked down, and to recover as it lands)
    bool g_wasReaching = false, g_breaks = false;  // (player 1 reaching out to throw, and the dummy to break it)
    int g_guardFor = 0; // (the frames something of player 1's may still be coming for)
    constexpr int kReversalButtons[4] = {1, 3, 4, 5}; // (A, C, D, E: weak and strong slash, kick, special)

    template <typename T>
    T Read(Naomi &naomi, uint32_t address) {
        T v{};
        std::memcpy(&v, naomi.RamRead(address), sizeof(T));
        return v;
    }
    template <typename T>
    void Write(Naomi &naomi, uint32_t address, T v) {
        if (Read<T>(naomi, address) != v) {
            std::memcpy(naomi.RamWrite(address, sizeof(T)), &v, sizeof(T));
        }
    }
    uint32_t Long(Naomi &naomi, uint32_t address) {
        return Read<uint32_t>(naomi, address);
    }
    // (a pointer the game keeps: 0 for anything else)
    uint32_t Pointer(Naomi &naomi, uint32_t address) {
        const uint32_t p = Long(naomi, address);
        return (p >> 24) == 0x8C ? p : 0;
    }

    uint32_t Screen(Naomi &naomi) {
        return Long(naomi, ss::kScreen);
    }
    bool Versus(Naomi &naomi) {
        return Long(naomi, ss::kGameMode) == ss::kModeVersus;
    }
    // In a battle: its record and the players' (0: none)
    uint32_t Battle(Naomi &naomi) {
        return Screen(naomi) == ss::kScreenBattle ? Pointer(naomi, ss::kBattle) : 0;
    }
    uint32_t Player(Naomi &naomi, int side) {
        const uint32_t players = Pointer(naomi, ss::kPlayers);
        return players ? players + static_cast<uint32_t>(side) * ss::kPlayerSize : 0;
    }
    uint32_t Sprite(Naomi &naomi, int side) {
        const uint32_t player = Player(naomi, side);
        return player ? Pointer(naomi, player + ss::kSprite) : 0;
    }
    int Health(Naomi &naomi, int side) {
        const uint32_t player = Player(naomi, side);
        return player ? std::clamp(Read<int32_t>(naomi, player + ss::kHealth), 0, ss::kFull) : 0;
    }
    // A round is being fought: the players have their controls and neither is beaten
    bool Fighting(Naomi &naomi) {
        const uint32_t battle = Battle(naomi);
        return battle && Long(naomi, battle + ss::kRoundStep) == ss::kRoundFought && Sprite(naomi, 0) && Sprite(naomi, 1) &&
               Health(naomi, 0) > 0 && Health(naomi, 1) > 0;
    }
    float Across(Naomi &naomi, int side) {
        const uint32_t sprite = Sprite(naomi, side);
        return sprite ? Read<float>(naomi, sprite + ss::kAcross) : 0.0f;
    }
    // Which way a player looks: left when it stands right of the other
    bool LooksLeft(Naomi &naomi, int side) {
        const float me = Across(naomi, side), other = Across(naomi, 1 - side);
        return me == other ? side == 1 : me > other;
    }

    training::Frames::Doing Doing(Naomi &naomi, int side) {
        using Frames = training::Frames;
        const uint32_t player = Player(naomi, side), sprite = Sprite(naomi, side);
        if (!player || !sprite) {
            return Frames::kFree;
        }
        const uint32_t state = Long(naomi, player + ss::kState), routine = Long(naomi, player + ss::kRoutine),
                       doing = Long(naomi, player + ss::kDoing), stance = Long(naomi, player + ss::kStance);
        if (doing == ss::kDoingReaction || (state & ss::kHit)) {
            if (routine == ss::kRoutineHeld) {
                return Frames::kHeld;
            }
            return (state & ss::kGuarding) ? Frames::kGuardStun : Frames::kHitStun;
        }
        const uint32_t action = Long(naomi, sprite + ss::kAction);
        const bool rising = action == ss::kActionRecover || (action >= ss::kActionRising && action <= ss::kActionRisen);
        if (rising || (!routine && !doing && action >= ss::kActionsReaction && action < ss::kActionsReacted)) { // (its last frame: samsptk.h)
            return (state & ss::kGuarding) ? Frames::kGuardStun : Frames::kHitStun;
        }
        if (doing == ss::kDoingOwn || (state & ss::kAttacking)) {
            return Frames::kStartup;
        }
        if (stance & ss::kStanceJump) {
            return Frames::kAir;
        }
        const bool own = (state & ss::kGuarding) || (stance & 0x400) || action < ss::kActionsFree;
        return own && (!stance || (stance & ss::kStanceFree)) ? Frames::kFree : Frames::kStartup;
    }

    // Each of a sprite's boxes there now: what it is to the game's test, and its edges, across the stage and up from the ground
    template <typename Each>
    void ForBoxes(Naomi &naomi, uint32_t sprite, Each each) {
        const int count = std::min<int>(Read<uint8_t>(naomi, sprite + ss::kBoxCount), 8);
        const uint32_t numbers = Pointer(naomi, sprite + ss::kBoxNumbers), owner = Long(naomi, sprite + ss::kOwner);
        const uint32_t list = owner < 2 ? Pointer(naomi, ss::kBoxLists + 4 * owner) : 0;
        for (int n = 0; numbers && list && n < count; n++) {
            const uint32_t box = list + 16u * Read<uint16_t>(naomi, numbers + 2 * static_cast<uint32_t>(n));
            const uint32_t kind = Long(naomi, box) >> 26;
            const uint8_t test = kind < ss::kKindsMost ? Read<uint8_t>(naomi, ss::kKinds + 2 * kind) : ss::kTestGone;
            const float way = (Long(naomi, sprite + ss::kFlags) & ss::kTurned) ? -1.0f : 1.0f;
            const float x = Read<float>(naomi, sprite + ss::kAcross), y = Read<float>(naomi, sprite + ss::kUp);
            const float one = x + way * static_cast<float>(Read<int16_t>(naomi, box + 6)), two = x + way * static_cast<float>(Read<int16_t>(naomi, box + 10));
            const float low = y + static_cast<float>(Read<int16_t>(naomi, box + 8)), high = y + static_cast<float>(Read<int16_t>(naomi, box + 12));
            each(test, std::min(one, two), std::min(low, high), std::max(one, two), std::max(low, high));
        }
    }
    bool Attacks(uint8_t test) {
        return test == ss::kTestAttack || test == ss::kTestAttackToo || test == ss::kTestAttackLight;
    }
    // Whether a sprite has a box out that hits
    bool AttackOut(Naomi &naomi, uint32_t sprite) {
        bool out = false;
        ForBoxes(naomi, sprite, [&](uint8_t test, float, float, float, float) { out = out || Attacks(test); });
        return out;
    }
    // Frame data: what both players did in the last frame
    void FramesFrame(Naomi &naomi) {
        bool busy[2], active[2], stunned[2], hit[2], frozen[2], air[2], held[2];
        for (int side = 0; side < 2; side++) {
            const training::Frames::Doing doing = Doing(naomi, side);
            held[side] = doing == training::Frames::kHeld;
            hit[side] = held[side] || doing == training::Frames::kHitStun;
            stunned[side] = training::Reeling(doing);
            frozen[side] = (Long(naomi, Player(naomi, side) + ss::kState) & ss::kStopped) != 0;
            busy[side] = doing == training::Frames::kStartup;
            active[side] = busy[side] && AttackOut(naomi, Sprite(naomi, side));
            air[side] = doing == training::Frames::kAir;
        }
        g_frames.Frame(busy, active, stunned, hit, frozen, air, held);
    }
    const char *CharacterName(uint32_t number) {
        return number < std::size(ss::kCharacterNames) ? ss::kCharacterNames[number] : "?";
    }
    // Something player 1 has thrown is out: what the game tests for hits besides the players themselves
    bool ThrownOut(Naomi &naomi) {
        const uint32_t count = std::min<uint32_t>(Long(naomi, ss::kTestedCount), ss::kTestedMost);
        for (uint32_t n = 0; n < count; n++) {
            const uint32_t sprite = Pointer(naomi, ss::kTested + 4 * n);
            if (sprite && sprite != Sprite(naomi, 0) && sprite != Sprite(naomi, 1) && Long(naomi, sprite + ss::kOwner) == 0 && AttackOut(naomi, sprite)) {
                return true;
            }
        }
        return false;
    }
    // How player 1's attack has to be guarded: the first frame of its animation, from the one on now, that says so (0: either way)
    uint16_t AttackGuard(Naomi &naomi) {
        const uint32_t sprite = Sprite(naomi, 0), now = sprite ? Pointer(naomi, sprite + ss::kFrame) : 0;
        for (uint32_t n = 0; now && n < 16; n++) {
            const uint16_t how = Read<uint16_t>(naomi, now + n * ss::kFrameSize + ss::kFrameFlags) & (ss::kFlagLow | ss::kFlagHigh);
            if (how) {
                return how;
            }
        }
        return 0;
    }

    // "Played by the game": the game's own computer player on player 2 for as long as the row says so. "CPU difficulty" holds
    // both things it plays by: the board's level, and the match it thinks it is in, from the first to the last (each put back
    // after)
    int g_ownLevel = -1;
    void ComputerFrame(Naomi &naomi, const std::vector<int> &on, bool fight) {
        static const training::Row level("dummy_cpu_level");
        const bool computer = fight && Two().Does(on) == training::kPlayedByGame && Versus(naomi);
        if (const uint32_t player = fight && Versus(naomi) ? Player(naomi, 1) : 0) {
            Write<uint32_t>(naomi, player + ss::kWorkedBy, computer ? ss::kByComputer : ss::kByPad);
        }
        const int chosen = computer ? level(on) : 0;
        if (chosen) {
            if (g_ownLevel < 0) {
                g_ownLevel = Read<uint8_t>(naomi, ss::kLevel);
            }
            const auto harder = static_cast<uint32_t>(std::min(chosen, 8) - 1);
            Write<uint8_t>(naomi, ss::kLevel, static_cast<uint8_t>(harder));
            Write<uint32_t>(naomi, Player(naomi, 1) + ss::kOpponent, harder == 7 ? ss::kOpponentLast : harder);
        } else if (g_ownLevel >= 0) {
            Write<uint8_t>(naomi, ss::kLevel, static_cast<uint8_t>(g_ownLevel));
            g_ownLevel = -1;
            if (const uint32_t player = Player(naomi, 1); player && Versus(naomi)) {
                Write<uint32_t>(naomi, player + ss::kOpponent, 0);
            }
        }
    }

    // Player 2's side in a match: the dummy's
    void DummyFrame(Naomi &naomi, const std::vector<int> &on, bool fight) {
        static const training::Row guards("dummy_guard"), button("reversal"), getsUp("dummy_recovery"), breaks("dummy_tech");
        JvsInputs &in = naomi.mie.inputs;
        training::DummyView view;
        view.frame = naomi.frame;
        view.fighting = fight;
        const uint32_t state = fight ? Long(naomi, Player(naomi, 0) + ss::kState) : 0;
        if (fight) {
            const uint32_t sprite = Sprite(naomi, 1);
            view.doing = Doing(naomi, 1);
            view.onRight = !LooksLeft(naomi, 0);
            view.x = Across(naomi, 1);
            view.oneX = Across(naomi, 0);
            view.y = Read<float>(naomi, sprite + ss::kUp);
            view.move = static_cast<int>(Long(naomi, sprite + ss::kAction));
            // (from the frame player 1's attack begins to a moment after it ends, and while something thrown is out)
            const bool attack = Doing(naomi, 0) == training::Frames::kStartup;
            g_guardFor = guards(on) && (attack || ThrownOut(naomi)) ? 6 : std::max(g_guardFor - 1, 0);
            view.attackInRange = guards(on) && g_guardFor > 0;
            // (as the attack needs, known from its animation's frames ahead; one that says nothing is guarded either way:
            // from the air standing, the others crouching)
            const uint16_t how = guards(on) && attack ? AttackGuard(naomi) : 0;
            view.guardStanding = how == ss::kFlagHigh || (!how && (state & ss::kInAir));
        }
        Two().BeforeFrame(in.player[0], in.player[1], in.coins[0], view, on);
        ComputerFrame(naomi, on, fight);
        if (!fight) {
            return;
        }
        // Knocked down: the special button, pressed afresh every four frames while it falls, until it lands
        const uint32_t dummy = Long(naomi, Player(naomi, 1) + ss::kState);
        const bool falling = (dummy & ss::kHit) && (dummy & ss::kInAir);
        if (falling && !g_wasFalling) {
            g_recovers = getsUp(on) == 1 || (getsUp(on) == 2 && Two().OneInTwo());
        }
        g_wasFalling = falling;
        if (falling && getsUp(on) && g_recovers) {
            in.player[1] = static_cast<uint16_t>((in.player[1] & 0x8000) | (naomi.frame % 4 < 2 ? ss::kE : 0));
        }
        // Player 1 reaching out to throw it: medium and strong slash together, until it is out of reach or caught
        const bool reaching = Long(naomi, Sprite(naomi, 0) + ss::kAction) == ss::kActionThrow &&
                              std::abs(Across(naomi, 0) - Across(naomi, 1)) < ss::kThrowReach;
        if (reaching && !g_wasReaching) {
            g_breaks = breaks(on) == 1 || (breaks(on) == 2 && Two().OneInTwo());
        }
        g_wasReaching = reaching;
        if (reaching && breaks(on) && g_breaks && view.doing == training::Frames::kFree) {
            in.player[1] = static_cast<uint16_t>((in.player[1] & 0x8000) | ss::kB | ss::kC);
        }
        // An answer with a button, as its stun ends
        if (const uint16_t act = g_reversal.Frame(button(on), training::Reeling(view.doing), !view.onRight, kReversalButtons)) {
            in.player[1] = static_cast<uint16_t>((in.player[1] & 0x8000) | act);
        }
    }

    // The readouts, from the state the last frame left
    void Readouts(Naomi &naomi, const std::vector<int> &on, bool fight) {
        std::vector<HudLine> lines;
        Two().Hud(lines);
        training::Column columns[2] = {{0.25f}, {0.25f}};
        if (on[kDamage] && fight) {
            for (int side = 0; side < 2; side++) {
                const training::Frames::Doing doing = Doing(naomi, side);
                const bool hit = doing == training::Frames::kHitStun || doing == training::Frames::kHeld;
                g_combos.Frame(side, static_cast<unsigned>(Health(naomi, side)), hit, g_wasHit[side]);
                g_wasHit[side] = hit;
                g_combos.Hud(side, lines, columns[side].Take(2));
            }
        } else if (!on[kDamage]) {
            g_combos.Clear();
        }
        if (on[kInputDisplay]) {
            for (int player = 0; player < 2; player++) {
                g_inputs.Push(player, naomi.mie.inputs.player[player], fight && LooksLeft(naomi, player));
                const float y = std::max(columns[player].y, 0.32f);
                columns[player].y = y;
                g_inputs.Hud(player, ss::kButtonNames, lines, y, training::Column::kStep, columns[player].Left(on[kFrameData] != 0));
            }
        } else {
            g_inputs.Clear();
        }
        if ((on[kFrameData] || on[kFrameMeter]) && fight) {
            std::vector<HudBox> meter;
            g_frames.Hud(on[kFrameData] != 0, on[kFrameMeter] != 0, lines, meter);
            SetMeterBoxes(std::move(meter));
        }
        if (!MeterBoxes().empty() && (!on[kFrameMeter] || !fight)) {
            SetMeterBoxes({});
        }
        if (on[kFrameLog] && fight) {
            for (int side = 0; side < 2; side++) {
                g_moves.Step(side, g_frames, [&](int n) {
                    training::MoveLog::Start start;
                    const uint32_t sprite = Sprite(naomi, n);
                    start.character = CharacterName(Long(naomi, sprite + ss::kCharacter));
                    start.input = training::Notation(naomi.mie.inputs.player[n], LooksLeft(naomi, n), ss::kButtonNames);
                    start.air = (Long(naomi, Player(naomi, n) + ss::kState) & ss::kInAir) != 0;
                    start.id = static_cast<uint16_t>(Long(naomi, sprite + ss::kAction));
                    return start;
                });
            }
        }
        if (!lines.empty() || !Hud().empty()) {
            SetHud(std::move(lines));
        }
    }

    // The clock, the health and the gauges: after the readouts have seen the last frame's hits
    void Refills(Naomi &naomi, const std::vector<int> &on, bool fight) {
        if (!fight) {
            return;
        }
        if (on[kInfiniteTime]) {
            // (in a training session the clock may run: from full again at its last second, so nobody loses on time)
            const uint32_t clock = Battle(naomi) + ss::kClock;
            const bool runs = on[kClockRuns] && session::On();
            if (!runs || Long(naomi, clock) <= ss::kClockSecond) {
                Write<uint32_t>(naomi, clock, (Read<uint8_t>(naomi, ss::kPlayTime) ? 90 : 60) * ss::kClockSecond);
            }
        }
        for (int side = 0; side < 2; side++) {
            const uint32_t player = Player(naomi, side);
            if (on[kInfiniteHealth]) {
                // Health full again at once, or once a side has not been hit for a moment; until then it is held above
                // what a hit takes, so that nobody is knocked out
                constexpr int kLeast = 120;
                const bool full = on[kInfiniteHealth] == training::kRefillNow || g_sinceHurt[side] >= training::kRefillAfter;
                Write<int32_t>(naomi, player + ss::kHealth, full ? ss::kFull : std::max(Health(naomi, side), kLeast));
                g_combos.Refilled(side, static_cast<unsigned>(Health(naomi, side)));
            }
            if (on[kRageRefills]) {
                // (raging, as the game has it with the gauge full: 0x8C05A284)
                const uint32_t step = Long(naomi, player + ss::kRageStep);
                if (step == ss::kRageFilling || step == ss::kRageSpent) {
                    Write<uint32_t>(naomi, player + ss::kRageStep, ss::kRageRaging);
                    Write<uint32_t>(naomi, player + ss::kRageDrain, ss::kRageDrainUsual);
                }
                if (Long(naomi, player + ss::kRageStep) == ss::kRageRaging) {
                    Write<uint32_t>(naomi, player + ss::kRage, ss::kRageMost);
                    if (Long(naomi, player + ss::kNothingness) == ss::kNothingnessSpent) {
                        Write<uint32_t>(naomi, player + ss::kNothingness, ss::kNothingnessThere);
                    }
                }
            }
            if (on[kWeaponRefills]) {
                Write<uint32_t>(naomi, player + ss::kWeapon, Long(naomi, player + ss::kWeaponMost));
            }
            g_healthBefore[side] = Health(naomi, side);
        }
    }

    // Hidden characters: Purple Nakoruru in her own square of the character select (a new board shows the one at random
    // there until she is unlocked), Demon Gaoh in the last (samsptk.h)
    bool g_hidden = false; // (the switch, for the game's own routines below)
    void PutDemon(Naomi &naomi, uint32_t character) {
        for (uint32_t player = 0; g_hidden && player < 2; player++) {
            const uint32_t choice = ss::kChoices + player * ss::kChoiceSize;
            if (Long(naomi, choice + ss::kChosenCharacter) && Long(naomi, choice + ss::kPickedAtRandom) == 1) {
                Write<uint32_t>(naomi, choice, character);
            }
        }
    }
    // (both run before the game's own code there, which goes on)
    bool AtLoadsPicture(SH4 &, void *context) {
        PutDemon(*static_cast<Naomi *>(context), ss::kDemon);
        return false;
    }
    bool AtCallsName(SH4 &, void *context) {
        PutDemon(*static_cast<Naomi *>(context), ss::kGaoh);
        return false;
    }
    // The Stage row: in a training session the game's pick of a stage is the one chosen
    int g_stage = 0;
    bool AtPicksStage(SH4 &cpu, void *) {
        const int stage = session::Viewer() ? ss::g_viewerStage : g_stage; // (the model viewer's: src/model.cpp)
        if (!stage) {
            return false;
        }
        cpu.R[0] = static_cast<uint32_t>(stage - 1);
        cpu.PC = cpu.PR;
        return true;
    }
    void OnBoard(Naomi &naomi) {
        naomi.cpu.SetNativeCall(ss::kPicksStage, AtPicksStage, nullptr);
        naomi.cpu.SetNativeCall(ss::kLoadsPicture, AtLoadsPicture, &naomi);
        naomi.cpu.SetNativeCall(ss::kCallsName, AtCallsName, &naomi);
    }
    void HiddenFrame(Naomi &naomi) {
        const uint32_t screen = Screen(naomi);
        if (screen == ss::kScreenSelect && Long(naomi, ss::kList) == ss::kListFirst) {
            Write<uint32_t>(naomi, ss::kList + 4 * ss::kPurpleSquare, ss::kPurple);
            Write<uint32_t>(naomi, ss::kList + 4 * ss::kDemonSquare, ss::kDemon);
            for (uint32_t player = 0; player < 2; player++) {
                const uint32_t squares = ss::kSquares + player * ss::kSquaresSize;
                if (Long(naomi, squares + 4) == 1) { // (this player's are there)
                    Write<uint32_t>(naomi, squares + 4 * ss::kPurpleSquare, ss::kPurpleSquare);
                }
            }
        }
        if (screen == ss::kScreenSelect || screen == ss::kScreenSpirits) {
            PutDemon(naomi, ss::kDemon);
        }
    }

    // The Board page: each setting as the board has it (the first choice) or as chosen, held in the game's copy while it
    // runs (samsptk.h); the board's saved settings and what its test menu shows are not changed, and the board's own is put
    // back when "As the board is set" is chosen again
    struct BoardSetting {
        Feature row;
        uint32_t at;
        bool turned; // (On, Off: 1 and 0 to the game, not 0 and 1)
    };
    constexpr BoardSetting kBoardSettings[] = {
        {kBoardLanguage, ss::kSetLanguage, false},   {kBoardVoice, ss::kSetVoice, false},
        {kBoardPlayTime, ss::kPlayTime, false},      {kBoardCpuRounds, ss::kSetCpuRounds, false},
        {kBoardRounds, ss::kSetRounds, false},       {kBoardVersusLimit, ss::kSetVersusLimit, false},
        {kBoardOneCoin, ss::kSetOneCoin, true},      {kBoardContinue, ss::kSetContinue, false},
        {kBoardLevel, ss::kLevel, false},
    };
    std::array<int, std::size(kBoardSettings)> g_own = [] {
        std::array<int, std::size(kBoardSettings)> own;
        own.fill(-1);
        return own;
    }();
    void BoardFrame(Naomi &naomi, const std::vector<int> &on) {
        if (!Read<uint8_t>(naomi, ss::kSetRounds)) {
            return; // (the game has not read them yet: never 0 after)
        }
        for (size_t n = 0; n < std::size(kBoardSettings); n++) {
            const BoardSetting &setting = kBoardSettings[n];
            const int choice = on[setting.row];
            if (setting.at == ss::kLevel && g_ownLevel >= 0) {
                continue; // (the dummy's computer has its own)
            }
            if (choice > 0) {
                if (g_own[n] < 0) {
                    g_own[n] = Read<uint8_t>(naomi, setting.at);
                }
                const int value = setting.turned ? (choice == 1 ? 1 : 0) : setting.at == ss::kSetRounds ? choice : choice - 1;
                Write<uint8_t>(naomi, setting.at, static_cast<uint8_t>(value));
            } else if (g_own[n] >= 0) {
                Write<uint8_t>(naomi, setting.at, static_cast<uint8_t>(g_own[n]));
                g_own[n] = -1;
            }
        }
    }

    // The hit boxes, with the picture they belong to (runtime/shown_boxes.h)
    void AfterFrame(Naomi &naomi, const std::vector<int> &on) {
        static const training::Row boxesOn("boxes");
        static ShownBoxes picture(1);
        std::vector<HudBox> boxes;
        if (boxesOn(on) && Battle(naomi) && Sprite(naomi, 0)) {
            // (in the wide picture the stage is moved over at its ends, and the boxes with it: video_wide_view)
            const float over = naomi.nativeVideo.wideOptions.on ? naomi.nativeVideo.wideRules.Slide(naomi.cpu) : 0.0f;
            const float across = Read<float>(naomi, ss::kCameraAcross), up = Read<float>(naomi, ss::kCameraUp), far = Read<float>(naomi, ss::kCameraFar),
                        flat = Read<float>(naomi, ss::kCameraFlat), foot = -Read<float>(naomi, ss::kCameraFoot);
            const uint32_t count = std::min<uint32_t>(Long(naomi, ss::kTestedCount), ss::kTestedMost);
            for (uint32_t n = 0; n < count; n++) {
                const uint32_t sprite = Pointer(naomi, ss::kTested + 4 * n);
                if (!sprite) {
                    continue;
                }
                const bool fighter = sprite == Sprite(naomi, 0) || sprite == Sprite(naomi, 1);
                const float away = Read<float>(naomi, sprite + ss::kFar) - far;
                const float size = away != 0.0f ? (flat - far) / away : 1.0f;
                ForBoxes(naomi, sprite, [&](uint8_t test, float x0, float y0, float x1, float y1) {
                    const bool attack = Attacks(test);
                    const unsigned kind = attack ? (fighter ? training::kBoxAttack : training::kBoxShot)
                                          : test == ss::kTestBody && fighter ? training::kBoxHurt
                                          : test == ss::kTestApart && fighter ? training::kBoxPush
                                          : test == ss::kTestThrow ? training::kBoxThrow : 0;
                    if (!kind) {
                        return;
                    }
                    const auto column = [&](float x) { return (2 * ((x - across) * size + 160) + over) / 640.0f; };
                    const auto row = [&](float y) { return (480 - 2 * ((y + 12 - up) * size + foot)) / 480.0f; };
                    HudBox box{column(x0), row(y1), column(x1), row(y0)};
                    if (training::StyleBox(on, kind, box)) {
                        boxes.push_back(box);
                    }
                });
            }
        }
        picture.Frame(naomi, std::move(boxes));
    }

    void BeforeFrame(Naomi &naomi, const std::vector<int> &on) {
        static training::Carried<training::Frames, std::array<int, std::size(kBoardSettings)>, training::Combos, training::Reversal, training::InputHistory, std::array<int, 2>, std::array<int, 2>, std::array<bool, 2>, int, int, bool, bool, bool, bool> carried;
        carried.Frame(naomi.frame, g_frames, g_own, g_combos, g_reversal, g_inputs, g_healthBefore, g_sinceHurt, g_wasHit, g_guardFor, g_ownLevel, g_wasFalling, g_recovers, g_wasReaching, g_breaks);
        const bool fight = Fighting(naomi);
        if (training::RoundAgain()) {
            g_combos.Clear();
            g_reversal.Clear();
            g_frames.Clear();
            g_guardFor = 0;
            Two().Afresh();
        }
        for (int side = 0; side < 2; side++) {
            const bool dropped = Health(naomi, side) < g_healthBefore[side];
            g_sinceHurt[side] = dropped ? 0 : std::min(g_sinceHurt[side] + 1, training::kRefillAfter);
        }
        if (fight) {
            FramesFrame(naomi);
        }
        DummyFrame(naomi, on, fight);
        Readouts(naomi, on, fight);
        Refills(naomi, on, fight);

        // Free play: a coin dropped in the first chute whenever the credits fall under three, through the board's coin
        // switch, so the game counts it as its own. The first takes the attract show to the title. Not before the first
        // screen is up. A training session's way there needs them too
        const uint32_t screen = Screen(naomi);
        if ((on[kFreePlay] || session::Driving()) && screen && Read<uint16_t>(naomi, ss::kCredits) < 3 && naomi.awIo.coinFrames[0] == 0) {
            naomi.mie.inputs.coins[0]++;
        }
        // Straight to the title: the warning at its last frame, once a credit is in if one is on its way (with none, the
        // logos and the opening come after it, as on the board)
        if (on[kStraightToTitle] && screen == ss::kScreenWarning && Long(naomi, ss::kWarningCount) < ss::kWarningLast - 1 &&
            (Read<uint16_t>(naomi, ss::kCredits) || !(on[kFreePlay] || session::Driving()))) {
            Write<uint32_t>(naomi, ss::kWarningCount, ss::kWarningLast - 1);
        }
        static const training::Row stage(session::kStage);
        g_stage = session::On() ? std::clamp(stage(on), 0, static_cast<int>(std::size(ss::kStageNames))) : 0;
        g_hidden = on[kHidden] != 0;
        if (g_hidden) {
            HiddenFrame(naomi);
        }
        BoardFrame(naomi, on);
        // A training session: no hurry on the choice screens (one player chooses for both sides)
        if (session::On() && (screen == ss::kScreenSelect || screen == ss::kScreenSpirits) && Long(naomi, ss::kSelectCount) > ss::kSelectHeld) {
            Write<uint32_t>(naomi, ss::kSelectCount, ss::kSelectHeld);
        }
    }

    // Training sessions (runtime/session.h): the choice screens are the character select and the spirit select; on each,
    // player 1 chooses for itself and then for player 2, who is asked about the items too
    uint8_t PlayersIn(Naomi &naomi) {
        const uint32_t mode = Long(naomi, ss::kGameMode);
        return mode <= ss::kModeVersus ? static_cast<uint8_t>(mode) : 0;
    }
    bool Choosing(Naomi &naomi) {
        return Screen(naomi) == ss::kScreenSelect;
    }
    bool Selecting(Naomi &naomi) {
        return Screen(naomi) == ss::kScreenSelect || Screen(naomi) == ss::kScreenSpirits;
    }
    bool Chosen(Naomi &naomi, int player) {
        const auto n = static_cast<uint32_t>(player);
        if (Screen(naomi) == ss::kScreenSelect) {
            return Long(naomi, ss::kChoices + n * ss::kChoiceSize + ss::kChosenCharacter) != 0;
        }
        return Long(naomi, ss::kSpiritStep + 4 * n) >= ss::kSpiritDone;
    }
    // Start over's places: in the middle as a round begins, or in a corner a step apart
    void Place(Naomi &naomi, int where, bool swapped) {
        const uint32_t battle = Battle(naomi);
        if (!battle) {
            return;
        }
        constexpr float kApart = 60.0f;
        const float view = where == 1 ? ss::kViewFirst : where == 2 ? ss::kViewLast : ss::kViewStart;
        const float left = where == 1 ? view + ss::kLimitInside : where == 2 ? view + ss::kViewWidth - ss::kLimitInside - kApart : ss::kStartLeft;
        const float right = where ? left + kApart : ss::kStartRight;
        for (const uint32_t middle : ss::kViewMiddles) {
            Write<float>(naomi, battle + middle, view + ss::kViewWidth / 2);
        }
        Write<int32_t>(naomi, battle + ss::kViewLeft, static_cast<int32_t>(view));
        Write<int32_t>(naomi, battle + ss::kViewRight, static_cast<int32_t>(view + ss::kViewWidth));
        for (int side = 0; side < 2; side++) {
            if (const uint32_t sprite = Sprite(naomi, side)) {
                Write<float>(naomi, sprite + ss::kAcross, (side == 0) != swapped ? left : right);
            }
        }
    }
    const session::Description &Session() {
        static const session::Description d = [] {
            session::Description s;
            s.playersInNow = PlayersIn;
            s.choosing = Choosing;
            s.selecting = Selecting;
            s.chosen = Chosen;
            s.fighting = Fighting;
            s.place = Place;
            s.stage = ss::kStage;
            s.stageNames.assign(std::begin(ss::kStageNames), std::end(ss::kStageNames));
            s.alwaysOn = {"infinite_health", "infinite_time"};
            return s;
        }();
        return d;
    }

    // Online sets: a match's result, from the rounds each side has won
    int MatchResult(Naomi &naomi) {
        const uint32_t battle = Battle(naomi);
        if (!battle) {
            return -1;
        }
        bool won[2];
        for (uint32_t side = 0; side < 2; side++) {
            const uint32_t record = battle + ss::kSides + side * ss::kSideSize;
            const uint32_t needed = Long(naomi, record + ss::kRoundsNeeded);
            won[side] = needed && Long(naomi, record + ss::kRoundsWon) >= needed;
        }
        return won[0] && won[1] ? 3 : won[0] ? 1 : won[1] ? 2 : 0;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        Game g;
        g.features = {
            {"free_play", "Game", "Free play",
             "No coins needed: just press Start. Skips the attract show.",
             recomp::kFeatureEnhanced, {}},
            {"straight_to_title", "Game", "Straight to the title",
             "Skips the ten-second warning at start-up.",
             recomp::kFeatureEnhanced, {}},
            {"infinite_time", session::kPage, "Infinite time",
             "The round's clock stays at 60. (Always so in a training session, unless \"Clock runs\".)", 0, {}},
            {"training_clock", session::kPage, "Clock runs",
             "In training, the clock counts down, then refills before time runs out.",
             0, {}},
            {"damage", session::kPage, "Combo readout",
             "The combo's hits and damage, and the session's best. A full bar is 200.",
             0, {}},
            {"input_display", session::kPage, "Input display",
             "What each player presses, and for how long. Directions are numbers. A, B, C slashes, D kick, E special.",
             0, {}},
            {"infinite_health", session::kPage, "Health refills", training::kRefillWords, 0, training::kRefillChoices},
            {"infinite_meter", session::kPage, "Rage refills",
             "Both players' rage gauge stays full.", 0, {}},
            {"weapon_refill", session::kPage, "Weapon gauge refills",
             "Both players' weapon gauge (under the health) kept full, for slashes at full strength.", 0, {}},
            {"frame_data", session::kPage, "Frame data",
             "A move's startup, active and recovery frames, and who acts first after a hit or guard.",
             0, {}},
            {"frame_log", session::kPage, "Frame data log",
             "Writes every move's frame data to frame_data.csv, beside the settings file.",
             0, {}},
            {"frame_meter", session::kPage, "Frame meter",
             "One cell a frame. Green: startup. Red: active. Blue: recovery. Yellow: hit. Light blue: guarded. Grey: in the air.",
             0, {}},
            {"hidden_characters", "Cheats", "Hidden characters",
             "Purple Nakoruru and Demon Gaoh, in the last squares of the next character select.",
             0, {}},
            {"board_language", "Board", "Language",
             "The language of the board's own screens and the words between matches. Default: Japanese.",
             0, {"As the board is set", "Japanese", "English"}},
            {"board_voice", "Board", "Voice", "VOICE in the game's test menu. Default: Japan.", 0, {"As the board is set", "Japan", "English"}},
            {"board_level", "Board", "Level", "LEVEL: how well the computer plays, from 0 (easiest) to 7. Default: 4.", 0,
             {"As the board is set", "0", "1", "2", "3", "4", "5", "6", "7"}},
            {"board_play_time", "Board", "Play time", "PLAY TIME: the seconds of a round. Default: 60.", 0, {"As the board is set", "60", "90"}},
            {"board_cpu_rounds", "Board", "Rounds against the computer",
             "Rounds you need to win, then rounds the computer needs. Default: 2:2.", 0,
             {"As the board is set", "2:2", "2:3", "2:4", "2:5", "3:3", "3:4", "3:5", "4:4", "4:5", "5:5", "1:1", "1:2", "1:3", "1:4", "1:5"}},
            {"board_rounds", "Board", "Rounds between players", "VS PLAY: how many rounds win a match between two players. Default: 2.", 0,
             {"As the board is set", "1", "2", "3", "4", "5"}},
            {"board_versus_limit", "Board", "Versus limit",
             "Your game against challengers ends after this many wins in a row. Default: no limit.", 0,
             {"As the board is set", "No limit", "5 wins", "10 wins", "15 wins", "20 wins"}},
            {"board_one_coin", "Board", "One coin versus", "1COIN VERSUS: a match between two players takes one credit, not one each. Default: off.", 0,
             {"As the board is set", "On", "Off"}},
            {"board_continue", "Board", "Continue", "CONTINUE: whether a game can be continued with another credit. Default: on.", 0,
             {"As the board is set", "On", "Off"}},
        };
        training::AddDummyRows(g.features, Two().Options());
        training::AddBoxRows(g.features, training::kBoxHurt | training::kBoxAttack | training::kBoxShot | training::kBoxPush | training::kBoxThrow,
                             "Where players can be hit, where attacks and projectiles land, where throws catch, and the bodies that keep them apart.");
        g.beforeFrame = BeforeFrame;
        g.pictureWaits = g.listsWait = true;
        g.afterFrame = AfterFrame;
        g.onBoard = OnBoard;
        g.session = &Session();
        g.model = &ss::Viewer();
        g.matchResult = MatchResult;
        g.versus = Versus;
        // (a replay's side the computer plays, taken over: its controls the player's, runtime/game.h)
        g.person = [](Naomi &naomi, int side) {
            const uint32_t player = Player(naomi, side);
            if (player) {
                Write<uint32_t>(naomi, player + ss::kWorkedBy, ss::kByPad);
            }
            return player != 0;
        };
        return g;
    }();
    return game;
}

} // namespace naomicomp
