// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp; from spelunkomp's and cps2recomp's port/side_art.h.
//
// The Display page's Side art, On and Split: pictures in the room a 4:3 picture leaves at its sides in a wide window, one
// each side or one split across both, each whole over a blurred copy of itself or made to fill its side. They are the
// game's covers, the launcher's (recomp-common/game_covers.h: its arcade flyers, downloaded for the player, or the
// player's own: the one the Library shows, on both sides, or its next on the right), or the title Make side art made
// (port/side_art.h, side-art/title.png); each stands in for the other where the game has not got it. A player's own
// left.png, right.png or split.png in side-art/ is shown in that side's place. Drawn as a layer of the window, never over
// the picture, and never read by or written to the board.
#pragma once

#include <SDL3/SDL.h>

#include "../recomp-common/game_covers.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace naomicomp {

class SidePictures {
public:
    std::vector<uint32_t> pixels; // red in the low byte, alpha in the high; width x height, stretched over the window
    int width = 0, height = 0;

    // How they are shown (the features: runtime/features.cpp): `split` one picture cut in two, its left half on the left and
    // its right half on the right, each against the game's picture (else one each side); `fill` each made as large as fills
    // its side, cut where it is larger (else all of it, as large as fits, over a blurred copy); `title` the game's title (else
    // its cover); `two` the game's next cover on the right
    void Choose(bool split, bool fill, bool title, bool two) {
        if (split != m_split || fill != m_fill || title != m_titleChosen || two != m_two) {
            m_split = split;
            m_fill = fill;
            m_titleChosen = title;
            m_two = two;
            m_shapeW = m_shapeH = -1;
        }
    }

    // The covers (the first two), the title made in `folder` (side-art/ in the saves folder) and the player's own there
    void Load(const std::filesystem::path &folder) {
        Clear();
        for (const std::filesystem::path &file : recomp::covers::Given()) {
            Art a;
            if (m_covers.size() < 2 && Read(file, 1, a)) {
                m_covers.push_back(std::move(a));
            }
        }
        // (side-art.txt: its first line the plan's, then each picture's name and its pixel's width over its height)
        std::ifstream in(folder / "side-art.txt");
        std::string name;
        double aspect = 1;
        std::getline(in, name);
        while (in >> name >> aspect) {
            if (name == "title.png") {
                Read(folder / name, aspect, m_title);
            }
        }
        Read(folder / "left.png", 1, m_left);
        Read(folder / "right.png", 1, m_right);
        Read(folder / "split.png", 1, m_whole);
    }
    void Clear() {
        m_covers.clear();
        m_title = m_left = m_right = m_whole = Art{};
        pixels.clear();
        width = height = 0;
        m_shapeW = m_shapeH = -1;
    }
    bool HasCover() const {
        return !m_covers.empty();
    }
    bool HasTitle() const {
        return !m_title.pixels.empty();
    }

