// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// A side of a fight against the computer made a person's (Game::person, runtime/game.h: a replay's side taken over in the viewer), in
// a fighting game on any of the front end's boards. No window, no sound:
//
//   build/checks/<id>-person ROMS          one game
//   build/checks/<id>-person ROMS --on     and plays on: past the end of the match, to the next fight, where it must be given again
//   build/checks/<id>-person ROMS --find   no check: which words of the board's memory make player 2's side a person's, for a game whose
//                                          own is not known: every one that is the same in three fights against the computer, and otherwise
//                                          but the same in three of two people, written as it is in those, in ever smaller lots that still work
//
// Player 1 puts a coin in, presses Start and buttons until a round is fought, and the board is kept there every two thirds of a second, six
// times, when both fighters are free. From each it is played on for three quarters of a second with nothing held, and with a side's stick and buttons worked: a side that answers
// has its fighter somewhere else, or doing something else, for it. And from each it is played on for four seconds with nothing held at all:
// the computer's fighter does things of its own then, a person's doesn't. Exits 0 if player 2's goes by its controls most times with
// Game::person and not without, and does nothing of its own with it, 1 if not, 2 if no fight was reached.
#include "../../../runtime/fight/training.h"
#include "../../../runtime/inputs.h"
#include "../../../runtime/romset.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

using namespace mare;

namespace {

constexpr int kMoments = 6, kApart = 40, kFrames = 45;

struct Word {
    size_t part, at;
    uint8_t one[4], two[4]; // (against the computer, and with two people)
};

class Run {
public:
    Board board;
    std::vector<int> values;

