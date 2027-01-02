// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// Runs the game with no window: for checks and for finding things out.
//
//   naomi-headless --game games/mvsc2/game.cfg --roms DIR [--frames N] [--shot FRAME:file.png]...
//                  [--trace-pc] [--dump-ram FRAME:file] [--dump-sound FRAME:file] [--wav file.wav]
//                  [--aim FRAME:COUNT:PLAYER:X:Y] (a light-gun game's gun pointed at X, Y of the board's 640 x 480)
//                  [--wide N] (widescreen: 1 the HUD at the edges, 2 where it is; --shot then writes the 16:9 picture)
//                  [--sound-hash FILE] (after every frame: sound RAM's hash, the AICA's and its ARM's whole state's and
//                  the samples': tools/check_sound.sh)
//                  [--sound-program FILE] (runs until the game lets the ARM go with the sound driver game.cfg names,
//                  sound_driver, and writes sound RAM's first megabyte as it is then: what tools/translate_arm.py
//                  reads, never committed. Exits 3 when it was not seen within --frames)
//                  [--log-ram ADDRESS:BYTES:FILE] (that range after every frame, one after another)
//                  [--poke FRAME:ADDRESS:BYTE[:COUNT]] [--cap FRAME:ADDRESS:VALUE] (a signed 16-bit word kept at most
//                  VALUE: a side's health, to play fights to a KO) [--start-over FRAME:PLACE] (a training session's
//                  Start over, PLACE as its "Start over at" row)
//                  [--rollback-test N] (after every frame, back N frames and on again, as online play's rollback
//                  does: with --frame-hash, the hashes must be a plain run's; NAOMICOMP_ROLLBACK_CHECK=1 says where the
//                  game first differs) [--rewind-test] (the states rewind keeps, gone back through again and again:
//                  each the board as it was then, whole?) [--no-draw] (the board's renders not drawn: the game's own time)
//                  [--host PORT [--net-spectators] | --join ADDRESS:PORT | --watch ADDRESS:PORT] [--net-service off]
//                  [--net-fake LAG:JITTER:LOSS]
//                  [--hash-log FILE] (online play, this side's player's controls from --press and --random)
//                  [--state-test X:Y] (saved after X, loaded at Y, run to Y again: the same? NAOMICOMP_STATE_EVERY=1
//                  compares every frame between and says the first apart (=FRAME: from that frame on, to save memory);
//                  NAOMICOMP_STATE_HASH=1 only a hash of each, for long windows; NAOMICOMP_STATE_ROLLBACK=1 keeps it as
//                  rollback does)
//                  [--match-record FOLDER] (match replays, port/match_replay.h: the matches the run plays, offline or
//                  online, kept in FOLDER as the game keeps them) [--match-replay FILE] (one played from its first frame
//                  to its end: exit 3 if it goes another way than the match did; --match-seek-test then goes back and
//                  on in it, a frame and further, and takes a side over and gives it back, each checked the same way)
//   naomi-headless --load-state FILE --sound-probe SCRIPT [--wav file.wav]
//                  (the sound driver alone, from a state saved with the ARM running: the SH-4 stopped, the script
//                  puts commands in the driver's ring as the SH-4 does; the C++ driver takes over at once, or with
//                  NAOMICOMP_SOUND_SHADOW=1 is checked beside the ARM. Lines: "wait SAMPLES", "send WORD" (hex),
//                  "poke ADDRESS WORD", "poke8 ADDRESS BYTE" (hex), "dump FILE" (sound RAM))
//   naomi-headless --game CFG --roms DIR --block-code LIST OUT
//                  (the block database tools/translate.py reads, address and code bytes, made from the game's tracked
//                  block list, games/<id>/block_list/: address, length in instructions, the first hex digits of the
//                  code's SHA-256. Each block's code is cut from RAM where the player's own set puts it, taken only
//                  when its hash matches: the program as the board loads it, the test program as the test switch loads
//                  it, the BIOS's code as the BIOS boots the board (when the BIOS set is there). Written to OUT, under
//                  work/: never committed. Exits 3 when some were not found, those left out)
#include "again.h"
#include "turn.h"
#include "../machine/naomi.h"
#include "../third_party/caique_aica_model.h"
#include "../video/frame_digest.h"
#include "../runtime/game.h"
#include "../runtime/romset.h"
#include "../runtime/model.h"
#include "../runtime/model_panel.h"
#include "../runtime/session.h"
#include "../runtime/sha256.h"
#include "../runtime/state.h"
#include "png_write.h"
#include "match_replay.h"
#include "net_game.h"
#include "rollback.h"
#include "../runtime/gun_aim.h"
#include "state_file.h"
#include "state_ring.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <cctype>

#include "jp_keys.h"
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <thread>
#include <vector>

using namespace naomicomp;

