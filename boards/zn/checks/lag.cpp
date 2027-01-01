// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Where a game's input lag is, and what the Input latency options take off it. No window: a hand plays, and in play
//   - what a frame does and when, in lines from the vertical blank a frame ends with: the controls read, pictures put on show, drawing sent
//   - the lag: from one moment the board run twice, with a press and without: the first frame whose picture differs (1: the press's own),
//     as the board shows it, with One frame less and with Draw at once
//   - the pictures of One frame less and Draw at once against the board's: how many frames sooner each new one is, and those never shown
//   <program> ROMS [--frames N] [--from FRAME] [--seed S] [--moments N] [--lines 90,160,...] [--shots PREFIX] [--ram 1]
#include "../../../frontend/png_write.h"
#include "../../../runtime/romset.h"
#include "hand.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

using namespace mare;

namespace {

std::vector<uint32_t> picture;

uint64_t HashOf(const std::vector<uint32_t> &p) {
    uint64_t h = 0xCBF29CE484222325;
    for (uint32_t v : p) {
        h = (h ^ v) * 0x100000001B3;
    }
    return h;
}

// The board's picture, and the options'
struct Pictures {
    uint64_t board = 0, less = 0;
    std::vector<uint64_t> draw; // (for each number of lines)
};
Pictures Take(Board &board, const std::vector<int> &lines) {
    Pictures p;
    board.Picture(picture.data());
    p.board = HashOf(picture);
    board.PictureAhead(picture.data(), false);
    p.less = HashOf(picture);
    for (int n : lines) {
        board.drawLines = n;
        board.PictureAhead(picture.data(), true);
        p.draw.push_back(HashOf(picture));
    }
    return p;
}

// What two frames from here do. `free`: with drawing taking no time
void Trace(Board &board, bool free) {
    static int line;
    static std::string said;
    line = 0;
    said.clear();
    std::vector<uint8_t> before;
    board.Save(before);
    const auto onInputs = board.z->onInputs;
    board.z->onInputs = [](void *) {
        if (said.size() < 3000) {
            const std::string now = " read@" + std::to_string(line);
            if (said.size() < now.size() || said.compare(said.size() - now.size(), now.size(), now) != 0) {
                said += now;
            }
        }
    };
    std::vector<uint64_t> sent;
    board.z->gpu.record = &sent;
    const int all = board.z->gpu.Lines() * 2;
    int began = -1, last = -1;
    size_t words = 0;
    const auto flush = [&] {
        if (began >= 0) {
            said += " sent@" + std::to_string(began) + "-" + std::to_string(last) + ":" + std::to_string(words);
        }
        began = -1;
        words = 0;
    };
    while (line < all) {
        const uint32_t pictures = board.z->gpu.pictures;
        if (free) {
            board.z->RunDrawing(1);
        } else {
            board.z->RunToFlip(1);
        }
        const size_t now = static_cast<size_t>(std::count_if(sent.begin(), sent.end(), [](uint64_t w) { return !(w >> 32); }));
        sent.clear();
        if (now > 2) {
            began = began < 0 ? line : began;
            last = line;
            words += now;
        } else if (began >= 0 && line - last > 6) {
            flush();
        }
        if (board.z->gpu.pictures != pictures) {
            flush();
            said += " SHOW@" + std::to_string(line);
            line += free ? 1 : 0;
        } else {
            line++;
        }
    }
    flush();
    board.z->gpu.record = nullptr;
    board.z->onInputs = onInputs;
    board.Load(before);
    printf("  %s:%s\n", free ? "free " : "board", said.c_str());
}

// Why a picture of Draw at once is not the board's: from here on with nobody touching the controls, once with drawing taking no time and once as
// the board does it. The same picture both ways: then it was the player's next press that changed it
struct Why {
    int same = 0, apart = 0, told = 0, none = 0;
    void Look(Board &board, uint64_t f, const std::string &shots) {
        std::vector<uint8_t> before;
        board.Save(before);
        const auto onInputs = board.z->onInputs;
        board.z->onInputs = nullptr;
        std::vector<uint64_t> words[2];
        uint64_t hash[2] = {};
        std::vector<uint32_t> shown[2];
        for (int way = 0; way < 2; way++) {
            board.Load(before);
            const uint32_t hidden = board.z->gpu.Display();
            if (!board.z->RunToFlip(60)) {
                none++;
                break;
            }
            board.z->gpu.record = &words[way];
            if (way == 0) {
                board.z->RunDrawing(200);
                board.z->gpu.SetDisplay(hidden);
            } else {
                board.z->RunToFlip(300);
            }
            board.z->gpu.record = nullptr;
            board.Picture(picture.data());
            hash[way] = HashOf(picture);
            shown[way] = picture;
        }
        board.Load(before);
        board.z->onInputs = onInputs;
        if (hash[0] == hash[1]) {
            same++;
            return;
        }
        apart++;
        if (told++ < 6) {
            size_t i = 0;
            while (i < words[0].size() && i < words[1].size() && words[0][i] == words[1][i]) {
                i++;
            }
            printf("  frame %llu: %zu and %zu words, the same up to %zu:", static_cast<unsigned long long>(f), words[0].size(), words[1].size(), i);
            for (int way = 0; way < 2; way++) {
                for (size_t k = i < 3 ? 0 : i - 3; k < std::min(words[way].size(), i + 9); k++) {
                    printf(" %llx", static_cast<unsigned long long>(words[way][k]));
                }
                printf(way ? "\n" : "  |  ");
            }
            if (!shots.empty()) {
                for (int way = 0; way < 2; way++) {
                    WritePng((shots + "why" + std::to_string(told) + (way ? "-board.png" : "-early.png")).c_str(), shown[way].data(), Board::kWidth, Board::kHeight);
                }
            }
        }
    }
};

} // namespace

