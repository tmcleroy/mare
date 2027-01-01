// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp; its idea is cps2recomp's port/rewind.h.
//
// Rewind's states: a whole state of the board is about 73 MB, nearly all of it the same from one kept state to the
// next. The newest is kept whole, and a newer one is kept into it: only the pages the board wrote since are copied
// (port/rollback.h), what they held put aside as the way back to the state before. (It was a whole state every time, and
// a thread that compared the two: some 10 ms of every fourth frame, which a 60 Hz frame with run-ahead has not got.)
#pragma once

#include "rollback.h"

#include <cstddef>
#include <deque>
#include <utility>

namespace port {

class StateRing {
public:
    StateRing(size_t most, size_t mostBytes)
        : m_most(most), m_mostBytes(mostBytes) {}

    void Clear() {
        m_older.clear();
        m_bytes = 0;
        m_have = false;
    }
    // The board as it is now: the newest state
    void Keep(naomicomp::Naomi &naomi) {
        if (!m_have) {
            naomicomp::rollback::Keep(naomi, m_newest);
            m_have = true;
            return;
        }
        Add([&](naomicomp::rollback::Undo &undo) { naomicomp::rollback::Keep(naomi, m_newest, undo); });
    }
    // The board as a state of it has it (run-ahead's, Draw at once's: kept already, so this needs the board no more)
    void Keep(const naomicomp::rollback::State &state) {
        if (!m_have) {
            m_newest = state;
            m_have = true;
            return;
        }
        Add([&](naomicomp::rollback::Undo &undo) { naomicomp::rollback::Keep(state, m_newest, undo); });
    }
    // How many there are to go back to
    size_t Size() const {
        return m_have ? 1 + m_older.size() : 0;
    }
    size_t Bytes() const {
        size_t n = m_bytes + m_newest.data.size();
        for (const naomicomp::rollback::State::Memory &m : m_newest.memories) {
            n += m.bytes.size();
        }
        return n;
    }
    // The newest state (valid until the next call), or nullptr
    const naomicomp::rollback::State *Newest() const {
        return m_have ? &m_newest : nullptr;
    }
    // The newest let go: the one before it is the newest. False with none before it (the newest is then kept)
    bool Back() {
        if (!m_have || m_older.empty()) {
            return false;
        }
        m_bytes -= m_older.back().Bytes();
        naomicomp::rollback::Back(m_newest, m_older.back());
        m_older.pop_back();
        return true;
    }

private:
    template <typename Into> void Add(Into into) {
        naomicomp::rollback::Undo undo = std::move(m_spare); // (its room used again)
        m_spare = {};
        into(undo);
        m_bytes += undo.Bytes();
        m_older.push_back(std::move(undo));
        while (!m_older.empty() && (m_older.size() > m_most || m_bytes > m_mostBytes)) {
            m_bytes -= m_older.front().Bytes();
            m_spare = std::move(m_older.front());
            m_older.pop_front();
        }
    }
    const size_t m_most, m_mostBytes;
    bool m_have = false;
    naomicomp::rollback::State m_newest;
    naomicomp::rollback::Undo m_spare;
    std::deque<naomicomp::rollback::Undo> m_older; // (the oldest first: each the way back to it from the one after it)
    size_t m_bytes = 0;                            // (theirs)
};

} // namespace port
