// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Power Stone 2: the game's features (games/pstone2/PROGRESS.md), from what pstone2.h knows of its RAM: free play; a
// training session (both players in, everyone's health kept, the game's two computer fighters standing still) with
// player 2 as the dummy (runtime/dummy.h), an input display and a damage readout; the board's difficulty and damage;
// Pride and Mel. Its battles are four fighters at once (the two players and two of the game's computer players), as on
// the board: the session keeps the four, the other two out of the fight.
#include "pstone2.h"

#include "../../../machine/naomi.h"
#include "../../../runtime/dummy.h"
#include "../../../runtime/game.h"
#include "../../../runtime/session.h"
#include "../../../runtime/shown_boxes.h"
#include "../../../runtime/training.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <utility>
#include <vector>

namespace naomicomp {

namespace {
    namespace ps = pstone2;

    // (the features written here; the dummy's rows follow them, found by name)
    enum Feature { kFreePlay, kOthersStill, kInfiniteHealth, kDamage, kInputDisplay, kFrameData, kFrameMeter, kHiddenCharacters, kBoardDifficulty, kBoardDamage };

    training::InputHistory g_inputs;
    training::Combos g_combos;
    training::Frames g_frames;
    std::array<int, ps::kFighterCount> g_sinceHurt{}; // (Health refills: frames since each fighter last lost health)
    std::array<float, ps::kFighterCount> g_health{};  //   and its health the frame before
    std::array<int, 2> g_sinceHit{};                   // (the damage readout: frames since each player was last hit)
    std::array<unsigned, 2> g_shown{};                 //   and its health the frame before
    bool g_computerGiven = false; // ("Played by the game" gave player 2's fighter to the computer: given back when it is chosen no more)
    bool g_othersHeld = false;    // (the computer's two fighters were taken from it: given back when the row is turned off)
    bool g_battleFought = false;  // (whether the current battle has begun: stays on across stage transitions until it ends)
    // (a board setting or a cheat's byte written over: the game's own, put back when "As the board is set" or off is chosen
    // again; -1 none kept)
    std::array<int, 3> g_own = {-1, -1, -1};

    training::DummyOptions Options() {
        training::DummyOptions o;
        o.stuns = false; // (no dizzies: knocked down, a fighter gets up by itself)
        // (no guarding and no crouching: the game has neither, and nothing here tells the dummy an attack is coming. A
        // Crouches set before, or by the other side online, stands)
        o.guards = false;
        o.wayNames = {{training::kCrouches, nullptr}};
        // (a button jumps, up only walks: pressed again once it has landed)
        o.jumpHeld = [](int since, bool) -> uint16_t { return since >= ps::kJumpAgain ? ps::kJumpButton : 0; };
        return o;
    }
    training::Dummy &Two() {
        static training::Dummy dummy(Options());
        return dummy;
    }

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
    uint8_t Byte(Naomi &naomi, uint32_t address) {
        return Read<uint8_t>(naomi, address);
    }
    float Health(Naomi &naomi, int n) {
        return Read<float>(naomi, ps::Fighter(n) + ps::kHealth);
    }

    // A battle is on, with a player in it (the attract loop's has nobody in), its fighters in place
    bool InBattle(Naomi &naomi) {
        return Byte(naomi, ps::kPlayersIn) != 0 && Byte(naomi, ps::kInBattle) != 0 && Byte(naomi, ps::kChoosing) == 0 &&
               Read<uint32_t>(naomi, ps::Fighter(0) + ps::kSlot) == 1;
    }
    // Whose a thing in the hit lists is: the fighter's number, -1 none's
    int FighterOf(uint32_t thing) {
        for (int n = 0; n < ps::kFighterCount; n++) {
            if (thing == ps::Fighter(n) + ps::kFighterThing) {
                return n;
            }
        }
        return -1;
    }
    bool AnyBody(Naomi &naomi) {
        for (uint32_t part = 0; part < ps::kListParts; part++) {
            const uint32_t count = std::min(Read<uint32_t>(naomi, ps::kBodiesCount + 4 * part), ps::kListRoom);
            for (uint32_t n = 0; n < count; n++) {
                if (FighterOf(Read<uint32_t>(naomi, ps::kBodiesList + (part * ps::kListRoom + n) * ps::kListEntry)) >= 0) {
                    return true;
                }
            }
        }
        return false;
    }
    // ... and being fought: from the first frame the fighters enter the hit list (not the stage's opening shots) until
    // the battle ends (at most one fighter left standing, or the battle leaves). Stays on across stage transitions
    // (such as the airship's skydiving) when kBodiesList briefly empties
    bool Fighting(Naomi &naomi) {
        if (!InBattle(naomi)) {
            g_battleFought = false;
            return false;
        }
        int alive = 0;
        for (int n = 0; n < ps::kFighterCount; n++) {
            if (Health(naomi, n) > 0.0f) {
                alive++;
            }
        }
        if (alive <= 1) {
            g_battleFought = false;
            return false;
        }
        if (!g_battleFought && AnyBody(naomi)) {
            g_battleFought = true;
        }
        return g_battleFought;
    }

