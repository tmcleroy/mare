// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// A game that is not a fighting game played from end to end by a scripted hand, with the game's own practice tools (games/<id>/src: out
// of harm, ships that never run out, the stage to begin at) to get it there. No window. Three programs of each game:
//
//   checks/<id>-play-explore  notes what of the programs runs (--explore FILE), for the translators
//   checks/<id>-play          the game translated;  checks/<id>-play-plain  the same interpreted: their hash logs must be the same
//
//   <program> ROMS --frames N [--boxes 1 (the hit boxes on the pictures, and what the game says it is at)] [--peek ADDRESS,...] [--memory PREFIX:FRAME,... (all of it then, to files)] [--seed S] [--from FRAME] [--slowdown-off 1] [--sound FILE] [--tool NAME=VALUE | all=1]... [--toward up|down|left|right] [--shots EVERY:PREFIX]
//             [--hash-log FILE] [--explore FILE] [--missed FILE]
// --missed (the translated one): the routines there are units for, but not as the memory had them, as it had them. A program changes a word of a
// routine, or loads another that shares most of it, and exploring notes the parts that ran, not which of them stood together.
// A coin and Start come round every seven seconds, so a game over is continued and a finished game begun again.
//
// A fighting game (PLAYTHROUGH_FIGHTS: what its training session knows of it, runtime/fight/training.h) is played by a hand that wins:
//   --win SECONDS   player 1's health is kept full, and the other's is put to its last point after so many seconds of a round's fighting (0:
//                   nobody is helped, and Start is pressed on for the continues). Once a match has been on, nothing is pressed between the
//                   fights for three minutes, so that an ending runs to its end
//   --turns N       at the character choice the stick is moved N times, N + 1 in the next game, and so on: other characters
// It prints each match it was in, and with --shots PREFIX pictures of each first round, of the choice, and of what is between the fights.
#include "../../../frontend/png_write.h"
#include "paint.h"
#include "../../../runtime/game.h"
#include "../../../runtime/inputs.h"
#include "../../../runtime/romset.h"
#include "hand.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <zlib.h>

#include <algorithm>
#include <ctime>
#include <set>

#ifdef R3000_WATCH
#include "found.h"
#else
#include "../../../cpus/r3000/native.h"
#endif

using namespace mare;

