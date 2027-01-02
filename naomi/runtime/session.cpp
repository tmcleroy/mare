// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// A fighting game's training session (session.h)
#include "session.h"

#include "../machine/naomi.h"
#include "game.h"
#include "model.h"
#include "state.h"

#include <cstdio>

namespace naomicomp::session {

namespace {
    constexpr uint16_t kStart = 0x8000;
    constexpr uint16_t kUp = 0x2000, kDown = 0x1000, kLeft = 0x0800, kRight = 0x0400;
    constexpr uint16_t kSticks = kUp | kDown | kLeft | kRight;
    constexpr uint16_t kHeld = kSticks | 0x03F0; // (the stick and the six buttons)
    constexpr int kDrivingMost = 6000;           // frames after which the way there gives up (and is shown)

    bool g_on = false, g_driving = false;
    int g_drivingFrames = 0;
    // The board as it was on the first frame of the round's fighting, for starting over
    std::vector<uint8_t> g_roundStart;
    // (a count for each 4 KB page of it, for rollback's states: runtime/page_track.h. Moved on whenever it is made or
    // read whole, so a state copies it again only then)
    std::vector<uint32_t> g_roundStartGen;
    const uint64_t g_roundStartId = NewTrackId() | 5;
    void RoundStartChanged() {
        g_roundStartGen.resize((g_roundStart.size() + 4095) >> 12);
        for (uint32_t &g : g_roundStartGen) {
            g++;
        }
    }
    bool g_fought = false;
    unsigned g_startOvers = 0;
    bool g_choosingTwo = false; // player 1's controls are choosing for player 2
    uint16_t g_heldOver = 0;    //   and what it held as it chose for player 1, not passed on until let go

    // The model viewer: on; on its way from the first choice screen, for so many frames; and the board as it was there
    bool g_viewer = false, g_editing = false, g_picking = false;
    uint64_t g_pickingFrames = 0;
    constexpr uint64_t kPickingMost = 12000;
    std::vector<uint8_t> g_choicesKept;
    void EndViewer(Naomi *naomi) {
        if (g_viewer) {
            model::Off(naomi);
        }
        g_viewer = g_editing = g_picking = false;
        g_choicesKept.clear();
        g_choicesKept.shrink_to_fit();
    }

