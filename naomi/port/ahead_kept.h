// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
//
// Run-ahead's frames kept (offline). The frames ahead of one shown are the next ones' own, unless the player does something else:
// each was run from the board as it was, with the controls as held. So the board after each is kept, with its sound, and at the
// next frame, if the board and what it is given are what the first was run from, to the byte, that is the frame: the board is put
// to the state after it, and of those ahead only the last is left to run. One frame run for each shown, where all were run again.
// Nothing else needs to know: between frames the board is the game's own, as ever, and whatever changed it (a cheat, a training
// aid, a state loaded, a frame run again for a chord) makes it another board, and the frames are run.
//
// NAOMICOMP_NO_AHEAD_KEEP=1: never. NAOMICOMP_AHEAD_KEPT_VERIFY=1: each frame taken is run too, and compared.
#pragma once

#include "../machine/naomi.h"
#include "rollback.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>
#include <vector>

namespace port {

class AheadKept {
public:
    static bool Wanted() {
        static const bool never = getenv("NAOMICOMP_NO_AHEAD_KEEP") != nullptr;
        return !never;
    }
    // The game's own frame, the board made ready for it: taken from those ahead (true: the board is after it, its sound added), or
    // not, and it is to be run
    bool Take(naomicomp::Naomi &naomi) {
        if (m_count < 2 || std::memcmp(&naomi.mie.inputs, m_inputs, sizeof m_inputs) != 0 || !naomicomp::rollback::Same(naomi, m_at[0].state)) {
            again += m_count > 1;
            m_count = 0;
            return false;
        }
        std::vector<int16_t> &audio = naomi.aica.audio;
        if (Verify()) {
            const size_t from = audio.size();
            naomi.RunFrame();
            const std::vector<int16_t> &want = m_at[1].sound;
            if (!naomicomp::rollback::Same(naomi, m_at[1].state) || audio.size() - from != want.size() ||
                std::memcmp(audio.data() + from, want.data(), want.size() * sizeof(int16_t)) != 0) {
                differed++;
                fprintf(stderr, "run-ahead: the kept frame %llu is not the one run\n", static_cast<unsigned long long>(naomi.frame));
            }
            audio.resize(from);
        }
        naomicomp::rollback::PutBack(naomi, m_at[1].state);
        audio.insert(audio.end(), m_at[1].sound.begin(), m_at[1].sound.end());
        std::rotate(m_at, m_at + 1, m_at + m_count);
        m_count--;
        kept++;
        return true;
    }
    // The game's own frame done: how many of the `ahead` after it are there already, the board put to the last of them
    int Begin(naomicomp::Naomi &naomi, int ahead) {
        if (m_count && !naomicomp::rollback::Same(naomi, m_at[0].state)) {
            m_count = 0;
        }
        if (!m_count) {
            naomicomp::rollback::Keep(naomi, m_at[0].state);
            m_count = 1;
        }
        std::memcpy(m_inputs, &naomi.mie.inputs, sizeof m_inputs);
        m_count = std::min(m_count, ahead + 1);
        if (m_count > 1) {
            naomicomp::rollback::PutBack(naomi, m_at[m_count - 1].state);
        }
        return m_count - 1;
    }
    // One more ahead was run, its sound all there is
    void Ran(naomicomp::Naomi &naomi) {
        naomicomp::rollback::Keep(naomi, m_at[m_count].state);
        m_at[m_count].sound.swap(naomi.aica.audio);
        m_count++;
    }
    // The board back at the game's own frame
    void End(naomicomp::Naomi &naomi) { naomicomp::rollback::PutBack(naomi, m_at[0].state); }
    // The game's own frame, from Begin on
    const naomicomp::rollback::State &Game() const { return m_at[0].state; }
    void Forget() { m_count = 0; }
    uint64_t kept = 0, again = 0, differed = 0;

private:
    static bool Verify() {
        static const bool verify = getenv("NAOMICOMP_AHEAD_KEPT_VERIFY") != nullptr;
        return verify;
    }
    struct After {
        naomicomp::rollback::State state;
        std::vector<int16_t> sound; // (the frame's, that ended there)
    };
    After m_at[4]; // (the game's own frame, then each ahead of it)
    int m_count = 0;
    uint8_t m_inputs[sizeof(naomicomp::JvsInputs)] = {}; // (the controls those ahead were given: looked at first, a change of them the usual reason)
};

} // namespace port
