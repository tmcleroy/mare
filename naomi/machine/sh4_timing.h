// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// How long the SH-4 takes over a block of code with everything in its caches: which instructions go in pairs, and which
// wait for a result or a unit. From the manual's groups and the latencies measured on a console (docs/TIMING.md).
//
// The time depends on the code alone, and on how the block was come to: by a taken branch (the fetch starts again: an
// instruction in the second half of a word goes alone), by going straight on, or straight on from a branch that was
// alone in its cycle (the block's first instruction can still go with it). What an earlier block left unfinished is not
// carried over.
#pragma once

#include <cstdint>

namespace naomicomp {

enum class BlockEntry : uint8_t { Jump, On, Open };

struct BlockTime {
    uint16_t cycles = 0; // from the block's first possible cycle to the next block's
    BlockEntry next = BlockEntry::Jump;
};

// The block of `count` instructions at `address` (its delay slot among them when it ends in a delayed branch, whether
// or not the branch is taken), come to by `entry`, FPSCR.SZ and PR as given at its start
BlockTime TimeBlock(const uint8_t *code, unsigned count, uint32_t address, BlockEntry entry, bool taken, bool sz, bool pr);

} // namespace naomicomp