    const Description *Described() {
        return ThisGame().session;
    }
    uint8_t &Byte(Naomi &naomi, uint32_t address) {
        return *naomi.RamWrite(address, 1);
    }
} // namespace

void Begin() {
    if (!Described()) {
        return;
    }
    EndViewer(nullptr);
    g_on = g_driving = true;
    g_drivingFrames = 0;
    g_roundStart.clear();
    RoundStartChanged();
    g_fought = g_choosingTwo = false;
    g_heldOver = 0;
}

void BeginViewer(bool editing) {
    if (!Described() || !ThisGame().model) {
        return;
    }
    Begin();
    g_viewer = true;
    g_editing = editing;
    model::Begin(false, editing);
}

bool Viewer() {
    return g_on && g_viewer;
}

void Resume() {
    Begin();
    g_driving = false;
}

bool On() {
    return g_on;
}
bool Driving() {
    return g_on && g_driving;
}

void End() {
    EndViewer(nullptr);
    g_on = g_driving = false;
    g_roundStart.clear();
    g_roundStart.shrink_to_fit();
    RoundStartChanged();
    g_fought = g_choosingTwo = false;
}

void BeforeFrame(Naomi &naomi, JvsInputs &inputs, int stage) {
    const Description *d = Described();
    if (!g_on || !d) {
        return;
    }
    uint16_t &one = inputs.player[0], &two = inputs.player[1];
    if (g_viewer && !g_driving && model::Changed()) {
        // (another character or stage: from the choices again)
        const JvsInputs held = inputs;
        Archive ar(g_choicesKept, false);
        naomi.Serialize(ar);
        inputs = held;
        naomi.onScene = nullptr;
        model::Begin(true, g_editing);
        g_driving = g_picking = true;
        g_pickingFrames = 0;
    }
    if (g_viewer && g_driving && g_picking) {
        if (model::Arrived(naomi)) {
            g_driving = g_picking = false;
        } else if (++g_pickingFrames > kPickingMost) {
            fprintf(stderr, "model viewer: the way to the round took too long; shown as it is\n");
            g_driving = false;
            EndViewer(&naomi);
        } else {
            model::Choose(naomi, inputs, g_pickingFrames);
            return;
        }
    }
    if (g_viewer && !g_driving) {
        if (model::BeforeFrame(naomi, inputs)) {
            return;
        }
        // (the round is gone from under it: the game began again)
        EndViewer(&naomi);
        g_on = false;
        return;
    }
    if (g_driving) {
        // The way there: credits kept, then player 1's Start until it is in, then player 2's (pressed and let go in
        // turn), then nothing until the first choice screen is up
        const uint8_t in = d->playersInNow ? d->playersInNow(naomi) : Byte(naomi, d->playersIn);
        if (++g_drivingFrames > kDrivingMost || (in == 3 && d->choosing(naomi))) {
            g_driving = false;
            if (g_drivingFrames > kDrivingMost) {
                fprintf(stderr, "training: the way to the choices took too long; shown as it is\n");
                EndViewer(&naomi);
            } else if (g_viewer) {
                Archive ar(g_choicesKept, true);
                naomi.Serialize(ar);
                g_driving = g_picking = true;
                g_pickingFrames = 0;
                one = two = 0;
                return;
            }
        } else {
            if (d->credits) { // (0: the game keeps its own credits up on the way, as with real coins)
                uint8_t &credits = Byte(naomi, d->credits);
                if (credits < 2) {
                    credits = 9;
                }
            }
            const bool press = g_drivingFrames % 16 < 6;
            one = two = 0;
            if (!(in & 1)) {
                one = press ? kStart : 0;
            } else if (!(in & 2)) {
                two = press ? kStart : 0;
            }
            return;
        }
    }
    if (d->stage && stage > 0 && stage <= static_cast<int>(d->stageNames.size()) && !g_fought && !d->fighting(naomi)) {
        const size_t n = static_cast<size_t>(stage - 1);
        Byte(naomi, d->stage) = n < d->stageNumbers.size() ? d->stageNumbers[n] : static_cast<uint8_t>(n);
    }
    if (d->selecting(naomi) && d->chosen(naomi, 0) && !d->chosen(naomi, 1)) {
        // Player 1 has chosen: its controls choose for player 2. What was held as it chose is not passed on until let
        // go, or the button that chose for player 1 would choose for player 2 at once
        const uint16_t held = one & kHeld;
        g_heldOver = g_choosingTwo ? static_cast<uint16_t>(g_heldOver & held) : held;
        g_choosingTwo = true;
        two = static_cast<uint16_t>(two | (held & ~g_heldOver));
        one = static_cast<uint16_t>(one & ~kHeld);
        return;
    }
    g_choosingTwo = false;
}

void AfterFrame(Naomi &naomi) {
    const Description *d = Described();
    if (!g_on || g_driving || !d) {
        return;
    }
    if (g_viewer) {
        model::AfterFrame(naomi);
        return;
    }
    const bool fought = d->fighting(naomi);
    if (fought && !g_fought) {
        g_roundStart.clear();
        Archive ar(g_roundStart, true);
        naomi.Serialize(ar);
        RoundStartChanged();
    }
    g_fought = fought;
}

int Shown(const std::string &name, int value) {
    const Description *d = Described();
    if (!g_on || !d || value) {
        return value;
    }
    for (const std::string &kept : d->alwaysOn) {
        if (kept == name) {
            return 1;
        }
    }
    return value;
}

void Values(std::vector<int> &values, const std::vector<std::string> &names) {
    const Description *d = Described();
    if (!g_on || !d) {
        return;
    }
    if (g_viewer) {
        // (no readout, dummy or hit box over the viewer's picture)
        for (size_t i = 0; i < values.size() && i < AllFeatures().size(); i++) {
            const std::string &category = AllFeatures()[i].category;
            if (category == kPage || category == kDummyPage || category == kBoxPage) {
                values[i] = 0;
            }
        }
    }
    for (const std::string &name : d->alwaysOn) {
        for (size_t i = 0; i < names.size() && i < values.size(); i++) {
            if (names[i] == name && !values[i]) {
                values[i] = 1;
            }
        }
    }
}

unsigned StartOvers() {
    return g_startOvers;
}

bool StartOver(Naomi &naomi, uint16_t stick, int &place) {
    const Description *d = Described();
    if (!g_on || g_viewer || !d || g_roundStart.empty()) {
        return false;
    }
    // (the setting's choices: kStartOverChoices, or with no corners kStartOverSidesOnly)
    int where = d->corners ? place % 3 : 0;
    bool swapped = d->corners ? place >= 3 : place == 1;
    stick &= kSticks;
    if (stick) {
        if (stick & kUp) {
            where = 0;
            swapped = false;
        }
        if (d->corners && (stick & kLeft)) {
            where = 1;
        } else if (d->corners && (stick & kRight)) {
            where = 2;
        }
        if (stick & kDown) {
            swapped = !swapped;
        }
        place = d->corners ? where + (swapped ? 3 : 0) : (swapped ? 1 : 0);
    }
    // (the controls held now stay: the board's state has those of the frame the round began on, since state version 4)
    const JvsInputs held = naomi.mie.inputs;
    Archive ar(g_roundStart, false);
    naomi.Serialize(ar);
    naomi.mie.inputs = held;
    if (d->place) {
        d->place(naomi, where, swapped);
    }
    g_fought = true;
    g_startOvers++;
    return true;
}

void PageTracks(std::vector<PageTrack> &tracks) {
    if (!g_roundStart.empty() && g_roundStartGen.size() == (g_roundStart.size() + 4095) >> 12) {
        tracks.push_back({g_roundStart.data(), g_roundStart.size(), g_roundStartGen.data(), nullptr, g_roundStartId});
    }
}

void RollbackState(Archive &ar) {
    ar.Pod(g_choosingTwo);
    ar.Pod(g_heldOver);
}

void State(Archive &ar) {
    ar.Mark(0x5452414E); // TRAN
    if (!ar.Saving() && !ar.Paging()) {
        EndViewer(nullptr); // (nothing of it is in a state: what is loaded is what the state holds)
    }
    ar.Pod(g_on);
    ar.Pod(g_driving);
    ar.Pod(g_drivingFrames);
    ar.Pod(g_fought);
    ar.Vec(g_roundStart);
    if (!ar.Saving() && ar.version != 0 && ar.version != kStateVersion) {
        g_roundStart.clear(); // (the round's start is a board as that version wrote it: Start over has one again from the next round)
    }
    if (!ar.Saving() && !ar.Paging()) {
        RoundStartChanged(); // (read whole; read a page at a time, the pages put back have had their counts moved on)
    }
    if (!ar.Saving()) {
        g_choosingTwo = false;
        if (!Described()) {
            g_on = g_driving = false;
        }
    }
}

} // namespace naomicomp::session
