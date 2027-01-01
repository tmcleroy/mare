// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
#include "pvr.h"
#include "ta_passes.h"

#include <algorithm>

#include "../runtime/state.h"

#include <cstring>

namespace naomicomp {

namespace {
    enum : uint32_t {
        kId = 0x000,
        kRevision = 0x004,
        kSoftReset = 0x008,
        kStartRender = 0x014,
        kFbRCtrl = 0x044,
        kFbRSof1 = 0x050,
        kFbRSof2 = 0x054,
        kFbRSize = 0x05C,
        kSpgLoad = 0x0D8,
        kSpgControl = 0x0D0,
        kSpgStatus = 0x10C,
        kTaListInit = 0x144,
        kTaListCont = 0x160,
    };
    uint32_t Get32(const uint8_t *p) {
        uint32_t v;
        std::memcpy(&v, p, 4);
        return v;
    }
} // namespace

Pvr::Pvr()
    : vram(kVramSize) {
    Reg(kId) = 0x17FD11DB;
    Reg(kRevision) = 0x00000011;
    Reg(kSpgLoad) = 0x020C0359; // (525 lines of 858 pixels: 480 lines progressive at 31 kHz)
}

uint32_t Pvr::Read32(uint32_t offset32) const {
    return Get32(&vram[Map32(offset32)]);
}

void Pvr::Write32(uint32_t offset32, uint32_t value) {
    std::memcpy(&vram[Map32(offset32)], &value, 4);
    Touch32(offset32);
}

uint32_t Pvr::ReadRegister(uint32_t offset, unsigned line, bool inVblank) {
    offset &= 0x1FFC;
    if (offset == kSpgStatus) {
        // scan line, field, blank, horizontal and vertical sync
        return (line & 0x3FF) | (inVblank ? (1u << 13) | (1u << 11) : 0);
    }
    return Reg(offset);
}

Pvr::Action Pvr::WriteRegister(uint32_t offset, uint32_t value) {
    offset &= 0x1FFC;
    switch (offset) {
    case kId: case kRevision: case kSpgStatus: return Action::None;
    case kStartRender:
        renderData = taLists[Reg(0x020) & 0x00F00000u];
        renders++;
        return Action::StartRender;
    case kTaListInit:
        if (value & 0x80000000u) {
            TaReset();
            return Action::ListInit;
        }
        return Action::None;
    case kTaListCont:
        if (value & 0x80000000u) {
            m_listType = -1;
            m_wordsLeft = 0;
            ta::MarkPass(taLists[taBase], regs);
            return Action::ListCont;
        }
        return Action::None;
    default:
        if (offset >= 0x1000) {
            paletteGen++;
        }
        Reg(offset) = value;
        return Action::None;
    }
}

void Pvr::TaReset() {
    taBase = Reg(0x128) & 0x00F00000u;
    taLists[taBase].clear();
    m_listType = -1;
    m_wordsLeft = 0;
}

// How many 32-bit words a vertex of the current polygon type takes (8 or 16)
unsigned Pvr::VertexWords() const {
    if (m_modVolume || m_sprite) {
        return 16;
    }
    const uint32_t c = m_polyControl;
    const bool texture = c & (1u << 3), volume = c & (1u << 6), uv16 = c & 1;
    const unsigned colour = (c >> 4) & 3;
    (void)uv16;
    if (!texture) {
        return 8;
    }
    if (!volume) {
        return colour == 1 ? 16 : 8; // (floating point colour with a texture: types 5 and 6)
    }
    return 16; // (two volumes with a texture: types 11 to 14)
}

void Pvr::TaWrite(const uint32_t *d, std::vector<unsigned> &listEnds) {
    std::vector<uint32_t> &list = taLists[taBase];
    AppendPacket(list, d);
    if (m_wordsLeft) {
        m_wordsLeft = 0; // (the second half of a 64-byte parameter)
        return;
    }
    const uint32_t pcw = d[0];
    const unsigned type = pcw >> 29;
    switch (type) {
    case 0: // end of list
        // (with no list open, an empty one: the list its own control word names, as Flycast has it. Melty Blood Actress
        // Again's library ends lists it put nothing in, and waits for their interrupts)
        if (m_listType < 0) {
            const int named = static_cast<int>((pcw >> 24) & 7);
            m_listType = named > 4 ? 0 : named;
        }
        {
            static const unsigned kEndBits[5] = {7, 8, 9, 10, 21};
            listEnds.push_back(kEndBits[m_listType]);
        }
        m_listType = -1;
        return;
    case 1: // user tile clip
    case 2: // object list set
        return;
    case 4: { // polygon or modifier volume
        if (m_listType < 0) {
            m_listType = static_cast<int>((pcw >> 24) & 7);
            if (m_listType > 4) {
                m_listType = 0;
            }
        }
        m_modVolume = m_listType == 1 || m_listType == 3;
        m_sprite = false;
        m_polyControl = pcw;
        if (!m_modVolume) {
            const bool volume = pcw & (1u << 6), texture = pcw & (1u << 3), offset = texture && (pcw & (1u << 2));
            const unsigned colour = (pcw >> 4) & 3;
            if (colour == 2 && (offset || volume)) {
                m_wordsLeft = 8; // (types 2 and 4: 64 bytes)
            }
        }
        return;
    }
    case 5: // sprite
        if (m_listType < 0) {
            m_listType = static_cast<int>((pcw >> 24) & 7);
            if (m_listType > 4) {
                m_listType = 0;
            }
        }
        m_sprite = true;
        m_modVolume = false;
        m_polyControl = pcw;
        return;
    case 7: // vertex
        if (VertexWords() == 16) {
            m_wordsLeft = 8;
        }
        return;
    default: return;
    }
}

void Pvr::ReadFrameBuffer(std::vector<uint32_t> &out, int &width, int &height) const {
    ReadFrameBufferRows(out, width, height, 0, 1 << 30);
}

void Pvr::ReadFrameBufferRows(const std::array<uint32_t, 0x2000 / 4> &regs, const std::vector<uint8_t> &vram, std::vector<uint32_t> &out,
                              int &width, int &height, int firstRow, int endRow) {
    const uint32_t ctrl = regs[kFbRCtrl >> 2], size = regs[kFbRSize >> 2];
    const unsigned depth = (ctrl >> 2) & 3;
    const unsigned words = (size & 0x3FF) + 1, lines = ((size >> 10) & 0x3FF) + 1;
    const unsigned modulus = ((size >> 20) & 0x3FF) - 1;
    const unsigned bytesPerPixel = depth == 0 || depth == 1 ? 2 : depth == 2 ? 3 : 4;
    width = static_cast<int>(words * 4 / bytesPerPixel);
    height = static_cast<int>(lines);
    if (!(ctrl & 1) || width <= 0 || width > 1024 || height > 1024) {
        width = 640;
        height = 480;
        out.assign(640 * 480, 0xFF000000u);
        return;
    }
    out.resize(static_cast<size_t>(width) * height);
    firstRow = std::max(firstRow, 0);
    endRow = std::min(endRow, height);
    uint32_t at = (regs[kFbRSof1 >> 2] & (kVramSize - 4)) + static_cast<uint32_t>(firstRow) * (words + modulus) * 4;
    for (int y = firstRow; y < endRow; y++) {
        const uint32_t lineStart = at;
        for (int x = 0; x < width; x++) {
            uint32_t r, g, b;
            const uint32_t byte = lineStart + static_cast<uint32_t>(x) * bytesPerPixel;
            auto readByte = [&](uint32_t o) { return vram[Map32(o & ~3u) + (o & 3)]; };
            if (bytesPerPixel == 2) {
                const uint32_t v = readByte(byte) | (readByte(byte + 1) << 8);
                if (depth == 0) {
                    r = (v >> 10) & 31, g = (v >> 5) & 31, b = v & 31;
                    r = (r << 3) | (r >> 2), g = (g << 3) | (g >> 2), b = (b << 3) | (b >> 2);
                } else {
                    r = (v >> 11) & 31, g = (v >> 5) & 63, b = v & 31;
                    r = (r << 3) | (r >> 2), g = (g << 2) | (g >> 4), b = (b << 3) | (b >> 2);
                }
            } else {
                b = readByte(byte), g = readByte(byte + 1), r = readByte(byte + 2);
            }
            out[static_cast<size_t>(y) * width + x] = 0xFF000000u | (b << 16) | (g << 8) | r;
        }
        at = lineStart + (words + modulus) * 4;
    }
}

void Pvr::Serialize(Archive &ar) {
    ar.Vec(vram);
    ar.Pod(regs);
    uint64_t count = taLists.size();
    ar.Pod(count);
    if (ar.Saving()) {
        for (auto &[base, list] : taLists) {
            uint32_t b = base;
            ar.Pod(b);
            ar.Vec(list);
        }
    } else {
        taLists.clear();
        for (uint64_t i = 0; i < count && ar.Ok(); i++) {
            uint32_t b = 0;
            ar.Pod(b);
            ar.Vec(taLists[b]);
        }
        // (whatever a renderer cached from video memory is stale now; a rollback state put back a page at a time has
        // moved on the counts of the pages it changed)
        if (!ar.Paging()) {
            for (uint32_t &g : pageGen) {
                g++;
            }
        }
        paletteGen++;
    }
    ar.Pod(taBase);
    ar.Vec(renderData);
    ar.Pod(m_listType);
    ar.Pod(m_wordsLeft);
    ar.Pod(m_polyControl);
    ar.Pod(m_modVolume);
    ar.Pod(m_sprite);
}

} // namespace naomicomp