    // A setting's bytes held at a value (-1: the game's own again, kept in g_own[n] while it is written over)
    void Setting(Naomi &naomi, int n, const uint32_t (&at)[2], int value) {
        if (value >= 0) {
            if (g_own[n] < 0) {
                g_own[n] = Byte(naomi, at[0]);
            }
            for (const uint32_t address : at) {
                Write<uint8_t>(naomi, address, static_cast<uint8_t>(value));
            }
        } else if (g_own[n] >= 0) {
            for (const uint32_t address : at) {
                Write<uint8_t>(naomi, address, static_cast<uint8_t>(g_own[n]));
            }
            g_own[n] = -1;
        }
    }

    // Player 2's side in a battle: the computer's or the dummy's; and the computer's own two, playing or standing still
    void DummyFrame(Naomi &naomi, const std::vector<int> &on, bool fight) {
        static const training::Row computerLevel("dummy_cpu_level");
        const bool battle = InBattle(naomi);
        const bool computer = Two().Does(on) == training::kPlayedByGame;
        const uint32_t two = ps::Fighter(1) + ps::kComputer;
        if (computer && battle) {
            if (!Byte(naomi, two)) {
                Write<uint8_t>(naomi, two, 1);
                g_computerGiven = true;
            }
        } else if (g_computerGiven && !computer) {
            if (battle) {
                Write<uint8_t>(naomi, two, 0);
            }
            g_computerGiven = false;
        }
        // (the computer's level: the board's difficulty while it plays player 2)
        const int level = computer && computerLevel(on) > 0 ? std::min(computerLevel(on), 8) - 1 : on[kBoardDifficulty] - 1;
        Setting(naomi, 0, ps::kSetDifficulty, level);
        if (battle && (on[kOthersStill] || g_othersHeld)) {
            for (int n = 2; n < ps::kFighterCount; n++) {
                Write<uint8_t>(naomi, ps::Fighter(n) + ps::kComputer, on[kOthersStill] ? 0 : 1);
            }
            g_othersHeld = on[kOthersStill] != 0;
        }
        JvsInputs &in = naomi.mie.inputs;
        training::DummyView view;
        view.frame = naomi.frame;
        view.fighting = fight;
        // (a 3D arena: the stick goes the same ways for both, so what is recorded is played as it was held)
        view.onRight = true;
        view.x = Read<float>(naomi, ps::Fighter(1) + ps::kPlace);
        view.y = Read<float>(naomi, ps::Fighter(1) + ps::kPlace + 4);
        view.oneX = Read<float>(naomi, ps::Fighter(0) + ps::kPlace);
        Two().BeforeFrame(in.player[0], in.player[1], in.coins[0], view, on);
    }

    // Frame data: a move from the frame its attack begins until the fighter can act (pstone2.h kDoing), its attack out while
    // the state says it is in the hit list, and reeling from a hit (there is no guarding)
    void CountFrames(Naomi &naomi) {
        bool busy[2] = {}, active[2] = {}, stunned[2] = {}, hit[2] = {};
        for (int side = 0; side < 2; side++) {
            const uint32_t at = ps::Fighter(side);
            hit[side] = stunned[side] = Byte(naomi, at + ps::kReeling) != 0;
            busy[side] = !stunned[side] && Byte(naomi, at + ps::kDoing) == ps::kDoingAttack;
            active[side] = busy[side] && Byte(naomi, at + ps::kMoveState) > ps::kMoveStateIdle;
        }
        g_frames.Frame(busy, active, stunned, hit);
    }

