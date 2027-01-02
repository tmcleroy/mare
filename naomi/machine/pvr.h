// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The PowerVR2 (Holly's CLX2): its registers, its video memory, and the tile accelerator (TA) that takes the
// game's display lists. The lists are kept as they arrive; drawing them is video/ (a separate piece).
#pragma once

#include <array>
#include <map>
#include <cstdint>
#include <algorithm>
#include <cstring>
#include <vector>

namespace naomicomp {

// A 32-byte TA packet onto the end of a stream of them (a copy of known size: a TA list is a few hundred thousand of
// these a frame)
inline void AppendPacket(std::vector<uint32_t> &to, const uint32_t *packet) {
    // (pushed a word at a time: resize would clear the words first, a call to memset for each packet)
    if (to.capacity() - to.size() < 8) [[unlikely]] {
        to.reserve(std::max<size_t>(to.capacity() * 2, 4096));
    }
    for (int i = 0; i < 8; i++) {
        to.push_back(packet[i]);
    }
}

class Archive;

class Pvr {
public:
    Pvr();

    static constexpr uint32_t kVramSize = 0x01000000u; // 16 MB on the NAOMI
    // Video memory as the 64-bit path sees it (the order textures and the TA's own data use)
    std::vector<uint8_t> vram;
    // An offset into the 32-bit path (frame buffers, what the CPU writes at 0x05000000) as a 64-bit one. The NAOMI's
    // 16 MB is two 8 MB halves, each laid out as the Dreamcast's 8 MB: two 4 MB banks, the first the even words of
    // the 64-bit view and the second the odd ones (bit 22 chooses the bank, bit 23 the half). Guilty Gear XX keeps its
    // two frame buffers at 0x800000 and 0xC00000: the two banks of the second half's first 1.2 MB, with textures
    // straight after
    static uint32_t Map32(uint32_t offset) {
        offset &= kVramSize - 4;
        constexpr uint32_t bank = 0x00400000u;
        return (offset & ~(2 * bank - 1)) | ((offset & (bank - 4)) << 1) | ((offset & bank) ? 4 : 0);
    }
    uint32_t Read32(uint32_t offset32) const;
    void Write32(uint32_t offset32, uint32_t value);
    // What changed in video memory and the palette since a texture was read from it: a count per 4 KB page (of the
    // 64-bit view) and one for the palette, moved on by every write (for the GPU renderer's texture cache)
    std::vector<uint32_t> pageGen = std::vector<uint32_t>(kVramSize >> 12);
    uint32_t paletteGen = 0;
    void Touch(uint32_t offset64, uint32_t length) {
        if (!length) {
            return;
        }
        const uint32_t first = (offset64 & (kVramSize - 1)) >> 12, last = ((offset64 & (kVramSize - 1)) + length - 1) >> 12;
        for (uint32_t p = first; p <= last && p < pageGen.size(); p++) {
            pageGen[p]++;
        }
    }
    void Touch32(uint32_t offset32) {
        pageGen[(Map32(offset32) & (kVramSize - 1)) >> 12]++;
    }

    // Registers (0x005F8000 - 0x005F9FFF): offsets from 0x005F8000
    std::array<uint32_t, 0x2000 / 4> regs{};
    // The video memory (64-bit view) the last render into a texture wrote: the GPU renderer reads that picture smoothly
    // when it draws at more than the board's resolution (port/gpu_render.cpp). Empty: none yet
    uint32_t textureRenderAt = 0, textureRenderEnd = 0;
    uint32_t &Reg(uint32_t offset) {
        return regs[(offset & 0x1FFF) >> 2];
    }
    uint32_t ReadRegister(uint32_t offset, unsigned line, bool inVblank);
    // What a write sets off: none, start a render, reset the TA's lists
    enum class Action { None, StartRender, ListInit, ListCont };
    Action WriteRegister(uint32_t offset, uint32_t value);

    // --- the tile accelerator ---
    // 32 bytes for the polygon path (0x10000000); the list types whose end it marks (bit numbers of ISTNRM)
    void TaWrite(const uint32_t *data32, std::vector<unsigned> &listEnds);
    void TaReset();
    // Everything the TA was given since its lists were last started, by where its parameters go in video memory
    // (TA_ISP_BASE: games build the next frame's lists in one place while the last frame's are drawn from another)
    std::map<uint32_t, std::vector<uint32_t>> taLists;
    uint32_t taBase = 0;
    // The lists handed over for drawing by the last STARTRENDER (those at PARAM_BASE)
    std::vector<uint32_t> renderData;
    uint64_t renders = 0;
    // How the renderers show that render past the board's picture (the widescreen feature, video/wide.h; set by the
    // native frame at STARTRENDER, nothing for the model's frames): `side` more board columns on each side of the
    // picture's width, everything drawn `side` to the right, and polygons whose parameters are in one of `shifts`
    // (word ranges of renderData: a level-2 call's output, a HUD element) moved by that range's dx as well, after
    // being stretched by its scale about the board's middle column (x 320). With `pillarbox` the picture is the
    // board's, shown in the middle of a wide one (screens that are not made to be seen wider).
    struct WideShift {
        uint32_t first = 0, end = 0; // words [first, end) of renderData
        float dx = 0, scale = 1;
    };
    struct WideView {
        int side = 0;
        bool pillarbox = false;
        float squeeze = 1; // (a render into a texture, with side 0: its wide scene drawn this much narrower, video/wide.h)
        float slide = 0;   // (what no shift covers, moved this many columns more: the view at its stage's end)
        std::vector<WideShift> shifts; // (in order, not overlapping)
    } wide;

