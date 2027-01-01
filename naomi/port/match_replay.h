// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp; from cps2recomp's port/match_replay.h.
//
// Save all replays: every match, or in a game that is no fighting game every play from its start to game over, is kept as
// a file (the game as it began, as a state, and what each player held on every frame after) and played back from the in-game menu's Replays tab, or from the launcher's Tools tab. The game
// runs again from that state with those controls, so the replay is the match itself, with whatever the port draws over
// a running game: the training readouts (hit boxes, input display, frame data...), each switched on for replays by
// itself on the Replay viewer page.
//
// While one plays, the player's controls work the viewer (../../frontend/replay_viewer.h, the same on every board).
//
// A match (a game's training session's `fighting`: a round is fought) begins with its first round and ends a while after
// its last. A play is on while the game says so (Game::playing); a game that says nothing begins one with a Start press and
// ends it once nothing has been pressed for a while. Offline, the frames are the ones the player plays (not run-ahead's, which are put back); online, the frames
// both sides have the real controls for (Netplay's NetGame::Confirmed). A replay is the build's that made it (the
// version, the game and how the games ran are kept: replay_head.h's WhyNotPlayed says which this build plays), and a
// hash of the game every few seconds says if a replay goes another way than the match did.
//
// A state of the board is about 72 MB, so a replay's is packed (zlib) into its file.
#pragma once

#include "hud.h"
#include "replay_head.h"
#include "rollback.h"
#include "../../frontend/replay_viewer.h"
#include "../recomp-common/menu.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace naomicomp {
class Naomi;
struct JvsInputs;
}

namespace port {

// The menu's tab and its pages
constexpr const char *kReplays = "Recordings";
constexpr const char *kReplayViewer = "Recording viewer";
constexpr const char *kSavedMatches = "Saved recordings";

class MatchReplays {
public:
    bool handsOver = true; // (a side the computer plays made a person's while it is taken over; off: the headless check's other half)
    // Each player's JVS bits for a frame (0x0001, which the JVS does not use: a coin put in that frame)
    using Pads = std::array<uint16_t, 2>;
    static constexpr int kMost = 30;            // files kept (the oldest go): a state makes each some 17 MB
    static constexpr uint32_t kQuiet = 900;     // frames with no round fought after which a match is over
    static constexpr uint32_t kTail = 240;      // ... and how many of them are kept
    static constexpr uint32_t kUntouched = 2700, kUntouchedTail = 600; // (both, in a game that doesn't say it is played)
    static constexpr uint32_t kLeast = 600;     // a match of fewer fought frames is not kept (nor one with next to no input)
    static constexpr uint32_t kLongest = 60 * 60 * 40;
    static constexpr uint32_t kHashEvery = 300;
    static constexpr double kFramesASecond = 60;

    // The controls that are no JVS bits, a frame's: player 1's pad's axes, the guns' aim, the keyboards (machine/mie.h)
    using Extra = std::array<uint8_t, 30>;
    static Extra ExtraOf(const naomicomp::JvsInputs &in);
    static void ExtraTo(const Extra &extra, naomicomp::JvsInputs &in);

    struct Data : ReplayHead {
        std::vector<uint8_t> state;          // (rollback::Keep's: the board, its controls, the session)
        std::map<uint32_t, Pads> changes;    // what the players held from each frame it changed at
        std::map<uint32_t, Extra> extras;    // ... and those that are no bits (none: online's, and format 1's)
        std::map<uint32_t, uint32_t> hashes; // after so many frames: rollback::HashPart, or Hash (Whole)
        bool Whole() const {
            return online || format < 2;
        }
    };
    // A file, as the menu and the launcher list it
    struct Entry {
        std::string path, title, detail;
        int64_t when = 0;
        bool playable = false;
    };
    static bool Write(const std::string &path, const Data &data);
    // (headOnly: all but the state and the controls, for the list)
    static bool Read(const std::string &path, Data &data, bool headOnly, std::string &error);
    // A folder's replays, the newest first, and which of them this build plays (WhyNotPlayed)
    // (for the check: a recording written again as a program of an older state version would have, its state too)
    bool WriteOlder(const std::string &file, uint32_t stateVersion, const std::string &to, std::string &error);
    static std::vector<Entry> List(const std::string &folder, const std::string &game);

    // --- what the program gives it ---
    std::unique_ptr<naomicomp::Naomi> *naomi = nullptr; // (the board: a reset puts a new one in its place)
    std::vector<int> *features = nullptr;               // each feature's value, AllFeatures()'s order
    // A frame of a replay with these controls (`drawn` false: on the way to a place, not drawn); its sound is thrown
    // away after one not drawn
    std::function<void(const Pads &pads, bool drawn)> run;
    std::function<void(const std::string &)> said; // (a line over the picture: "MATCH REPLAY SAVED")
    std::string folder;                            // where they are kept (the saves folder's replays/; "": nowhere)
    std::string game, version;                     // (game.cfg's id; the program's version)
    bool headless = false; // (a check's run: the replay plays on to its end, nothing waited for, files written at once)

    MatchReplays();
    ~MatchReplays();

    // Whether this game has matches (it says when a round is fought: else what is kept is plays), and the switch is on
    static bool Matches();
    bool On() const;

