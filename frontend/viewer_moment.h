// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// A moment of a replay the viewer goes back to: the board, and what the readouts count beside it. The board is last: some
// boards' states have parts written only when in use, and read whenever anything is left (Archive::AtEnd), so nothing may
// follow one. tests/viewer_moment_test.cpp
#pragma once

#include <cstdint>
#include <vector>

#include "../runtime/state.h"

namespace port {

template <typename Board>
void WriteMoment(std::vector<uint8_t> &to, Board &board, std::vector<uint8_t> counted) {
    to.clear();
    mare::Archive ar(to, true);
    ar.Vec(counted);
    board.Serialize(ar);
}

// false: it did not read, and the board is not to be played on
template <typename Board>
bool ReadMoment(const std::vector<uint8_t> &from, Board &board, std::vector<uint8_t> &counted) {
    mare::Archive ar(const_cast<std::vector<uint8_t> &>(from), false); // (only read)
    ar.Vec(counted);
    board.Serialize(ar);
    return ar.Ok();
}

} // namespace port