    bool Start(const std::string &roms, std::string &error) {
        GameConfig config;
        ParseGameConfig(BuiltInGameConfig(), config);
        if (!LoadSet(roms, config, board, error)) {
            return false;
        }
        for (const recomp::FeatureInfo &f : ThisGame().features) {
            values.push_back(f.name == "free_play" ? 1 : 0);
        }
        if (ThisGame().start) {
            ThisGame().start(board);
        }
        board.noPicture = true;
        board.onInputReadContext = this;
        board.onInputRead = [](void *context) { static_cast<Run *>(context)->Controls(); };
        return true;
    }
    void Step(uint32_t one, uint32_t two, uint32_t system = 0) {
        m_held[0] = one, m_held[1] = two, m_system = system;
        if (const int unseen = ThisGame().unseen ? ThisGame().unseen(board, values) : -1; unseen >= 0) {
            m_held[0] = static_cast<uint32_t>(unseen) & 0xFFFF;
            m_system = (unseen & kUnseenStart ? kSysStart1 : 0u) | (unseen & kUnseenStart2 ? kSysStart2 : 0u) | (unseen & kUnseenCoin ? kSysCoin1 : 0u);
        }
        if (ThisGame().beforeFrame) {
            ThisGame().beforeFrame(board, values);
        }
        Controls();
        board.RunFrame();
        board.soundOut.clear();
        if (ThisGame().afterFrame) {
            ThisGame().afterFrame(board, values);
        }
    }
    bool Fighting() const {
        return ThisGame().fighting && ThisGame().fighting(board);
    }
    // Played from the board as it is to a round that has been fought for a second and a half (`people`: 1 or 2; `way`: other fighters)
    bool Reach(int people, int way = 0) {
        int fought = 0;
        for (int f = 0; f < 60 * 240; f++) {
            const uint32_t system = (f % 240 < 6 ? static_cast<uint32_t>(kSysCoin1) : 0u) |
                                    (f % 240 >= 60 && f % 240 < 66 ? kSysStart1 | (people == 2 ? kSysStart2 : 0u) : 0u);
            const bool fight = Fighting();
            constexpr uint32_t kWays[] = {0, kInRight, kInLeft, kInDown};
            const uint32_t press = fight ? 0u : f % 40 < 4 ? static_cast<uint32_t>(kInButton1) : f % 40 >= 20 && f % 40 < 24 ? kWays[(way * (1 + f / 40)) % 4] : 0u;
            Step(press, people == 2 ? press : 0u, fight ? 0u : system);
            fought = Fighting() ? fought + 1 : 0;
            if (f > 1200 && fought > 90 && (!ThisGame().versus || ThisGame().versus(board).people == (people == 2))) {
                return true;
            }
        }
        return false;
    }
    static uint32_t Worked(int n) {
        return (n / 25 % 2 ? static_cast<uint32_t>(kInLeft) : static_cast<uint32_t>(kInRight)) | (n % 20 < 6 ? static_cast<uint32_t>(kInButton1) : 0u) |
               (n % 60 > 50 ? static_cast<uint32_t>(kInUp) : 0u);
    }
    std::vector<std::vector<uint8_t>> Memory() const {
        std::vector<std::vector<uint8_t>> all;
        for (const auto &[data, size] : board.RamParts()) {
            all.emplace_back(data, data + size);
        }
        return all;
    }
    void Write(const std::vector<Word> &words, size_t from, size_t to) {
        const auto parts = board.RamParts();
        for (size_t i = from; i < to; i++) {
            std::copy(std::begin(words[i].two), std::end(words[i].two), const_cast<uint8_t *>(parts[words[i].part].first) + words[i].at);
        }
    }
    // At how many of these moments `side`'s fighter goes by its controls, `hold` done before each frame
    template <typename Hold> int Answers(const std::vector<std::vector<uint8_t>> &moments, int side, Hold hold) {
        const auto &d = fight::Described();
        int answers = 0;
        for (const std::vector<uint8_t> &moment : moments) {
            std::vector<fight::Player> went[2];
            for (int way = 0; way < 2; way++) {
                std::vector<uint8_t> state = moment;
                board.Load(state);
                for (int n = 0; n < kFrames; n++) {
                    hold();
                    const uint32_t held = way ? Worked(n) : 0u;
                    Step(side == 0 ? held : 0u, side == 1 ? held : 0u);
                    went[way].push_back(d.player(board, side));
                }
            }
            for (int n = 0; n < kFrames; n++) {
                const fight::Player &a = went[0][static_cast<size_t>(n)], &b = went[1][static_cast<size_t>(n)];
                if (a.x != b.x || a.airborne != b.airborne || a.canAct != b.canAct || a.attackOut != b.attackOut || a.moveFrame != b.moveFrame) {
                    answers++;
                    break;
                }
            }
        }
        return answers;
    }
    // How much of the time `side`'s fighter does something of its own (an attack, a jump, any move) with nothing held, in thousandths: from
    // a second after each of these moments on, what it was in the middle of being over then. `provoked`: the other side is played meanwhile
    template <typename Hold> int Alone(const std::vector<std::vector<uint8_t>> &moments, int side, bool provoked, Hold hold) {
        int does = 0, frames = 0;
        for (const std::vector<uint8_t> &moment : moments) {
            std::vector<uint8_t> state = moment;
            board.Load(state);
            for (int n = 0; n < 240 && Fighting(); n++) {
                hold();
                const uint32_t other = provoked ? Worked(n) : 0u;
                Step(side == 0 ? 0u : other, side == 1 ? 0u : other);
                const fight::Player p = fight::Described().player(board, side);
                if (n >= 60) {
                    frames++;
                    does += p.control == fight::Player::Own && (p.attackOut || p.airborne || !p.canAct);
                }
            }
        }
        return frames ? does * 1000 / frames : 0;
    }
    // Played on from `moment` with player 2's side given in its rounds, as the viewer does, and `one` and `two` worked or not, past the
    // end of the match and into the next fight against the computer, nobody's side given there: what became of it
    struct After {
        int rounds = 0, still = 0; // (the rounds the side was given in; the longest the picture stood still, in frames)
        bool next = false;
        int own = 0;               // (in the next fight, of its time, thousandths: what the computer does)
        int answers[2] = {0, 0};   // (there, each player's, player 2's side given again)
    };
    static constexpr int kNextMatch = 60 * 10; // (without a fight: rounds of one match come sooner, the next match later)
    After On(const std::vector<uint8_t> &moment, bool one, bool two, bool given) {
        After a;
        std::vector<uint8_t> state = moment;
        board.Load(state);
        bool was = false, said = false;
        uint64_t seen = 0;
        int same = 0, out = 0, fought = 0, in = 0;
        for (int f = 0; f < 60 * 300; f++) {
            const bool fight = Fighting();
            // (each round is decided soon, by who has more health as the time runs out: a draw after a draw stops Psychic Force for good
            // against the computer, with nothing given too)
            in = fight ? in + 1 : 0;
            if (const auto &d = fight::Described(); in == 120 && out < kNextMatch) {
                if (d.setHealth) {
                    d.setHealth(board, two ? 0 : 1, std::max(d.player(board, two ? 0 : 1).health / 4, 1));
                }
                if (d.setClock) {
                    d.setClock(board, 3);
                }
            }
            if (out < kNextMatch && fight) { // (the same match still: rounds come within seconds of each other)
                if (given) {
                    ThisGame().person(board, 1);
                }
                a.rounds += !was;
            } else if (was && out < kNextMatch && given && ThisGame().computer) {
                ThisGame().computer(board, 1);
            }
            // (two rounds, each decided, are a match: in some games the next one comes as soon as a round does)
            out = fight && out < kNextMatch ? 0 : was && a.rounds == 2 && out < kNextMatch ? kNextMatch : out + 1;
            was = fight;
            const bool over = out >= kNextMatch;
            if (std::getenv("SAY") && fight != said) {
                printf("    %d.%02d s: %s%s\n", f / 60, f % 60 * 100 / 60, fight ? "fight" : "none", ThisGame().versus && ThisGame().versus(board).people ? ", two people" : "");
                said = fight;
            }
            fought = over && fight ? fought + 1 : 0;
            if (fought > 90 && (!ThisGame().versus || !ThisGame().versus(board).people)) {
                a.next = true;
                break;
            }
            const uint32_t system = fight || out < 60 * 4 ? 0u : (f % 240 < 6 ? static_cast<uint32_t>(kSysCoin1) : 0u) | (f % 240 >= 60 && f % 240 < 66 ? static_cast<uint32_t>(kSysStart1) : 0u);
            const uint32_t press = f % 40 < 4 ? static_cast<uint32_t>(kInButton1) : 0u;
            Step(fight ? (one && !over ? Worked(f) : 0u) : press, fight && two && !over ? Worked(f + 7) : 0u, system);
            uint64_t now = 14695981039346656037ull;
            for (const auto &[data, size] : board.RamParts()) {
                for (size_t i = 0; i < size; i += 61) {
                    now = (now ^ data[i]) * 1099511628211ull;
                }
            }
            same = now == seen ? same + 1 : 0;
            seen = now;
            a.still = std::max(a.still, same);
        }
        if (a.next) {
            const std::vector<std::vector<uint8_t>> then = Moments(kMoments);
            std::vector<uint8_t> next = then[0]; // (over a longer while than Alone's, player 1 played: some computers stand still for seconds)
            board.Load(next);
            int does = 0, frames = 0;
            for (; frames < 60 * 40 && Fighting(); frames++) {
                Step(Worked(frames), 0);
                const fight::Player p = fight::Described().player(board, 1);
                does += p.control == fight::Player::Own && (p.attackOut || p.airborne || !p.canAct);
            }
            a.own = frames ? does * 1000 / frames : 0;
            for (int side = 0; side < 2; side++) {
                a.answers[side] = Answers(then, side, [&] { ThisGame().person(board, 1); });
            }
        }
        return a;
    }
    // Both fighters could begin a move: nobody is being hit, down or in the middle of something
    bool Free() const {
        const auto &d = fight::Described();
        return Fighting() && d.player(board, 0).canAct && d.player(board, 1).canAct;
    }
    // The board as it is now and as it goes on with nothing held, each time from where both fighters are free
    std::vector<std::vector<uint8_t>> Moments(int count) {
        std::vector<std::vector<uint8_t>> all(static_cast<size_t>(count));
        for (auto &moment : all) {
            for (int n = 0; n < 1200 && !Free(); n++) {
                Step(0, 0);
            }
            board.Save(moment);
            for (int n = 0; n < kApart; n++) {
                Step(0, 0);
            }
        }
        return all;
    }

private:
    uint32_t m_held[2] = {0, 0}, m_system = 0;
    void Controls() {
        board.inputs[0] = m_held[0];
        board.inputs[1] = m_held[1];
        board.system = m_system;
        if (ThisGame().controls) {
            ThisGame().controls(board, board.inputs, board.system);
        }
    }
};

// The words that stay as they are all through a second of each of these fights, the same in those of a kind, and otherwise in one kind
// than in the other
std::vector<Word> Differing(Run &run, const std::vector<std::vector<uint8_t>> (&fights)[2]) {
    std::vector<std::vector<uint8_t>> was[2], still[2];
    for (int kind = 0; kind < 2; kind++) {
        for (const std::vector<uint8_t> &fight : fights[kind]) {
            std::vector<uint8_t> state = fight;
            run.board.Load(state);
            if (was[kind].empty()) {
                was[kind] = run.Memory();
                for (const auto &part : was[kind]) {
                    still[kind].emplace_back(part.size(), uint8_t{1});
                }
            }
            for (int n = 0; n < 60; n++) {
                const auto now = run.board.RamParts();
                for (size_t p = 0; p < now.size(); p++) {
                    for (size_t i = 0; i < now[p].second; i++) {
                        still[kind][p][i] &= now[p].first[i] == was[kind][p][i];
                    }
                }
                run.Step(Run::Worked(n), kind ? Run::Worked(n + 13) : 0u);
            }
        }
    }
    std::vector<Word> words;
    for (size_t p = 0; p < was[0].size(); p++) {
        for (size_t i = 0; i + 4 <= was[0][p].size(); i += 4) {
            Word w{p, i, {}, {}};
            bool same = true, other = false, small = true;
            for (size_t b = 0; b < 4; b++) {
                w.one[b] = was[0][p][i + b];
                w.two[b] = was[1][p][i + b];
                same = same && still[0][p][i + b] && still[1][p][i + b];
                other = other || w.one[b] != w.two[b];
                const auto few = [](uint8_t v) { return v <= 8 || v == 0xFF; }; // (a switch's: small numbers both)
                small = small && (w.one[b] == w.two[b] || (few(w.one[b]) && few(w.two[b])));
            }
            if (same && other && small) {
                words.push_back(w);
            }
        }
    }
    return words;
}

} // namespace