    // The picture the display shows now (from FB_R_SOF1 in the format FB_R_CTRL says), 0xAABBGGRR
    void ReadFrameBuffer(std::vector<uint32_t> &out, int &width, int &height) const;
    // Rows [firstRow, endRow) of it into `out` (sized for the whole picture): the display scanning it out a band
    // at a time
    void ReadFrameBufferRows(std::vector<uint32_t> &out, int &width, int &height, int firstRow, int endRow) const {
        ReadFrameBufferRows(regs, vram, out, width, height, firstRow, endRow);
    }
    // (from a register file and video memory held elsewhere: the native board's)
    static void ReadFrameBufferRows(const std::array<uint32_t, 0x2000 / 4> &regs, const std::vector<uint8_t> &vram, std::vector<uint32_t> &out,
                                    int &width, int &height, int firstRow, int endRow);

    void Serialize(Archive &ar);

    // The TA's place in the stream (which list is open, a 64-byte parameter's second half to come, the last header): handed
    // over when the board's native part (video/native_board.h) and the model take turns
    struct TaState {
        int listType = -1;
        unsigned wordsLeft = 0;
        uint32_t polyControl = 0;
        bool modVolume = false, sprite = false;
    };
    // The TA's place after a packet (as TaWrite and video/native_board.h's Packet keep it); the list end's ISTNRM bit, or -1
    static int TaStep(TaState &t, const uint32_t *packet) {
        if (t.wordsLeft) {
            t.wordsLeft = 0;
            return -1;
        }
        const uint32_t pcw = packet[0];
        switch (pcw >> 29) {
        case 0: {
            static constexpr int kEndBits[5] = {7, 8, 9, 10, 21};
            const int named = static_cast<int>((pcw >> 24) & 7);
            const int bit = kEndBits[t.listType >= 0 ? t.listType : named > 4 ? 0 : named];
            t.listType = -1;
            return bit;
        }
        case 4:
        case 5:
            if (t.listType < 0) {
                const int type = static_cast<int>((pcw >> 24) & 7);
                t.listType = type > 4 ? 0 : type;
            }
            t.polyControl = pcw;
            t.sprite = (pcw >> 29) == 5;
            t.modVolume = !t.sprite && (t.listType == 1 || t.listType == 3);
            if (!t.sprite && !t.modVolume) {
                const bool volume = pcw & (1u << 6), texture = pcw & (1u << 3), offset = texture && (pcw & (1u << 2));
                if (((pcw >> 4) & 3) == 2 && (offset || volume)) {
                    t.wordsLeft = 8;
                }
            }
            return -1;
        case 7: {
            const uint32_t c = t.polyControl;
            const bool texture = c & (1u << 3), volume = c & (1u << 6);
            if (t.sprite || t.modVolume || (texture && (volume || ((c >> 4) & 3) == 1))) {
                t.wordsLeft = 8;
            }
            return -1;
        }
        default: return -1;
        }
    }
    // Whether 32-byte vertices after this one leave its place as it is (TaStep's case 7)
    static bool TaStays(const TaState &t) {
        const uint32_t c = t.polyControl;
        return !t.wordsLeft && !t.sprite && !t.modVolume && !((c & (1u << 3)) && ((c & (1u << 6)) || ((c >> 4) & 3) == 1));
    }
    static bool SameTaState(const TaState &a, const TaState &b) {
        return a.listType == b.listType && a.wordsLeft == b.wordsLeft && a.polyControl == b.polyControl && a.modVolume == b.modVolume &&
               a.sprite == b.sprite;
    }
    TaState GetTaState() const {
        return {m_listType, m_wordsLeft, m_polyControl, m_modVolume, m_sprite};
    }
    void SetTaState(const TaState &t) {
        m_listType = t.listType;
        m_wordsLeft = t.wordsLeft;
        m_polyControl = t.polyControl;
        m_modVolume = t.modVolume;
        m_sprite = t.sprite;
    }

private:
    int m_listType = -1;        // the open list (-1: none)
    unsigned m_wordsLeft = 0;   // of a 64-byte parameter whose first half has come
    uint32_t m_polyControl = 0; // the last polygon or sprite header's parameter control word
    bool m_modVolume = false, m_sprite = false;
    unsigned VertexWords() const;
};

} // namespace naomicomp