    // The layer for a window of ow x oh pixels with the picture at `picture`: true if it is new (to be handed on);
    // nothing to show (no room, no pictures): pixels empty. `topLeft`, `topRight`: how far down the window (in its
    // pixels) the gadgets reach on that side, the picture there fitted below them (../frontend/side_art.h's alike)
    bool Frame(const SDL_FRect &picture, int ow, int oh, int topLeft = 0, int topRight = 0) {
        const int px0 = static_cast<int>(std::floor(picture.x)), px1 = static_cast<int>(std::ceil(picture.x + picture.w));
        if (ow <= 0 || oh <= 0 || (ow == m_shapeW && oh == m_shapeH && px0 == m_px0 && px1 == m_px1 && topLeft == m_topLeft && topRight == m_topRight)) {
            return false;
        }
        m_shapeW = ow;
        m_shapeH = oh;
        m_px0 = px0;
        m_px1 = px1;
        m_topLeft = topLeft;
        m_topRight = topRight;
        // (made at most about 1080 lines high, smoothed up to the window)
        const int s = std::max(1, (oh + 1079) / 1080);
        width = (ow + s - 1) / s;
        height = (oh + s - 1) / s;
        // (the room the gadgets leave, in the layer's pixels: a side with less than a third of its height left is
        // drawn whole as before, the panels over it)
        auto below = [&](int top) {
            const int t = (top + s - 1) / s;
            return t > 0 && height - t >= height / 3 ? t : 0;
        };
        const int tl = below(topLeft), tr = below(topRight);
        const int left = px0 / s, right = (px1 + s - 1) / s;
        const int least = std::max(8, height / 12); // (a side narrower than this: none there)
        const Art *title = HasTitle() ? &m_title : nullptr, *l = title, *r = title;
        if (HasCover() && !(m_titleChosen && title)) {
            l = &m_covers.front();
            r = m_two ? &m_covers.back() : l;
        }
        l = !m_left.pixels.empty() ? &m_left : l;
        r = !m_right.pixels.empty() ? &m_right : r ? r : l;
        if (m_split) {
            l = r = !m_whole.pixels.empty() ? &m_whole : HasCover() && !(m_titleChosen && title) ? &m_covers.front() : title;
        }
        const bool drawLeft = l && left >= least, drawRight = r && width - right >= least;
        if (!drawLeft && !drawRight) {
            const bool was = !pixels.empty();
            pixels.clear();
            return was;
        }
        pixels.assign(static_cast<size_t>(width) * height, 0);
        // (split: as large as both sides allow, the narrower side's room deciding, so that the halves are the same size)
        const int room = std::min(drawLeft ? left : width - right, drawRight ? width - right : left);
        if (drawLeft) {
            m_split ? Panel(*l, 0, left, 0.0, 0.5, +1, room, tl) : Panel(*l, 0, left, 0.0, 1.0, 0, left, tl);
        }
        if (drawRight) {
            m_split ? Panel(*r, right, width, 0.5, 1.0, -1, room, tr) : Panel(*r, right, width, 0.0, 1.0, 0, width - right, tr);
        }
        return true;
    }

private:
    struct Art {
        std::vector<uint32_t> pixels;
        int w = 0, h = 0;
        double aspect = 1; // (a pixel's width over its height)
    };
    std::vector<Art> m_covers;             // (the Library's, then the next, where there are two)
    Art m_title, m_left, m_right, m_whole; // (the title made; the player's own)
    bool m_split = false, m_fill = false, m_titleChosen = false, m_two = false;
    int m_shapeW = -1, m_shapeH = -1, m_px0 = 0, m_px1 = 0, m_topLeft = 0, m_topRight = 0;

    static bool Read(const std::filesystem::path &path, double aspect, Art &art) {
        std::error_code e;
        if (!std::filesystem::is_regular_file(path, e)) {
            return false;
        }
        SDL_Surface *loaded = SDL_LoadPNG(path.string().c_str());
        if (!loaded) {
            return false;
        }
        SDL_Surface *rgba = SDL_ConvertSurface(loaded, SDL_PIXELFORMAT_ABGR8888); // (red in the low byte)
        SDL_DestroySurface(loaded);
        if (!rgba) {
            return false;
        }
        art.w = rgba->w;
        art.h = rgba->h;
        art.aspect = aspect > 0.1 && aspect < 10 ? aspect : 1;
        art.pixels.resize(static_cast<size_t>(art.w) * art.h);
        for (int y = 0; y < art.h; y++) {
            const auto *row = reinterpret_cast<const uint32_t *>(static_cast<const uint8_t *>(rgba->pixels) + static_cast<size_t>(y) * rgba->pitch);
            std::copy(row, row + art.w, art.pixels.begin() + static_cast<std::ptrdiff_t>(y) * art.w);
        }
        SDL_DestroySurface(rgba);
        return art.w > 0 && art.h > 0;
    }

    // (a picture's colour at a place in it, 0 to 1 across and down, smoothed between its four nearest pixels)
    static uint32_t Sample(const Art &a, double u, double v) {
        const double fx = std::clamp(u * a.w - 0.5, 0.0, a.w - 1.0), fy = std::clamp(v * a.h - 0.5, 0.0, a.h - 1.0);
        const int x0 = static_cast<int>(fx), y0 = static_cast<int>(fy);
        const int x1 = std::min(x0 + 1, a.w - 1), y1 = std::min(y0 + 1, a.h - 1);
        const double tx = fx - x0, ty = fy - y0;
        const uint32_t c00 = a.pixels[static_cast<size_t>(y0) * a.w + x0], c10 = a.pixels[static_cast<size_t>(y0) * a.w + x1];
        const uint32_t c01 = a.pixels[static_cast<size_t>(y1) * a.w + x0], c11 = a.pixels[static_cast<size_t>(y1) * a.w + x1];
        uint32_t out = 0xFF000000u;
        for (int sh = 0; sh < 24; sh += 8) {
            const double top = ((c00 >> sh) & 0xFF) * (1 - tx) + ((c10 >> sh) & 0xFF) * tx;
            const double bottom = ((c01 >> sh) & 0xFF) * (1 - tx) + ((c11 >> sh) & 0xFF) * tx;
            out |= static_cast<uint32_t>(std::lround(top * (1 - ty) + bottom * ty)) << sh;
        }
        return out;
    }

