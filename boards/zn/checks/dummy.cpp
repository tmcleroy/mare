// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The training dummy's Record and Replay (runtime/fight/training.cpp), played through in a fighting game and judged frame by
// frame: a recording made with player 1's controls must come back as the same moves. No window, no sound, no front end:
//
//   build/checks/<id>-dummy ROMS [--log FILE]     one game (make check-dummy GAME=<id>; every fighting game: make check-dummy)
//   build/checks/<id>-dummy ROMS --readouts       frame meter and move timings in a training fight
//   build/checks/psyforce-dummy ROMS --projectiles  the training readouts on hit and on guard
//   build/checks/<id>-dummy ROMS --sets [FILE]    the part `sets` alone
//   build/checks/<id>-dummy ROMS --menu           the part `menu` alone
//   build/checks/<id>-dummy ROMS --boxes demo|one PREFIX    no check: pictures to look at with the hit boxes drawn, every 100 frames of
//                                                 the demo or of one person's game against the computer, and a line for each
//   build/checks/<id>-dummy ROMS --camera EARLY EVERY PREFIX [ADDRESS...]    no check: the boxes while the camera moves (Camera, below)
//
// A session is begun as the menu begins one, two characters chosen, and the board kept once the two may move. From there:
//   own      for four seconds with nothing pressed neither fighter acts, and with player 1's buttons player 1's does (a session that
//            brought in only one person has the computer fight for the other)
//   clock    two minutes with nothing pressed, and the round still goes on (a clock may be more than the number it shows)
//   record   Record, and player 1's controls worked: down, a jump, a step back and one forward, a crouch, a quarter circle and three
//            attacks, down. Player 2 must be given every press on its frame, player 1 none, and it must attack and move
//   replay   three passes over: every press on its frame (left and right turned round while the dummy stands on player 1's other
//            side), each pass a pause after the one before
//   again    the board put back and the replay begun on the frame the recording's first press had: the whole board must be as it
//            was, frame for frame. Then switched on 1, 2 and 3 frames later (a game that takes a step only every other frame answers a
//            replay off that beat otherwise, so a pass waits up to three frames for the recording's): in the air, busy and moved
//            across on the same frames
//   side     started over with the players swapped: the presses turned round, the step back going the other way
//   restart  Start over in the middle of a pass: the replay from its first press again, whole
//   loaded   the board put back in the middle of a pass: the same
//   thrown   where the game says how it throws: player 2 thrown loses health, and none with Escapes throws; with Gets up quickly it can
//            act again at least 15 frames sooner, guarding or not, and does not attack
//   menu     the coin's keys and the in-game menu: the Select that opens it is no tap, and its row says what the taps chose
//   sets     the session ended and two people's games played on: each counted once, for its winner (Sets, below)
//   rises    where someone knocked down stays there until they press: left alone, player 2 gets up by itself (Rises, below; --rises
//            [PREFIX]: this part alone, in any game, with pictures)
//   played   a session begun on another board with the EEPROM this one now has: it must come to a fight as well
//   choose   (first) the character choice four times over, each time with both cursors moved another way before the button: no press of
//            player 1's goes to player 2 before player 1 has pressed a button, all go there once player 1 is done, and a fight comes of it
//            sooner than the screens' clocks run out. `--choose PREFIX`: this part alone, with pictures of each step to look at
// Exits 0 if every part is right.
#include "../../../frontend/first_to.h"
#include "../../../frontend/png_write.h"
#include "../../../runtime/fight/training.h"
#include "../../../runtime/inputs.h"
#include "../../../runtime/romset.h"
#include "paint.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <string>
#include <vector>

using namespace mare;
using fight::Description;

namespace {

constexpr int kReplayPause = 60; // (training.cpp's)
enum Way { kOwn = 0, kJumps = 3, kRecord = 4, kReplay = 5 };

// What is recorded: from which of the recording's frames, for how many, and what is held (the dummy stands on the right: left
// is towards player 1). It ends as the last press does, for the wait after it is not kept. The step back
// is the longer, so that no attack reaches player 1, whose fighter stands otherwise from pass to pass
struct Press {
    int first, count;
    uint32_t bits;
};
constexpr Press kMoves[] = {{30, 3, kInDown}, {60, 6, kInUp}, {170, 44, kInRight}, {220, 20, kInLeft}, {250, 30, kInDown}, {310, 4, kInDown},
                            {314, 4, kInDown | kInLeft}, {318, 6, kInLeft}, {321, 3, kInLeft | kInButton1}, {420, 3, kInButton2}, {500, 3, kInButton3}, {600, 3, kInDown}};
// (the steps: from before the press to before the next one. Some games move a fighter's place only as a motion ends)
constexpr int kFirst = 30, kLength = 603, kPass = kLength - kFirst, kBack = 170 - kFirst, kBackEnd = 219 - kFirst, kOn = 219 - kFirst, kOnEnd = 249 - kFirst;

uint32_t Recorded(int n) {
    uint32_t bits = 0;
    for (const Press &p : kMoves) {
        bits |= n >= p.first && n < p.first + p.count ? p.bits : 0;
    }
    return bits;
}
uint32_t Turned(uint32_t bits) {
    const uint32_t sides = bits & (kInLeft | kInRight);
    return sides == kInLeft || sides == kInRight ? bits ^ (kInLeft | kInRight) : bits;
}

// A frame as it was left
struct Frame {
    uint32_t given[2] = {0, 0};
    fight::Player players[2];
    uint64_t hash = 0, at = 0; // (the board's frame)
    bool fighting = false;
    bool OnRight() const {
        return players[1].x >= players[0].x;
    }
    int Apart() const {
        return players[1].x - players[0].x;
    }
};

class Run {
public:
    Board board;
    std::vector<int> values;
    std::vector<Frame> log;
    FILE *out = nullptr;