int main(int argc, char **argv) {
    uint64_t frames = 9000, from = 900, moments = 8, compared = 900;
    std::vector<int> lines = {90, 240};
    std::string shots;
    int newest = 0;
    bool brief = false;
    uint64_t shift = 0;
    bool ramToo = false, whyToo = false, poke = true;
    uint64_t blind = 0; // (a fighting game that does not say when one person plays: this many frames after the choice is taken for play)
    Why why;
    Hand hand;
    for (int i = 2; i + 1 < argc; i += 2) {
        const std::string a = argv[i], v = argv[i + 1];
        const uint64_t number = std::strtoull(v.c_str(), nullptr, 0);
        if (a == "--frames") {
            frames = number;
        } else if (a == "--from") {
            from = number;
        } else if (a == "--seed") {
            hand.seed = number;
        } else if (a == "--moments") {
            moments = number;
        } else if (a == "--compared") {
            compared = number;
        } else if (a == "--shots") {
            shots = v;
        } else if (a == "--ram") {
            ramToo = number != 0;
        } else if (a == "--why") {
            whyToo = number != 0;
        } else if (a == "--newest") {
            newest = std::atoi(v.c_str());
        } else if (a == "--brief") {
            brief = number != 0;
        } else if (a == "--shift") {
            shift = number;
        } else if (a == "--blind") {
            blind = number;
        } else if (a == "--win") {
            poke = number != 0;
        } else if (a == "--lines") {
            lines.clear();
            for (size_t at = 0; at < v.size(); at = std::min(v.find(',', at), v.size() - 1) + 1) {
                lines.push_back(std::atoi(v.c_str() + at));
            }
        } else {
            fprintf(stderr, "unknown option %s\n", a.c_str());
            return 2;
        }
    }
    if (argc < 2) {
        fprintf(stderr, "%s ROMS [options]\n", argv[0]);
        return 2;
    }
    GameConfig config;
    ParseGameConfig(BuiltInGameConfig(), config);
    Board board;
    std::string error;
    if (!LoadSet(argv[1], config, board, error)) {
        fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    picture.resize(static_cast<size_t>(Board::kWidth) * Board::kHeight);
    const Game &game = ThisGame();
    std::vector<int> values(game.features.size(), 0);
    if (game.start) {
        game.start(board);
    }
#ifdef PLAYTHROUGH_FIGHTS
    Fighter fighter{.hand = hand};
    fighter.winAfter = poke ? 10 : 0;
#endif
    // Newest controls only hands the game each reading so many frames sooner: the same play with it on, and every press that much later, is
    // the same game
    if (shift) {
        Board late;
        if (!LoadSet(argv[1], config, late, error)) {
            return 1;
        }
        if (game.start) {
            game.start(late);
        }
        late.controlsWait = static_cast<int>(shift);
        std::vector<std::array<uint32_t, 2>> pressed(shift + 1);
        std::vector<uint32_t> other(picture.size());
        int briefs = 0, answered = 0, alike = 0;
        uint64_t apart = 0, firsts = 0, most = 0, fresh = 0, play = 0, before = 0;
        std::map<uint32_t, int> where;
        for (uint64_t f = 0; f < frames; f++) {
            board.inputs[0] = board.inputs[1] = board.system = 0;
            if (f >= from) {
#ifdef PLAYTHROUGH_FIGHTS
                fighter.Before(board, f);
                play += fighter.phase == Phase::Fighting ? 1 : 0;
                if (blind && fighter.games && fighter.phase == Phase::Elsewhere && f - fighter.since > blind) {
                    board.inputs[0] = hand.At(f, 10);
                    play++;
                }
#else
                const uint64_t turn = (f - from) % 420;
                board.inputs[0] = hand.At(f, 10);
                board.system = turn < 6 || (turn >= 40 && turn < 46) ? kSysCoin1 : turn >= 80 && turn < 86 ? kSysStart1 : 0u;
                play++;
#endif
            }
            if (brief) { // (one play, and from a moment in it now and then, a press: with it off, and with it on and pressed that much later)
#ifdef PLAYTHROUGH_FIGHTS
                const bool now = fighter.phase == Phase::Fighting;
#else
                const bool now = f >= from + 900;
#endif
                if (now && f % 23 == 0) {
                    static const uint32_t ways[8] = {kInRight, kInLeft, kInUp, kInDown, kInButton1, kInButton2, kInButton3, kInRight | kInButton1};
                    const uint32_t press = ways[f / 23 % 8];
                    std::vector<uint8_t> state;
                    board.Save(state);
                    std::vector<uint64_t> shown[3];
                    for (int way = 0; way < 3; way++) { // (2: nothing pressed)
                        Board &b = way == 1 ? late : board;
                        const int at = b.controlsWait;
                        b.controlsWait = 0;
                        b.Load(state);
                        b.controlsWait = way == 1 ? static_cast<int>(shift) : at;
                        for (uint64_t k = 0; k < 20; k++) {
                            const uint64_t first = 4 + (way == 1 ? shift : 0);
                            b.system = 0;
                            b.inputs[0] = way < 2 && k >= first && k < first + 5 ? press : 0;
                            b.RunFrame();
                            b.soundOut.clear();
                            b.Picture((way == 1 ? other : picture).data());
                            shown[way].push_back(HashOf(way == 1 ? other : picture));
                        }
                    }
                    board.Load(state);
                    briefs++;
                    answered += shown[0] != shown[2] ? 1 : 0;
                    alike += shown[0] == shown[1] ? 1 : 0;
                    if (shown[0] != shown[1]) {
                        printf("  moment at %llu, press %x: off", static_cast<unsigned long long>(f), press);
                        for (int way = 0; way < 2; way++) {
                            size_t k = 0;
                            while (k < 20 && shown[way][k] == shown[2][k]) {
                                k++;
                            }
                            printf(way ? ", on %zu" : " answers at %zu", k);
                        }
                        size_t k = 0;
                        while (shown[0][k] == shown[1][k]) {
                            k++;
                        }
                        printf("; pictures part at %zu\n", k);
                    }
                }
                board.RunFrame();
                board.soundOut.clear();
                continue;
            }
            pressed[f % (shift + 1)] = {board.inputs[0], board.system};
            const std::array<uint32_t, 2> then = f >= shift ? pressed[(f - shift) % (shift + 1)] : std::array<uint32_t, 2>{};
            late.inputs[0] = then[0];
            late.system = then[1];
            for (Board *b : {&board, &late}) {
                if (game.beforeFrame) {
                    game.beforeFrame(*b, values);
                }
                b->RunFrame();
                b->soundOut.clear();
                if (game.afterFrame) {
                    game.afterFrame(*b, values);
                }
            }
            board.Picture(picture.data());
            late.Picture(other.data());
            const uint64_t h = HashOf(picture);
            fresh += h != before ? 1 : 0;
            before = h;
            if (picture != other && ++apart <= 3) {
                printf("  frame %llu: another picture\n", static_cast<unsigned long long>(f));
            }
            uint64_t words = 0;
            for (size_t at = 0; at + 4 <= board.z->ram.size(); at += 4) {
                if (std::memcmp(&board.z->ram[at], &late.z->ram[at], 4) != 0) {
                    words++;
                    where[static_cast<uint32_t>(at)]++;
                }
            }
            if (words && firsts++ < 4) {
                printf("  frame %llu: %llu words of RAM apart, controls %x %x:", static_cast<unsigned long long>(f), static_cast<unsigned long long>(words), board.inputs[0], late.inputs[0]);
                int told = 0;
                for (size_t at = 0; at + 4 <= board.z->ram.size() && told < 24; at += 4) {
                    uint32_t a, c;
                    std::memcpy(&a, &board.z->ram[at], 4);
                    std::memcpy(&c, &late.z->ram[at], 4);
                    if (a != c) {
                        printf(" %06zx:%x/%x", at, a, c);
                        told++;
                    }
                }
                printf("\n");
            }
            most = std::max(most, words);
        }
        if (brief) {
            printf("newest controls, %llu frames sooner, in moments of play: %d looked at, %d answer the press; %d the same with it on and pressed that much later\n", static_cast<unsigned long long>(shift), briefs, answered, alike);
            return alike == briefs ? 0 : 1;
        }
        printf("newest controls, %llu frames sooner: %llu frames, %llu of play, %llu new pictures; %llu not the same; at most %llu words of RAM apart, in %zu places:",
               static_cast<unsigned long long>(shift), static_cast<unsigned long long>(frames), static_cast<unsigned long long>(play), static_cast<unsigned long long>(fresh),
               static_cast<unsigned long long>(apart), static_cast<unsigned long long>(most), where.size());
        size_t told = 0;
        for (const auto &[at, n] : where) {
            if (told++ < 12) {
                printf(" %06x (%d)", at, n);
            }
        }
        printf("\n");
        return apart ? 1 : 0;
    }
    board.controlsWait = newest;
    board.onePicture = game.onePicture;
    std::vector<Pictures> seen;
    std::map<int, int> lags[8]; // (0: the board, 1: One frame less, 2...: Draw at once)
    uint64_t looked = 0, played = 0, shot = 0, wrong = 0;
    for (uint64_t f = 0; f < frames && (looked < moments || seen.size() < compared); f++) {
        board.inputs[0] = board.inputs[1] = board.system = 0;
        bool playing = false;
        if (f >= from) {
#ifdef PLAYTHROUGH_FIGHTS
            fighter.Before(board, f);
            playing = fighter.phase == Phase::Fighting && fighter.foughtFor > 40 && !fighter.over;
            if (blind && fighter.games && fighter.phase == Phase::Elsewhere && f - fighter.since > blind) {
                board.inputs[0] = hand.At(f, 10);
                playing = true;
            }
#else
            const uint64_t turn = (f - from) % 420;
            board.inputs[0] = hand.At(f, 10);
            board.system = turn < 6 || (turn >= 40 && turn < 46) ? kSysCoin1 : turn >= 80 && turn < 86 ? kSysStart1 : 0u;
            playing = f > from + 1500;
#endif
        }
        if (game.beforeFrame) {
            game.beforeFrame(board, values);
        }
        if (playing && played++ % 113 == 0 && looked < moments) {
            looked++;
            const uint32_t held = board.inputs[0], system = board.system;
            if (looked <= 3) {
                printf("frame %llu\n", static_cast<unsigned long long>(f));
                Trace(board, false);
                Trace(board, true);
            }
            if (!shots.empty()) {
                board.Picture(picture.data());
                WritePng((shots + std::to_string(shot++) + ".png").c_str(), picture.data(), Board::kWidth, Board::kHeight);
            }
            constexpr int kLook = 10;
            std::vector<uint8_t> back, before;
            board.Save(back);
            for (int k = 0; k < 75; k++) { // (nothing held for a while first: a fighter in the middle of a move does not heed a press)
                board.inputs[0] = board.system = 0;
                board.RunFrame();
                board.soundOut.clear();
            }
            board.Save(before);
            const auto run = [&](uint32_t bits, std::vector<Pictures> &out, std::vector<std::vector<uint8_t>> *rams) {
                board.Load(before);
                board.system = 0;
                for (int k = 0; k < kLook; k++) {
                    board.inputs[0] = bits;
                    board.RunFrame();
                    board.soundOut.clear();
                    out.push_back(Take(board, lines));
                    if (rams && k < 4) {
                        rams->push_back(board.z->ram);
                        rams->back().insert(rams->back().end(), board.Scratch(), board.Scratch() + 1024);
                    }
                }
            };
            std::vector<Pictures> none;
            std::vector<std::vector<uint8_t>> noneRam;
            run(0, none, &noneRam);
            for (uint32_t press : {static_cast<uint32_t>(kInUp), static_cast<uint32_t>(kInDown), static_cast<uint32_t>(kInLeft), static_cast<uint32_t>(kInRight), static_cast<uint32_t>(kInButton1),
                                   static_cast<uint32_t>(kInButton2), static_cast<uint32_t>(kInButton3)}) {
                std::vector<Pictures> with;
                std::vector<std::vector<uint8_t>> ram;
                run(press, with, &ram);
                for (size_t way = 0; way < 2 + lines.size(); way++) {
                    int k = 0;
                    const auto of = [way](const Pictures &p) { return way == 0 ? p.board : way == 1 ? p.less : p.draw[way - 2]; };
                    while (k < kLook && of(none[static_cast<size_t>(k)]) == of(with[static_cast<size_t>(k)])) {
                        k++;
                    }
                    lags[way][k == kLook ? 99 : k + 1]++;
                }
                if (ramToo && looked <= 2) {
                    for (size_t k = 0; k < ram.size(); k++) {
                        int n = 0;
                        std::string where;
                        for (size_t at = 0; at + 4 <= ram[k].size(); at += 4) {
                            uint32_t a, b;
                            std::memcpy(&a, &noneRam[k][at], 4);
                            std::memcpy(&b, &ram[k][at], 4);
                            if (a != b && ++n <= 14) {
                                char word[48];
                                snprintf(word, sizeof word, " %06zx:%x>%x", at, a, b);
                                where += word;
                            }
                        }
                        printf("  press %x, frame %zu: %d words%s\n", press, k + 1, n, where.c_str());
                    }
                }
            }
            board.Load(back);
            board.inputs[0] = held;
            board.system = system;
        }
        board.RunFrame();
        board.soundOut.clear();
        if (game.afterFrame) {
            game.afterFrame(board, values);
        }
        if (playing && seen.size() < compared) {
            seen.push_back(Take(board, lines));
            if (whyToo) {
                why.Look(board, f, shots);
            }
            // (the last lines' pictures that the board does not show two frames later, nor one: the first few kept to look at)
            const size_t n = seen.size();
            static std::vector<uint32_t> early[2];
            if (!shots.empty() && n > 12 && wrong < 4 && seen[n - 3].draw.back() != seen[n - 1].board && seen[n - 3].draw.back() != seen[n - 2].board &&
                seen[n - 3].draw.back() != seen[n - 3].board) {
                const std::string name = shots + "wrong" + std::to_string(wrong++);
                WritePng((name + "-early.png").c_str(), early[0].data(), Board::kWidth, Board::kHeight);
                board.Picture(picture.data());
                WritePng((name + "-board.png").c_str(), picture.data(), Board::kWidth, Board::kHeight);
            }
            early[0] = early[1];
            board.PictureAhead(picture.data(), true);
            early[1] = picture;
        }
    }
    if (whyToo) {
        printf("controls left as they are: Draw at once shows the board's picture in %d, another in %d, nothing put on show in %d\n", why.same, why.apart, why.none);
    }
    printf("%llu frames of play, %llu moments\n", static_cast<unsigned long long>(played), static_cast<unsigned long long>(looked));
    for (size_t way = 0; way < 2 + lines.size(); way++) {
        const std::string name = way == 0 ? "board" : way == 1 ? "one frame less" : "draw at once, " + std::to_string(lines[way - 2]) + " lines";
        printf("lag, %s:", name.c_str());
        for (const auto &[k, n] : lags[way]) {
            printf(" %s (%d)", k == 99 ? "none in 10" : std::to_string(k).c_str(), n);
        }
        printf("\n");
        if (way == 0) {
            continue;
        }
        const auto of = [&](size_t i) { return way == 1 ? seen[i].less : seen[i].draw[way - 2]; };
        std::map<int, int> sooner;
        int never = 0, fresh = 0;
        for (size_t t = 8; t + 8 < seen.size(); t++) {
            if (seen[t].board != seen[t - 1].board) {
                fresh++;
                int by = -9;
                for (int s = 6; s >= 0 && by < 0; s--) {
                    by = of(t - static_cast<size_t>(s)) == seen[t].board ? s : by;
                }
                sooner[by]++;
            }
            bool shown = false;
            for (size_t s = 0; s <= 8 && !shown; s++) {
                shown = of(t) == seen[t + s].board;
            }
            never += shown ? 0 : 1;
        }
        printf("  %d new pictures, frames sooner:", fresh);
        for (const auto &[by, n] : sooner) {
            printf(" %s (%d)", by == -9 ? "not at all" : std::to_string(by).c_str(), n);
        }
        printf("; never shown by the board: %d of %zu\n", never, seen.size() > 16 ? seen.size() - 16 : 0);
    }
    return 0;
}
