// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The Guilty Gear XX games in the wide picture: the stage drawn past the board's edges.
//
// The game leaves out a piece of the stage that lies wholly left or right of the board's 640 columns, so the wide
// picture (video/wide.h: 107 more columns a side) showed a piece or so past each edge and black beyond. Its test is one
// routine (ggxx.h, ggxxac.h: kStagePieceSeen): after the vertical test it calls, it works out the piece's left and right edges on
// the screen from the camera, leaves the piece out when the left is past 640 or the right before 0, and hands the
// edges back. While the wide picture is on, the rest of the routine from where that call returns is done here with the
// bounds the wide picture's: the same sums, the same results in the same places, 107 columns more each way.
// (each game's wide.cpp names its facts as `gg` and includes this, as engine.h)
#pragma once

#include "../../../machine/naomi.h"
#include "../../../video/wide.h"

#include <bit>
#include <cmath>

namespace naomicomp {

namespace {
    float Float(SH4 &c, uint32_t address) {
        return std::bit_cast<float>(c.Read32(address));
    }
    // (ftrc then float: the game keeps whole pixels)
    float Whole(float v) {
        return std::isfinite(v) && std::fabs(v) < 2.0e9f ? static_cast<float>(static_cast<int32_t>(v)) : 0.0f;
    }

    bool StagePieceSeenWide(SH4 &c, void *context) {
        Naomi &naomi = *static_cast<Naomi *>(context);
        if (!naomi.nativeVideo.wideOptions.on || c.Read16(gg::kStagePieceSeenTail) != (gg::kStagePieceSeenTailCode & 0xFFFF) ||
            c.Read16(gg::kStagePieceSeenTail + 2) != (gg::kStagePieceSeenTailCode >> 16) ||
            c.Read32(gg::kStagePieceRight) != std::bit_cast<uint32_t>(640.0f)) {
            return false; // (the board's picture, or other code there: the game's code runs)
        }
        const uint32_t piece = c.R[13], out = c.R[14];
        uint32_t seen = 0;
        if (c.R[0] != 0) {
            const float x = std::bit_cast<float>(c.fr[15]);
            const float cameraX = Float(c, gg::kStageCamera), scale = Float(c, gg::kStageCamera + 8);
            const float left = Whole((Whole(x) - cameraX) * scale);
            c.Write32(out + 4, std::bit_cast<uint32_t>(left));
            if (!(left > 640.0f + video::kWideSide)) {
                const float width = static_cast<float>(static_cast<int16_t>(c.Read16(c.Read32(piece + 56))));
                const float right = Whole((Whole(width + x) - cameraX) * scale);
                c.Write32(out + 16, std::bit_cast<uint32_t>(right));
                if (!(-static_cast<float>(video::kWideSide) > right)) {
                    c.Write32(out, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(c.Read16(piece + 18)))));
                    seen = 1;
                }
            }
        }
        // (the routine's way out: its saved registers back, and to its caller)
        c.R[0] = seen;
        c.PR = c.Read32(c.R[15]);
        c.fr[15] = c.Read32(c.R[15] + 4);
        c.R[13] = c.Read32(c.R[15] + 8);
        c.R[14] = c.Read32(c.R[15] + 12);
        c.R[15] += 16;
        c.PC = c.PR;
        return true;
    }
} // namespace

void InstallWideStage(Naomi &naomi) {
    naomi.cpu.SetNativeCall(gg::kStagePieceSeenTail, StagePieceSeenWide, &naomi);
}

} // namespace naomicomp