    // One side, columns x0 to x1 of the layer, given the part u0 to u1 of the picture across (all of it, or a half
    // for split). Fit: first the part made small and large again (blurred), darkened, filling the side; then the part
    // whole, as large as fits (with a margin, none for split), centred, or against the game's picture (`toward`: +1 the
    // side's right edge, -1 its left). Fill: the part as large as fills the side, cut at the far edges. Its pixels
    // kept square-edged when it is made 2x or more and that is near the size wanted. `room`: the width the scale is
    // worked out for (split: the narrower side's, so that both halves are the same size).
    // (`top`: the side's rows from there down only, the gadgets above)
    void Panel(const Art &art, int x0, int x1, double u0, double u1, int toward, int room, int top = 0) {
        const int pw = x1 - x0, ph = height - top;
        const double partW = art.w * art.aspect * (u1 - u0), partH = art.h; // (the part's shape as the screen shows it)
        // (the scale: fill the side, or fit in it)
        const int margin = m_fill || toward != 0 ? 0 : std::max(2, room / 16);
        const double want = m_fill ? std::max(room / partW, ph / partH) : std::min((room - 2.0 * margin) / partW, (ph - 2.0 * margin) / partH);
        if (want <= 0) {
            return;
        }
        // (one shown at half its size or less, a cover: made half as large first, as often as that takes, to be smooth)
        Art less;
        for (double s = want; s <= 0.5 && (less.pixels.empty() ? art.w > 1 && art.h > 1 : less.w > 1 && less.h > 1); s *= 2) {
            if (less.pixels.empty()) {
                less = art;
            }
            recomp::covers::Halve(less.pixels, less.w, less.h);
        }
        const Art &a = less.pixels.empty() ? art : less;
        const double whole = std::floor(want);
        const bool sharp = whole >= 2 && (m_fill ? want / (whole + 1) >= 0.8 : whole / want >= 0.8);
        const double scale = !sharp ? want : m_fill ? whole + 1 : whole;
        const int dw = static_cast<int>(std::lround(partW * scale)), dh = static_cast<int>(std::lround(partH * scale));
        const int dx = toward > 0 ? x1 - dw : toward < 0 ? x0 : x0 + (pw - dw) / 2, dy = (ph - dh) / 2;
        if (dw < pw || dh < ph) {
            // (the fill behind where the part does not cover the side: the part cut to the side's shape, 1/12 of its
            // size, smoothed up and darkened to 30%)
            Art small;
            const double cover = std::max(pw / partW, ph / partH);
            small.w = std::max(2, pw / 12);
            small.h = std::max(2, ph / 12);
            small.pixels.resize(static_cast<size_t>(small.w) * small.h);
            for (int y = 0; y < small.h; y++) {
                for (int x = 0; x < small.w; x++) {
                    const double sx = ((x + 0.5) / small.w * pw - pw / 2.0) / (partW * cover) + 0.5;
                    const double sy = ((y + 0.5) / small.h * ph - ph / 2.0) / (partH * cover) + 0.5;
                    uint32_t r = 0, g = 0, b = 0;
                    for (int k = 0; k < 9; k++) {
                        const double u = u0 + std::clamp(sx + ((k % 3) - 1) * 0.02, 0.0, 1.0) * (u1 - u0);
                        const uint32_t c = Sample(a, u, sy + ((k / 3) - 1) * 0.02);
                        r += c & 0xFF;
                        g += (c >> 8) & 0xFF;
                        b += (c >> 16) & 0xFF;
                    }
                    small.pixels[static_cast<size_t>(y) * small.w + x] = 0xFF000000u | (b / 9 * 3 / 10) << 16 | (g / 9 * 3 / 10) << 8 | (r / 9 * 3 / 10);
                }
            }
            for (int y = 0; y < ph; y++) {
                for (int x = 0; x < pw; x++) {
                    pixels[static_cast<size_t>(y + top) * width + x0 + x] = Sample(small, (x + 0.5) / pw, (y + 0.5) / ph);
                }
            }
        }
        // (the part, only where it is in the side)
        for (int y = std::max(0, dy); y < std::min(ph, dy + dh); y++) {
            for (int x = std::max(x0, dx); x < std::min(x1, dx + dw); x++) {
                const double u = u0 + (x - dx + 0.5) / dw * (u1 - u0), v = (y - dy + 0.5) / dh;
                uint32_t c;
                if (sharp) {
                    const int ax = std::min(a.w - 1, static_cast<int>(u * a.w)), ay = std::min(a.h - 1, static_cast<int>(v * a.h));
                    c = a.pixels[static_cast<size_t>(ay) * a.w + ax] | 0xFF000000u;
                } else {
                    c = Sample(a, u, v);
                }
                pixels[static_cast<size_t>(y + top) * width + x] = c;
            }
        }
    }
};

} // namespace naomicomp