    // The readouts, from the state the last frame left
    void Readouts(Naomi &naomi, const std::vector<int> &on, bool fight) {
        std::vector<HudLine> lines;
        Two().Hud(lines);
        training::Column columns[2] = {{0.24f}, {0.24f}};
        if (on[kDamage] && fight) {
            for (int side = 0; side < 2; side++) {
                // (no state of being hit is known: a fall in health is a hit, and hits less than kComboGap frames apart
                // one combo)
                const unsigned health = static_cast<unsigned>(std::lround(std::max(Health(naomi, side), 0.0f)));
                const bool fell = g_shown[side] > health;
                g_shown[side] = health;
                const bool wasHit = g_sinceHit[side] < ps::kComboGap;
                g_combos.Frame(side, health, fell, wasHit);
                g_sinceHit[side] = fell ? 0 : std::min(g_sinceHit[side] + 1, ps::kComboGap);
                g_combos.Hud(side, lines, columns[side].Take(2));
            }
        } else if (!on[kDamage]) {
            g_combos.Clear();
        }
        if (on[kInputDisplay]) {
            for (int player = 0; player < 2; player++) {
                g_inputs.Push(player, naomi.mie.inputs.player[player], false);
                const float y = std::max(columns[player].y, 0.32f);
                columns[player].y = y;
                g_inputs.Hud(player, ps::kButtonNames, lines, y, training::Column::kStep, columns[player].Left(on[kFrameData] && fight));
            }
        } else {
            g_inputs.Clear();
        }
        if (fight && (on[kFrameData] || on[kFrameMeter])) {
            std::vector<HudBox> meter;
            g_frames.Hud(on[kFrameData] != 0, on[kFrameMeter] != 0, lines, meter);
            SetMeterBoxes(std::move(meter));
        }
        if (!MeterBoxes().empty() && (!on[kFrameMeter] || !fight)) {
            SetMeterBoxes({});
        }
        if (!lines.empty() || !Hud().empty()) {
            SetHud(std::move(lines));
        }
    }

    // The clock and the health: after the readouts have seen the last frame's hits
    void Refills(Naomi &naomi, const std::vector<int> &on) {
        const bool battle = InBattle(naomi);
        if (!on[kInfiniteHealth] || !battle) {
            g_health.fill(0);
            return;
        }
        // Everyone's health full again at once, or once they have not lost any for a moment; until then held above what one
        // attack takes, so that nobody is knocked out (a battle ends when two are left)
        for (int n = 0; n < ps::kFighterCount; n++) {
            float health = Health(naomi, n);
            g_sinceHurt[n] = health < g_health[n] ? 0 : std::min(g_sinceHurt[n] + 1, training::kRefillAfter);
            const bool full = on[kInfiniteHealth] == training::kRefillNow || g_sinceHurt[n] >= training::kRefillAfter;
            health = full ? ps::kHealthFull : std::max(health, ps::kHealthLeast);
            Write<float>(naomi, ps::Fighter(n) + ps::kHealth, health);
            g_health[n] = health;
            if (n < 2) {
                g_shown[n] = static_cast<unsigned>(std::lround(health));
                g_combos.Refilled(n, g_shown[n]);
            }
        }
    }

    void BeforeFrame(Naomi &naomi, const std::vector<int> &on) {
        FreshControls(naomi, on);
        static training::Carried<training::Frames, training::Combos, std::array<int, ps::kFighterCount>, std::array<float, ps::kFighterCount>, std::array<int, 2>,
                           std::array<unsigned, 2>, bool, bool, bool, std::array<int, 3>> carried;
        carried.Frame(naomi.frame, g_frames, g_combos, g_sinceHurt, g_health, g_sinceHit, g_shown, g_computerGiven, g_othersHeld, g_battleFought, g_own);
        const bool fight = Fighting(naomi);
        if (fight) {
            CountFrames(naomi);
        } else {
            g_frames.Clear();
        }
        if (training::RoundAgain()) {
            g_frames.Clear();
            g_combos.Clear();
            Two().Afresh();
        }
        DummyFrame(naomi, on, fight);
        Setting(naomi, 1, ps::kSetDamage, on[kBoardDamage] - 1);
        Setting(naomi, 2, ps::kSetHidden, on[kHiddenCharacters] ? ps::kHiddenBoth : -1);
        Readouts(naomi, on, fight);
        Refills(naomi, on);
        if (on[kFreePlay] && Read<uint32_t>(naomi, ps::kCredits) < 2) {
            // Free play: the credits kept up (two players can join)
            Write<uint32_t>(naomi, ps::kCredits, 9);
        }
    }