namespace {

#ifndef R3000_WATCH
// Routines that stood in the memory otherwise than they were translated: a line each for translate.py
std::set<std::string> missed;
void Missed(const R3000 &cpu, uint32_t start, uint32_t count) {
    char word[24];
    snprintf(word, sizeof word, "M %x:", start);
    std::string line = word;
    for (uint32_t n = 0; n < count; n++) {
        uint32_t op;
        std::memcpy(&op, cpu.ram + ((start + n * 4) & cpu.ramMask), 4);
        snprintf(word, sizeof word, n ? ",%x" : "%x", op);
        line += word;
    }
    if (missed.size() < 20000) {
        missed.insert(line);
    }
}
#endif

// This thread's own time, so that what else the computer does is left out (steady to about the time of a page fault)
double Milliseconds() {
    timespec t{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return static_cast<double>(t.tv_sec) * 1e3 + static_cast<double>(t.tv_nsec) / 1e6;
}

} // namespace

int main(int argc, char **argv) {
    std::string hashLog, explored, shots, missedTo;
    uint64_t frames = 6000, from = 900, every = 0;
    std::vector<HitBox> boxes[8]; // (the last frames')
    bool boxed = false, slowdownOff = false;
    FILE *soundFile = nullptr; // (--sound: what it plays, 44100 Hz stereo 16-bit)
    std::vector<uint32_t> peeks; // (addresses in RAM, or in the scratch memory from 1F800000)
    FILE *track = nullptr;
    std::string tracked;
    std::string memoryTo;
    std::vector<uint64_t> memoryAt;
    Hand hand;
    std::vector<std::pair<std::string, int>> tools;
#ifdef PLAYTHROUGH_FIGHTS
    Fighter fighter{.hand = hand};
#endif
    for (int i = 2; i + 1 < argc; i += 2) {
        const std::string a = argv[i], v = argv[i + 1];
        const size_t cut = v.find_first_of("=:");
        if (a == "--frames") {
            frames = std::strtoull(v.c_str(), nullptr, 0);
        } else if (a == "--seed") {
            hand.seed = std::strtoull(v.c_str(), nullptr, 0);
        } else if (a == "--sound") {
            soundFile = std::fopen(v.c_str(), "wb");
        } else if (a == "--slowdown-off") {
            slowdownOff = v == "1";
        } else if (a == "--from") {
            from = std::strtoull(v.c_str(), nullptr, 0);
        } else if (a == "--tool" && cut != std::string::npos) {
            tools.emplace_back(v.substr(0, cut), std::atoi(v.c_str() + cut + 1));
        } else if (a == "--toward") {
            hand.toward = v == "up" ? kInUp : v == "down" ? kInDown : v == "left" ? kInLeft : kInRight;
        } else if (a == "--shots" && cut != std::string::npos) {
            every = std::strtoull(v.c_str(), nullptr, 0);
            shots = v.substr(cut + 1);
        } else if (a == "--hash-log") {
            hashLog = v;
#ifndef R3000_WATCH
        } else if (a == "--missed") {
            missedTo = v;
            r3000Missed = Missed;
#endif
#ifdef PLAYTHROUGH_FIGHTS
        } else if (a == "--boxes") {
            boxed = std::atoi(v.c_str()) != 0;
        } else if (a == "--memory" && cut != std::string::npos) { // PREFIX:FRAME,FRAME,...
            memoryTo = v.substr(0, cut);
            for (size_t at = cut; at != std::string::npos; at = v.find(',', at + 1)) {
                memoryAt.push_back(std::strtoull(v.c_str() + at + 1, nullptr, 10));
            }
        } else if (a == "--track") { // every change of the boxes being drawn and of what --peek names, by frame
            track = fopen(v.c_str(), "w");
        } else if (a == "--peek") {
            for (size_t at = 0; at < v.size(); at = std::min(v.find(',', at), v.size() - 1) + 1) {
                peeks.push_back(static_cast<uint32_t>(std::strtoul(v.c_str() + at, nullptr, 16)));
            }
        } else if (a == "--win") {
            fighter.winAfter = std::atoi(v.c_str());
        } else if (a == "--turns") {
            fighter.turns = std::strtoull(v.c_str(), nullptr, 0);
#endif
#ifdef R3000_WATCH
        } else if (a == "--explore") {
            explored = v;
            found::Watch();
#endif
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
    const Game &game = ThisGame();
    std::vector<int> values(game.features.size(), 0);
    for (const auto &[name, value] : tools) {
        if (name == "all") { // (every switch of the practice page; what has a list to choose from is left as the board has it)
            for (size_t i = 0; i < game.features.size(); i++) {
                if (game.features[i].category == kTrainingPage && game.features[i].choices.empty() && game.features[i].name.rfind("hit_box", 0) != 0) {
                    values[i] = value;
                }
            }
            continue;
        }
        size_t at = 0;
        while (at < game.features.size() && game.features[at].name != name) {
            at++;
        }
        if (at == game.features.size()) {
            fprintf(stderr, "no tool %s in this game\n", name.c_str());
            return 2;
        }
        values[at] = value;
    }
    if (game.start) {
        game.start(board);
    }
    board.noPicture = true;
    board.slowdownOff = slowdownOff;
    FILE *hashes = hashLog.empty() ? nullptr : fopen(hashLog.c_str(), "w");
    std::vector<uint32_t> picture(static_cast<size_t>(Board::kWidth) * Board::kHeight);
    std::vector<std::pair<double, uint64_t>> times; // (each frame's milliseconds, and which)
    times.reserve(frames);
    // (the game's own slowdown: refreshes after --from with no new picture shown, in stretches of up to 6; longer stops, loading
    // and the game's pauses, are left out. docs/SLOWDOWN.md)
    uint64_t unshown = 0, stops = 0, run = 0;
    uint32_t pictures = board.z->gpu.pictures;
    auto endRun = [&]() {
        (run <= 6 ? unshown : stops) += run ? (run <= 6 ? run : 1) : 0;
        run = 0;
    };
    for (uint64_t f = 0; f < frames; f++) {
        board.inputs[0] = board.inputs[1] = board.system = 0;
        if (f >= from) {
#ifdef PLAYTHROUGH_FIGHTS
            fighter.Before(board, f);
#else
            const uint64_t turn = (f - from) % 420;
            board.inputs[0] = hand.At(f, 10);
            board.system = turn < 6 || (turn >= 40 && turn < 46) ? kSysCoin1 : turn >= 80 && turn < 86 ? kSysStart1 : 0u;
#endif
        }
        if (game.beforeFrame) {
            game.beforeFrame(board, values);
        }
#ifdef R3000_WATCH
        if (!explored.empty() && f % 60 == 0) {
            found::explorer.Sweep(board.z->cpu);
        }
#endif
        const double before = Milliseconds();
        board.RunFrame();
        times.emplace_back(Milliseconds() - before, f);
        if (f >= from) {
            if (board.z->gpu.pictures == pictures) {
                run++;
            } else {
                endRun();
            }
        }
        pictures = board.z->gpu.pictures;
        if (soundFile) {
            std::fwrite(board.soundOut.data(), sizeof(int16_t), board.soundOut.size(), soundFile);
        }
        board.soundOut.clear();
        if (game.afterFrame) {
            game.afterFrame(board, values);
        }
        if (hashes) {
            const auto &ram = board.z->ram;
            const auto &vram = board.z->gpu.vram;
            const auto &sound = board.z->sound;
            const auto crc = [](const auto &v) { return static_cast<unsigned>(crc32(0, reinterpret_cast<const Bytef *>(v.data()), static_cast<uInt>(v.size() * sizeof v[0]))); };
            fprintf(hashes, "%llu ram %08x vram %08x sound %08x pc %08x clock %lld\n", static_cast<unsigned long long>(f), crc(ram), crc(vram), crc(sound), board.z->cpu.pc,
                    static_cast<long long>(board.z->cpu.clock));
        }
#ifdef PLAYTHROUGH_FIGHTS
        const bool worth = fighter.picture;
#else
        const bool worth = false;
#endif
#ifdef PLAYTHROUGH_FIGHTS
        if (boxed && game.hitBoxes) {
            boxes[f % 8].clear();
            game.hitBoxes(board, boxes[f % 8]);
        }
        const auto peeked = [&] {
            std::string text;
            for (const uint32_t at : peeks) {
                const uint8_t *from = (at >> 20) == 0x1F8 ? board.Scratch() + (at & 0x3FC) : &board.z->ram[at & 0x3FFFFC];
                char word[32];
                snprintf(word, sizeof word, " %06x:%02x%02x%02x%02x", at, from[3], from[2], from[1], from[0]);
                text += word;
            }
            return text;
        };
        if (track) {
            const std::string now = (boxes[f % 8].empty() ? " none " : " boxes") + peeked();
            if (now != tracked) {
                fprintf(track, "%07llu%s\n", static_cast<unsigned long long>(f), now.c_str());
                tracked = now;
            }
        }
#endif
        if (std::find(memoryAt.begin(), memoryAt.end(), f) != memoryAt.end()) { // (RAM, then the scratch memory)
            if (FILE *file = fopen((memoryTo + std::to_string(f) + ".ram").c_str(), "wb")) {
                fwrite(board.z->ram.data(), 1, board.z->ram.size(), file);
                fwrite(board.Scratch(), 1, 1024, file);
                fclose(file);
            }
        }
        if (every && f && (f % every == 0 || worth)) {
            board.Picture(picture.data());
#ifdef PLAYTHROUGH_FIGHTS
            if (boxed) {
                for (const HitBox &box : boxes[(f - static_cast<uint64_t>(game.pictureLag)) % 8]) {
                    Paint(picture, box);
                }
                const fight::Description &d = fight::Described();
                printf("%07llu phase %d alone %d boxes %zu", static_cast<unsigned long long>(f), static_cast<int>(d.phase(board)), d.alone ? static_cast<int>(d.alone(board)) : -1,
                       boxes[f % 8].size());
                printf("%s\n", peeked().c_str());
            }
#endif
            char name[32];
            snprintf(name, sizeof name, "%07llu.png", static_cast<unsigned long long>(f));
            WritePng((shots + name).c_str(), picture.data(), Board::kWidth, Board::kHeight);
        }
    }
    if (hashes) {
        fclose(hashes);
    }
#ifdef PLAYTHROUGH_FIGHTS
    if (track) {
        fclose(track);
    }
#endif
#ifdef R3000_WATCH
    if (!explored.empty()) {
        found::Write(explored, board.z->Made(), board.z->Flashes().sound);
    }
#endif
#ifndef R3000_WATCH
    if (!missedTo.empty()) {
        if (FILE *f = fopen(missedTo.c_str(), "w")) {
            for (const std::string &line : missed) {
                fprintf(f, "%s\n", line.c_str());
            }
            fclose(f);
        }
        printf("%zu routines stood otherwise than translated\n", missed.size());
    }
#endif
    if (!times.empty()) {
        const auto late = std::count_if(times.begin(), times.end(), [](const auto &t) { return t.first > 16.6; });
        std::sort(times.rbegin(), times.rend());
        printf("frames: %.1f ms the middle one, %.1f one in a hundred, over 16.6 ms: %lld of %zu; the longest", times[times.size() / 2].first, times[times.size() / 100].first,
               static_cast<long long>(late), times.size());
        for (size_t i = 0; i < std::min<size_t>(5, times.size()); i++) {
            printf(" %.0f (at %llu)", times[i].first, static_cast<unsigned long long>(times[i].second));
        }
        printf("\n");
    }
    endRun();
    printf("pictures: %llu refreshes without a new one in %llu, %llu longer stops left out\n", static_cast<unsigned long long>(unshown),
           static_cast<unsigned long long>(frames > from ? frames - from : 0), static_cast<unsigned long long>(stops));
    if (board.z->cutShort) {
        printf("the graphics chip was stopped while it drew %u times\n", board.z->cutShort);
    }
    const auto &s = board.z->cpu.shares;
    const double all = std::max<double>(1, static_cast<double>(s.native + s.interpreted + s.stepped)) / 100;
    printf("clocks: %.3f %% translated, %.3f %% not: %.3f %% interpreted in stretches, %.3f %% in %lld single steps of the interpreter\n", static_cast<double>(s.native) / all,
           static_cast<double>(s.interpreted + s.stepped) / all, static_cast<double>(s.interpreted) / all, static_cast<double>(s.stepped) / all, static_cast<long long>(s.steps));
    uint64_t native = 0, interpreted = 0;
    board.z->SoundShares(native, interpreted);
    if (native + interpreted) {
        printf("sound clocks: %.3f %% translated\n", 100 * static_cast<double>(native) / static_cast<double>(native + interpreted));
    }
    native = interpreted = 0;
    board.z->EffectShares(native, interpreted);
    if (native + interpreted) {
        printf("effects: %.3f %% of the instructions translated\n", 100 * static_cast<double>(native) / static_cast<double>(native + interpreted));
    }
    if (soundFile) {
        std::fclose(soundFile);
    }
    return 0;
}
