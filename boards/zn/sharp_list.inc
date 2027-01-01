// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include <cstring>
namespace mare::zn {
void SharpList::Begin(int factor, int rows) {
    mask = rows;
    scale = factor;
    data.assign(1 + kPages, 0);
    table = 1;
    dirty.fill(0);
    passes.clear();
    upload = 0;
}

void SharpList::Dirty(int l, int t, int r, int b) {
    if (l > r || t > b) {
        return;
    }
    const auto bits = uint16_t((2u << (r >> 6)) - (1u << (l >> 6)));
    for (int y = t >> 3; y <= b >> 3; ++y) {
        dirty[y & (mask >> 3)] |= bits;
    }
}

// Texture words (and palette indices) are the native 16-bit values in the
// reference chip, not obtained by rounding any of the enlarged subpixels.
// Freeze pages on first read, preserving the earlier mapping on a rewrite.
void SharpList::Reads(const Gpu &chip, int x, int y, int w, int h) {
    EndUpload();
    bool cloned = false;
    for (int j = y >> 3; j <= (y + h - 1) >> 3; ++j) {
        const unsigned band = unsigned(j) & unsigned(mask >> 3);
        for (int i = x >> 6; i <= (x + w - 1) >> 6; ++i) {
            const unsigned col = unsigned(i) & 15, id = band * 16 + col;
            if (data[table + id]) {
                if (!(dirty[band] & (1u << col))) {
                    continue;
                }
                if (!cloned) {
                    const auto next = unsigned(data.size());
                    data.resize(next + kPages);
                    memcpy(data.data() + next, data.data() + table, kPages * sizeof(uint32_t));
                    table = next;
                    cloned = true;
                }
            }
            dirty[band] &= uint16_t(~(1u << col));
            const auto at = unsigned(data.size());
            data[table + id] = at;
            data.resize(at + 256);
            for (unsigned k = 0; k < 8; k++) {
                memcpy(data.data() + at + 32 * k, chip.vram.data() + (band * 8 + k) * 1024 + col * 64, 128);
            }
        }
    }
}

void SharpList::Add(unsigned at, int l, int t, int r, int b) {
    for (int y = t / 8; y <= (b - 1) / 8; y++) {
        for (int x = l / 8; x <= (r - 1) / 8; x++) {
            const auto tile = unsigned((y & (mask >> 3)) * 128 + x);
            auto &bin = bins[tile];
            if (bin.empty()) {
                used.push_back(tile);
            }
            bin.push_back(at);
        }
    }
}
void SharpList::EndUpload() {
    if (!upload) {
        return;
    }
    auto *p = data.data() + upload;
    Add(upload, int(p[1]), int(p[2]), int(p[3]), int(p[4]));
    Dirty(int(p[1]), int(p[2]), int(p[3]) - 1, int(p[2]));
    upload = 0;
}
void SharpList::Block(int x, int y, uint32_t colour) {
    y &= mask;
    if (!upload || int(data[upload + 3]) != x || int(data[upload + 2]) != y) {
        EndUpload();
        upload = unsigned(data.size());
        data.insert(data.end(), {3, unsigned(x), unsigned(y), unsigned(x), unsigned(y + 1)});
    }
    ++data[upload + 3];
    data.push_back(colour);
}

void SharpList::Fill(int x, int y, int w, int h, uint32_t colour) {
    EndUpload();
    if (w <= 0) {
        return;
    }
    while (h > 0) {
        y &= mask;
        const int n = std::min(h, mask + 1 - y);
        Add(unsigned(data.size()), x, y, x + w, y + n);
        data.insert(data.end(), {2, unsigned(x), unsigned(y), unsigned(x + w), unsigned(y + n), colour});
        y += n;
        h -= n;
    }
}

unsigned SharpList::Shape(const Gpu &g, const Gpu::Mode &m, int l, int t, int r, int b, bool triangle) {
    EndUpload();
    if (l >= r || t >= b) {
        return 0;
    }
    const auto at = unsigned(data.size());
    Add(at, l, t, r, b);
    const auto flags = unsigned(m.textured | m.raw << 1 | m.blend << 2 | m.woven << 3 | g.m_setMask << 4 | g.m_checkMask << 5 | m.abr << 6 |
                                std::min(m.depth, 2) << 8 | g.m_flipX << 10 | g.m_flipY << 11);
    data.insert(data.end(), {triangle ? 0u : 1u, unsigned(l), unsigned(t), unsigned(r), unsigned(b), flags, table, m.tx, m.ty, m.cx, m.cy, g.m_uAnd, g.m_uOr,
                             g.m_vAnd, g.m_vOr});
    return at;
}
void Gpu::SharpRectangle(int l, int t, int r, int b, const Mode &m, uint32_t c, uint32_t u, uint32_t v) {
    auto &list = *sharp->list;
    if (list.Shape(*this, m, l, t, r, b, false)) {
        list.data.insert(list.data.end(), {c, u & 255, v & 255});
    }
}

void SharpList::Flush() {
    EndUpload();
    if (used.empty()) {
        return;
    }
    const auto first = unsigned(data.size());
    passes.push_back({0, first, unsigned(used.size())});
    data.resize(first + 3 * used.size());
    unsigned at = first;
    for (auto tile : used) {
        auto &bin = bins[tile];
        data[at++] = tile;
        data[at++] = unsigned(data.size());
        data[at++] = unsigned(bin.size());
        data.insert(data.end(), bin.begin(), bin.end());
        bin.clear();
    }
    used.clear();
}
void SharpList::Copy(unsigned sx, unsigned sy, unsigned tx, unsigned ty, unsigned w, unsigned h, unsigned flags) {
    Flush();
    passes.push_back({1, unsigned(data.size()), h});
    data.insert(data.end(), {sx, sy, tx, ty, w, h, flags});
    Dirty(0, int(ty), 1023, int(ty + h - 1));
}

void SharpList::Finish(const Gpu &chip, const Gpu &now) {
    Flush();
    shown = now.Where();
    fallback = unsigned(data.size());
    data.resize(fallback + unsigned(shown.height), 0);
    // A jump can leave the replay and the board showing different words.
    // Supply only rows that need the board's own pixels, including 24-bit video.
    for (int y = 0; y < shown.height; y++) {
        const unsigned row = ((shown.fromY + unsigned(y - shown.top)) & unsigned(mask)) * 1024;
        const auto *a = chip.vram.data() + row, *b = now.vram.data() + row;
        if (!shown.deep && !memcmp(a, b, 2048)) {
            continue;
        }
        data[fallback + unsigned(y)] = unsigned(data.size());
        for (int x = 0; x < 1024; ++x) {
            data.push_back(shown.deep || a[x] != b[x] ? 0x10000u | b[x] : 0u);
        }
    }
}
} // namespace mare::zn