    bool Start(const std::string &roms, std::string &error) {
        GameConfig config;
        ParseGameConfig(BuiltInGameConfig(), config);
        if (!LoadSet(roms, config, board, error)) {
            return false;
        }
        for (const recomp::FeatureInfo &f : Game().features) {
            values.push_back(f.name == "health_refill" ? 1 : 0);
        }
        if (Game().start) {
            Game().start(board);
        }
        board.noPicture = true;
        board.onInputReadContext = this;
        board.onInputRead = [](void *context) { static_cast<Run *>(context)->Controls(); };
        return true;
    }
    static const mare::Game &Game() {
        return ThisGame();
    }
    void Set(const char *feature, int value) {
        const auto &list = Game().features;
        for (size_t i = 0; i < list.size(); i++) {
            if (list[i].name == feature) {
                values[i] = value;
            }
        }
    }
    // A frame as the front end runs one, player 1 and the cabinet holding this
    const Frame &Step(uint32_t one, uint32_t system = 0) {
        m_one = one;
        m_system = system;
        if (const int unseen = Game().unseen ? Game().unseen(board, values) : -1; unseen >= 0) {
            m_one = static_cast<uint32_t>(unseen) & 0xFFFF;
            m_system = (unseen & kUnseenStart ? kSysStart1 : 0u) | (unseen & kUnseenStart2 ? kSysStart2 : 0u) | (unseen & kUnseenCoin ? kSysCoin1 : 0u);
            booting = true;
        } else {
            booting = false;
        }
        Game().beforeFrame(board, values);
        Controls();
        board.RunFrame();
        board.soundOut.clear();
        Game().afterFrame(board, values);
        Frame f;
        f.given[0] = board.inputs[0];
        f.given[1] = board.inputs[1];
        const Description &d = fight::Described();
        f.fighting = !booting && d.phase(board) == Description::Phase::Fighting;
        for (int n = 0; f.fighting && n < 2; n++) {
            f.players[n] = d.player(board, n);
        }
        f.hash = board.StateHash();
        f.at = board.frame;
        if (const std::vector<uint8_t> *to = Game().jump()) {
            m_jump = *to;
            board.Load(m_jump);
            Game().jumped(board);
        }
        if (out) {
            const fight::Player &p = f.players[1];
            fprintf(out, "%zu board %llu fight %d one %03x two %03x x %d %d air %d free %d hit %d move %d hash %016llx\n", log.size(), static_cast<unsigned long long>(board.frame),
                    f.fighting, f.given[0], f.given[1], f.players[0].x, p.x, p.airborne, p.canAct, p.attackOut, p.moveFrame, static_cast<unsigned long long>(f.hash));
        }
        log.push_back(f);
        return log.back();
    }
    bool booting = false, menuOnly = false;
    uint32_t two = 0; // (player 2's own controls: only for the sets, with no session on)

private:
    uint32_t m_one = 0, m_system = 0;
    std::vector<uint8_t> m_jump;
    void Controls() {
        board.inputs[0] = m_one;
        board.inputs[1] = two;
        board.system = m_system;
        Game().controls(board, board.inputs, board.system);
    }
};

bool g_failed = false;
void Say(const std::string &part, const std::vector<std::string> &wrong, const std::string &right = "") {
    std::string line = "    " + part + ": ";
    for (size_t i = 0; i < wrong.size(); i++) {
        line += (i ? "; " : "FAIL: ") + wrong[i];
    }
    printf("%s\n", (wrong.empty() ? line + "ok" + (right.empty() ? "" : ": " + right) : line).c_str());
    fflush(stdout);
    g_failed |= !wrong.empty();
}
// "N frames WHAT, the first F", where a frame of `count` is wrong
void Count(std::vector<std::string> &wrong, int count, const std::string &what, const std::function<bool(int)> &bad) {
    int n = 0, first = 0;
    for (int i = count - 1; i >= 0; i--) {
        if (bad(i)) {
            n++;
            first = i;
        }
    }
    if (n) {
        wrong.push_back(std::to_string(n) + " frames " + what + ", the first " + std::to_string(first));
    }
}

// The pass begun at `begin` against the recording, whose first press was at `recorded`, press for press: turned round where the
// dummy stands on the other side than it did there. (Its side is as the frame before left it, or a frame begun anew: then its own.)
void Presses(std::vector<std::string> &wrong, const std::vector<Frame> &log, size_t begin, size_t recorded) {
    const auto side = [&](size_t at) { return (at && log[at - 1].fighting ? log[at - 1] : log[at]).OnRight(); };
    Count(wrong, kPass, "with other presses than recorded", [&](int n) {
        const size_t at = begin + static_cast<size_t>(n), as = recorded + static_cast<size_t>(n);
        const uint32_t kept = Recorded(kFirst + n);
        return log[at].given[1] != (side(at) == side(as) ? kept : Turned(kept));
    });
}
#ifndef DUMMY_FRAMES_ASIDE
#define DUMMY_FRAMES_ASIDE 0
#endif
constexpr int kFramesAside = DUMMY_FRAMES_ASIDE;
// ... and as moves: off the ground, free to act and moved across as when it was recorded
// (`sway`: how much the two part and close as they only stand: some games' fighters never stand still)
void Moves(std::vector<std::string> &wrong, const std::vector<Frame> &log, size_t begin, size_t recorded, int sway) {
    const auto at = [&](size_t from, int n) -> const Frame & { return log[from + static_cast<size_t>(n)]; };
    Count(wrong, kPass, "off the ground otherwise", [&](int n) { return at(begin, n).players[1].airborne != at(recorded, n).players[1].airborne; });
    // (game.cfg's check_frames: as it was so many frames before or after, for a game that does not move its fighters on alike in
    // every frame, so that the same move goes by a little otherwise when it begins in another frame)
    Count(wrong, kPass, "busy otherwise", [&](int n) {
        const bool now = at(begin, n).players[1].canAct;
        for (int as = std::max(n - kFramesAside, 0); as <= std::min(n + kFramesAside, kPass - 1); as++) {
            if (now == at(recorded, as).players[1].canAct) {
                return false;
            }
        }
        return true;
    });
    // (within a tenth of the step forward, or as it was a frame before or after: a fighter that breathes as it stands begins the
    // same moves from another pose a frame later, and so ends them a little elsewhere)
    const int step = std::abs(at(recorded, kOnEnd).Apart() - at(recorded, kOn).Apart()), least = std::max(1, step / 10) + sway;
    Count(wrong, kPass, "in another place", [&](int n) {
        const int now = at(begin, n).Apart() - log[begin].Apart();
        const int aside = std::max(kFramesAside, 1);
        for (int as = std::max(n - aside, 0); as <= std::min(n + aside, kPass - 1); as++) {
            if (std::abs(now - (at(recorded, as).Apart() - log[recorded].Apart())) <= least) {
                return false;
            }
        }
        return true;
    });
}

// A session begun as the menu begins one, two characters chosen, on to half a second in which the two may move (false: it got nowhere)
bool Reach(Run &run) {
    ThisGame().command(0);
    int fought = 0;
    for (int n = 0, chosen = 0; fought < 30; n++) {
        if (n > 20000) {
            return false;
        }
        const Frame &f = run.Step(run.booting || fought ? 0 : chosen++ % 40 < 5 ? kInButton1 : 0);
        fought = f.fighting && f.players[0].canAct && f.players[1].canAct ? fought + 1 : 0;
    }
    return true;
}

// Psychic Force: a light shot from the opening positions, first into a hit, then a guard.
int Projectiles(Run &run) {
    if (!Reach(run)) {
        return 1;
    }
    std::vector<uint8_t> kept;
    run.board.Save(kept);
    run.Set("frame_meter", 1);
    run.Set("frame_data", 1);
    for (int guard : {0, 1}) {
        run.board.Load(kept);
        run.Set("dummy_guard", guard);
        for (int frame = 0; frame < 150; ++frame) {
            run.Step(frame >= 45 && frame < 50 ? kInButton2 : 0);
        }
        HudDrawing hud;
        ThisGame().hud(run.board, hud);
        std::vector<std::string> wrong;
        for (const uint32_t colour : {0xFF6EC83Cu, 0xFF3C3CF0u, 0xFFFA7846u, guard ? 0xFFE6DC5Au : 0xFF3CD2FAu}) {
            if (std::none_of(hud.boxes.begin(), hud.boxes.end(), [&](const auto &box) { return box.colour == colour; })) {
                wrong.push_back("missing meter color");
            }
        }
        for (const char *part : {"STARTUP ", guard ? " ON GUARD" : " ON HIT"}) {
            if (std::none_of(hud.lines.begin(), hud.lines.end(), [&](const auto &line) { return line.words.find(part) != std::string::npos; })) {
                wrong.push_back(std::string("missing ") + part);
            }
        }
        Say(guard ? "guarded shot" : "shot", wrong);
    }
    return g_failed;
}

// The choice of characters, away from where the cursors begin: a game's word for "has chosen" may be right for one character only, or
// say so before the last of player 1's screens
void Choose(Run &run, const std::string &shots) {
    using P = Description::Phase;
    const Description &d = fight::Described();
    static constexpr uint32_t kFirst[4][4] = {{kInRight, 0, 0, 0}, {kInLeft, 0, 0, 0}, {kInDown, kInRight, kInRight, 0}, {kInRight, kInRight, kInRight, kInLeft}};
    static constexpr uint32_t kSecond[4][4] = {{kInLeft, 0, 0, 0}, {kInRight, kInRight, 0, 0}, {kInLeft, kInLeft, kInLeft, 0}, {kInDown, kInLeft, 0, 0}};
    std::vector<uint32_t> picture(static_cast<size_t>(Board::kWidth) * Board::kHeight);
    std::vector<std::string> wrong;
    std::vector<uint8_t> begun;
    std::string took;
    run.board.noPicture = shots.empty();
    ThisGame().command(0);
    for (int n = 0; run.booting || !n || d.phase(run.board) != P::Choosing; n++) {
        if (n > 20000) {
            Say("choose", {"no choice of characters reached"});
            return;
        }
        run.Step(0);
    }
    run.board.Save(begun);
    for (int way = 0; way < 4; way++) {
        const std::string which = "way " + std::to_string(way + 1) + ": ";
        run.board.Load(begun);
        int frame = 0, shot = 0, early = 0, presses = 0, passed = -1, fought = 0;
        const auto take = [&](const char *what) {
            if (!shots.empty()) {
                run.board.Picture(picture.data());
                char name[48];
                snprintf(name, sizeof name, "%d-%02d-%s.png", way + 1, shot++, what);
                WritePng((shots + name).c_str(), picture.data(), Board::kWidth, Board::kHeight);
            }
        };
        const auto step = [&](uint32_t held) {
            const Frame &f = run.Step(held);
            frame++;
            if (held && f.given[1] && !presses) {
                early++;
            }
            if (held && f.given[1] && !f.given[0] && passed < 0) {
                passed = frame;
            }
            fought = f.fighting ? fought + 1 : 0;
        };
        const auto wait = [&](int count) {
            for (int i = 0; i < count; i++) {
                step(0);
            }
        };
        const auto move = [&](const uint32_t (&moves)[4]) {
            for (const uint32_t one : moves) {
                for (int i = 0; one && i < 4; i++) {
                    step(one);
                }
                wait(one ? 20 : 0);
            }
        };
        const auto press = [&] {
            for (int i = 0; i < 4; i++) {
                step(kInButton1);
            }
            wait(56);
            presses++;
        };
        wait(30);
        move(kFirst[way]);
        take("one-moved");
        // (player 1's screens: a press a second, and a move that shows whose the controls are)
        while (passed < 0 && !fought && frame < 1800) {
            press();
            take("one-pressed");
            step(kInUp);
            wait(4);
        }
        if (passed < 0) {
            wrong.push_back(which + (fought ? "the fight came and player 2 was never given the controls" : "player 2 not given the controls in half a minute"));
        }
        if (d.holdChoice && way == 0) {
            wait(1500); // (long enough to time out both the character and the guard choice)
            if (d.phase(run.board) != P::Choosing || d.chosen(run.board, 1)) {
                wrong.push_back(which + "player 2 chosen without a press");
            }
        }
        const int own = presses;
        move(kSecond[way]);
        if (d.holdChoice) {
            wait(36); // Psychic Force ignores confirm while the portraits slide.
        }
        take("two-moved");
        const int since = frame;
        while (!fought && frame - since < 1500) {
            press();
            take("two-pressed");
            for (int i = 0; !fought && i < 4; i++) { // (a partner has to be another)
                step(kInRight);
            }
            wait(d.holdChoice ? 36 : 4);
        }
        if (!fought) {
            // (what the stage's name and the like take is waited for, with no more presses counted)
            wait(1200);
            wrong.push_back(which + "no fight 25 seconds after player 2's choice");
        }
        wait(90);
        take("fight");
        if (early) {
            wrong.push_back(which + std::to_string(early) + " presses of player 1's went to player 2 before player 1 chose");
        }
        took += (way ? ", " : "") + std::to_string(own) + "+" + std::to_string(presses - own);
    }
    ThisGame().command(-1);
    Say("choose", wrong, "player 1's presses + player 2's to the fight: " + took);
}

// With no session on: where the hit boxes are drawn, and where they are not
void Boxes(Run &run, bool plays, const std::string &shots) {
    const Description &d = fight::Described();
    const mare::Game &game = ThisGame();
    std::vector<uint32_t> picture(static_cast<size_t>(Board::kWidth) * Board::kHeight);
    std::vector<HitBox> boxes[8]; // (the last frames')
    game.command(-1);
    run.board.noPicture = false;
    run.board.freePlay = true;
    for (int n = 0, played = 0; n < 16000; n++) {
        const int beat = run.booting ? -1 : played++;
        const bool on = plays && beat > 900;
        run.Step(!on ? 0 : beat % 24 < 4 ? kInButton1 << (beat / 24 % 3) : beat % 24 < 16 ? (beat / 240 % 4 ? kInRight : kInLeft) : 0, on && beat % 300 < 5 ? kSysStart1 : 0);
        std::vector<HitBox> &now = boxes[n % 8];
        now.clear();
        game.hitBoxes(run.board, now);
        if (n % 100 || n < 8) {
            continue;
        }
        run.board.Picture(picture.data());
        const std::vector<HitBox> &then = boxes[(n - game.pictureLag) % 8];
        for (const HitBox &box : then) {
            Paint(picture, box);
        }
        printf("%07d phase %d boxes %zu\n", n, static_cast<int>(d.phase(run.board)), then.size());
        char name[32];
        snprintf(name, sizeof name, "%07d.png", n);
        WritePng((shots + name).c_str(), picture.data(), Board::kWidth, Board::kHeight);
    }
}

#ifdef MARE_BOARD_ZN // (it reads the board's GTE and GPU)
// In a session: player 1 walks off, comes back, goes round and jumps, so the camera draws back, closes in and turns. A picture every
// `every` frames with the boxes on it as the front end would draw them (frontend/main.cpp's ShownHitBoxes), taken as the board shows it
// (early 0), with One frame less (1) or Draw at once (2), 10 more for Newest controls as well, and a line a frame: the GTE's screen distance and middle, and `peeks`
void Camera(Run &run, int early, int every, const std::string &shots, const std::vector<uint32_t> &peeks) {
    const mare::Game &game = ThisGame();
    std::vector<uint32_t> picture(static_cast<size_t>(Board::kWidth) * Board::kHeight);
    std::vector<HitBox> boxes[8];
    if (!Reach(run)) {
        printf("no fight reached\n");
        return;
    }
    run.board.noPicture = false;
    run.board.controlsWait = early >= 10 ? game.controlsWait : 0;
    early %= 10;
    struct Walk {
        int frames;
        uint32_t bits;
    };
    static constexpr Walk kWalks[] = {{20, 0}, {5, kInLeft}, {5, 0}, {110, kInLeft}, {20, 0}, {5, kInRight}, {5, 0}, {110, kInRight}, {60, kInUp}, {60, kInDown}, {20, 0}, {4, kInButton1}, {40, 0}, {4, kInButton2}, {50, 0}};
    int n = 0;
    for (const Walk &walk : kWalks) {
        for (int i = 0; i < walk.frames; i++, n++) {
            run.Step(walk.bits);
            std::vector<HitBox> &now = boxes[n % 8];
            now.clear();
            game.hitBoxes(run.board, now);
            // (where the GTE's middle comes to lie on the board's picture: with the drawing's own offset, on whichever of its two pictures it
            // draws, and that picture where it begins on the screen)
            const auto &gte = run.board.z->cpu.gte;
            const auto shown = run.board.z->gpu.Where();
            const bool old = run.board.z->gpu.Old();
            int left = 0, top = 0, offX = 0, offY = 0;
            for (const uint64_t word : run.board.z->gpu.Registers()) {
                const auto at = [&](int shift, int bits) { return static_cast<int>(word >> shift & ((1u << bits) - 1)); };
                if (word >> 24 == 0xE3) {
                    left = at(0, 10), top = at(old ? 12 : 10, 10);
                } else if (word >> 24 == 0xE5) {
                    offX = (at(0, 11) ^ 1024) - 1024, offY = (at(old ? 12 : 11, 11) ^ 1024) - 1024;
                }
            }
            printf("%04d H %u middle %.1f %.1f boxes %zu", n, gte.ReadControl(26), static_cast<int32_t>(gte.ReadControl(24)) / 65536.0 + offX,
                   static_cast<int32_t>(gte.ReadControl(25)) / 65536.0 + offY, now.size());
            printf(" draws at %d %d shows %u %u from %d %d (%dx%d)", left, top, shown.fromX, shown.fromY, shown.left, shown.top, shown.width, shown.height);
            for (const uint32_t at : peeks) {
                const uint8_t *from = &run.board.z->ram[at & 0x3FFFFC];
                printf(" %02x%02x%02x%02x", from[3], from[2], from[1], from[0]);
            }
            int got = 0;
            if (n >= 8 && n % every == 0) {
                got = early ? run.board.PictureAhead(picture.data(), early > 1) : 0;
                if (!got) {
                    run.board.Picture(picture.data());
                }
                for (const HitBox &box : boxes[(n - std::max(game.pictureLag - got, 0)) % 8]) {
                    Paint(picture, box, true);
                }
                char name[32];
                snprintf(name, sizeof name, "%04d.png", n);
                WritePng((shots + name).c_str(), picture.data(), Board::kWidth, Board::kHeight);
            }
            printf(" early %d\n", got);
        }
    }
}
#endif

// Player 2 left as a session begins, on its own controls with nobody at them: knocked down by player 1's attacks again and again, and then
// left alone, it must be on its feet and free to act within kRisesIn frames, having pressed nothing but what gets it up. A game says when
// someone lies there (Description::rise); in the others it is only looked at (`shots`: a picture before it is judged)
void Rises(Run &run, const std::string &shots) {
    constexpr int kTries = 12, kRisesIn = 300, kLooksFor = 1500;
    const Description &d = fight::Described();
    const int longestLie = d.rise ? kRisesIn : kLooksFor;
    std::vector<uint32_t> picture(static_cast<size_t>(Board::kWidth) * Board::kHeight);
    std::vector<std::string> wrong;
    int falls = 0, longest = 0;
    uint32_t random = 1;
    for (int one = 0; one < kTries; one++) {
        int since = 0;
        bool down = false;
        for (int n = 0; n < 900 && !down; n++) {
            if (n % 12 == 0) {
                random = random * 1103515245 + 12345;
            }
            const uint32_t buttons = (random >> 16 & 7) * kInButton1 | (random >> 20 & 1 ? kInButton4 : 0u) | (random >> 21 & 3 ? 0u : static_cast<uint32_t>(kInDown));
            const bool right = !run.log.empty() && run.log.back().fighting && !run.log.back().OnRight();
            const Frame &f = run.Step((right ? kInLeft : kInRight) | (n % 12 < 4 ? buttons : 0));
            const bool reels = f.fighting && !f.players[1].canAct && f.players[1].control == fight::Player::Hit;
            since = reels ? since + 1 : 0;
            down = f.fighting && (d.rise ? d.rise(run.board, 1) != 0 : since > 45);
        }
        if (!down) {
            continue;
        }
        falls++;
        uint32_t pressed = 0;
        int up = -1, attacks = 0;
        bool over = false; // (the round, which says nothing of getting up)
        for (int n = 0, steady = 0; n < kLooksFor && up < 0 && !over; n++) {
            const Frame &f = run.Step(0);
            over = !f.fighting;
            pressed |= f.given[1];
            attacks += f.fighting && f.players[1].attackOut;
            steady = f.fighting && f.players[1].canAct && !f.players[1].airborne && !(d.rise && d.rise(run.board, 1)) ? steady + 1 : 0;
            if (steady == 30 && up < 0) {
                up = n - 29;
            }
        }
        if (over) {
            falls--;
            continue;
        }
        longest = std::max(longest, up);
        const std::string which = "fall " + std::to_string(one + 1) + ": ";
        if (up < 0 || up > longestLie) {
            wrong.push_back(which + "not up after " + std::to_string(longestLie) + " frames" + (up < 0 ? "" : ", but " + std::to_string(up)));
        }
        if (attacks && pressed) {
            wrong.push_back(which + "it attacked");
        }
        if (!shots.empty()) {
            run.board.noPicture = false;
            for (int n = 0; n < 4; n++) {
                run.Step(0);
            }
            run.board.Picture(picture.data());
            WritePng((shots + std::to_string(one) + ".png").c_str(), picture.data(), Board::kWidth, Board::kHeight);
            run.board.noPicture = true;
            const fight::Player &p = run.log.back().players[1];
            printf("fall %d: up after %d, pressed %03x, control %d%s\n", one + 1, up, pressed, static_cast<int>(p.control), p.canAct ? ", can act" : "");
        }
    }
    if (d.rise && !falls) {
        wrong.push_back("never knocked down");
    }
    Say("rises", wrong, std::to_string(falls) + " falls, up " + std::to_string(longest) + " frames after at most" + (d.rise ? "" : " (by itself)"));
}

// Two people's games as the sets online count them (frontend/first_to.h), on a board with free play, from the two-player fight in
// `run`: player 2 beaten, gone on at once; player 1 beaten, and left to it, while player 2 plays the computer; then back in, and beaten
// again. Each game must be counted once, for its winner, before the next one's first round is a second old; and the computer's never
int Sets(Run &run) {
    const Description &d = fight::Described();
    std::vector<std::string> wrong;
    ThisGame().command(-1);
    run.board.freePlay = true;
    port::FirstTo set;
    set.Begin(1, ThisGame().versus != nullptr);
    std::string games, wants;
    int frame = 0, computers = 0;
    bool people = true;
    const auto step = [&](uint32_t one, uint32_t two, uint32_t system) {
        run.two = two;
        run.Step(one, system);
        const Versus now = ThisGame().versus(run.board);
        const bool start[2] = {frame == 0 || (system & kSysStart1), frame == 0 || (system & kSysStart2)}; // (both are in as it begins)
        frame++;
        const int won = set.Confirm(now, start);
        if (won >= 0) {
            games += std::to_string(won + 1);
        }
        if (run.out) {
            fprintf(run.out, "set %d people %d fighting %d known %d rounds %d %d won %d\n", frame, now.people, now.fighting, now.known, now.rounds[0], now.rounds[1], won);
        }
        return now;
    };
    // (the rounds of the fight on, each lost by `loser`, until the game is counted; false: it never was)
    const auto beat = [&](int loser, bool goOn) {
        const size_t had = games.size();
        wants += std::to_string(2 - loser);
        int fought = 0, over = 0;
        for (int n = 0; n < 12000 && games.size() == had; n++) {
            const bool now = d.phase(run.board) == Description::Phase::Fighting;
            if (now && people) {
                for (int player = 0; player < 2; player++) {
                    d.setHealth(run.board, player, player == loser ? d.healthFull / 4 : d.healthFull);
                }
                if (fought++ % 240 == 30) {
                    d.setClock(run.board, 1);
                }
                over = 0;
            } else {
                fought = 0;
                over++;
            }
            // (gone on: Start now and then, once the round has been over for a while)
            const bool press = goOn && over > 60 && n % 60 < 5;
            people = step(0, 0, press ? (loser ? kSysStart2 : kSysStart1) : 0).people;
        }
        if (games.size() == had) {
            wrong.push_back("a game player " + std::to_string(2 - loser) + " won was not counted");
        }
        return games.size() > had;
    };
    // (on through the choices to the next two-player fight: `who` presses Start until they are in; two of them in turn, as
    // Rival Schools takes neither of two at once)
    const auto join = [&](uint32_t who) {
        int fought = 0;
        bool left = false; // (the fight on now, the computer's, left for a new one)
        for (int n = 0; n < 12000 && fought < 30; n++) {
            const uint32_t press = n % 40 < 5 ? kInButton1 : 0;
            const Versus v = step(press, press, n % 60 < 5 && !fought ? who & (n / 60 % 2 ? kSysStart1 : kSysStart2) : 0);
            people = v.people;
            left = left || !v.fighting;
            fought = left && v.people && v.fighting && !v.rounds[0] && !v.rounds[1] ? fought + 1 : 0;
        }
        if (fought < 30) {
            wrong.push_back("no second fight between two reached");
        }
        return fought >= 30;
    };
    bool on = beat(1, true) && join(kSysStart2) && beat(0, false);
    if (on) {
        const size_t had = games.size();
        for (int n = 0; n < 3600; n++) {
            const Versus v = step(0, n % 40 < 5 ? kInButton1 : 0, 0);
            computers += v.fighting && v.people && n > 1800;
        }
        if (games.size() > had) {
            wrong.push_back("a game against the computer was counted");
        }
        on = join(kSysStart1 | kSysStart2) && beat(0, false); // (the computer may have put player 2 out too)
    }
    if (on && games != wants) {
        wrong.push_back("counted for " + games + ", not " + wants);
    }
    if (on && (set.Score(0) != 1 || set.Score(1) != 2)) {
        wrong.push_back("the score is " + std::to_string(set.Score(0)) + "-" + std::to_string(set.Score(1)));
    }
    Say("sets", wrong, "won by " + games + (computers ? ", with " + std::to_string(computers) + " frames of the computer's fight as two people's" : ""));
    return !wrong.empty();
}

// The coin's keys and the in-game menu, which opens by Select (the coin) and Start together: the coin seen as it opens is no tap, and
// the menu's row says what the taps chose. `kept`: the fight's board
void Menu(Run &run, std::vector<uint8_t> &kept) {
    std::vector<std::string> wrong;
    const auto jumping = [&](int count) { // (of that many frames, those the dummy is made to hold up in)
        int up = 0;
        for (int n = 0; n < count; n++) {
            up += (run.Step(0).given[1] & kInUp) != 0;
        }
        return up;
    };
    // The menu opened `after` frames of the coin's four, a row chosen in it (-1 none), and closed
    const auto menu = [&](int after, int choice) {
        for (int n = 0; n < after; n++) {
            run.Step(0, kSysCoin1);
        }
        Run::Game().menuOpens(run.values);
        if (choice >= 0) {
            run.Set("dummy_does", choice);
        }
        for (int n = after; after && n < 4; n++) {
            run.Step(0, kSysCoin1);
        }
    };
    run.board.Load(kept);
    run.Set("dummy_coin_keys", 1);
    run.Set("dummy_does", kRecord);
    for (int n = 0; n < 40; n++) {
        run.Step(n >= 5 && n < 30 ? kInDown : 0);
    }
    run.Set("dummy_does", kOwn);
    run.Step(0);
    for (int after = 0; after < 5; after++) {
        const std::string with = ", the coin down " + std::to_string(after) + " frames before the menu";
        menu(after, kJumps);
        run.Step(0);
        if (const int up = jumping(200); up < 195) {
            wrong.push_back("Jumps chosen, it jumps in " + std::to_string(up) + " of 200 frames" + with);
        }
        menu(after, kReplay);
        run.Step(0);
        if (const int up = jumping(200)) {
            wrong.push_back("Replay chosen, it jumps in " + std::to_string(up) + " of 200 frames" + with);
        }
    }
    // (a tap by itself still begins a replay; the menu's row then says Replay, and Jumps chosen there jumps)
    menu(0, kJumps);
    jumping(5);
    for (int n = 0; n < 4; n++) {
        run.Step(0, kSysCoin1);
    }
    jumping(20);
    if (jumping(100)) {
        wrong.push_back("a tap of the coin began no replay");
    }
    menu(0, -1);
    const auto &list = Run::Game().features;
    for (size_t i = 0; i < list.size(); i++) {
        if (list[i].name == "dummy_does" && run.values[i] != kReplay) {
            wrong.push_back("the menu's row does not say Replay while a tap's replay goes on");
        }
    }
    menu(0, kJumps);
    run.Step(0);
    if (jumping(100) < 95) {
        wrong.push_back("Jumps chosen while a tap's replay goes on, and it does not jump");
    }
    run.Set("dummy_does", kOwn);
    run.Set("dummy_coin_keys", 0);
    run.Step(0);
    Say("menu", wrong);
}

// A move that finishes must leave numbers as well as colored cells. Damage alone can work even
// if a game is reading the wrong step counter and the meter never advances.
int Readouts(Run &run) {
    if (!Reach(run)) {
        return 1;
    }
    run.Set("frame_data", 1);
    run.Set("frame_meter", 1);
    bool meter = false, data = false;
    for (const uint32_t button : {kInButton1, kInButton2, kInButton4, kInButton3}) {
        for (int n = 0; n < 150; ++n) {
            run.Step(n < 5 ? button : 0);
            HudDrawing hud;
            ThisGame().hud(run.board, hud);
            meter |= !hud.boxes.empty();
            for (const auto &line : hud.lines) {
                if (line.words.find("STARTUP ") == 0 && !data) {
                    printf("%s %s\n", DUMMY_GAME, line.words.c_str());
                    data = true;
                }
            }
        }
        if (meter && data) {
            break;
        }
    }
    printf("%s meter %d data %d\n", DUMMY_GAME, meter, data);
    return meter && data ? 0 : 1;
}

int Check(Run &run) {
    printf("%s:\n", DUMMY_GAME);
    std::vector<Frame> &log = run.log;
    if (!Reach(run)) {
        Say("session", {"no fight reached"});
        return 1;
    }
    std::vector<uint8_t> kept;
    run.board.Save(kept);
    if (run.menuOnly) {
        Menu(run, kept);
        return 1;
    }
    const auto idle = [&](int count) {
        for (int n = 0; n < count; n++) {
            run.Step(0);
        }
    };
    const auto back = [&]() {
        run.board.Load(kept);
        run.Set("dummy_does", kOwn);
        idle(1);
    };
    // (counted from the frame after `back`, so that a part's nth frame is the board's same one)
    constexpr int kLead = 40, kLong = 120 * 60;

    // (standing for four seconds)
    back();
    const size_t stood = log.size();
    idle(240);
    int nearest = log[stood].Apart(), furthest = nearest;
    for (size_t n = stood; n < log.size(); n++) {
        nearest = std::min(nearest, log[n].Apart());
        furthest = std::max(furthest, log[n].Apart());
    }
    const int sway = furthest - nearest;
    // (each of the first four buttons: player 1's fighter must be the one that acts)
    std::vector<std::string> own;
    for (int player = 0; player < 2; player++) {
        Count(own, 240, "with player " + std::to_string(player + 1) + " busy and nothing pressed", [&](int n) { return !log[stood + static_cast<size_t>(n)].players[player].canAct; });
    }
    int acts = 0;
    for (const uint32_t button : {kInButton1, kInButton2, kInButton3, kInButton4}) {
        back();
        idle(kLead);
        for (int n = 0; n < 40; n++) {
            acts += !run.Step(n < 4 ? button : 0).players[0].canAct;
        }
    }
    if (!acts) {
        own.push_back("player 1's fighter does nothing with player 1's buttons");
    }
    Say("own", own);
    back();
    const size_t longest = log.size();
    idle(kLong);
    std::vector<std::string> over;
    Count(over, kLong, "out of the fight, standing in it for two minutes", [&](int n) { return !log[longest + static_cast<size_t>(n)].fighting; });
    Say("clock", over);
    back();
    idle(kLead);
    run.Set("dummy_does", kRecord);
    const size_t record = log.size(), recorded = record + kFirst;
    for (int n = 0; n < kLength + 20; n++) {
        run.Step(Recorded(n));
    }
    run.Set("dummy_does", kOwn);
    idle(20);
    std::vector<std::string> wrong;
    Count(wrong, kLength, "with other presses than were made", [&](int n) { return log[record + static_cast<size_t>(n)].given[1] != Recorded(n); });
    Count(wrong, kLength, "with presses for player 1's own fighter", [&](int n) { return log[record + static_cast<size_t>(n)].given[0] != 0; });
    Count(wrong, kLength, "out of the fight", [&](int n) { return !log[record + static_cast<size_t>(n)].fighting; });
    int flown = 0, busy = 0;
    for (int n = 0; n < kLength; n++) {
        flown += log[record + static_cast<size_t>(n)].players[1].airborne;
        busy += !log[record + static_cast<size_t>(n)].players[1].canAct;
    }
    const auto went = [&](size_t from, int first, int last) { return log[from + static_cast<size_t>(last)].Apart() - log[from + static_cast<size_t>(first)].Apart(); };
    // (some games' facts say only which side each stands on: then the presses alone tell a replay turned round)
    bool places = false;
    for (int n = 0; n < kLength; n++) {
        places |= std::abs(log[record + static_cast<size_t>(n)].Apart()) > 1;
    }
    const int stepped = went(recorded, kOn, kOnEnd);
    if (!busy || (places && std::abs(stepped) <= sway)) {
        wrong.push_back("busy for " + std::to_string(busy) + " frames, its step forward " + std::to_string(stepped) + ": nothing to judge a replay by");
    }
    Say("record", wrong, std::to_string(kLength) + " frames, " + std::to_string(flown) + " in the air, " + std::to_string(busy) + " busy" + (places ? "" : "; the game's facts say sides, not places"));

    // The frame a pass begins on that may from `n`: the first on the recording's beat of four frames (counted by the board)
    const auto onBeat = [&](size_t n) {
        while (n + 1 < log.size() && ((log[n].at - log[recorded].at) & 3)) {
            n++;
        }
        return n;
    };
    run.Set("dummy_does", kReplay);
    size_t replay = log.size();
    idle(3 * (kPass + kReplayPause + 3));
    for (int n = 0; n < 3; n++) {
        wrong.clear();
        const size_t begin = onBeat(replay);
        Count(wrong, static_cast<int>(begin - replay), "before the pass with something pressed", [&](int i) { return log[replay + static_cast<size_t>(i)].given[1] != 0; });
        replay = begin + kPass + kReplayPause;
        Presses(wrong, log, begin, recorded);
        Count(wrong, kReplayPause, "of the pause with something pressed", [&](int i) { return log[begin + static_cast<size_t>(kPass + i)].given[1] != 0; });
        Say("replay, pass " + std::to_string(n + 1), wrong);
    }

    for (int late = 0; late < 4; late++) {
        back();
        idle(kLead + kFirst + late);
        run.Set("dummy_does", kReplay);
        size_t begin = log.size();
        idle(kPass + 3);
        begin = onBeat(begin);
        wrong.clear();
        Presses(wrong, log, begin, recorded);
        if (late == 0) {
            Count(wrong, kPass, "with the board not as it was recorded", [&](int n) { return log[begin + static_cast<size_t>(n)].hash != log[recorded + static_cast<size_t>(n)].hash; });
        } else {
            Moves(wrong, log, begin, recorded, sway);
        }
        Say(late ? "again, " + std::to_string(late) + " frames later" : "again, from the same frame", wrong);
    }

    // Start over (player 1's Start; with down held: the players swapped)
    const auto startOver = [&](uint32_t stick) {
        for (int n = 0; n < 3; n++) {
            run.Step(stick, kSysStart1);
        }
    };
    // The first press after a start over or a state put back in the middle of a pass
    const auto fromTheFirst = [&](size_t from) {
        size_t begin = from;
        while (begin < log.size() && log[begin].given[1] != kInDown) {
            begin++;
        }
        return begin;
    };
    back();
    startOver(kInDown);
    idle(kLead);
    run.Set("dummy_does", kReplay);
    size_t begin = log.size();
    idle(kPass + 3);
    begin = onBeat(begin);
    wrong.clear();
    if (log[begin].OnRight()) {
        wrong.push_back("the dummy is not on the other side");
    }
    Presses(wrong, log, begin, recorded);
    // (the step back and the one forward: neither the way it went as recorded, and one at least the other way)
    const int steps[2][2] = {{went(recorded, kBack, kBackEnd), went(recorded, kOn, kOnEnd)}, {went(begin, kBack, kBackEnd), went(begin, kOn, kOnEnd)}};
    const auto against = [&](int n) { return (steps[0][n] > 0) - (steps[0][n] < 0) + (steps[1][n] > 0) - (steps[1][n] < 0); };
    const auto other = [&](int n) { return steps[0][n] && steps[1][n] && !against(n); };
    if (places && (std::abs(against(0)) == 2 || std::abs(against(1)) == 2 || (!other(0) && !other(1)))) {
        wrong.push_back("not turned round: back " + std::to_string(steps[1][0]) + ", forward " + std::to_string(steps[1][1]) + "; as recorded " + std::to_string(steps[0][0]) + " and " + std::to_string(steps[0][1]));
    }
    Say("side", wrong);

    for (const bool loads : {false, true}) {
        back();
        idle(kLead);
        run.Set("dummy_does", kReplay);
        idle(200);
        const size_t from = log.size();
        if (loads) {
            run.board.Load(kept);
        } else {
            run.Step(0, kSysStart1);
        }
        idle(kPass + 60);
        begin = fromTheFirst(from + 1);
        wrong.clear();
        if (begin > from + 5) {
            wrong.push_back("the replay is from its first press only " + std::to_string(begin - from) + " frames later");
        }
        if (begin + kPass <= log.size()) {
            Presses(wrong, log, begin, recorded);
        }
        Say(loads ? "loaded" : "restart", wrong);
    }

    const Description &d = fight::Described();
    if (d.throwButtons) {
        // (thrown from close by: the health lost, and the frames from lying down until it can act)
        const auto thrown = [&](int escapes, int hurries, int guards, int &lost, int &lay) {
            back();
            run.Set("dummy_tech", escapes);
            run.Set("dummy_recovery", hurries);
            d.setX(run.board, 0, -d.closeApart * 45 / 100);
            d.setX(run.board, 1, d.closeApart * 45 / 100);
            idle(20);
            const int health = run.Step(0).players[1].health;
            lost = lay = 0;
            bool attacked = false, risen = false; // (its health on its way back up)
            int free = 0, was = health;
            for (int n = 0; n < 500 && free < 30; n++) {
                run.Set("dummy_guard", n > 20 ? guards : 0); // (it would step aside from the throw)
                const fight::Player p = run.Step(n < 3 ? d.throwButtons : 0).players[1];
                uint32_t press = 0;
                lost = std::max(lost, health - p.health);
                if (risen && p.health < was) {
                    wrong.push_back("its health fell from " + std::to_string(was) + " to " + std::to_string(p.health) + " after it had come back");
                } else if (n > 120 && p.health < was) {
                    wrong.push_back("its health fell from " + std::to_string(was) + " to " + std::to_string(p.health) + " long after the throw");
                }
                risen |= p.health > was;
                was = p.health;
                lay += d.hurryUp && d.hurryUp(run.board, 1, press);
                attacked |= p.attackOut;
                free = n > 60 && p.canAct ? free + 1 : 0;
            }
            for (const char *feature : {"dummy_tech", "dummy_recovery", "dummy_guard"}) {
                run.Set(feature, 0);
            }
            if (attacked || free < 30) {
                wrong.push_back(attacked ? "the dummy attacked" : "the dummy never got up");
            }
        };
        wrong.clear();
        int lost = 0, lay = 0, lostEscaping = 0, layHurrying = 0, layGuarding = 0, none = 0;
        thrown(0, 0, 0, lost, lay);
        thrown(1, 0, 0, lostEscaping, none);
        thrown(0, 1, 0, none, layHurrying);
        thrown(0, 1, 1, none, layGuarding);
        if (!lost || lostEscaping) {
            wrong.push_back("thrown it loses " + std::to_string(lost) + ", escaping " + std::to_string(lostEscaping));
        }
        if (d.hurryUp && (layHurrying > lay - 15 || layGuarding > lay - 15 || !layHurrying || !layGuarding)) {
            wrong.push_back("not up sooner");
        }
        Say("thrown", wrong, "loses " + std::to_string(lost) + ", escaping " + std::to_string(lostEscaping) + "; lies " + std::to_string(lay) + " frames, hurrying " + std::to_string(layHurrying) + ", and guarding " + std::to_string(layGuarding));
    }
    Menu(run, kept);
    return g_failed;
}

} // namespace

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "%s ROMS [--log FILE]\n", argv[0]);
        return 2;
    }
    if (!ThisGame().command || !fight::Described().phase) {
        fprintf(stderr, "no training session in this game\n");
        return 2;
    }
    Run run;
    std::string error;
    if (!run.Start(argv[1], error)) {
        fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    if (argc > 3 && std::string(argv[2]) == "--log") {
        run.out = fopen(argv[3], "w");
    }
    if (argc > 2 && std::string(argv[2]) == "--readouts") {
        return Readouts(run);
    }
    run.menuOnly = argc > 2 && std::string(argv[2]) == "--menu"; // (this part alone)
    if (argc > 2 && std::string(argv[2]) == "--projectiles") {
        return Projectiles(run);
    }
    if (argc > 2 && std::string(argv[2]) == "--sets") { // (this part alone; with a file, a line a frame in it)
        run.out = argc > 3 ? fopen(argv[3], "w") : nullptr;
        return Reach(run) ? Sets(run) : 1;
    }
    if (argc > 4 && std::string(argv[2]) == "--boxes") {
        Boxes(run, std::string(argv[3]) == "one", argv[4]);
        return 0;
    }
#ifdef MARE_BOARD_ZN
    if (argc > 5 && std::string(argv[2]) == "--camera") { // --camera EARLY EVERY PREFIX [ADDRESS...]
        std::vector<uint32_t> peeks;
        for (int i = 6; i < argc; i++) {
            peeks.push_back(static_cast<uint32_t>(std::strtoul(argv[i], nullptr, 16)));
        }
        Camera(run, std::atoi(argv[3]), std::max(1, std::atoi(argv[4])), argv[5], peeks);
        return 0;
    }
#endif
    if (argc > 2 && std::string(argv[2]) == "--rises") { // (this part alone; with pictures)
        if (!Reach(run)) {
            return 1;
        }
        Rises(run, argc > 3 ? argv[3] : "");
        return g_failed;
    }
    if (argc > 3 && std::string(argv[2]) == "--choose") { // (this part alone)
        Choose(run, argv[3]);
        return g_failed;
    }
    if (!run.menuOnly) {
        const auto chooses = std::make_unique<Run>();
        if (chooses->Start(argv[1], error)) {
            Choose(*chooses, "");
        }
    }
    if (!Check(run)) {
        const auto played = std::make_unique<Run>();
        std::vector<std::string> wrong;
        if (!played->Start(argv[1], error)) {
            wrong.push_back(error);
        } else {
            played->board.Eeprom() = run.board.Eeprom();
            if (!Reach(*played)) {
                wrong.push_back("no fight reached");
            }
        }
        Say("played", wrong);
        if (const auto fallen = std::make_unique<Run>(); fight::Described().rise && fallen->Start(argv[1], error)) {
            if (Reach(*fallen)) {
                Rises(*fallen, "");
            } else {
                Say("rises", {"no fight reached"});
            }
        }
        const auto between = std::make_unique<Run>();
        if (between->Start(argv[1], error) && Reach(*between)) {
            Sets(*between);
        } else {
            Say("sets", {"no fight reached"});
        }
    }
    printf("%s: %s\n", DUMMY_GAME, g_failed ? "FAIL" : "ok");
    if (run.out) {
        fclose(run.out);
    }
    return g_failed;
}
