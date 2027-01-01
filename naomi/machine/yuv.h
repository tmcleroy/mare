// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The tile accelerator's YUV converter (0x10800000): macroblocks of 16 x 16 pixels in, as a movie's decoder leaves them
// (8 x 8 of U, 8 x 8 of V, four 8 x 8 of Y: 4:2:0), a YUV422 texture in video memory out (U Y V Y, rows in order).
// TA_YUV_TEX_BASE says where and starts over, TA_YUV_TEX_CTRL how many macroblocks across and down, TA_YUV_TEX_CNT
// counts them; after the last the chip raises ISTNRM bit 6 and starts over at the base.
#pragma once

#include <cstdint>
#include <cstring>

namespace naomicomp {

struct YuvConverter {
    static constexpr uint32_t kBase = 0x148, kControl = 0x14C, kCount = 0x150; // (registers, from 0x005F8000)
    static constexpr uint32_t kBlockIn = 384;
    uint8_t block[kBlockIn] = {};
    uint32_t have = 0;  // (bytes of the macroblock that have come)
    uint32_t count = 0; // (macroblocks done)

    void Restart() {
        have = count = 0;
    }
    // Four bytes in; true when they complete a macroblock
    bool Put(uint32_t word) {
        std::memcpy(&block[have], &word, 4);
        have += 4;
        if (have < kBlockIn) {
            return false;
        }
        have = 0;
        return true;
    }
    // A row (0 to 15) of the macroblock as the texture has it: 32 bytes
    void Row(unsigned y, uint8_t *out) const {
        const uint8_t *u = &block[(y >> 1) * 8], *v = u + 64;
        const uint8_t *left = &block[128 + (y >> 3) * 128 + (y & 7) * 8], *right = left + 64;
        for (unsigned pair = 0; pair < 8; pair++) {
            const uint8_t *luma = (pair < 4 ? left : right) + (pair & 3) * 2;
            out[4 * pair] = u[pair];
            out[4 * pair + 1] = luma[0];
            out[4 * pair + 2] = v[pair];
            out[4 * pair + 3] = luma[1];
        }
    }
    // Where the macroblock's row goes, from the base: one texture across, or (control bit 16) a small one each
    uint32_t RowOffset(uint32_t control, unsigned y) const {
        const uint32_t across = (control & 63) + 1;
        if (control & 0x10000u) {
            return count * 512 + y * 32;
        }
        return (count / across * 16 + y) * across * 32 + count % across * 32;
    }
    static uint32_t Blocks(uint32_t control) {
        return ((control & 63) + 1) * (((control >> 8) & 63) + 1);
    }
};

} // namespace naomicomp