int main(int argc, char **argv) {
    if (argc < 2) {
        return 2;
    }
    const bool find = argc > 2 && std::strcmp(argv[2], "--find") == 0;
    Run run;
    std::string error;
    if (!run.Start(argv[1], error)) {
        fprintf(stderr, "%s\n", error.c_str());
        return 2;
    }
    std::vector<uint8_t> begun;
    run.board.Save(begun);
    if (!run.Reach(1)) {
        printf("no fight against the computer reached\n");
        return 2;
    }
    const std::vector<std::vector<uint8_t>> one = run.Moments(kMoments);
    const auto nothing = [] {};
    const int first = run.Answers(one, 0, nothing), second = run.Answers(one, 1, nothing);
    printf("as it is: player 1's fighter goes by its controls at %d of %d moments, player 2's at %d\n", first, kMoments, second);
    if (!find) {
        if (!ThisGame().person) {
            printf("FAIL: no Game::person\n");
            return 1;
        }
        int with[2];
        for (int side = 0; side < 2; side++) {
            with[side] = run.Answers(one, side, [&] { ThisGame().person(run.board, side); });
        }
        int own = run.Alone(one, 1, false, nothing);
        const bool provoked = !own; // (some stand still as long as the other does)
        if (provoked) {
            own = run.Alone(one, 1, true, nothing);
        }
        const int left = run.Alone(one, 1, provoked, [&] { ThisGame().person(run.board, 1); });
        printf("nothing held%s: player 2's does things of its own %d.%d %% of the time, made a person's %d.%d %%\n", provoked ? ", player 1 played" : "", own / 10, own % 10, left / 10, left % 10);
        const bool right = with[1] >= kMoments - 2 && with[1] > second + 2 && with[0] >= first && own > 0 && left * 10 <= own;
        printf("%s: made a person's: player 1's at %d, player 2's at %d\n", right ? "ok" : "FAIL", with[0], with[1]);
        if (argc > 2 && std::strcmp(argv[2], "--on") == 0) {
            bool on = right;
            for (int way = std::getenv("SAY") ? -1 : 0; way < 3; way++) {
                const Run::After a = run.On(one[0], way == 1, way == 0, way >= 0);
                printf("played on, %s: %d rounds, memory still for %d frames at most; ", way < 0 ? "not given" : way == 0 ? "player 2 fights" : way == 1 ? "player 1 fights" : "nobody does", a.rounds, a.still);
                // (still taken in the next fight, the side is given again; the computer has to have it back in between only where the
                // game has a way for that: Game::computer)
                const bool well = a.next && a.answers[0] >= std::min(first, kMoments - 2) && a.answers[1] >= kMoments - 2 && (!ThisGame().computer || a.own > 0);
                printf(a.next ? "%s: in the next fight player 1 answers at %d of 6, player 2 at %d; not given, player 2's does things of its own %d.%d %% of the time\n" : "%s: no fight after it\n",
                       well ? "ok" : "FAIL", a.answers[0], a.answers[1], a.own / 10, a.own % 10);
                fflush(stdout);
                on = on && well;
            }
            return on ? 0 : 1;
        }
        return right ? 0 : 1;
    }
    std::vector<std::vector<uint8_t>> fights[2] = {{one[0]}, {}};
    for (int kind = 0; kind < 2; kind++) {
        for (int way = 1 - kind; way < 3; way++) {
            std::vector<uint8_t> state = begun;
            run.board.Load(state);
            if (run.Reach(kind + 1, way)) {
                fights[kind].emplace_back();
                run.board.Save(fights[kind].back());
            }
        }
    }
    printf("%zu fights against the computer, %zu of two people\n", fights[0].size(), fights[1].size());
    if (fights[1].empty()) {
        return 2;
    }
    const std::vector<Word> words = Differing(run, fights);
    printf("%zu words to try\n", words.size());
    fflush(stdout);
    const std::vector<std::vector<uint8_t>> few{one[1], one[3], one[5]};
    const int enough = std::min(run.Answers(few, 1, nothing) + 1, 3);
    int found = 0;
    // (halves of halves: a lot that doesn't work whole may hold one that does, spoiled by the others, so down to lots of `least` all are tried)
    const size_t least = 16;
    const auto known = [&] {
        if (ThisGame().person) { // (what is known of it, if not enough)
            ThisGame().person(run.board, 1);
        }
    };
    const auto search = [&](const auto &self, size_t from, size_t to) -> bool {
        const int got = run.Answers(few, 1, [&] {
            run.Write(words, from, to);
            known();
        });
        const bool works = got >= std::max(enough, 2);
        if (works && to - from == 1) {
            const int all = run.Answers(one, 1, [&] {
            run.Write(words, from, to);
            known();
        });
            const Word &w = words[from];
            printf("  part %zu, %06zX: %02X %02X %02X %02X to %02X %02X %02X %02X: %d of %d\n", w.part, w.at, w.one[0], w.one[1], w.one[2], w.one[3], w.two[0], w.two[1], w.two[2], w.two[3], all, kMoments);
            fflush(stdout);
            found++;
            return true;
        }
        if (to - from <= 1 || (!works && to - from <= least)) {
            return works;
        }
        const size_t middle = from + (to - from) / 2;
        const bool a = self(self, from, middle), b = self(self, middle, to);
        if (works && !a && !b) {
            printf("  only together: %zu words from part %zu, %06zX to %06zX: %d\n", to - from, words[from].part, words[from].at, words[to - 1].at, got);
            for (size_t i = from; i < to && to - from <= 24; i++) {
                const Word &w = words[i];
                printf("    %06zX: %02X %02X %02X %02X to %02X %02X %02X %02X\n", w.at, w.one[0], w.one[1], w.one[2], w.one[3], w.two[0], w.two[1], w.two[2], w.two[3]);
            }
            fflush(stdout);
        }
        return works || a || b;
    };
    if (!words.empty()) {
        search(search, 0, words.size());
    }
    printf("%d found\n", found);
    return found ? 0 : 1;
}