    // --- keeping a match (offline) ---
    // Before each frame the player plays, with what the board is given (`allowed` false: not here: a training session,
    // the attract show, online; a match being kept ends); after it. Run-ahead's frames and a rollback's are neither.
    void Before(const Pads &pads, bool allowed);
    void After();
    // The frame just kept, run again with other controls (Early frame's, port/early_frame.h): its controls and hash put right
    void Amend(const Pads &pads);
    // The match being kept ends here: kept if it was long enough
    void End(bool keep = true);
    // ... by a state loaded, a reset, the practice point: and the next begins with the next play, not in the middle of one
    void Jumped();
    // The game was rewound: what is kept goes on from the moment it came back to
    void Rewound() {
        rewound = true;
    }
    bool Recording() const {
        return recording;
    }
    // --- online: the frames both sides have the real controls for, in order (netplay.h's NetGame::Confirmed) ---
    bool WantStates() const;
    void Confirmed(uint64_t at, const uint16_t players[2], bool hashed, uint32_t hash, const naomicomp::rollback::State *before, const std::string &label);
    // (files still being written: waited for)
    void Flush();

    // --- playing one ---
    ReplayViewer viewer; // (frontend/replay_viewer.h: every board's; its controls, frontend/replay_controls.h)
    bool Playing() const {
        return playing;
    }
    bool Play(const std::string &path, std::string &error);
    void Stop(bool putBack = true); // (putBack: the player's own game as it was before)
    // A tick while one plays: what is held of the viewer's controls (ReplayViewer::Act), and the players' own as the game
    // takes them (JVS bits), for a side taken over; how many frames ran (0: none, the picture is as it was)
    int Tick(uint32_t held, const uint32_t own[2]);
    // The player's own controls that are no JVS bits, for a side taken over (set before Tick)
    Extra ownExtra{};
    // The frame's, into the board's (`run`'s)
    void Give(naomicomp::JvsInputs &in) const;
    // Watching, no side taken over
    bool Watching() const {
        return playing && !viewer.AnyTaken();
    }
    // The game's training readouts as the Replay viewer page's switches say, for a frame of a replay
    void ViewerValues(std::vector<int> &values) const;
    // The bar and its notes, as the readout's panels, for a picture of this size (the board's part of it)
    void Panels(std::vector<naomicomp::HudPanel> &panels, int width, int height, ReplayViewer::Type type) const;

    // --- the in-game menu ---
    // The Replays tab: its pages and its commands, after the rest (recomp::layout::Tabbed's tabs): the kept matches as
    // they are now, each a page of its own
    void AddToMenu(recomp::MenuConfig &config);
    // A command chosen: false if it is not one of the Replays'; else `close` (the menu closes), `back` (a page back)
    bool MenuCommand(size_t id, bool &close, bool &back, std::string &error);

private:

    uint32_t Hash(const Data &of, uint32_t frames) const;
    bool Fighting(const Pads &pads, bool online);
    void Ready(bool now);
    std::vector<std::pair<std::string, int>> SharedNow() const;
    void Begin(const naomicomp::rollback::State *from, const std::string &label);
    void Frame(const Pads &pads, bool fighting);
    bool TakenBack();
    bool RanOut() const;
    Pads PadsAt(uint32_t frame) const;
    void RunAt(uint32_t at, bool drawn);
    const char *Refuses(int side); // (ReplayViewer::Host's)
    bool handed[2] = {}; // the sides taken over that the computer played: made a person's each frame of a round
    void Connect(); // (the viewer to the board)
    int takenBy(int side) const {
        return viewer.TakenBy(side);
    }
    bool Taken(int side) const {
        return viewer.TakenBy(side) >= 0;
    }
    bool AnyTaken() const {
        return viewer.AnyTaken();
    }

    // --- a match being kept ---
    bool recording = false, wasFighting = false, madeFighting = false, pending = false;
    Data made;
    uint32_t lastFought = 0;
    Pads lastHeld{};
    uint64_t startedAt = 0; // (online: the frame the match's state is before)
    std::vector<std::pair<std::string, int>> madeShared;
    std::vector<std::future<void>> writing;
    // The board's state for a match's beginning, made ready ahead of it (its pages written since are all that is left to
    // copy then); with the thread that writes the file for a moment after a match
    struct Spare {
        std::mutex mutex;
        std::unique_ptr<naomicomp::rollback::State> state;
    };
    std::shared_ptr<Spare> spare = std::make_shared<Spare>();
    std::unique_ptr<naomicomp::rollback::State> start; // (the state in hand)
    int sinceReady = 0;
    bool rewound = false;
    Extra lastExtra{};
    // (a game that doesn't say whether it is played: a play begun by Start, the frames since anything was pressed)
    bool begun = false, startWas = false, touched = false;
    uint32_t untouched = 0;
    Pads touchPads{};
    Extra touchExtra{}, extraNow{};
    bool haveExtra = false;

    // --- a replay being played ---
    bool playing = false;
    std::string path;
    Data play;
    uint32_t ownNow[2] = {};
    std::vector<uint8_t> ownState;
    std::shared_ptr<naomicomp::rollback::State> forGood; // (the viewer's last moment kept for good, the next kept into it)
    std::map<size_t, int> ownFeatures;

    // --- the menu ---
    std::vector<Entry> list;
    size_t firstCommand = SIZE_MAX;
    struct Row {
        size_t entry;
        int what;
    };
    std::vector<Row> rows;
};

} // namespace port