    // What the game tests for a hit this step (pstone2.h kHitsList), as the camera sees it: a ball is a circle, a box and a
    // cylinder their edges
    void AddBoxes(Naomi &naomi, const std::vector<int> &on, std::vector<HudBox> &boxes) {
        const float far = Read<float>(naomi, ps::kPictureAway);
        if (!(far > 50 && far < 10000)) {
            return;
        }
        float m[16];
        for (uint32_t k = 0; k < 16; k++) {
            m[k] = Read<float>(naomi, ps::kCameraView + 4 * k);
        }
        struct Point {
            float x = 0, y = 0, away = 0; // (parts of the picture; how far in front of the camera)
        };
        const auto seen = [&](float x, float y, float z) {
            Point p;
            p.away = -(x * m[2] + y * m[6] + z * m[10] + m[14]);
            p.x = 0.5f + far * (x * m[0] + y * m[4] + z * m[8] + m[12]) / p.away / 640;
            p.y = 0.5f - far * (x * m[1] + y * m[5] + z * m[9] + m[13]) / p.away / 480;
            return p;
        };
        const auto put = [&](uint32_t volume, unsigned kind) {
            HudBox box;
            if (!training::StyleBox(on, kind, box)) {
                return;
            }
            const auto line = [&](const Point &a, const Point &b) {
                if (a.away > 1 && b.away > 1 && std::isfinite(a.x + a.y + b.x + b.y)) {
                    box.line = true;
                    box.left = a.x, box.top = a.y, box.right = b.x, box.bottom = b.y;
                    boxes.push_back(box);
                }
            };
            float at[3], size[3];
            for (uint32_t k = 0; k < 3; k++) {
                at[k] = Read<float>(naomi, volume + ps::kVolumeMiddle + 4 * k);
                size[k] = Read<float>(naomi, volume + ps::kVolumeSizes + 4 * k);
            }
            switch (Byte(naomi, volume + ps::kVolumeShape)) {
            case ps::kShapeBall: {
                const Point p = seen(at[0], at[1], at[2]);
                if (p.away > 1 && size[0] > 0 && std::isfinite(p.x + p.y)) {
                    const float across = far * size[0] / p.away / 640, up = far * size[0] / p.away / 480;
                    box.round = true;
                    box.left = p.x - across, box.right = p.x + across, box.top = p.y - up, box.bottom = p.y + up;
                    boxes.push_back(box);
                }
                break;
            }
            case ps::kShapeBox: {
                if (std::max({size[0], size[1], size[2]}) > ps::kArenaWide) {
                    break;
                }
                Point corners[8];
                for (int n = 0; n < 8; n++) {
                    corners[n] = seen(at[0] + (n & 1 ? size[0] : -size[0]), at[1] + (n & 2 ? size[1] : -size[1]), at[2] + (n & 4 ? size[2] : -size[2]));
                }
                for (int n = 0; n < 8; n++) {
                    for (const int side : {1, 2, 4}) {
                        if (!(n & side)) {
                            line(corners[n], corners[n | side]);
                        }
                    }
                }
                break;
            }
            case ps::kShapeCylinder: {
                constexpr int kSides = 16;
                Point top[kSides], bottom[kSides];
                int left = 0, right = 0;
                for (int n = 0; n < kSides; n++) {
                    const float turn = 6.2831853f * static_cast<float>(n) / kSides;
                    const float x = at[0] + size[0] * std::cos(turn), z = at[2] + size[0] * std::sin(turn);
                    top[n] = seen(x, at[1] + size[1], z), bottom[n] = seen(x, at[1] - size[1], z);
                    left = bottom[n].x < bottom[left].x ? n : left, right = bottom[n].x > bottom[right].x ? n : right;
                }
                for (int n = 0; n < kSides; n++) {
                    line(top[n], top[(n + 1) % kSides]), line(bottom[n], bottom[(n + 1) % kSides]);
                }
                line(top[left], bottom[left]), line(top[right], bottom[right]);
                break;
            }
            default:
                break;
            }
        };
        const auto inRam = [](uint32_t address) { return (address >> 24) == 0x0C; };
        std::vector<uint32_t> done; // (a thing over two parts of the arena is in both lists)
        const auto each = [&](uint32_t list, uint32_t counts, const auto &act) {
            for (uint32_t part = 0; part < ps::kListParts; part++) {
                const uint32_t count = std::min(Read<uint32_t>(naomi, counts + 4 * part), ps::kListRoom);
                for (uint32_t n = 0; n < count; n++) {
                    const uint32_t entry = list + (part * ps::kListRoom + n) * ps::kListEntry;
                    const uint32_t thing = Read<uint32_t>(naomi, entry), volume = Read<uint32_t>(naomi, entry + 4);
                    if (inRam(thing) && inRam(volume) && std::find(done.begin(), done.end(), volume) == done.end()) {
                        done.push_back(volume);
                        act(thing, volume);
                    }
                }
            }
        };
        // (the fighters; the crates, barrels and the like that can be hit too are left out)
        each(ps::kBodiesList, ps::kBodiesCount, [&](uint32_t thing, uint32_t volume) {
            if (FighterOf(thing) >= 0 && Read<uint16_t>(naomi, thing + ps::kBodyTouchedBy)) {
                put(volume, training::kBoxHurt);
            }
        });
        each(ps::kHitsList, ps::kHitsCount, [&](uint32_t thing, uint32_t volume) {
            put(volume, FighterOf(thing) >= 0 ? training::kBoxAttack : training::kBoxShot);
        });
    }