namespace {

void WriteWav(const std::string &path, const std::vector<int16_t> &sound) {
    if (FILE *out = fopen(path.c_str(), "wb")) {
        const uint32_t bytes = static_cast<uint32_t>(sound.size() * 2);
        auto u32 = [&](uint32_t v) { fwrite(&v, 4, 1, out); };
        auto u16 = [&](uint16_t v) { fwrite(&v, 2, 1, out); };
        fwrite("RIFF", 1, 4, out);
        u32(36 + bytes);
        fwrite("WAVEfmt ", 1, 8, out);
        u32(16);
        u16(1);
        u16(2);
        u32(44100);
        u32(44100 * 4);
        u16(4);
        u16(16);
        fwrite("data", 1, 4, out);
        u32(bytes);
        fwrite(sound.data(), 2, sound.size(), out);
        fclose(out);
    }
}

// --sound-probe: the sound driver driven directly, the SH-4 stopped
int SoundProbe(Naomi &naomi, const std::string &path, const std::string &wavPath) {
    FILE *in = fopen(path.c_str(), "r");
    if (!in) {
        fprintf(stderr, "could not read %s\n", path.c_str());
        return 1;
    }
    Aica &aica = naomi.aica;
    std::vector<uint8_t> &ram = naomi.soundRam;
    auto word = [&](uint32_t a) {
        uint32_t v;
        memcpy(&v, &ram[a], 4);
        return v;
    };
    aica.TakeOverFromArm();
    std::vector<int16_t> sound;
    auto run = [&](uint64_t n) {
        aica.Run(aica.samples + n);
        sound.insert(sound.end(), aica.audio.begin(), aica.audio.end());
        aica.audio.clear();
    };
    // The ring's next free slot from where the driver reads
    uint32_t at = word(0x44) & 0xFC;
    while (word(0x400 + at)) {
        at = (at + 4) & 0xFC;
    }
    char line[256];
    unsigned sent = 0;
    while (fgets(line, sizeof(line), in)) {
        char op[32] = {};
        unsigned long long a = 0, b = 0;
        const int n = sscanf(line, "%31s %llx %llx", op, &a, &b);
        if (n < 1 || op[0] == '#') {
            continue;
        }
        const std::string o = op;
        if (o == "wait") {
            run(strtoull(line + 4, nullptr, 0));
        } else if (o == "send") {
            for (unsigned tries = 0; word(0x400 + at) && tries < 44100; tries++) {
                run(1);
            }
            const uint32_t v = static_cast<uint32_t>(a);
            memcpy(&ram[0x400 + at], &v, 4);
            naomi.aica.ramPages.Mark(0x400 + at);
            at = (at + 4) & 0xFC;
            sent++;
        } else if (o == "poke") {
            const uint32_t v = static_cast<uint32_t>(b);
            memcpy(&ram[a & 0x7FFFFC], &v, 4);
            naomi.aica.ramPages.Mark(a & 0x7FFFFC);
        } else if (o == "poke8") {
            ram[a & 0x7FFFFF] = static_cast<uint8_t>(b);
            naomi.aica.ramPages.Mark(a & 0x7FFFFF);
        } else if (o == "dump") {
            char file[200] = {};
            sscanf(line, "%*s %199s", file);
            if (FILE *out = fopen(file, "wb")) {
                fwrite(ram.data(), 1, ram.size(), out);
                fclose(out);
            }
        }
    }
    fclose(in);
    run(4410);
    fprintf(stderr, "sound probe: %u commands sent, %llu samples; %llu pieces of work handed to the ARM\n", sent,
            static_cast<unsigned long long>(aica.samples), static_cast<unsigned long long>(aica.handbacks));
    if (!wavPath.empty()) {
        WriteWav(wavPath, sound);
    }
    return 0;
}

// --block-code: the block list's code read from RAM as the player's set fills it (above)
int BlockCode(const std::string &configPath, const std::string &romFolder, const std::string &listPath,
              const std::string &outPath) {
    struct Block {
        uint32_t address, length; // (length in bytes)
        std::string hash;
        bool found;
        std::vector<uint8_t> code;
        bool have = false;
    };
    std::vector<Block> blocks;
    // (the list's files: games/<id>/block_list/*.txt)
    std::vector<std::string> files;
    std::error_code ec;
    for (const auto &entry : std::filesystem::directory_iterator(listPath, ec)) {
        if (entry.path().extension() == ".txt") {
            files.push_back(entry.path().string());
        }
    }
    if (files.empty()) {
        fprintf(stderr, "--block-code: no block list in %s\n", listPath.c_str());
        return 1;
    }
    for (const std::string &path : files) {
        FILE *in = fopen(path.c_str(), "r");
        if (!in) {
            fprintf(stderr, "--block-code: cannot read %s\n", path.c_str());
            return 1;
        }
        char line[256];
        while (fgets(line, sizeof(line), in)) {
            unsigned address = 0, length = 0;
            char hash[32] = {}, flag[16] = {};
            const int n = line[0] == '#' ? 0 : sscanf(line, "%x %u %31s %15s", &address, &length, hash, flag);
            if (n >= 3 && length > 0) {
                blocks.push_back({address, length * 2, hash, n == 4 && strcmp(flag, "found") == 0, {}});
            }
        }
        fclose(in);
    }
    size_t missing = blocks.size();
    // (each block not yet read, cut from this RAM at its address and taken if its hash matches)
    auto look = [&](const std::vector<uint8_t> &ram, const char *where) {
        size_t got = 0;
        for (Block &b : blocks) {
            const uint32_t at = b.address & 0x1FFFFFFFu;
            if (b.have || at < 0x0C000000u || at >= 0x10000000u) {
                continue;
            }
            const uint32_t offset = at & (SH4::kRamSize - 1);
            if (offset + b.length > ram.size() ||
                Sha256Hex(&ram[offset], b.length, static_cast<int>(b.hash.size())) != b.hash) {
                continue;
            }
            b.code.assign(ram.begin() + offset, ram.begin() + offset + b.length);
            b.have = true;
            got++;
        }
        missing -= got;
        if (got) {
            fprintf(stderr, "block code: %zu from %s\n", got, where);
        }
    };
    GameConfig config;
    std::string error;
    if (!ReadGameConfig(configPath, config, error)) {
        fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    auto board = [&]() -> std::unique_ptr<Naomi> {
        auto naomi = std::make_unique<Naomi>();
        if (!LoadNaomiSet(romFolder, config, *naomi, error) || !naomi->Start(error)) {
            fprintf(stderr, "%s\n", error.c_str());
            return nullptr;
        }
        return naomi;
    };
    // The program, as the board loads it from the cart's header (0x360: offset, RAM address, length)
    std::unique_ptr<Naomi> naomi = board();
    if (!naomi) {
        return 1;
    }
    look(naomi->ram, "the program as loaded");
    // The test program, as the test switch loads it over the game (the header's 0x3C0 list: runtime/hle_bios.cpp)
    if (missing) {
        std::vector<uint8_t> ram = naomi->ram;
        const std::vector<uint8_t> rom = naomi->cart.Header();
        auto word = [&](size_t o) {
            uint32_t v = 0;
            if (o + 4 <= rom.size()) {
                std::memcpy(&v, &rom[o], 4);
            }
            return v;
        };
        for (size_t at = 0x3C0; at + 12 <= 0x420 && word(at) != 0xFFFFFFFFu; at += 12) {
            const uint32_t from = word(at), to = word(at + 4) & (SH4::kRamSize - 1), length = word(at + 8);
            if (to + static_cast<size_t>(length) <= ram.size()) {
                naomi->cart.Load(from, &ram[to], length);
            }
        }
        look(ram, "the test program as loaded");
    }
    // The BIOS's code, as it copies it into RAM booting the board (blocks a BIOS boot ran: NAOMICOMP_BIOS_BOOT, a
    // check), frame by frame for its first 10 seconds
    const bool haveBios = naomi->bios.size() == 0x200000;
    if (missing && haveBios) {
        naomi.reset();
#ifdef _WIN32
        _putenv_s("NAOMICOMP_BIOS_BOOT", "1"); // (MinGW has no setenv; an empty value takes it out)
        naomi = board();
        _putenv_s("NAOMICOMP_BIOS_BOOT", "");
#else
        setenv("NAOMICOMP_BIOS_BOOT", "1", 1);
        naomi = board();
        unsetenv("NAOMICOMP_BIOS_BOOT");
#endif
        for (uint64_t f = 0; naomi && missing && f < 600; f++) {
            naomi->RunFrame();
            look(naomi->ram, "the BIOS's boot");
        }
    }
    // The game's own loader: a program the game deciphers into RAM itself as it starts (Dead or Alive 2's boot program
    // reads the main program through the M2 board's 315-5881), the board run as it starts, for its first 20 seconds
    if (missing) {
        naomi.reset();
        naomi = board();
        for (uint64_t f = 1; naomi && missing && f <= 1200; f++) {
            naomi->RunFrame();
            if (f % 20 == 0) {
                look(naomi->ram, "the game's own loader");
            }
        }
    }
    FILE *out = fopen(outPath.c_str(), "w");
    if (!out) {
        fprintf(stderr, "--block-code: cannot write %s\n", outPath.c_str());
        return 1;
    }
    std::vector<const Block *> sorted;
    size_t told = 0;
    for (const Block &b : blocks) {
        if (b.have) {
            sorted.push_back(&b);
        } else if (told++ < 20) {
            fprintf(stderr, "block code: %08X (%u instructions, %s) not found in RAM\n", b.address, b.length / 2,
                    b.hash.c_str());
        }
    }
    // (by address, then code: the order the merged recordings had)
    std::sort(sorted.begin(), sorted.end(), [](const Block *x, const Block *y) {
        return x->address != y->address ? x->address < y->address : x->code < y->code;
    });
    for (const Block *b : sorted) {
        fprintf(out, "%08X ", b->address);
        for (uint8_t v : b->code) {
            fprintf(out, "%02X", v);
        }
        fprintf(out, "%s\n", b->found ? " found" : "");
    }
    fclose(out);
    fprintf(stderr, "block code: %zu of %zu blocks read into %s\n", sorted.size(), blocks.size(), outPath.c_str());
    // (a block not found is left to the interpreter: those the BIOS's boot ran need the BIOS set, naomi.zip or .7z. Every
    // block recorded so far is in one of the three; code that came into RAM only as the game played would need a
    // fourth, a run of the game)
    if (missing) {
        fprintf(stderr, "block code: %zu not found (left to the interpreter)%s\n", missing,
                haveBios ? "" : "; without the BIOS set (naomi.zip or .7z) the BIOS's boot was not run");
    }
    return missing ? 3 : 0;
}

} // namespace

namespace port {
// --match-replay FILE: the replay played from its first frame to its end, its hashes against the match's; with
// --match-seek-test, then gone back and on in as the viewer does (a seek, frames back and rewind, a seek on, a side
// taken over and given back), each time on to its end again, the hashes checked the same way. 0: in step; 3: not
int MatchReplayCheck(MatchReplays &replays, const std::string &file, bool seekTest) {
    std::string error;
    if (!replays.Play(file, error)) {
        fprintf(stderr, "--match-replay: %s\n", error.c_str());
        return 1;
    }
    const auto began = std::chrono::steady_clock::now();
    const uint32_t nothing[2] = {0, 0};
    const auto toEnd = [&]() {
        while (replays.Playing() && !replays.viewer.Over()) {
            replays.Tick(0, nothing);
        }
    };
    toEnd();
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
    fprintf(stderr, "match replay: %u frames, %s; %.1f s, %zu states kept\n", replays.viewer.Frames(), replays.viewer.OutOfStep() ? "OUT OF STEP" : "in step",
            seconds, replays.viewer.KeptStates());
    if (replays.viewer.OutOfStep() || !seekTest) {
        return replays.viewer.OutOfStep() ? 3 : 0;
    }
    const uint32_t frames = replays.viewer.Frames();
    bool ok = true;
    const auto check = [&](const char *what) {
        toEnd();
        fprintf(stderr, "seek test: %s: %s (%zu states kept)\n", what, replays.viewer.OutOfStep() ? "OUT OF STEP" : "in step", replays.viewer.KeptStates());
        ok = ok && !replays.viewer.OutOfStep();
    };
    replays.viewer.Seek(frames * 2 / 5, true);
    replays.viewer.Settle();
    check("a seek back");
    replays.viewer.Seek(frames / 3, true);
    replays.viewer.Settle();
    for (int n = 0; n < 6; n++) {
        replays.viewer.Back(1);
    }
    for (int n = 0; n < 300; n++) { // (held: past every moment kept lately)
        replays.viewer.Back(ReplayViewer::kRewindFrames);
    }
    check("frames back and rewind");
    replays.viewer.Seek(frames / 4, true);
    replays.viewer.Settle();
    replays.viewer.Seek(frames * 3 / 4);
    replays.viewer.Settle();
    check("a seek on");
    replays.viewer.Seek(frames / 2, true);
    replays.viewer.Settle();
    for (int n = 0; n < 60 && replays.viewer.At() > 0; n++) { // (seeking held, back and then on)
        replays.viewer.SeekBy(-ReplayViewer::kSeekFrames);
    }
    for (int n = 0; n < 40 && replays.viewer.At() < frames * 3 / 4; n++) {
        replays.viewer.SeekBy(ReplayViewer::kSeekFrames);
    }
    check("seeking held");
    // (a side taken over with player 1's Start, played a while with other controls, and given back with Start again)
    replays.viewer.Seek(frames / 3, true);
    replays.viewer.Settle();
    replays.Tick(ReplayViewer::kTake1, nothing);
    uint32_t seed = 12345;
    for (int n = 0; n < 200; n++) {
        seed = seed * 1103515245u + 12345u;
        const uint32_t own[2] = {(seed >> 8) & 0x3FF0u, 0};
        replays.Tick(0, own);
    }
    replays.Tick(0, nothing);
    replays.Tick(ReplayViewer::kTake1, nothing); // (given back: stopped where it was taken)
    replays.Tick(0, nothing);
    replays.Tick(ReplayViewer::kPlay, nothing); // (and played on)
    check("a side taken over and given back");
    // (each side taken over: played on from the same moment with nothing held, and with the stick and a button. A side that
    // answers has the game's memory go another way; one that doesn't, only the controls read. Both as the side was, the
    // computer's in a fight against it, and made a person's as the viewer has it)
    for (int side = 0; side < 2; side++) {
        for (const uint32_t from : {frames / 4, frames / 2, frames * 3 / 4}) {
            for (const bool over : {false, true}) {
                std::vector<uint8_t> ends[2];
                bool taken = true;
                replays.handsOver = over;
                for (int way = -1; way < 2 && taken; way++) { // (once before, for both to start the same way)
                    replays.viewer.Seek(from, true);
                    replays.viewer.Settle();
                    replays.Tick(0, nothing);
                    replays.Tick(side == 0 ? ReplayViewer::kTake1 : ReplayViewer::kTake2, nothing);
                    taken = replays.viewer.AnyTaken();
                    for (int n = 0; n < 240 && taken; n++) {
                        const uint32_t own[2] = {way > 0 ? (n / 25 % 2 ? 0x0800u : 0x0400u) | (n % 20 < 6 ? 0x0200u : 0u) : 0u, 0};
                        replays.Tick(0, own);
                    }
                    if (way >= 0) {
                        const uint8_t *ram = (*replays.naomi)->cpu.ram;
                        ends[way].assign(ram, ram + SH4::kRamSize);
                    }
                    if (taken) {
                        replays.Tick(0, nothing);
                        replays.Tick(ReplayViewer::kTake1, nothing); // (given back)
                        replays.Tick(0, nothing);
                    }
                }
                size_t differs = 0;
                for (size_t i = 0; taken && i < ends[1].size(); i++) {
                    differs += ends[0][i] != ends[1][i];
                }
                printf("player %d taken over at %u, %s: ", side + 1, from, over ? "handed over" : "as it was");
                printf(taken ? "%zu bytes of memory go by its controls\n" : "not to be had\n", differs);
            }
        }
    }
    replays.handsOver = true;
    replays.Stop(true);
    return ok ? 0 : 3;
}
} // namespace port

int main(int argc, char **argv) {
    std::string configPath = "games/mvsc2/game.cfg", romFolder;
    uint64_t frames = 600;
    FILE *ramLog = nullptr; // (--log-ram)
    uint32_t logAddress = 0, logBytes = 0;
    std::map<uint64_t, std::string> shots, dumps, saveStates, soundDumps; // (--dump-sound FRAME:file: the 8 MB of sound RAM)
    std::string loadState; // (a state saved by --save-state: the run starts from it, at its frame)
    std::string sramFile;  // (--sram: the board is switched on with this backup memory, the FILE.sram --dump-ram leaves)
    std::map<uint64_t, std::string> loadsAt; // (--load-at FRAME:file: such a state loaded before that frame of the run, as a player loads one while playing)
    // Input: --coin FRAME (a coin into slot 1), --press FRAME:COUNT:BITS (player 1's JVS bits held for COUNT frames)
    std::map<uint64_t, int> coins;
    std::string digestPath;
    struct Switch {
        uint64_t from, count;
        bool service;
    };
    std::vector<Switch> switches;
    std::string handoffPrefix;
    uint32_t handoffPc = 0x0C021000u;
    bool handedOff = false;
    struct Press {
        uint64_t from, count;
        uint16_t bits;
        int player;
    };
    std::string cardPath;
    std::vector<Press> presses;
    // --axis FRAME:COUNT:AXIS:VALUE: player 1's gamepad axis (0 the left stick's X, 1 its Y, 2 and 3 the triggers) held at
    // VALUE (-32768..32767) for COUNT frames (a driving game's wheel and pedals); --log-analog FILE: each frame's I/O
    // board analog channels, as the game reads them, a line a frame
    struct Axis {
        uint64_t from, count;
        int axis, value;
    };
    std::vector<Axis> axes;
    // --aim FRAME:COUNT:PLAYER:X:Y: a light-gun game's gun (machine/mie.h, JvsInputs::aim)
    struct Aim {
        uint64_t from, count;
        int player, x, y;
    };
    std::vector<Aim> aims;
    FILE *analogLog = nullptr;
    // --type FRAME:PLAYER:TEXT: text typed on a player's maple keyboard from FRAME, each character held 3 frames and
    // let go 3 ('_' a space, '/' Enter, '<' and '>' the arrows; letters, digits, '-', '.', ',' and '\'' as themselves)
    struct Typing {
        uint64_t from;
        int player;
        std::string text;
    };
    std::vector<Typing> typings;
    // --auto-type: The Typing of the Dead plays itself (checks: its words shown, the stages gone through): with nothing
    // being typed, the first word the game is waiting for (a record of two pointers, to the text shown and its codes,
    // then the romaji or English to type as capitals) is typed as player 1
    bool autoType = false;
    std::string autoLast;
    int autoSame = 0;
    struct Poke {
        uint64_t from, count;
        uint32_t address;
        uint8_t value;
    };
    std::vector<Poke> pokes;
    std::vector<Poke> caps; // (--cap FRAME:ADDRESS:VALUE: a signed 16-bit word kept at most VALUE from FRAME on: a side's health)
    std::map<uint64_t, int> startOvers; // (--start-over FRAME:PLACE: a training session's Start over before that frame)
    FILE *soundHash = nullptr; // (--sound-hash FILE)
    std::string soundProgram;  // (--sound-program FILE)
    bool tracePc = false, frameHash = false, rewindTest = false;
    int wide = 0; // (--wide N: the widescreen feature's value, 1 the HUD at the edges, 2 the HUD where it is)
    uint64_t stateFrom = 0, stateTo = 0;
    unsigned rollbackFrames = 0;
    bool noDraw = false;
    Netplay::Settings netSettings;
    bool online = false;
    std::string hashLog;
    std::map<uint64_t, unsigned> asks; // (--ask)
    uint64_t trainAt = 0; // (--train-online)
    std::string cpuMode = "native", recordPath, wavPath, soundProbe;
    std::string blockList, blockCode; // (--block-code LIST OUT)
    std::string program;              // (--program FILE)
    unsigned recordStatic = 0;
    // A training session from the start (as the menu's Start does it), the game's features (name=N,...), and random
    // play from a frame on (for recording the blocks the game runs: tools/explore.sh)
    bool training = false, viewer = false, colorEditor = false;
    std::string forcedFeatures;
    struct FeatureChange {
        uint64_t frame;
        std::string name;
        int value;
    };
    std::vector<FeatureChange> featureChanges;
    struct Random {
        uint64_t seed = 0, from = 0;
        unsigned players = 0; // (bit 0 player 1, bit 1 player 2)
    } random;
    std::vector<int16_t> sound;
    FILE *matchLog = nullptr;
    bool matchExtras = false, matchRewind = false;
    rollback::State rewindTo;
    std::string matchRecord, matchReplay, matchOlder; // (--match-record FOLDER, --match-replay FILE)
    bool matchSeekTest = false;
    for (int i = 1; i < argc; i++) {
        const std::string a = argv[i];
        auto next = [&]() { return i + 1 < argc ? std::string(argv[++i]) : std::string(); };
        if (a == "--game") {
            configPath = next();
        } else if (a == "--roms") {
            romFolder = next();
        } else if (a == "--frames") {
            frames = strtoull(next().c_str(), nullptr, 0);
        } else if (a == "--dump-sound") {
            const std::string v = next();
            const size_t colon = v.find(':');
            soundDumps[strtoull(v.substr(0, colon).c_str(), nullptr, 0)] = v.substr(colon + 1);
        } else if (a == "--shot" || a == "--dump-ram") {
            const std::string v = next();
            const size_t colon = v.find(':');
            (a == "--shot" ? shots : dumps)[strtoull(v.substr(0, colon).c_str(), nullptr, 0)] = v.substr(colon + 1);
        } else if (a == "--log-ram") {
            const std::string v = next();
            const size_t one = v.find(':'), two = v.find(':', one + 1);
            logAddress = static_cast<uint32_t>(strtoul(v.substr(0, one).c_str(), nullptr, 16)) & (SH4::kRamSize - 1);
            logBytes = static_cast<uint32_t>(strtoul(v.substr(one + 1, two - one - 1).c_str(), nullptr, 0));
            logBytes = std::min(logBytes, SH4::kRamSize - logAddress);
            ramLog = fopen(v.substr(two + 1).c_str(), "wb");
        } else if (a == "--save-state") {
            const std::string v = next(); // FRAME:file (the board after FRAME, as --state-test saves it)
            const size_t colon = v.find(':');
            saveStates[strtoull(v.substr(0, colon).c_str(), nullptr, 0)] = v.substr(colon + 1);
        } else if (a == "--load-state") {
            loadState = next();
        } else if (a == "--sram") {
            sramFile = next();
        } else if (a == "--load-at") {
            const std::string v = next(); // FRAME:file (the run's frames go on being counted from where they were)
            const size_t colon = v.find(':');
            loadsAt[strtoull(v.substr(0, colon).c_str(), nullptr, 0)] = v.substr(colon + 1);
        } else if (a == "--poke") {
            unsigned long long f = 0, n = 0;
            unsigned addr = 0, value = 0;
            // FRAME:ADDRESS:BYTE[:COUNT] (each frame from FRAME on, or COUNT frames)
            sscanf(next().c_str(), "%llu:%x:%x:%llu", &f, &addr, &value, &n);
            pokes.push_back({f, n ? n : ~0ull, addr, static_cast<uint8_t>(value)});
        } else if (a == "--cap") {
            unsigned long long f = 0;
            unsigned addr = 0, value = 0;
            sscanf(next().c_str(), "%llu:%x:%x", &f, &addr, &value);
            caps.push_back({f, ~0ull, addr, static_cast<uint8_t>(std::min(value, 255u))});
        } else if (a == "--handoff") {
            // PREFIX[:PC]: when the game's code is first reached (0x0C021000 unless PC is given), the board as text
            // (PREFIX.txt), main RAM (PREFIX.ram), the battery RAM (PREFIX.sram) and a saved state (PREFIX.state); then the run ends
            const std::string v = next();
            const size_t colon = v.find(':');
            handoffPrefix = v.substr(0, colon);
            if (colon != std::string::npos) {
                handoffPc = static_cast<uint32_t>(strtoul(v.c_str() + colon + 1, nullptr, 16));
            }
        } else if (a == "--switch") {
            // FRAME:COUNT:test|service: the board's own switch held (checks)
            const std::string v = next();
            unsigned long long f = 0, n = 0;
            char which[16] = {};
            sscanf(v.c_str(), "%llu:%llu:%15s", &f, &n, which);
            switches.push_back({f, n, std::string(which) == "service"});
        } else if (a == "--render-digests") {
            digestPath = next(); // FILE: each render's scene digest (video/frame_digest.h), a line each
        } else if (a == "--coin") {
            coins[strtoull(next().c_str(), nullptr, 0)]++;
        } else if (a == "--type") {
            const std::string v = next();
            const size_t one = v.find(':'), two = one == std::string::npos ? one : v.find(':', one + 1);
            if (two == std::string::npos) {
                fprintf(stderr, "--type FRAME:PLAYER:TEXT\n");
                return 2;
            }
            typings.push_back({strtoull(v.substr(0, one).c_str(), nullptr, 0), atoi(v.substr(one + 1, two - one - 1).c_str()) == 2 ? 1 : 0,
                               v.substr(two + 1)});
        } else if (a == "--player-files") {
            playerFiles = next(); // (the game's own folder: runtime/romset.h)
        } else if (a == "--auto-type") {
            autoType = true;
        } else if (a == "--press") {
            Press p{};
            unsigned bits = 0;
            unsigned long long from = 0, count = 0;
            unsigned player = 1;
            sscanf(next().c_str(), "%llu:%llu:%x:%u", &from, &count, &bits, &player); // FRAME:COUNT:BITS[:PLAYER]
            p.from = from;
            p.count = count;
            p.bits = static_cast<uint16_t>(bits);
            p.player = player == 2 ? 1 : 0;
            presses.push_back(p);
        } else if (a == "--axis") {
            unsigned long long from = 0, count = 0;
            int axis = 0, value = 0;
            sscanf(next().c_str(), "%llu:%llu:%d:%d", &from, &count, &axis, &value);
            axes.push_back({from, count, std::clamp(axis, 0, 3), std::clamp(value, -32768, 32767)});
        } else if (a == "--aim") {
            // FRAME:COUNT:PLAYER:X:Y: a light-gun game's gun pointed at (X, Y) on the board's picture (outside 0-639,
            // 0-479: off the screen) from FRAME for COUNT frames; before and after, where the last one left it
            unsigned long long from = 0, count = 0;
            int player = 1, x = 320, y = 240;
            sscanf(next().c_str(), "%llu:%llu:%d:%d:%d", &from, &count, &player, &x, &y);
            aims.push_back({from, count, player == 2 ? 1 : 0, std::clamp(x, -1000, 2000), std::clamp(y, -1000, 2000)});
        } else if (a == "--log-analog") {
            analogLog = fopen(next().c_str(), "w");
        } else if (a == "--rollback-test") {
            // N: after each frame, back to the game as it was N frames before and those frames run again (online
            // play's rollback, at its most every frame): the frames' hashes must be a plain run's
            rollbackFrames = static_cast<unsigned>(atoi(next().c_str()));
        } else if (a == "--rewind-test") {
            rewindTest = true;
        } else if (a == "--state-test") {
            unsigned long long x = 0, y = 0;
            sscanf(next().c_str(), "%llu:%llu", &x, &y); // save at x, run to y, load, run to y again: the same?
            stateFrom = x;
            stateTo = y;
        } else if (a == "--trace-pc") {
            tracePc = true;
        } else if (a == "--cpu") {
            cpuMode = next(); // interp, blocks or native
        } else if (a == "--record-blocks") {
            recordPath = next();
        } else if (a == "--program") {
            program = next(); // (an SH-4 ELF run on the board in the game's place: tests/emulators)
        } else if (a == "--block-code") {
            blockList = next();
            blockCode = next();
        } else if (a == "--record-static") {
            recordStatic = static_cast<unsigned>(atoi(next().c_str())); // N: and blocks found by following the code, N steps
        } else if (a == "--viewer") { // (the model viewer from the start, as its page's Start does it: runtime/model.h)
            viewer = training = true;
        } else if (a == "--color-editor") {
            colorEditor = viewer = training = true;
        } else if (a == "--viewer-characters") { // (how many it has: tools/check_model_viewer.sh)
            printf("%zu\n", ThisGame().model ? ThisGame().model->characters.size() : size_t{0});
            return 0;
        } else if (a == "--saves") {
            model::SavesFolder(next());
        } else if (a == "--training") {
            training = true;
        } else if (a == "--features") {
            forcedFeatures = next(); // name,name=N,-name (as the game program takes them)
        } else if (a == "--feature-at") {
            const std::string v = next(); // FRAME:name=N (checks: a feature switched while running, as the menu does)
            const size_t colon = v.find(':'), equals = v.find('=');
            if (colon != std::string::npos && equals != std::string::npos) {
                featureChanges.push_back({strtoull(v.c_str(), nullptr, 0), v.substr(colon + 1, equals - colon - 1), atoi(v.c_str() + equals + 1)});
            }
        } else if (a == "--train-online") {
            trainAt = strtoull(next().c_str(), nullptr, 0); // (online, the host: training together from FRAME, every option on)
        } else if (a == "--ask") {
            unsigned long long at = 0;
            unsigned what = 0;
            sscanf(next().c_str(), "%llu:%u", &at, &what); // (online: FRAME:N, this side's player asks: 1 rematch, 2 pick again, 3 taken back)
            asks[at] = what & 3;
        } else if (a == "--random") {
            // SEED:FROM[:PLAYERS]: from FRAME on, the players (1, 2 or 3 for both) hold random sticks and buttons, now
            // and then a special's or super's motion
            unsigned long long seed = 0, from = 0;
            unsigned players = 1;
            sscanf(next().c_str(), "%llu:%llu:%u", &seed, &from, &players);
            random = {seed, from, players};
        } else if (a == "--frame-hash") {
            frameHash = true;
        } else if (a == "--no-draw") {
            noDraw = true; // (the board's renders not drawn, but for --shot's: the game's own time, as the game program's GPU leaves it)
        } else if (a == "--sound-program") {
            soundProgram = next();
        } else if (a == "--sound-hash") {
            soundHash = fopen(next().c_str(), "w");
        } else if (a == "--sound-probe") {
            soundProbe = next();
        } else if (a == "--wide") {
            wide = atoi(next().c_str());
        } else if (a == "--start-over") {
            // FRAME:PLACE: before that frame, the training session's Start over (PLACE as the "Start over at" row: 0-5)
            unsigned long long f = 0;
            int place = 0;
            sscanf(next().c_str(), "%llu:%d", &f, &place);
            startOvers[f] = place;
        } else if (a == "--hash-log") {
            hashLog = next(); // (online: each frame's hash once both players' controls for it are known, to compare)
        } else if (Netplay::Option(argc, argv, i, netSettings, online)) {
            // (--host, --join, --net-*: online play, this side's player's controls from --press and --random)
        } else if (a == "--match-record") {
            matchRecord = next();
        } else if (a == "--match-replay") {
            matchReplay = next();
        } else if (a == "--match-older") {
            matchOlder = next(); // (with --match-replay: the recording written to this file as state version 4 had it, no more)
        } else if (a == "--match-seek-test") {
            matchSeekTest = true;
        } else if (a == "--match-log") {
            matchLog = fopen(next().c_str(), "w"); // (the whole game's hash after each frame of a run kept, or of a replay)
        } else if (a == "--match-extras") {
            matchExtras = true; // (the controls that are no JVS bits at random too: axes, guns, keys)
        } else if (a == "--match-rewind") {
            matchRewind = true; // (the game taken back two seconds every twelve, as rewind does)
        } else if (a == "--card") {
            cardPath = next(); // (the card reader's card: game.cfg's card_reader)
        } else if (a == "--wav") {
            wavPath = next(); // (the AICA's output, 44.1 kHz stereo, the whole run)
        } else {
            fprintf(stderr, "unknown option %s\n", a.c_str());
            return 2;
        }
    }
    if (!blockList.empty()) {
        return BlockCode(configPath, romFolder, blockList, blockCode);
    }
    GameConfig config;
    std::string error;
    if (!ReadGameConfig(configPath, config, error)) {
        fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    auto naomi = std::make_unique<Naomi>();
    if (!LoadNaomiSet(romFolder, config, *naomi, error) || !naomi->Start(error)) {
        fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    naomi->cardReader.cardPath = cardPath;
    naomi->cpu.mode = cpuMode == "interp" ? SH4::Mode::Interpreter : cpuMode == "blocks" ? SH4::Mode::Blocks : SH4::Mode::Native;
    if (naomi->cpu.mode == SH4::Mode::Native) {
        naomi->cpu.InstallTranslations();
    }
    rewrite::Install(naomi->cpu, ThisGame().rewrites);
    if (ThisGame().onBoard) {
        ThisGame().onBoard(*naomi);
    }
    if (!program.empty()) {
        std::ifstream in(program, std::ios::binary);
        const std::vector<uint8_t> elf{std::istreambuf_iterator<char>(in), {}};
        auto word = [&](size_t at) {
            uint32_t v = 0;
            if (at + 4 <= elf.size()) {
                std::memcpy(&v, &elf[at], 4);
            }
            return v;
        };
        const uint32_t heads = word(28), count = word(44) & 0xFFFF;
        for (uint32_t i = 0; i < count; i++) {
            const uint32_t h = heads + i * 32, from = word(h + 4), to = word(h + 8) & 0x01FFFFFF, size = word(h + 16);
            if (word(h) == 1 && static_cast<size_t>(from) + size <= elf.size() && to + size <= SH4::kRamSize) {
                std::memcpy(naomi->RamWrite(to, size), &elf[from], size);
            }
        }
        naomi->cpu.mode = SH4::Mode::Interpreter;
        naomi->cpu.PC = word(24);
        constexpr uint32_t kResults = 0x0001F000;
        for (int f = 0; f < 600; f++) {
            naomi->RunFrame();
            uint32_t done;
            std::memcpy(&done, naomi->cpu.ram + kResults, 4);
            if (done == 0x444F4E45) {
                for (uint32_t i = 1; i <= 10; i++) {
                    std::memcpy(&done, naomi->cpu.ram + kResults + i * 4, 4);
                    printf("L %08X\n", done);
                }
                return 0;
            }
        }
        fprintf(stderr, "the program did not finish (pc %08X)\n", naomi->cpu.PC);
        return 1;
    }
    naomi->cpu.recording = !recordPath.empty();
    naomi->cpu.recordStatic = recordStatic;
    const char *interpretedPath = getenv("NAOMICOMP_INTERPRETED"); // FILE: the blocks interpreted, by address and count
    naomi->cpu.countInterpreted = interpretedPath && *interpretedPath;
    // The game's features (only with --features or --training: otherwise the board alone, as the checks run it)
    const bool withGame = training || !forcedFeatures.empty() || !featureChanges.empty() || !matchRecord.empty() || !matchReplay.empty();
    std::vector<int> features(AllFeatures().size(), 0);
    model::Use(&features);
    std::vector<std::string> featureNames;
    for (const recomp::FeatureInfo &f : AllFeatures()) {
        if (!NetPage(f.category)) {
            // (checked in every run of every game, online or not: the feature would be off in a match without a word)
            fprintf(stderr, "the feature %s is on the page %s, which port/netplay.cpp's NetPage does not name\n", f.name.c_str(), f.category.c_str());
            return 2;
        }
        featureNames.push_back(f.name);
    }
    for (size_t from = 0; !forcedFeatures.empty() && from <= forcedFeatures.size();) {
        const size_t comma = forcedFeatures.find(',', from);
        std::string name = forcedFeatures.substr(from, comma == std::string::npos ? std::string::npos : comma - from);
        const bool off = !name.empty() && name[0] == '-';
        if (off) {
            name.erase(0, 1);
        }
        int value = off ? 0 : 1;
        if (const size_t equals = name.find('='); equals != std::string::npos) {
            value = atoi(name.c_str() + equals + 1);
            name.resize(equals);
        }
        if (const size_t at = FeatureIndex(name); at < features.size()) {
            features[at] = value;
        } else {
            fprintf(stderr, "no feature %s\n", name.c_str());
            return 2;
        }
        if (comma == std::string::npos) {
            break;
        }
        from = comma + 1;
    }
    // (--shot and --save-state: the picture and the board after a frame, offline and online)
    const auto keepAsked = [&](uint64_t f) {
        if (const auto it = shots.find(f); it != shots.end()) {
            // (the wide picture, when the render the display shows was drawn wide: video/wide.h)
            if (const SoftRenderer::Wide *wide = naomi->renderer.WideFor(naomi->PvrRegisters()[0x50 / 4], naomi->Video().renders)) {
                WritePng(it->second.c_str(), wide->pixels.data(), static_cast<uint32_t>(wide->width),
                         static_cast<uint32_t>(wide->height));
            } else {
                // (turned upright, as the window shows it, for a game made for a monitor on its side: port/turn.h;
                // NAOMICOMP_SHOT_RAW=1 leaves it as the board draws it)
                static const int turn = getenv("NAOMICOMP_SHOT_RAW") ? 0 : port::QuarterTurns(config.count("rotate") ? atoi(config["rotate"].c_str()) : 0);
                int tw = static_cast<int>(naomi->pictureWidth), th = static_cast<int>(naomi->pictureHeight);
                std::vector<uint32_t> turned = port::Turned(naomi->picture.data(), tw, th, turn);
                if (session::Viewer() && model::ShownPanel().Any()) {
                    model::ShownPanel().Draw(turned.data(), tw, th, false);
                }
                if (static const bool drawBoxes = getenv("NAOMICOMP_DRAW_BOXES"); drawBoxes) {
                    // (checks: the features' boxes outlined in the picture written, which otherwise leaves them out; on
                    // the picture as shown, as the readout lays them out)
                    const int w = tw, h = th;
                    for (const HudBox &box : Boxes()) {
                        if (box.line) {
                            const float ax = box.left * w, ay = box.top * h, bx = box.right * w, by = box.bottom * h;
                            const int steps = static_cast<int>(std::max(std::abs(bx - ax), std::abs(by - ay))) + 1;
                            for (int n = 0; n <= steps; n++) {
                                const int x = static_cast<int>(ax + (bx - ax) * n / steps), y = static_cast<int>(ay + (by - ay) * n / steps);
                                if (x >= 0 && x < w && y >= 0 && y < h) {
                                    turned[static_cast<size_t>(y) * w + x] = 0xFF000000u | (static_cast<uint32_t>(box.b) << 16) | (static_cast<uint32_t>(box.g) << 8) | box.r;
                                }
                            }
                            continue;
                        }
                        const int x0 = static_cast<int>(box.left * w), x1 = static_cast<int>(box.right * w);
                        const int y0 = static_cast<int>(box.top * h), y1 = static_cast<int>(box.bottom * h);
                        const uint32_t colour = 0xFF000000u | (static_cast<uint32_t>(box.b) << 16) | (static_cast<uint32_t>(box.g) << 8) | box.r;
                        for (int y = std::max(y0, 0); y <= y1 && y < h; y++) {
                            for (int x = std::max(x0, 0); x <= x1 && x < w; x++) {
                                const float dx = static_cast<float>(x) - 0.5f * static_cast<float>(x0 + x1);
                                const float dy = static_cast<float>(y) - 0.5f * static_cast<float>(y0 + y1);
                                const float rr = 0.5f * static_cast<float>(x1 - x0), d2 = dx * dx + dy * dy;
                                if (box.round ? d2 <= rr * rr && (box.fill || d2 >= (rr - 1) * (rr - 1))
                                              : x == x0 || x == x1 || y == y0 || y == y1) {
                                    turned[static_cast<size_t>(y) * w + x] = colour;
                                }
                            }
                        }
                    }
                }
                WritePng(it->second.c_str(), turned.data(), static_cast<uint32_t>(tw), static_cast<uint32_t>(th));
            }
        }
        if (const auto it = saveStates.find(f); it != saveStates.end()) {
            std::vector<uint8_t> saved, packed;
            Archive ar(saved, true);
            naomi->Serialize(ar);
            if (training) {
                session::State(ar); // (the training session after the board, as the game's save states have it)
            }
            if (PackState(saved, packed)) {
                if (FILE *out = fopen(it->second.c_str(), "wb")) {
                    fwrite(packed.data(), 1, packed.size(), out);
                    fclose(out);
                }
            }
        }
    };
    // Match replays (port/match_replay.h): kept as the game keeps them, or one played back
    port::MatchReplays replays;
    replays.naomi = &naomi;
    replays.features = &features;
    replays.game = config.count("id") ? config["id"] : "naomi";
    replays.version = kVersion;
    replays.headless = true;
    if (!matchRecord.empty()) {
        replays.folder = matchRecord + "/";
        if (const size_t at = FeatureIndex("match_replays"); at < features.size()) {
            features[at] = 1;
        }
    }
    if (training) {
        if (!ThisGame().session) {
            fprintf(stderr, "no training sessions in this build's game\n");
            return 2;
        }
        if (viewer && !ThisGame().model) {
            fprintf(stderr, "no model viewer in this build's game\n");
            return 2;
        }
        viewer ? session::BeginViewer(colorEditor) : session::Begin();
    }
    // Random play: a stick and buttons held a while, or a motion (quarter and half circles, dragon punches, charges,
    // doubled for supers, either way round) ending in buttons
    struct RandomPlayer {
        uint64_t state = 0;
        std::vector<uint16_t> queue;
        uint32_t Next() {
            state = state * 6364136223846793005ull + 1442695040888963407ull;
            return static_cast<uint32_t>(state >> 33);
        }
        uint16_t Frame() {
            if (queue.empty()) {
                constexpr uint16_t U = 0x2000, D = 0x1000, L = 0x0800, R = 0x0400;
                const uint16_t buttons[6] = {0x0200, 0x0100, 0x0080, 0x0040, 0x0020, 0x0010};
                uint16_t press = 0;
                for (uint32_t b = 0, n = 1 + Next() % 3; b < n; b++) {
                    press |= buttons[Next() % 6];
                }
                if (Next() % 10 < 4) {
                    const bool flip = Next() & 1;
                    const uint16_t F = flip ? L : R, B = flip ? R : L;
                    static const char *const motions[] = {"236", "214", "623", "421", "41236", "63214", "236236", "214214",
                                                          "46", "28", "41236987", "6", "4"};
                    const char *m = motions[Next() % (sizeof(motions) / sizeof(motions[0]))];
                    for (const char *c = m; *c; c++) {
                        // (numpad notation, 6 forward; a charge's first direction held long)
                        const int d = *c - '0';
                        uint16_t stick = 0;
                        stick |= d >= 7 ? U : d <= 3 ? D : 0;
                        stick |= d % 3 == 0 ? F : d % 3 == 1 ? B : 0;
                        const bool charge = (c[0] == '4' && c[1] == '6') || (c[0] == '2' && c[1] == '8');
                        for (unsigned k = 0, hold = charge ? 45 : 2; k < hold; k++) {
                            queue.push_back(stick);
                        }
                    }
                    for (uint32_t k = 0, n = 2 + Next() % 5; k < n; k++) {
                        queue.push_back(static_cast<uint16_t>(queue.back() | press));
                    }
                } else {
                    const uint16_t sticks[9] = {0, U, D, L, R, U | L, U | R, D | L, D | R};
                    const uint16_t stick = sticks[Next() % 9];
                    const uint16_t held = static_cast<uint16_t>(stick | (Next() % 3 ? press : 0) | (Next() % 60 == 0 ? 0x8000 : 0));
                    for (uint32_t k = 0, n = 1 + Next() % 20; k < n; k++) {
                        queue.push_back(held);
                    }
                }
                std::reverse(queue.begin(), queue.end());
            }
            const uint16_t v = queue.back();
            queue.pop_back();
            return v;
        }
    } randomPlayers[2];
    // (random play in a light-gun game: each random player's gun moved to another place on the screen every 12 frames,
    // made from the seed and the frame alone, so a frame run again points where it did)
    const auto randomAim = [&](int k, uint64_t f, int16_t (&aim)[2]) {
        uint64_t z = random.seed * 0x9E3779B97F4A7C15ull + (f / 12) * 2 + static_cast<uint64_t>(k) + 1;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        z ^= z >> 31;
        aim[0] = static_cast<int16_t>(40 + z % 561);
        aim[1] = static_cast<int16_t>(40 + (z >> 20) % 401);
    };
    randomPlayers[0].state = random.seed * 2 + 1;
    randomPlayers[1].state = random.seed * 2 + 2;
    if (!handoffPrefix.empty()) {
        naomi->cpu.stopPc = handoffPc;
        naomi->cpu.onStopPc = [&]() {
            if (FILE *out = fopen((handoffPrefix + ".txt").c_str(), "w")) {
                naomi->Describe(out);
                fclose(out);
            }
            if (FILE *out = fopen((handoffPrefix + ".ram").c_str(), "wb")) {
                fwrite(naomi->ram.data(), 1, naomi->ram.size(), out);
                fclose(out);
            }
            if (FILE *out = fopen((handoffPrefix + ".sram").c_str(), "wb")) {
                fwrite(naomi->sram.data(), 1, naomi->sram.size(), out);
                fclose(out);
            }
            std::vector<uint8_t> saved, packed;
            Archive ar(saved, true);
            naomi->Serialize(ar);
            if (PackState(saved, packed)) {
                if (FILE *out = fopen((handoffPrefix + ".state").c_str(), "wb")) {
                    fwrite(packed.data(), 1, packed.size(), out);
                    fclose(out);
                }
            }
            fprintf(stderr, "handoff: at %08X, cycle %llu\n", naomi->cpu.PC, static_cast<unsigned long long>(naomi->cpu.cycles));
            handedOff = true;
        };
    }
    if (noDraw) {
        // (but for the frames up to a picture asked for with --shot)
        naomi->onRender = [&naomi, &shots](Pvr &pvr) {
            if (const auto next = shots.lower_bound(naomi->frame); next != shots.end() && next->first - naomi->frame < 12) {
                naomi->DrawSoft(pvr);
            }
        };
    }
    FILE *digests = digestPath.empty() ? nullptr : fopen(digestPath.c_str(), "w");
    if (digests) {
        naomi->onRender = [&naomi, digests](Pvr &pvr) {
            ta::Scene scene(pvr);
            scene.Parse(pvr.renderData);
            const FrameDigest d = DigestScene(scene);
            fprintf(digests, "%llu", static_cast<unsigned long long>(naomi->frame));
            for (int i = 0; i < 5; i++) {
                fprintf(digests, " %u:%016llX", d.triangles[i], static_cast<unsigned long long>(d.lists[i]));
            }
            fprintf(digests, " tex %u\n", d.textures);
            naomi->DrawSoft(pvr);
        };
    }
    uint64_t firstFrame = 0;
    if (!sramFile.empty()) {
        FILE *in = fopen(sramFile.c_str(), "rb");
        const bool read = in && fread(naomi->sram.data(), 1, naomi->sram.size(), in) == naomi->sram.size();
        if (in) {
            fclose(in);
        }
        if (!read) {
            fprintf(stderr, "could not load %s\n", sramFile.c_str());
            return 1;
        }
    }
    // A state's file put on the board: one of --save-state's, or one of the game's program (its save slots, --state-out).
    // False: it can't be read, or is another game's (the board may then be half the state's)
    const auto putState = [&](const std::string &path) {
        std::vector<uint8_t> saved;
        if (FILE *in = fopen(path.c_str(), "rb")) {
            fseek(in, 0, SEEK_END);
            saved.resize(static_cast<size_t>(ftell(in)));
            fseek(in, 0, SEEK_SET);
            if (fread(saved.data(), 1, saved.size(), in) != saved.size()) {
                saved.clear();
            }
            fclose(in);
        }
        if (saved.empty() || !UnpackState(saved)) {
            return false;
        }
        Archive ar(saved, false);
        if (HasStateHead(saved)) {
            ar.version = ReadStateHead(ar, config.count("id") ? config["id"] : "naomi");
            if (!ar.version) {
                return false;
            }
        }
        naomi->Serialize(ar);
        if (!ar.Ok()) {
            return false;
        }
        if (training) {
            // (the session as it was saved after the board; a state without it: the session on where the state is, not
            // driven to the select screen again, which would hold the controls at nothing)
            session::State(ar);
            if (!ar.Ok()) {
                session::Resume();
            }
        }
        return true;
    };
    if (!loadState.empty()) {
        if (!putState(loadState)) {
            fprintf(stderr, "could not load %s\n", loadState.c_str());
            return 1;
        }
        firstFrame = naomi->frame;
        fprintf(stderr, "state: loaded %s at frame %llu\n", loadState.c_str(), static_cast<unsigned long long>(firstFrame));
    }
    if (!soundProbe.empty()) {
        return SoundProbe(*naomi, soundProbe, wavPath);
    }
    naomi->aica.keepProgram = !soundProgram.empty();
    const auto start = std::chrono::steady_clock::now();
    // One frame: its controls, the switches and pokes, the game's features, the board's frame
    // (each frame's controls, for a frame run again: all of them, some bytes a frame, so a --state-test window of any
    // length runs again with random play's own. Letting the oldest go once erased the entry just made for a frame
    // run again from before them, and its controls were read from freed memory)
    std::map<uint64_t, std::array<uint16_t, 2>> heldAt;
    auto step = [&](uint64_t f) {
        bool coined = false; // (match replays: a coin this frame)
        if (const auto it = coins.find(f); it != coins.end()) {
            naomi->mie.inputs.coins[0] += static_cast<uint16_t>(it->second);
            coined = true;
        }
        // (a frame run again has the controls it had: random play's are not made again)
        auto known = heldAt.find(f);
        if (known == heldAt.end()) {
            std::array<uint16_t, 2> made{};
            for (const Press &p : presses) {
                if (f >= p.from && f < p.from + p.count) {
                    made[p.player] |= p.bits;
                }
            }
            for (int k = 0; k < 2; k++) {
                if ((random.players >> k & 1) && f >= random.from) {
                    made[k] |= randomPlayers[k].Frame();
                }
            }
            known = heldAt.emplace(f, made).first;
        }
        const std::array<uint16_t, 2> held = known->second;
        naomi->mie.inputs.player[0] = held[0];
        naomi->mie.inputs.player[1] = held[1];
        if (!axes.empty()) {
            for (int k = 0; k < 4; k++) {
                naomi->mie.inputs.padAxes[k] = 0;
            }
            for (const Axis &x : axes) {
                if (f >= x.from && f < x.from + x.count) {
                    naomi->mie.inputs.padAxes[x.axis] = static_cast<int16_t>(x.value);
                }
            }
        }
        for (const Aim &x : aims) {
            if (f >= x.from && f < x.from + x.count) {
                naomi->mie.inputs.aim[x.player][0] = static_cast<int16_t>(x.x);
                naomi->mie.inputs.aim[x.player][1] = static_cast<int16_t>(x.y);
            }
        }
        // (random play in a light-gun game: each random player's gun moves to another place on the screen every 12
        // frames, made from the seed and the frame alone, so a frame run again points where it did)
        if (naomi->lightGuns) {
            for (int k = 0; k < 2; k++) {
                if ((random.players >> k & 1) && f >= random.from) {
                    randomAim(k, f, naomi->mie.inputs.aim[k]);
                }
            }
        }
        // (the keyboards: the key each typing holds this frame, as a USB HID usage code)
        for (int k = 0; k < 2; k++) {
            std::memset(naomi->mie.inputs.keys[k], 0, 6);
            naomi->mie.inputs.keyModifiers[k] = 0;
        }
        if (autoType && f % 10 == 0) {
            bool busy = false;
            for (const Typing &t : typings) {
                busy = busy || (f >= t.from && (f - t.from) / 6 < t.text.size());
            }
            const std::vector<uint8_t> &ram = naomi->ram;
            for (size_t o = 0x00F00000; !busy && o + 72 < ram.size(); o += 4) {
                uint32_t p1, p2;
                std::memcpy(&p1, &ram[o], 4);
                std::memcpy(&p2, &ram[o + 4], 4);
                if ((p1 >> 24) != 0x0C || p2 <= p1 || p2 - p1 > 0x400 || !ram[p1 & (ram.size() - 1)]) {
                    continue;
                }
                std::string text;
                size_t k = o + 8;
                for (; k < o + 72 && ram[k]; k++) {
                    const char c = static_cast<char>(ram[k]);
                    if (!(isupper(static_cast<unsigned char>(c)) || isdigit(static_cast<unsigned char>(c)) || strchr(" ,.'!?-", c))) {
                        break;
                    }
                    text += c == ' ' ? '_' : c;
                }
                if (!text.empty() && k < o + 72 && !ram[k]) {
                    // (the same word again and again: another word, begun by a key too many, holds the keyboard. Every
                    // letter in turn ends it)
                    autoSame = text == autoLast ? autoSame + 1 : 0;
                    autoLast = text;
                    typings.push_back({f + 1, 0, autoSame % 6 == 5 ? "abcdefghijklmnopqrstuvwxyz" : text});
                    printf("auto-type %llu %s\n", static_cast<unsigned long long>(f), text.c_str());
                    busy = true;
                }
            }
        }
        for (const Typing &t : typings) {
            if (f < t.from || (f - t.from) / 6 >= t.text.size() || (f - t.from) % 6 >= 3) {
                continue;
            }
            const char c = static_cast<char>(tolower(static_cast<unsigned char>(t.text[(f - t.from) / 6])));
            uint8_t code = 0;
            bool shift = false;
            // (as typed on a US keyboard, then moved to the Japanese keyboard's keys, as the window does: port/jp_keys.h)
            static const struct { char c; uint8_t code; bool shift; } kShifted[] = {
                {'!', 30, true}, {'?', 56, true}, {'"', 52, true}, {'&', 36, true}, {'(', 38, true}, {')', 39, true},
                {':', 51, true}, {';', 51, false}, {'$', 33, true}, {'%', 34, true}, {'#', 32, true}, {'@', 31, true}};
            for (const auto &k : kShifted) {
                if (c == k.c) {
                    code = k.code;
                    shift = k.shift;
                }
            }
            if (code) {
            } else if (c >= 'a' && c <= 'z') {
                code = static_cast<uint8_t>(4 + (c - 'a'));
            } else if (c >= '1' && c <= '9') {
                code = static_cast<uint8_t>(30 + (c - '1'));
            } else if (c == '0') {
                code = 39;
            } else if (c == '_') {
                code = 44;
            } else if (c == '/') {
                code = 40;
            } else if (c == '-') {
                code = 45;
            } else if (c == '.') {
                code = 55;
            } else if (c == ',') {
                code = 54;
            } else if (c == '\'') {
                code = 52;
            } else if (c == '>' || c == '<') {
                code = c == '>' ? 0x4F : 0x50;
            }
            const port::JpKey jp = port::UsToJp(code, shift);
            naomi->mie.inputs.keys[t.player][0] = jp.code;
            naomi->mie.inputs.keyModifiers[t.player] = jp.shifted ? 0x02 : 0;
        }
        naomi->mie.inputs.testSwitch = naomi->mie.inputs.serviceSwitch = false;
        for (const Switch &w : switches) {
            if (f >= w.from && f < w.from + w.count) {
                (w.service ? naomi->mie.inputs.serviceSwitch : naomi->mie.inputs.testSwitch) = true;
            }
        }
        // (the test switch on the I/O board's system byte too, as the game program has F2: a game's own test menu reads it)
        naomi->mie.inputs.system = naomi->mie.inputs.testSwitch ? 0x80 : 0;
        for (const Poke &p : pokes) {
            if (f >= p.from && f - p.from < p.count) {
                *naomi->RamWrite(p.address, 1) = p.value;
            }
        }
        for (const Poke &p : caps) {
            uint8_t *w = naomi->RamWrite(p.address & ~1u, 2);
            if (f >= p.from && static_cast<int16_t>(w[0] | w[1] << 8) > p.value) {
                w[0] = p.value;
                w[1] = 0;
            }
        }
        if (const auto it = startOvers.find(f); it != startOvers.end()) {
            int place = it->second;
            fprintf(stderr, "start over (%d): %s\n", place, session::StartOver(*naomi, 0, place) ? "done" : "no round kept");
        }
        naomi->nativeVideo.SetWide({wide != 0, wide == 1});
        std::vector<int> values;
        if (matchRewind && f % 720 == 500) {
            rollback::Keep(*naomi, rewindTo);
        } else if (matchRewind && f % 720 == 620 && !rewindTo.Empty()) {
            const JvsInputs held = naomi->mie.inputs;
            rollback::PutBack(*naomi, rewindTo);
            JvsInputs &in = naomi->mie.inputs; // (this frame's controls; the coins and the analog channels are the game's:
            const JvsInputs was = in;          // a driving game's wheel goes on from where it is)
            in = held;
            std::copy(std::begin(was.coins), std::end(was.coins), in.coins);
            std::copy(std::begin(was.analog), std::end(was.analog), in.analog);
            replays.Rewound();
        }
        if (matchExtras) {
            static uint32_t seed = 99;
            seed = seed * 1103515245u + 12345u;
            JvsInputs &in = naomi->mie.inputs;
            if (f % 7 == 0) {
                in.padAxes[(seed >> 8) % 4] = static_cast<int16_t>((seed >> 12) & 0x7FFF);
                in.aim[(seed >> 9) & 1][0] = static_cast<int16_t>((seed >> 11) % 640);
                in.aim[(seed >> 10) & 1][1] = static_cast<int16_t>((seed >> 13) % 480);
            }
            if (naomi->mapleKeyboards) {
                in.keys[0][0] = f % 6 < 3 ? static_cast<uint8_t>(4 + (seed >> 14) % 26) : 0;
            }
        }
        if (!matchRecord.empty() && !rollbackFrames) {
            replays.Before({static_cast<uint16_t>(naomi->mie.inputs.player[0] | (coined ? 1 : 0)), naomi->mie.inputs.player[1]}, !training);
        }
        if (withGame) {
            const size_t stageAt = FeatureIndex(session::kStage);
            session::BeforeFrame(*naomi, naomi->mie.inputs, stageAt < features.size() ? features[stageAt] : 0);
            for (const FeatureChange &change : featureChanges) {
                if (change.frame == f) {
                    if (const size_t at = FeatureIndex(change.name); at < features.size()) {
                        features[at] = change.value;
                    }
                }
            }
            values = features;
            session::Values(values, featureNames);
            SetFrame(*naomi, values);
        }
        // (NAOMICOMP_SILENCE_MUSIC=1, checks: the music's voices left unheard as a custom soundtrack leaves them, to hear
        // what is left in --wav)
        if (static const bool silenceMusic = getenv("NAOMICOMP_SILENCE_MUSIC") != nullptr; silenceMusic) {
            naomi->aica.Core().silenced = ThisGame().musicVoices;
            naomi->aica.Core().silencedEffects = 0xFFFF;
        }
        // (NAOMICOMP_SET_LOG=1, checks: the game's match result for online sets, and whether both sides are people's,
        // each time either changes: Game::matchResult, Game::versus)
        static const bool setLog = getenv("NAOMICOMP_SET_LOG") && ThisGame().matchResult;
        const bool versusBefore = setLog && ThisGame().versus && ThisGame().versus(*naomi);
        naomi->RunFrame();
        if (setLog) {
            static int lastResult = -2, lastVersus = -1;
            const int result = ThisGame().matchResult(*naomi);
            if (result != lastResult || int(versusBefore) != lastVersus) {
                fprintf(stderr, "set %llu: result %d, versus %d\n", static_cast<unsigned long long>(f), result, int(versusBefore));
                lastResult = result, lastVersus = versusBefore;
            }
        }
        if (withGame) {
            if (ThisGame().afterFrame) {
                ThisGame().afterFrame(*naomi, values);
            }
            if (static const bool printHud = getenv("NAOMICOMP_PRINT_HUD"); printHud) {
                // (checks: the features' lines over the picture, which the pictures here leave out, when they change)
                static std::string last;
                std::string now;
                for (const HudLine &line : Hud()) {
                    now += " | " + line.text;
                }
                if (now != last) {
                    fprintf(stderr, "hud %llu%s\n", static_cast<unsigned long long>(f), now.c_str());
                    last = now;
                }
            }
            session::AfterFrame(*naomi);
        }
        if (!matchRecord.empty() && !rollbackFrames) {
            replays.After();
        }
        if (matchLog) {
            fprintf(matchLog, "%llu %08X\n", static_cast<unsigned long long>(naomi->frame), rollback::Hash(*naomi));
        }
    };
    // A frame of a replay being played: as the game program runs one (port/main.cpp)
    replays.run = [&](const port::MatchReplays::Pads &pads, bool) {
        JvsInputs &in = naomi->mie.inputs;
        for (int k = 0; k < 2; k++) {
            in.coins[0] = static_cast<uint16_t>(in.coins[0] + (pads[k] & 1));
            in.player[k] = static_cast<uint16_t>(pads[k] & ~1u);
        }
        replays.Give(in);
        in.testSwitch = in.serviceSwitch = false;
        naomi->nativeVideo.SetWide({wide != 0, wide == 1});
        const size_t stageAt = FeatureIndex(session::kStage);
        session::BeforeFrame(*naomi, in, stageAt < features.size() ? features[stageAt] : 0);
        std::vector<int> values = features;
        session::Values(values, featureNames);
        replays.ViewerValues(values);
        SetFrame(*naomi, values);
        naomi->RunFrame();
        if (ThisGame().afterFrame) {
            ThisGame().afterFrame(*naomi, values);
        }
        session::AfterFrame(*naomi);
        if (matchLog) {
            fprintf(matchLog, "%llu %08X\n", static_cast<unsigned long long>(naomi->frame), rollback::Hash(*naomi));
        }
    };
    if (!matchReplay.empty() && !matchOlder.empty()) {
        std::string error;
        const bool ok = replays.WriteOlder(matchReplay, 4, matchOlder, error);
        fprintf(stderr, "--match-older: %s\n", ok ? "written" : error.c_str());
        return ok ? 0 : 1;
    }
    if (!matchReplay.empty()) {
        return port::MatchReplayCheck(replays, matchReplay, matchSeekTest);
    }
    if (online) {
        // Online play (netplay.h), for checks: this side's player's controls as --press and --random give them (the
        // other player's from the other copy), each frame drawn by the software renderer as a plain run's are
        BoardNetGame game;
        game.naomi = &naomi;
        game.features = &features;
        game.id = config.count("id") ? config["id"] : "naomi";
        game.name = config.count("name") ? config["name"] : game.id;
        game.set = config.count("rom_set") ? config["rom_set"] : game.id;
        game.asks = Again::Has();
        Again again;
        game.forViewers = [&](uint64_t at) { return again.ForViewers(at); };
        game.asViewer = [&](const std::vector<uint8_t> &state, const std::vector<uint8_t> &more) { return again.AsViewer(state, more); };
        game.training = [&again] { return again.Training(); };
        again.said = [&](int player, Again::Ask ask) {
            fprintf(stderr, "online: again: frame %llu, player %d, %d\n", static_cast<unsigned long long>(naomi->frame), player + 1, ask);
        };
        game.step = [&](const uint16_t players[2], bool) {
            JvsInputs &in = naomi->mie.inputs;
            uint16_t held[2] = {players[0], players[1]};
            again.Before(*naomi, held, features);
            for (int k = 0; k < 2; k++) {
                in.coins[0] = static_cast<uint16_t>(in.coins[0] + (held[k] & 1)); // (0x0001: a coin)
                in.player[k] = static_cast<uint16_t>(held[k] & ~3u); // (0x0002: Reset game's, port/bindings.h, is not the game's)
            }
            in.testSwitch = in.serviceSwitch = false;
            naomi->nativeVideo.SetWide({wide != 0, wide == 1});
            std::vector<int> values;
            if (withGame) {
                const size_t stageAt = FeatureIndex(session::kStage);
                session::BeforeFrame(*naomi, in, stageAt < features.size() ? features[stageAt] : 0);
                values = features;
                session::Values(values, featureNames);
                SetFrame(*naomi, values);
            }
            naomi->RunFrame();
            if (withGame) {
                if (ThisGame().afterFrame) {
                    ThisGame().afterFrame(*naomi, values);
                }
                session::AfterFrame(*naomi);
            }
            again.After(*naomi);
        };
        if (!hashLog.empty()) {
            game.hashFile = fopen(hashLog.c_str(), "w");
        }
        Netplay net(netSettings);
        if (!matchRecord.empty()) {
            // (match replays: the frames both sides have the real controls for, as the game program keeps them)
            game.wantStates = [&replays] { return replays.WantStates(); };
            game.confirmed = [&replays, &net](uint64_t at, const uint16_t players[2], bool hashed, uint32_t hash, const rollback::State *before) {
                const std::string other = net.Name(1 - net.Local());
                replays.Confirmed(at, players, hashed, hash, before, other.empty() ? "Online" : "Online vs " + other);
            };
        }
        std::string why;
        naomi->StartupReady(); // (the cartridge's key search hurried, beside the wait for the other player)
        int state = net.Begin(game, why) ? 0 : -1;
        while (state == 0 && (state = net.Waiting(game, why)) == 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        if (state < 0) {
            fprintf(stderr, "online: %s\n", why.c_str());
            return 1;
        }
        // The game made ready before its first frame (the key, as main.cpp waits too), the connection kept meanwhile
        const auto readying = std::chrono::steady_clock::now();
        while (!naomi->StartupReady()) {
            if (!net.Hold()) {
                fprintf(stderr, "online: %s\n", net.ended.c_str());
                return 1;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        if (const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - readying).count(); ms > 100) {
            fprintf(stderr, "online: the game made ready in %lld ms, the match held meanwhile\n", static_cast<long long>(ms));
        }
        const int me = net.Local();
        again.host = net.Hosting() ? me : 1 - me;
        int16_t netAim[2] = {320, 240}; // (this side's gun as the game has it, made of the moves sent)
        const auto began = std::chrono::steady_clock::now();
        for (uint64_t f = naomi->frame; f < frames;) {
            if (!net.Ready(f)) {
                if (!net.ended.empty()) {
                    break;
                }
                std::this_thread::sleep_for(std::chrono::microseconds(500));
                continue;
            }
            uint16_t held = 0;
            for (const Press &p : presses) {
                if (p.player == me && f >= p.from && f < p.from + p.count) {
                    held |= p.bits;
                }
            }
            if ((random.players >> me & 1) && f >= random.from) {
                held |= randomPlayers[me].Frame();
            }
            if (const auto it = coins.find(f); it != coins.end() && me == 0) {
                held |= 1; // (a coin, from player 1's side)
            }
            if (naomi->lightGuns) {
                // (this side's gun, as the port sends it: a move toward where --aim or random play points, runtime/gun_aim.h)
                int16_t to[2] = {320, 240};
                bool aimed = false;
                for (const Aim &x : aims) {
                    if (x.player == me && f >= x.from && f < x.from + x.count) {
                        to[0] = static_cast<int16_t>(x.x);
                        to[1] = static_cast<int16_t>(x.y);
                        aimed = true;
                    }
                }
                if (!aimed && (random.players >> me & 1) && f >= random.from) {
                    randomAim(me, f, to);
                    aimed = true;
                }
                if (aimed) {
                    const uint16_t move = gun_aim::Move(netAim[0], netAim[1], std::clamp<int>(to[0], 0, 639), std::clamp<int>(to[1], 0, 479));
                    gun_aim::Apply(move, netAim[0], netAim[1]);
                    held = static_cast<uint16_t>((held & ~gun_aim::kBits) | move);
                }
            }
            if (game.asks) {
                held = Again::Plain(held);
                if (const auto it = asks.find(f); it != asks.end()) {
                    held = Again::Controls(static_cast<Again::Ask>(it->second));
                } else if (trainAt && f >= trainAt && f - trainAt < 2 * (Again::Options().size() + 1)) {
                    // (every option of the training on, then the training)
                    const uint64_t n = f - trainAt, option = n / 2;
                    const bool last = option == Again::Options().size();
                    held = Again::ByteOf(n % 2 ? 1 : last ? Again::kTraining : static_cast<uint8_t>(option));
                }
            }
            net.Frame(game, held);
            naomi->aica.audio.clear();
            keepAsked(f); // (the frame as this side has it now: a late control may still run it again)
            f++;
        }
        net.Report(true);
        net.Leave();
        if (game.hashFile) {
            fclose(game.hashFile);
        }
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
        fprintf(stderr, "online: %s; %llu frames in %.1f s; %llu rollbacks, %llu frames run again\n",
                net.ended.empty() ? "played to the end" : net.ended.c_str(), static_cast<unsigned long long>(naomi->frame), seconds,
                static_cast<unsigned long long>(net.Rollbacks()), static_cast<unsigned long long>(net.Rerun()));
        return net.failed ? 1 : 0;
    }
    // --rollback-test: the game kept before each frame, and the time keeping and putting it back took
    std::vector<rollback::State> keptStates(rollbackFrames + 1); // (a page at a time, as online play keeps them)
    double keepSeconds = 0, putBackSeconds = 0, rerunSeconds = 0;
    uint64_t keeps = 0, putBacks = 0, rerunFrames = 0;
    size_t keptSize = 0;
    using Clock = std::chrono::steady_clock;
    const auto since = [](Clock::time_point t) { return std::chrono::duration<double>(Clock::now() - t).count(); };
    // (checks: where two keepings of the game differ, by byte, with where the parts that mark themselves begin)
    const auto reportDiff = [&](const char *what, uint64_t f, const std::vector<uint8_t> &before, const std::vector<uint8_t> &after) {
        size_t at = 0;
        while (at < before.size() && at < after.size() && before[at] == after[at]) {
            at++;
        }
        size_t differing = 0;
        for (size_t i = 0; i < std::min(before.size(), after.size()); i++) {
            differing += before[i] != after[i];
        }
        fprintf(stderr, "%s: frame %llu: the game differs: sizes %zu %zu, first at byte %zu, %zu bytes differ (main RAM %zu, sound RAM %zu, "
                        "backup %zu bytes)\n",
                what, static_cast<unsigned long long>(f), before.size(), after.size(), at, differing, naomi->ram.size(), naomi->soundRam.size(),
                naomi->sram.size());
        for (const uint32_t mark : {0x53483420u, 0x4E564944u, 0x4E425244u, 0x5452414Eu}) {
            for (size_t i = 41975836; i + 4 <= before.size(); i++) {
                uint32_t v;
                memcpy(&v, &before[i], 4);
                if (v == mark) {
                    fprintf(stderr, "  mark %08X at %zu\n", mark, i);
                    break;
                }
            }
        }
        unsigned shown = 0;
        for (size_t i = at; i < before.size() && i < after.size() && shown < 24; i++) {
            if (before[i] != after[i]) {
                fprintf(stderr, "  byte %zu: %02X then %02X\n", i, before[i], after[i]);
                shown++;
            }
        }
    };
    // (NAOMICOMP_WATCH: a line before each frame's writes, so they can be timed)
    static const bool watchFrames = getenv("NAOMICOMP_WATCH") != nullptr;
    uint64_t loadedBefore = firstFrame; // (the last --load-at's frame: a rollback goes no farther back, as online play loads none)
    for (uint64_t f = firstFrame; f < frames; f++) {
        if (const auto it = loadsAt.find(f); it != loadsAt.end()) {
            loadedBefore = f;
            const bool ok = putState(it->second);
            fprintf(stderr, "state: %s %s before frame %llu (the board's frame now %llu)\n", ok ? "loaded" : "could not load",
                    it->second.c_str(), static_cast<unsigned long long>(f), static_cast<unsigned long long>(naomi->frame));
        }
        if (watchFrames) {
            fprintf(stderr, "frame %llu\n", static_cast<unsigned long long>(f));
        }
        if (rollbackFrames) {
            const auto t = Clock::now();
            rollback::Keep(*naomi, keptStates[f % keptStates.size()]);
            keepSeconds += since(t);
            keeps++;
            keptSize = keptStates[f % keptStates.size()].data.size();
            for (const rollback::State::Memory &m : keptStates[f % keptStates.size()].memories) {
                keptSize += m.bytes.size();
            }
        }
        step(f);
        if (viewer) {
            static bool there = false;
            if (session::Viewer() && !session::Driving() && !there) {
                fprintf(stderr, "viewer: there at frame %llu\n", static_cast<unsigned long long>(f));
            }
            there = session::Viewer() && !session::Driving();
            if (model::Reported()) {
                break;
            }
        }
        // (NAOMICOMP_PAGE_TRACE=FROM: from that frame, the whole state kept after each frame and compared with the one
        // before, 4 KB at a time: how many pages of each large memory a frame changes, and over 4 and 8 frames)
        if (static const uint64_t traceFrom = getenv("NAOMICOMP_PAGE_TRACE") ? strtoull(getenv("NAOMICOMP_PAGE_TRACE"), nullptr, 10) : 0;
            traceFrom && f >= traceFrom) {
            static std::vector<uint8_t> was[9];
            static std::vector<Archive::Span> spans;
            static uint64_t n = 0, sum1[8] = {}, sum4[8] = {}, sum8[8] = {}, most1[8] = {}, rest = 0;
            std::vector<uint8_t> &now = was[n % 9];
            rollback::Keep(*naomi, now, &spans);
            auto count = [&](const std::vector<uint8_t> &a, const std::vector<uint8_t> &b, uint64_t *into, uint64_t *most) {
                for (size_t s = 0; s < spans.size() && s < 8; s++) {
                    uint64_t c = 0;
                    for (size_t o = 0; o < spans[s].size; o += 4096) {
                        const size_t len = std::min<size_t>(4096, spans[s].size - o);
                        c += memcmp(a.data() + spans[s].offset + o, b.data() + spans[s].offset + o, len) != 0;
                    }
                    into[s] += c;
                    if (most) {
                        most[s] = std::max(most[s], c);
                    }
                }
            };
            if (n >= 1) count(now, was[(n - 1) % 9], sum1, most1);
            if (n >= 4) count(now, was[(n - 4) % 9], sum4, nullptr);
            if (n >= 8) count(now, was[(n - 8) % 9], sum8, nullptr);
            n++;
            if (f + 1 == frames && n > 8) {
                size_t large = 0;
                for (const auto &sp : spans) large += sp.size;
                rest = now.size() - large;
                for (size_t s = 0; s < spans.size() && s < 8; s++) {
                    fprintf(stderr, "page trace: span %zu (%zu KB at %zu): pages changed a frame %.1f (most %llu), over 4 frames %.1f, over 8 %.1f of %zu\n",
                            s, spans[s].size / 1024, spans[s].offset, double(sum1[s]) / (n - 1), (unsigned long long)most1[s], double(sum4[s]) / (n - 4),
                            double(sum8[s]) / (n - 8), (spans[s].size + 4095) / 4096);
                }
                fprintf(stderr, "page trace: %zu KB outside the large memories, %llu frames\n", size_t(rest / 1024), (unsigned long long)n);
            }
        }
        if (rollbackFrames && f + 1 >= loadedBefore + rollbackFrames) {
            // (back to before frame f + 1 - N, and on to here again; the sound of those frames is heard once)
            const uint64_t back = f + 1 - rollbackFrames;
            const size_t heard = naomi->aica.audio.size();
            // (NAOMICOMP_ROLLBACK_CHECK: the game after the frames run again, against the game as the first run left
            // it, compared byte by byte: where the two first differ, once)
            static const bool checking = getenv("NAOMICOMP_ROLLBACK_CHECK") != nullptr;
            static std::vector<uint8_t> before, after;
            if (checking) {
                rollback::Keep(*naomi, before);
            }
            auto t = Clock::now();
            if (!rollback::PutBack(*naomi, keptStates[back % keptStates.size()])) {
                fprintf(stderr, "rollback: the state kept before frame %llu did not read\n", static_cast<unsigned long long>(back));
                return 1;
            }
            putBackSeconds += since(t);
            putBacks++;
            for (uint64_t g = back; g <= f; g++) {
                if (g != back) {
                    const auto k = Clock::now();
                    rollback::Keep(*naomi, keptStates[g % keptStates.size()]);
                    keepSeconds += since(k);
                    keeps++;
                }
                t = Clock::now();
                step(g);
                rerunSeconds += since(t);
                rerunFrames++;
            }
            naomi->aica.audio.resize(heard);
            if (checking) {
                static int told = 0;
                rollback::Keep(*naomi, after);
                if (told < 3 && before != after) {
                    reportDiff("rollback check", f, before, after);
                    told++;
                }
            }
        }
        if (handedOff) {
            break;
        }
        if (stateTo) {
            static std::vector<uint8_t> saved;
            static uint64_t firstHash = 0;
            static std::vector<uint8_t> firstKept;
            auto hashRam = [&]() {
                uint64_t h = 1469598103934665603ull;
                const uint64_t *w = reinterpret_cast<const uint64_t *>(naomi->ram.data());
                for (size_t i = 0; i < naomi->ram.size() / 8; i++) {
                    h = (h ^ w[i]) * 1099511628211ull;
                }
                return h ^ naomi->cpu.cycles ^ naomi->cpu.PC;
            };
            // (NAOMICOMP_STATE_EVERY: the whole game kept after each frame between, the first run's against the
            // second's: the first frame they differ, and where)
            static const bool every = getenv("NAOMICOMP_STATE_EVERY") != nullptr;
            static std::map<uint64_t, std::vector<uint8_t>> firstFrames;
            static bool toldEvery = false;
            static const uint64_t everyFrom = getenv("NAOMICOMP_STATE_EVERY") ? strtoull(getenv("NAOMICOMP_STATE_EVERY"), nullptr, 10) : 0; // (from that frame on, if given)
            // (NAOMICOMP_STATE_HASH: only a hash of the whole game after each frame between, for long windows: the
            // first frame apart, then NAOMICOMP_STATE_EVERY just before it says where)
            static const bool hashEvery = getenv("NAOMICOMP_STATE_HASH") != nullptr;
            static std::map<uint64_t, uint64_t> firstHashes;
            static bool toldHash = false;
            if (hashEvery && f > stateFrom && f < stateTo && !toldHash) {
                static std::vector<uint8_t> now;
                rollback::Keep(*naomi, now);
                uint64_t h = 1469598103934665603ull;
                const uint64_t *w = reinterpret_cast<const uint64_t *>(now.data());
                for (size_t i = 0; i < now.size() / 8; i++) {
                    h = (h ^ w[i]) * 1099511628211ull;
                }
                for (size_t i = now.size() / 8 * 8; i < now.size(); i++) {
                    h = (h ^ now[i]) * 1099511628211ull;
                }
                if (!firstHash) {
                    firstHashes[f] = h;
                } else if (firstHashes[f] != h) {
                    fprintf(stderr, "state test, first frame apart (hash): %llu\n", static_cast<unsigned long long>(f));
                    toldHash = true;
                }
            }
            if (every && f > stateFrom && f > everyFrom && f < stateTo) {
                if (!firstHash) {
                    rollback::Keep(*naomi, firstFrames[f]);
                } else if (!toldEvery) {
                    std::vector<uint8_t> now;
                    rollback::Keep(*naomi, now);
                    if (now != firstFrames[f]) {
                        reportDiff("state test, first frame apart", f, firstFrames[f], now);
                        toldEvery = true;
                    }
                }
            }
            // (NAOMICOMP_STATE_ROLLBACK: kept and put back as online play's rollback does it, rollback.h)
            static const bool asRollback = getenv("NAOMICOMP_STATE_ROLLBACK") != nullptr;
            if (f == stateFrom) {
                saved.clear();
                if (asRollback) {
                    rollback::Keep(*naomi, saved);
                } else {
                    Archive ar(saved, true);
                    naomi->Serialize(ar);
                }
                fprintf(stderr, "state: saved at %llu (%zu bytes)\n", static_cast<unsigned long long>(f), saved.size());
            } else if (f == stateTo && !firstHash) {
                firstHash = hashRam();
                rollback::Keep(*naomi, firstKept);
                bool ok = true;
                if (asRollback) {
                    ok = rollback::PutBack(*naomi, saved);
                } else {
                    Archive ar(saved, false);
                    naomi->Serialize(ar);
                    ok = ar.Ok();
                }
                fprintf(stderr, "state: loaded (%s); running again\n", ok ? "ok" : "FAILED");
                f = stateFrom;
                continue;
            } else if (f == stateTo) {
                const uint64_t second = hashRam();
                std::vector<uint8_t> secondKept;
                rollback::Keep(*naomi, secondKept);
                if (secondKept != firstKept) {
                    reportDiff("state test", f, firstKept, secondKept);
                }
                fprintf(stderr, "state: %s\n", second == firstHash ? "same after loading" : "DIFFERENT after loading");
                break;
            }
        }
        if (rewindTest && f % 4 == 0) {
            // Every state kept whole too, by its hash. After each 60, back through the last of them (farther each time), the
            // board put back to where that ends, and on from there
            static port::StateRing ring(450, size_t{512} << 20);
            static std::vector<std::pair<uint64_t, uint64_t>> states; // (the frame, the hash)
            static uint64_t kept = 0, checked = 0, differ = 0;
            static std::vector<uint8_t> whole;
            const auto hashOf = [](const std::vector<uint8_t> &data) {
                uint64_t h = 1469598103934665603ull;
                for (size_t i = 0; i + 8 <= data.size(); i += 8) {
                    uint64_t v;
                    std::memcpy(&v, &data[i], 8);
                    h = (h ^ v) * 1099511628211ull;
                    h ^= h >> 29;
                }
                return h;
            };
            ring.Keep(*naomi);
            rollback::Keep(*naomi, whole);
            states.emplace_back(f, hashOf(whole));
            if (++kept % 60 == 0) {
                for (size_t back = 5 + kept / 60 % 40; back && ring.Back(); back--) {
                    states.pop_back();
                    rollback::Whole(*ring.Newest(), whole);
                    checked++;
                    if (hashOf(whole) != states.back().second) {
                        differ++;
                        fprintf(stderr, "rewind test: the state of frame %llu is not as it was\n", static_cast<unsigned long long>(states.back().first));
                    }
                }
                rollback::PutBack(*naomi, *ring.Newest());
                rollback::Keep(*naomi, whole);
                differ += hashOf(whole) != states.back().second;
                f = states.back().first;
                fprintf(stderr, "rewind test: %llu states gone back through, %llu not as they were; on from frame %llu (%zu kept, %.0f MB)\n",
                        static_cast<unsigned long long>(checked), static_cast<unsigned long long>(differ), static_cast<unsigned long long>(f), ring.Size(),
                        static_cast<double>(ring.Bytes()) / 1e6);
            }
        }
        if (!wavPath.empty()) {
            sound.insert(sound.end(), naomi->aica.audio.begin(), naomi->aica.audio.end());
        }
        if (!soundProgram.empty() && naomi->aica.programHash == strtoull(config["sound_driver"].substr(config["sound_driver"].rfind(' ') + 1).c_str(), nullptr, 16)) {
            FILE *out = fopen(soundProgram.c_str(), "wb");
            const bool wrote = out && fwrite(naomi->aica.program.data(), 1, naomi->aica.program.size(), out) == naomi->aica.program.size();
            if (out) {
                fclose(out);
            }
            fprintf(stderr, "sound program: %s at frame %llu\n", wrote ? "written" : "COULD NOT BE WRITTEN", static_cast<unsigned long long>(f));
            return wrote ? 0 : 1;
        }
        if (soundHash) {
            // (sound RAM; the AICA whole: its registers, voices, effects, timers, and the ARM's registers and clock;
            // the samples this frame made)
            const auto hash = [](const void *p, size_t n) {
                uint64_t h = 1469598103934665603ull, w;
                const uint8_t *b = static_cast<const uint8_t *>(p);
                for (; n >= 8; n -= 8, b += 8) {
                    std::memcpy(&w, b, 8);
                    h = (h ^ w) * 1099511628211ull;
                    h ^= h >> 29;
                }
                while (n--) {
                    h = (h ^ *b++) * 1099511628211ull;
                }
                return static_cast<unsigned long long>(h);
            };
            static std::vector<uint8_t> chip;
            chip.clear();
            Archive ar(chip, true);
            naomi->aica.Serialize(ar);
            fprintf(soundHash, "%llu ram %016llX chip %016llX samples %zu %016llX\n", static_cast<unsigned long long>(f), hash(naomi->soundRam.data(), naomi->soundRam.size()),
                    hash(chip.data(), chip.size()), naomi->aica.audio.size(), hash(naomi->aica.audio.data(), naomi->aica.audio.size() * 2));
        }
        naomi->aica.audio.clear();
        if (tracePc && (f % 30 == 0 || (f >= 340 && f < 346))) {
            const auto &r = naomi->PvrRegisters();
            fprintf(stderr, "frame %llu pc %08X pr %08X sr %08X | renders %llu polys %zu fb_r_ctrl %08X sof1 %08X size %08X fb_w %08X/%08X spg_load %08X\n",
                    static_cast<unsigned long long>(f), naomi->cpu.PC, naomi->cpu.PR, naomi->cpu.GetSR(),
                    static_cast<unsigned long long>(naomi->Video().renders), naomi->renderer.Polygons(), r[0x44 / 4], r[0x50 / 4], r[0x5C / 4], r[0x48 / 4], r[0x60 / 4], r[0xD8 / 4]);
            fprintf(stderr, "   sof2 %08X spg_control %08X vo_control %08X fb_r_size %08X\n", r[0x54 / 4], r[0xD0 / 4], r[0xE8 / 4], r[0x5C / 4]);
        }
        if (frameHash) {
            // (FNV-1a over main RAM and the CPU's registers)
            uint64_t h = 1469598103934665603ull;
            auto mix = [&](const void *p, size_t n) {
                const uint8_t *b = static_cast<const uint8_t *>(p);
                for (size_t i = 0; i < n; i++) {
                    h = (h ^ b[i]) * 1099511628211ull;
                }
            };
            {
                // (RAM a word at a time: the whole 32 MB each frame)
                const uint64_t *w = reinterpret_cast<const uint64_t *>(naomi->ram.data());
                uint64_t a = 0, b = 0;
                for (size_t i = 0; i < naomi->ram.size() / 8; i += 2) {
                    a = (a ^ w[i]) * 0x9E3779B97F4A7C15ull;
                    b = (b ^ w[i + 1]) * 0xC2B2AE3D27D4EB4Full;
                }
                mix(&a, 8);
                mix(&b, 8);
            }
            mix(naomi->cpu.R.data(), sizeof(naomi->cpu.R));
            mix(&naomi->cpu.PC, 4);
            mix(&naomi->cpu.cycles, 8);
            printf("hash %llu %016llX\n", static_cast<unsigned long long>(f), static_cast<unsigned long long>(h));
        }
        keepAsked(f);
        if (const auto it = soundDumps.find(f); it != soundDumps.end()) {
            if (FILE *out = fopen(it->second.c_str(), "wb")) {
                fwrite(naomi->soundRam.data(), 1, naomi->soundRam.size(), out);
                fclose(out);
            }
        }
        if (ramLog) {
            fwrite(naomi->ram.data() + logAddress, 1, logBytes, ramLog);
        }
        if (analogLog) {
            const uint16_t *ch = naomi->mie.inputs.analog;
            fprintf(analogLog, "%llu %04X %04X %04X\n", static_cast<unsigned long long>(f), ch[0], ch[1], ch[2]);
        }
        if (const auto it = dumps.find(f); it != dumps.end()) {
            if (FILE *out = fopen(it->second.c_str(), "wb")) {
                fwrite(naomi->ram.data(), 1, naomi->ram.size(), out);
                fclose(out);
            }
            // (and the board's backup memory beside it, FILE.sram: what a game keeps from one run to the next)
            if (FILE *out = fopen((it->second + ".sram").c_str(), "wb")) {
                fwrite(naomi->sram.data(), 1, naomi->sram.size(), out);
                fclose(out);
            }
        }
    }
    if (stateTo) {
        // (the board is at stateTo now if frames > stateTo... run it separately)
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    if (!wavPath.empty()) {
        if (FILE *out = fopen(wavPath.c_str(), "wb")) {
            const uint32_t bytes = static_cast<uint32_t>(sound.size() * 2);
            auto u32 = [&](uint32_t v) { fwrite(&v, 4, 1, out); };
            auto u16 = [&](uint16_t v) { fwrite(&v, 2, 1, out); };
            fwrite("RIFF", 1, 4, out);
            u32(36 + bytes);
            fwrite("WAVEfmt ", 1, 8, out);
            u32(16);
            u16(1);
            u16(2);
            u32(44100);
            u32(44100 * 4);
            u16(4);
            u16(16);
            fwrite("data", 1, 4, out);
            u32(bytes);
            fwrite(sound.data(), 2, sound.size(), out);
            fclose(out);
        }
    }
    if (!recordPath.empty()) {
        naomi->cpu.SaveRecording(recordPath.c_str());
    }
    if (naomi->cpu.countInterpreted) {
        naomi->cpu.SaveInterpreted(interpretedPath);
    }
    if (rollbackFrames) {
        fprintf(stderr, "rollback: %u frames back after every frame; state %.1f MB; keep %.2f ms, put back %.2f ms, a frame run again %.2f ms "
                        "(%llu kept, %llu put back, %llu frames run again)\n",
                rollbackFrames, keptSize / 1048576.0, keeps ? keepSeconds * 1000 / keeps : 0.0, putBacks ? putBackSeconds * 1000 / putBacks : 0.0,
                rerunFrames ? rerunSeconds * 1000 / rerunFrames : 0.0,
                static_cast<unsigned long long>(keeps), static_cast<unsigned long long>(putBacks), static_cast<unsigned long long>(rerunFrames));
    }
    if (naomi->aica.handbacks) {
        fprintf(stderr, "sound: %llu pieces of work handed to the ARM\n", static_cast<unsigned long long>(naomi->aica.handbacks));
    }
    if (!soundProgram.empty()) {
        fprintf(stderr, "sound program: the driver %s was not seen (the last was %016llX)\n", config["sound_driver"].c_str(),
                static_cast<unsigned long long>(naomi->aica.programHash));
        return 3;
    }
    if (const uint64_t translated = naomi->aica.ArmTranslated(), all = translated + naomi->aica.ArmInterpreted(); all) {
        fprintf(stderr, "sound ARM: %llu instructions, %llu translated, %llu interpreted (%.4f %% translated); %llu words of empty sound RAM walked over\n", static_cast<unsigned long long>(all),
                static_cast<unsigned long long>(translated), static_cast<unsigned long long>(all - translated), 100.0 * static_cast<double>(translated) / static_cast<double>(all), static_cast<unsigned long long>(naomi->aica.ArmEmpty()));
    }
    if (soundHash) {
        fclose(soundHash);
    }
    fprintf(stderr, "blocks: %llu native, %llu interpreted\n", static_cast<unsigned long long>(naomi->cpu.nativeBlocks),
            static_cast<unsigned long long>(naomi->cpu.interpretedBlocks));
    if (naomi->cpu.idleLoopsSkipped) {
        fprintf(stderr, "wait loop: %llu times round passed over\n", static_cast<unsigned long long>(naomi->cpu.idleLoopsSkipped));
    }
    if (naomi->renderer.withVolumes) {
        fprintf(stderr, "%llu renders had modifier volumes\n", static_cast<unsigned long long>(naomi->renderer.withVolumes));
    }
    fprintf(stderr, "%llu frames in %.2f s (%.1f fps); pc %08X\n", static_cast<unsigned long long>(frames - firstFrame), seconds, (frames - firstFrame) / seconds, naomi->cpu.PC);
    return 0;
}