    void AfterFrame(Naomi &naomi, const std::vector<int> &on) {
        // The boxes of the step the picture on the screen shows
        static const training::Row shown("boxes");
        static ShownBoxes picture(2); // (1 ran two pixels ahead of a running fighter's shadow)
        if (!shown(on)) {
            picture.Clear();
            return;
        }
        std::vector<HudBox> boxes;
        if (Fighting(naomi)) {
            AddBoxes(naomi, on, boxes);
        }
        picture.Frame(naomi, std::move(boxes));
    }

    // Training sessions (runtime/session.h): the player select, each player's bit in kChoosing until it has chosen
    bool Selecting(Naomi &naomi) {
        return Byte(naomi, ps::kChoosing) != 0 && Byte(naomi, ps::kInBattle) == 0;
    }
    bool Choosing(Naomi &naomi) {
        return Selecting(naomi) && Byte(naomi, ps::kPlayersIn) == 3 && Byte(naomi, ps::kChoosing) == 3;
    }
    bool Chosen(Naomi &naomi, int player) {
        return !((Byte(naomi, ps::kChoosing) >> player) & 1);
    }
    const session::Description &Session() {
        static const session::Description d = [] {
            session::Description s;
            s.credits = ps::kCredits;
            s.playersIn = ps::kPlayersIn;
            s.choosing = Choosing;
            s.selecting = Selecting;
            s.chosen = Chosen;
            s.fighting = Fighting;
            s.corners = false;
            s.alwaysOn = {"infinite_health", "others_still"};
            return s;
        }();
        return d;
    }
} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        Game g;
        g.features = {
            {"free_play", "Game", "Free play", "Start with no coins: the credits stay topped up.", recomp::kFeatureEnhanced, {}},
            {"others_still", session::kPage, "Computer's fighters stand still",
             "The computer's two fighters don't fight. You can still hit them.",
             0, {}},
            {"infinite_health", session::kPage, "Health refills",
             "Everyone's health comes back after a moment without being hit, or at once.",
             0, training::kRefillChoices},
            {"damage", session::kPage, "Damage readout",
             "The last hit's damage, the total of quick hits, and the battle's best. A full bar is 1000.",
             0, {}},
            {"input_display", session::kPage, "Input display",
             "What each player presses, and for how long. Directions are numbers: 8 up, 2 down.",
             0, {}},
            {"frame_data", session::kPage, "Frame data",
             "A move's startup, active and recovery frames, and who acts first after a hit.",
             0, {}},
            {"frame_meter", session::kPage, "Frame meter",
             "One cell a frame. Green: startup. Red: active. Blue: recovery. Yellow: hit.",
             0, {}},
            {"hidden_characters", "Cheats", "Pride and Mel",
             "The two hidden fighters on the player select. Off: the board's own setting.",
             0, {}},
            {"board_difficulty", "Board", "Difficulty",
             "DIFFICULTY: how well the game's computer fighters play, 1 (easiest) to 8. Default: 4.", 0,
             {"As the board is set", "1", "2", "3", "4", "5", "6", "7", "8"}},
            {"board_damage", "Board", "Damage level",
             "DAMAGE LEVEL: how much every hit takes, 1 (least) to 4. Default: 2.", 0,
             {"As the board is set", "1", "2", "3", "4"}},
        };
        training::AddDummyRows(g.features, Two().Options());
        training::AddBoxRows(g.features, training::kBoxHurt | training::kBoxAttack | training::kBoxShot,
                             "Blue: where a fighter can be hit. Red: attacks. Orange: thrown things and stage dangers. In 3D, boxes that overlap on screen can still miss.");
        g.wideDescription = "16:9 in battles and their scenes: more of the stage, nothing stretched. The title and menus stay 4:3 "
                            "in the middle.";
        g.beforeFrame = BeforeFrame;
        g.pictureWaits = g.listsWait = true;
        g.controlsWait = 1;
        g.afterFrame = AfterFrame;
        g.session = &Session();
        return g;
    }();
    return game;
}

} // namespace naomicomp
