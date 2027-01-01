// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from spelunkomp.
// What the port writes over the game's picture (the training tools' notes and readouts): a picture of its own, three
// times the game's size so its text is fine, see-through where nothing is written. The GPU lays it over the screen
// (Gpu::SetOverlay); the software path blends it into the picture.
#pragma once

#include "../recomp-common/frame_time.h"
#include "overlay_font.h"
#include "overlay_opacity.h"
#include "../recomp-common/menu_turn.h"
#include "../recomp-common/text.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace port {

class Hud {
public:
    static constexpr int kScale = 3;
    int width = 0, height = 0;
    std::vector<uint32_t> pixels; // red in the low byte, alpha in the high

    // A frame's writing begins: nothing written yet. `turn`: the words' turn on this picture, in degrees clockwise
    // (the Menu orientation: recomp-common/menu_turn.h), so they stand upright on a monitor turned on its side; the
    // marks (the hit boxes) are the picture's own, never turned
    // `large`: the words' letters a board pixel a dot (capitals 10 of the board's lines tall, not 20 of the 3x picture's 24): an
    // arcade monitor at the board's own lines (the compact menu's screen), where the small ones are a few lines and blur
    void Begin(int w, int h, int turn = 0, bool large = false) {
        m_wordsBefore.swap(m_words);
        m_words.clear();
        if (w != width || h != height || recomp::turn::Normal(turn) != m_turn || large != m_large) {
            m_large = large;
            width = w;
            height = h;
            m_turn = recomp::turn::Normal(turn);
            pixels.assign(static_cast<size_t>(w) * h, 0);
            m_wordsBefore = "\x01"; // (drawn again)
        }
        m_drawn = false;
        m_under.clear();
        m_panels.clear();
        m_marks.clear();
        m_showInputs = false;
        m_showCorner = false;
        m_showLine = false;
        m_texts.clear();
        m_graph.clear();
    }
    // The Frame time graph (recomp-common/frame_time.h): its small picture in the top right corner, under the FPS
    // counter's line when that is shown too
    void Graph(const recomp::FrameTimeGraph &graph, bool underFps) {
        constexpr int kW = recomp::FrameTimeGraph::kSmallWidth, kH = recomp::FrameTimeGraph::kSmallHeight;
        m_graph.assign(static_cast<size_t>(kW) * kH, 0);
        graph.DrawSmall({m_graph.data(), kW, kH}, 0, 0, static_cast<uint8_t>(PlateAlpha(0xDC000000u, m_opacity) >> 24));
        // (its words written again under it in the Overlay font, as large as the FPS counter's: recomp-common's dots
        // under the bars taken off; the longest that fits is chosen when it is drawn)
        std::fill(m_graph.begin() + static_cast<std::ptrdiff_t>(kGraphRows) * kW, m_graph.end(), 0u);
        m_graphWords.clear();
        for (int chars = 20; chars >= 4; chars--) {
            const std::string words = graph.Words(chars, kW - 4);
            if (m_graphWords.empty() || words != m_graphWords.back()) {
                m_graphWords.push_back(words);
            }
        }
        m_graphUnderFps = underFps;
        uint64_t hash = 0xCBF29CE484222325ull; // (FNV-1a: drawn again only when a bar changes)
        for (const uint32_t p : m_graph) {
            hash = (hash ^ p) * 0x100000001B3ull;
        }
        m_words += "G:" + std::to_string(hash) + (underFps ? "f:" : ":") + m_graphWords.front() + "\n";
    }
    // The Overlay opacity the frame's writing is drawn with (a change draws it again)
    void Opacity(const OverlayOpacity &o) {
        m_opacity = o;
    }
    // The Overlay font (overlay_font, frontend/overlay_font.h): Retro's letters or Modern's (a change draws it again).
    // On an arcade monitor's picture (`large`) Retro's always, a board pixel a dot: Modern's could not be read there
    void Font(bool retro) {
        retro = retro || m_large;
        TheOverlayFont().Retro(retro);
        m_words += retro ? "F:r\n" : "F:s\n";
    }
    // A line of words in a box near the top, in the middle
    void Note(const char *words) {
        m_words += "N:";
        m_words += words;
        m_words += '\n';
        m_note = words;
    }
    // The stick and buttons held (machine/cv1000.h's kIn bits), in the bottom left corner
    void SetButtons(int buttons) { // (how many the game has: four are shown of a game with fewer)
        m_buttons = buttons > 4 ? 6 : 4;
    }
    void Inputs(uint32_t bits) {
        m_words += "I:" + std::to_string(bits & 0x3FF) + "\n";
        m_inputs = bits & 0x3FF;
        m_showInputs = true;
    }
    // A box over the picture (the hit boxes), in this picture's pixels: from x0, y0 up to x1, y1; filled with `fill`
    // (its alpha as how much shows) inside an outline of `edge` (none if its alpha is 0)
    void Mark(int x0, int y0, int x1, int y1, uint32_t fill, uint32_t edge, bool round = false) {
        m_marks.push_back({x0, y0, x1, y1, fill, edge, round, {}});
        m_words += "M:" + std::to_string(x0) + "," + std::to_string(y0) + "," + std::to_string(x1) + "," + std::to_string(y1) + "," +
                   std::to_string(fill) + (round ? "o\n" : "\n");
    }
    // The same for what lies within some corners, in order round it (HitBox::corner; two are a line)
    void MarkShape(const std::vector<std::pair<float, float>> &corners, uint32_t fill, uint32_t edge) {
        m_marks.push_back({0, 0, 0, 0, fill, edge, false, corners});
        m_words += "S:";
        for (const auto &[x, y] : corners) {
            m_words += std::to_string(std::lround(x)) + "," + std::to_string(std::lround(y)) + ",";
        }
        m_words += std::to_string(fill) + "\n";
    }
    // A picture under all the rest (Game::drawOver), of w x h pixels, already turned as the picture is: stretched over
    // the whole of this one, each pixel as it is (the Overlay opacity is not its)
    void Under(const std::vector<uint32_t> &picture, int w, int h) {
        m_under = picture;
        m_underW = w;
        m_underH = h;
        uint64_t hash = 0xCBF29CE484222325ull; // (FNV-1a: whether it differs from the last frame's)
        for (const uint32_t p : picture) {
            hash = (hash ^ p) * 0x100000001B3ull;
        }
        m_words += "U:" + std::to_string(hash) + "\n";
    }
    // A short line in the bottom right corner (the game's speed)
    void Corner(const char *words) {
        m_words += "C:";
        m_words += words;
        m_words += '\n';
        m_corner = words;
        m_showCorner = true;
    }
    // A line along the bottom, in the middle (the input lag readout), at the foot of the picture where the input
    // display and the corner leave it room, above them where they do not
    void Line(const char *words) {
        m_words += "L:";
        m_words += words;
        m_words += '\n';
        m_line = words;
        m_showLine = true;
    }
    // Words anywhere (online play's names, ping, chat and notes): at x, y (fractions of the picture's width and height:
    // its left, middle or right at x as `align` is -1, 0 or 1; its top at y), in a colour (red in the low byte), on a
    // dark box
    // (`readout`: a game's own readout, the scoring readouts or a mode's lines: in the Overlay text size only on Small)
    void Text(float x, float y, int align, const std::string &words, uint32_t colour = 0xFFFFFFFFu, bool readout = false) {
        if (words.empty()) {
            return;
        }
        const float scale = readout ? m_readoutScale : m_ownScale;
        m_texts.push_back({x, y, align, words, colour, scale});
        m_words += "T:" + std::to_string(x) + "," + std::to_string(y) + "," + std::to_string(align) + "," + std::to_string(colour) + "," +
                   std::to_string(scale) + ":" + words + "\n";
    }
    // The Overlay text (overlay_text, as NAOMI's: Medium, Large, Extra large, Small): how large the port's own lines are
    // (the FPS counter, the input lag readout, notes, online play's lines); on Small a game's readouts are smaller too
    void TextSize(int choice) {
        constexpr float kOwn[] = {1.0f, 1.5f, 2.0f, 0.5f}; // (Retro's dots 2, 3, 4 and 1 pixels)
        m_ownScale = kOwn[std::clamp(choice, 0, 3)];
        m_readoutScale = choice == 3 ? m_ownScale : 1.0f;
        m_words += "S:" + std::to_string(choice) + "\n";
    }
    // One of the replay viewer's pictures (frontend/replay_viewer.h) over the words, upright as they are, in this picture's pixels
    void Panel(std::vector<uint32_t> picture, int x, int y, int w, int h) {
        uint64_t hash = 0xCBF29CE484222325ull; // (FNV-1a: whether it differs from the last frame's)
        for (const uint32_t p : picture) {
            hash = (hash ^ p) * 0x100000001B3ull;
        }
        m_words += "P:" + std::to_string(x) + "," + std::to_string(y) + "," + std::to_string(w) + "," + std::to_string(hash) + "\n";
        m_panels.push_back({std::move(picture), x, y, w, h});
    }
    // How tall the port's own lines' capitals are (TextSize)
    float OwnCapital() const {
        return Cap(m_ownScale);
    }
    // How tall they are at least (ReplayViewer::Type): on an arcade monitor a board pixel a dot, else no limit
    float LeastCapital() const {
        return m_large ? 10 * Dot() : 0;
    }
    // Something is written this frame
    bool Any() const {
        return !m_words.empty();
    }
    // What is written differs from the frame before: the picture is drawn again (call once, after the frame's writing)
    bool Changed() {
        const bool sameOpacity = m_opacity.panel == m_drawnOpacity.panel && m_opacity.ink == m_drawnOpacity.ink;
        if (m_words == m_wordsBefore && sameOpacity) {
            return false;
        }
        m_drawnOpacity = m_opacity;
        std::fill(pixels.begin(), pixels.end(), 0u);
        if (m_words.empty()) {
            return true;
        }
        m_to = pixels.data();
        m_toW = width;
        m_toH = height;
        for (const MarkBox &m : m_marks) {
            if (!m.corners.empty()) {
                Shape(m);
                continue;
            }
            if (m.round) { // (row by row, as wide as the circle is there, within one two pixels larger for its edge)
                const float mx = static_cast<float>(m.x0 + m.x1) / 2, my = static_cast<float>(m.y0 + m.y1) / 2;
                const float rx = static_cast<float>(m.x1 - m.x0) / 2, ry = static_cast<float>(m.y1 - m.y0) / 2;
                const auto half = [&](int y, float more) {
                    const float d = (static_cast<float>(y) + 0.5f - my) / (ry + more);
                    return d * d >= 1 ? 0.0f : (rx + more) * std::sqrt(1 - d * d);
                };
                for (int y = m.y0 - Edge(); y < m.y1 + Edge(); y++) {
                    const float in = half(y, 0), out = m.edge >> 24 ? half(y, static_cast<float>(Edge())) : in;
                    const int o0 = static_cast<int>(std::lround(mx - out)), i0 = static_cast<int>(std::lround(mx - in));
                    const int i1 = static_cast<int>(std::lround(mx + in)), o1 = static_cast<int>(std::lround(mx + out));
                    if (i1 > i0) {
                        Box(i0, y, i1 - i0, 1, Faded(m.fill, m_opacity.ink, 232, 254));
                    }
                    Box(o0, y, i0 - o0, 1, m.edge);
                    Box(i1, y, o1 - i1, 1, m.edge);
                }
                continue;
            }
            Box(m.x0, m.y0, m.x1 - m.x0, m.y1 - m.y0, Faded(m.fill, m_opacity.ink, 232, 254));
            if (m.edge >> 24) {
                const int t = Edge(); // (the outline's thickness)
                Box(m.x0 - t, m.y0 - t, m.x1 - m.x0 + 2 * t, t, m.edge);
                Box(m.x0 - t, m.y1, m.x1 - m.x0 + 2 * t, t, m.edge);
                Box(m.x0 - t, m.y0, t, m.y1 - m.y0, m.edge);
                Box(m.x1, m.y0, t, m.y1 - m.y0, m.edge);
            }
        }
        if (m_turn == 0) {
            Words(width, height);
            FadePixels(pixels, m_opacity, false);
            PutUnder();
            return true;
        }
        // (turned: the words drawn upright on a picture of the turned screen's shape, then turned onto this one over
        // the marks)
        int uw = 0, uh = 0;
        recomp::turn::TurnedSize(m_turn, width, height, uw, uh);
        m_upright.assign(static_cast<size_t>(uw) * uh, 0);
        m_to = m_upright.data();
        m_toW = uw;
        m_toH = uh;
        Words(uw, uh);
        m_turned.resize(pixels.size());
        recomp::turn::TurnPixels(m_upright.data(), uw, uh, m_turn, m_turned.data());
        for (size_t i = 0; i < pixels.size(); i++) {
            if (m_turned[i] >> 24) {
                pixels[i] = m_turned[i];
            }
        }
        m_to = pixels.data();
        m_toW = width;
        m_toH = height;
        FadePixels(pixels, m_opacity, false);
        PutUnder();
        return true;
    }
    // What is written this frame without the marks and the note (the scene export's readout layer, frontend/scene.h: the
    // note is what the port says, as "SCENE SAVED"), drawn again into `out`, this picture's size, see-through where
    // nothing is written. The picture itself is left as it is.
    void WordsPicture(std::vector<uint32_t> &out) {
        out.assign(pixels.size(), 0);
        std::vector<MarkBox> marks;
        marks.swap(m_marks);
        std::string note;
        note.swap(m_note);
        const std::string before = m_wordsBefore;
        m_wordsBefore = "\x01"; // (drawn again)
        out.swap(pixels);
        Changed();
        out.swap(pixels);
        m_wordsBefore = before;
        marks.swap(m_marks);
        note.swap(m_note);
        m_to = pixels.data();
    }
    // Blended into a picture of the same size (the software path)
    void Over(uint32_t *picture) const {
        for (size_t i = 0; i < pixels.size(); i++) {
            const uint32_t o = pixels[i], a = o >> 24;
            if (!a) {
                continue;
            }
            const uint32_t p = picture[i];
            const uint32_t r = ((p & 0xFF) * (255 - a) + (o & 0xFF) * a) / 255;
            const uint32_t g = (((p >> 8) & 0xFF) * (255 - a) + ((o >> 8) & 0xFF) * a) / 255;
            const uint32_t b = (((p >> 16) & 0xFF) * (255 - a) + ((o >> 16) & 0xFF) * a) / 255;
            picture[i] = 0xFF000000u | (b << 16) | (g << 8) | r;
        }
    }

private:
    // Under's picture where nothing is written, and through what is see-through
    void PutUnder() {
        if (m_under.empty()) {
            return;
        }
        for (int y = 0; y < height; y++) {
            const uint32_t *from = &m_under[static_cast<size_t>(y * m_underH / height) * m_underW];
            uint32_t *to = &pixels[static_cast<size_t>(y) * width];
            for (int x = 0; x < width; x++) {
                const uint32_t under = from[x * m_underW / width], ua = under >> 24, over = to[x], oa = over >> 24;
                if (!ua || oa == 255) {
                    continue;
                }
                if (!oa) {
                    to[x] = under;
                    continue;
                }
                const uint32_t shows = ua * (255 - oa) / 255, a = oa + shows;
                uint32_t out = a << 24;
                for (int c = 0; c < 24; c += 8) {
                    out |= (((over >> c) & 0xFF) * oa + ((under >> c) & 0xFF) * shows) / a << c;
                }
                to[x] = out;
            }
        }
    }
    // The words (all but the marks) on the picture m_to is (width x height: this one's, or the turned screen's)
    void Words(int width, int height) {
        WriteWords(width, height);
        for (const PanelAt &p : m_panels) {
            for (int y = std::max(p.y, 0); y < std::min(height, p.y + p.h); y++) {
                std::copy_n(&p.pixels[static_cast<size_t>(y - p.y) * p.w], std::clamp(width - p.x, 0, p.w), m_to + static_cast<size_t>(y) * width + p.x);
            }
        }
    }
    // The note, in the middle near the top: a long one, a shader's error say, in lines across the picture
    void WriteNote(int width, int height) {
        const float most = static_cast<float>(width) - 48;
        if (TW(m_note, m_ownScale) > most) {
            // (its lines broken at spaces, each in the middle)
            std::vector<std::string> rows{""};
            float wide = 0;
            for (size_t at = 0; at < m_note.size();) {
                const size_t end = std::min(m_note.find(' ', at), m_note.size());
                std::string word = m_note.substr(at, end - at);
                while (TW(word, m_ownScale) > most && word.size() > 1) { // (one wider than a line, a file's path: cut)
                    size_t cut = word.size();
                    while (cut > 1 && (TW(word.substr(0, cut), m_ownScale) > most || (static_cast<unsigned char>(word[cut]) & 0xC0) == 0x80)) {
                        cut--;
                    }
                    rows.back().empty() ? void(rows.back() = word.substr(0, cut)) : rows.push_back(word.substr(0, cut));
                    word.erase(0, cut);
                }
                const std::string with = rows.back().empty() ? word : rows.back() + " " + word;
                if (!rows.back().empty() && TW(with, m_ownScale) > most) {
                    rows.push_back(word);
                } else {
                    rows.back() = with;
                }
                at = end + 1;
            }
            for (const std::string &row : rows) {
                wide = std::max(wide, TW(row, m_ownScale));
            }
            const float step = TH(m_ownScale) * 1.25f, top = height * 0.12f;
            Box(static_cast<int>((width - wide) / 2 - 8), static_cast<int>(top - 6), static_cast<int>(wide + 16),
                static_cast<int>((rows.size() - 1) * step + TH(m_ownScale) + 12), PlateAlpha(0xC0000000u, m_opacity));
            for (size_t n = 0; n < rows.size(); n++) {
                Put(std::round((width - TW(rows[n], m_ownScale)) / 2), std::round(top + n * step), 0xFFFFFFFFu, rows[n], m_ownScale);
            }
            return;
        }
        const float w = TW(m_note, m_ownScale), x = (width - w) / 2, y = height * 0.12f;
        Box(static_cast<int>(x - 8), static_cast<int>(y - 6), static_cast<int>(w + 16), static_cast<int>(TH(m_ownScale) + 12), PlateAlpha(0xC0000000u, m_opacity));
        Put(x, y, 0xFFFFFFFFu, m_note, m_ownScale);
    }
    void WriteWords(int width, int height) {
        if (!m_note.empty() && m_words.find("N:") != std::string::npos) {
            WriteNote(width, height);
        }
        struct Placed {
            float x0, y0, x1, y1;
        };
        std::vector<Placed> placed; // (a line over one before it, Large and Extra large's: moved clear of it, down in the
                                    // top half of the picture and up in the bottom half)
        for (const TextAt &t : m_texts) {
            const float w = TW(t.words, t.scale), h = TH(t.scale);
            float x = t.x * width - (t.align == 0 ? w / 2 : t.align > 0 ? w : 0);
            x = std::max(8.0f, std::min(x, width - w - 8.0f));
            float y = std::max(6.0f, std::min(t.y * height, height - h - 6.0f));
            const bool low = t.y > 0.5f;
            for (size_t n = 0; n < placed.size(); n++) {
                const Placed &o = placed[n];
                if (x - 6 < o.x1 && o.x0 < x + w + 6 && y - 5 < o.y1 && o.y0 < y + h + 5) {
                    const float moved = low ? o.y0 - h - 6 : o.y1 + 6;
                    if (moved < 6 || moved > height - h - 6) {
                        break;
                    }
                    y = moved;
                    n = static_cast<size_t>(-1); // (and there over none of the others)
                }
            }
            placed.push_back({x - 6, y - 5, x + w + 6, y + h + 5});
            Box(static_cast<int>(x - 6), static_cast<int>(y - 5), static_cast<int>(w + 12), static_cast<int>(TH(t.scale) + 10), PlateAlpha(0xA0000000u, m_opacity));
            Put(x, y, t.colour | 0xFF000000u, t.words, t.scale);
        }
        if (!m_graph.empty()) {
            // (each of its pixels a square of the words' dot; below the FPS counter's box when there is one)
            constexpr int kW = recomp::FrameTimeGraph::kSmallWidth, kH = recomp::FrameTimeGraph::kSmallHeight;
            const int d = static_cast<int>(std::max(1.0f, std::round(Dots(m_ownScale)))); // (as large as the Overlay text makes the FPS counter)
            const int x0 = width - 8 - kW * d, y0 = 6 + (m_graphUnderFps ? static_cast<int>(TH(m_ownScale)) + 14 : 0);
            // (the words' box under the bars, the graph's width, and in it the longest of its words that fits)
            const int wordsTop = y0 + kGraphRows * d, wordsTall = static_cast<int>(TH(m_ownScale)) + 8;
            Box(x0, wordsTop, kW * d, wordsTall, PlateAlpha(0xDC000000u | 0x1E1614u, m_opacity));
            for (const std::string &words : m_graphWords) {
                if (TW(words, m_ownScale) <= static_cast<float>(kW * d - 4 * d) || &words == &m_graphWords.back()) {
                    Put(static_cast<float>(x0 + 2 * d), static_cast<float>(wordsTop + 3), 0xFFFFFFFFu, words, m_ownScale);
                    break;
                }
            }
            for (int y = 0; y < kH * d; y++) {
                for (int x = 0; x < kW * d; x++) {
                    const int px = x0 + x, py = y0 + y;
                    if (px >= 0 && py >= 0 && px < m_toW && py < m_toH) {
                        if (const uint32_t c = m_graph[static_cast<size_t>(y / d) * kW + x / d]; c >> 24) {
                            m_to[static_cast<size_t>(py) * m_toW + px] = c;
                        }
                    }
                }
            }
        }
        // (the rest stand along the foot of the picture: over the replay viewer's bar while it is there)
        for (const PanelAt &p : m_panels) {
            if (p.y + p.h >= height && p.w > width / 2) {
                height = p.y;
                break;
            }
        }
        if (m_showCorner) {
            const float w = TW(m_corner, m_ownScale);
            const float x = width - w - 14, y = height - TH(m_ownScale) - 14;
            Box(static_cast<int>(x - 6), static_cast<int>(y - 5), static_cast<int>(w + 12), static_cast<int>(TH(m_ownScale) + 10), PlateAlpha(0x90000000u, m_opacity));
            Put(x, y, 0xFFFFFFFFu, m_corner, m_ownScale);
        }
        if (m_showLine) {
            // (at the foot of the picture, on the corner's line, clear of the game's play; moved over in the room
            // between the input display and the corner, or above whichever of those, or words along the bottom, it
            // would cover)
            const float w = TW(m_line, m_ownScale), h = TH(m_ownScale) + 10;
            struct Room {
                float x0, y0, x1, y1;
            };
            std::vector<Room> taken;
            if (m_showInputs) {
                taken.push_back({8, static_cast<float>(InputsTop(height)) - 6, static_cast<float>(14 + 7 * (Cell() + CellGap()) + 10),
                                 static_cast<float>(height)});
            }
            if (m_showCorner) {
                const float cw = TW(m_corner, m_ownScale);
                taken.push_back({width - cw - 20, height - TH(m_ownScale) - 19, static_cast<float>(width), static_cast<float>(height)});
            }
            for (const TextAt &t : m_texts) {
                if (t.y > 0.85f) {
                    const float tw = TW(t.words, t.scale);
                    const float tx = std::max(8.0f, std::min(t.x * width - (t.align == 0 ? tw / 2 : t.align > 0 ? tw : 0), width - tw - 8.0f));
                    const float ty = std::max(6.0f, std::min(t.y * height, height - TH(t.scale) - 6.0f));
                    taken.push_back({tx - 6, ty - 5, tx + tw + 6, static_cast<float>(height)});
                }
            }
            // (the room on the line at y: from left to right, the boxes there; the line centred in it if it can be)
            float y = height - TH(m_ownScale) - 14, x = (width - w) / 2;
            for (int tries = 0; tries < 4; tries++) {
                float left = 8, right = static_cast<float>(width) - 8, top = y - 5;
                bool clear = true;
                for (const Room &r : taken) {
                    if (r.y1 <= y - 5 || r.y0 >= y - 5 + h) {
                        continue;
                    }
                    if (r.x0 + r.x1 < width) {
                        left = std::max(left, r.x1 + 4); // (one in the left half: the room begins after it)
                    } else {
                        right = std::min(right, r.x0 - 4);
                    }
                    top = std::min(top, r.y0);
                }
                if (right - left >= w + 12) {
                    x = std::clamp((width - w) / 2, left + 6, right - 6 - w);
                } else {
                    clear = false;
                }
                // (a box in the middle, words along the bottom, is in the way too)
                for (const Room &r : taken) {
                    if (clear && !(r.y1 <= y - 5 || r.y0 >= y - 5 + h) && r.x0 < x + w + 6 && r.x1 > x - 6) {
                        clear = false;
                    }
                }
                if (clear) {
                    break;
                }
                y = top - h - 4 + 5; // (above the highest in the way)
                x = (width - w) / 2;
            }
            Box(static_cast<int>(x - 6), static_cast<int>(y - 5), static_cast<int>(w + 12), static_cast<int>(h), PlateAlpha(0x90000000u, m_opacity));
            Put(x, y, 0xFFFFFFFFu, m_line, m_ownScale);
        }
        if (m_showInputs) {
            // (the stick as a 3 x 3 grid with the way it leans lit, then the buttons: past four, in two rows of three)
            const int cell = Cell(), gap = CellGap(), x0 = 14, y0 = InputsTop(height);
            Box(x0 - 6, y0 - 6, 7 * (cell + gap) + 16, 3 * (cell + gap) + 9, PlateAlpha(0x90000000u, m_opacity));
            const int sx = (m_inputs & 0x08 ? 1 : 0) - (m_inputs & 0x04 ? 1 : 0), sy = (m_inputs & 0x02 ? 1 : 0) - (m_inputs & 0x01 ? 1 : 0);
            for (int gy = -1; gy <= 1; gy++) {
                for (int gx = -1; gx <= 1; gx++) {
                    const bool lit = gx == sx && gy == sy;
                    Box(x0 + (gx + 1) * (cell + gap), y0 + (gy + 1) * (cell + gap), cell, cell, lit ? 0xFF40E0FFu : PlateAlpha(0xA0404040u, m_opacity));
                }
            }
            for (int b = 0; b < m_buttons; b++) {
                const bool held = m_inputs & (0x10u << b), rows = m_buttons > 4;
                const int bx = x0 + 3 * (cell + gap) + 8 + (rows ? b % 3 : b) * (cell + gap);
                const int by = y0 + (rows ? (b / 3) * 2 : 1) * (cell + gap);
                Box(bx, by, cell, cell, held ? 0xFF60FF60u : PlateAlpha(0xA0404040u, m_opacity));
                const char digit[2] = {static_cast<char>('1' + b), 0};
                const float cap = m_large ? 10 * Dot() : rows ? 10 : 14;
                TheOverlayFont().Draw(m_to, m_toW, m_toH, bx + (cell - TheOverlayFont().Width(digit, cap)) / 2,
                                      rows ? by + (cell - cap) / 2 : by - cell + 2, cap, 0xFFDCDCDCu, digit);
            }
        }
    }

    // (the input display's: its squares and the gap between, and its top on a picture `height` tall)
    int m_buttons = 4;
    // (larger on an arcade monitor's picture, for the digits in them)
    int Cell() const {
        return m_large ? 36 : 20;
    }
    int CellGap() const {
        return m_large ? 6 : 4;
    }
    int InputsTop(int height) const {
        return height - 12 - 3 * (Cell() + CellGap());
    }

    struct MarkBox {
        int x0, y0, x1, y1;
        uint32_t fill, edge;
        bool round;
        std::vector<std::pair<float, float>> corners; // (MarkShape's: empty, none)
    };
    std::vector<MarkBox> m_marks;
    struct PanelAt {
        std::vector<uint32_t> pixels;
        int x, y, w, h;
    };
    std::vector<PanelAt> m_panels;
    std::vector<uint32_t> m_under; // (Under's: empty, none)
    int m_underW = 0, m_underH = 0;
    struct TextAt {
        float x, y;
        int align;
        std::string words;
        uint32_t colour;
        float scale; // (the Overlay text size's: TextSize)
    };
    std::vector<TextAt> m_texts;
    std::vector<uint32_t> m_graph;
    std::vector<std::string> m_graphWords;                   // (its words, longest first)
    static constexpr int kGraphRows = 21;                    // (the bars' rows of DrawSmall's picture, its words under them) // (Graph's small picture: empty, none)
    bool m_graphUnderFps = false;
    std::string m_words, m_wordsBefore, m_note;
    bool m_large = false;
    OverlayOpacity m_opacity = kOverlayOpacity[0], m_drawnOpacity = kOverlayOpacity[0];
    // (how thick a mark's outline is: a whole board pixel on an arcade monitor, where two of these pixels may fall between its lines)
    int Edge() const {
        return m_large ? kScale : 2;
    }
    float Dot() const {
        return m_large ? static_cast<float>(kScale) : 2.0f;
    }
    float m_ownScale = 1.0f, m_readoutScale = 1.0f; // (TextSize)
    // The words' letters (frontend/overlay_font.h): their capitals, 10 of the 3x picture's pixels a dot (as large a share of the
    // screen as NAOMI's, and Retro's dots then two whole pixels), on an arcade monitor's picture whole board pixels; a
    // line's width, its height, and one drawn with its top at y
    float Cap(float scale = 1.0f) const {
        return 10 * Dots(scale);
    }
    float Dots(float scale) const {
        return m_large ? Dot() * std::max(1.0f, std::round(scale)) : Dot() * scale;
    }
    float TW(const std::string &words, float scale = 1.0f) const {
        return TheOverlayFont().Width(words, Cap(scale));
    }
    float TH(float scale = 1.0f) const {
        return TheOverlayFont().Tall(Cap(scale));
    }
    void Put(float x, float y, uint32_t colour, const std::string &words, float scale = 1.0f) {
        if (m_large) { // (a dot the board's own pixel, not parts of two)
            x = std::round(x / Dot()) * Dot();
            y = std::round(y / Dot()) * Dot();
        }
        TheOverlayFont().Draw(m_to, m_toW, m_toH, x, y, Cap(scale), colour, words);
    }
    bool m_drawn = false, m_showInputs = false, m_showCorner = false, m_showLine = false;
    std::string m_corner, m_line;
    uint32_t m_inputs = 0;
    int m_turn = 0;
    std::vector<uint32_t> m_upright, m_turned; // (the words upright, and turned: m_turn)
    uint32_t *m_to = nullptr;                  // (where Box draws, m_toW x m_toH)
    int m_toW = 0, m_toH = 0;
    // A mark's shape: row by row, from its leftmost side to its rightmost there, then its sides two pixels thick (a line of two corners more)
    void Shape(const MarkBox &m) {
        const size_t count = m.corners.size();
        float top = m.corners[0].second, bottom = top;
        for (const auto &[x, y] : m.corners) {
            top = std::min(top, y);
            bottom = std::max(bottom, y);
        }
        const int last = static_cast<int>(std::min(std::ceil(bottom), static_cast<float>(m_toH)));
        for (int y = static_cast<int>(std::max(std::floor(top), 0.0f)); count > 2 && y < last; y++) {
            const float at = static_cast<float>(y) + 0.5f;
            float left = 1e9f, right = -1e9f;
            for (size_t i = 0; i < count; i++) {
                const auto &[ax, ay] = m.corners[i];
                const auto &[bx, by] = m.corners[(i + 1) % count];
                if ((ay <= at) != (by <= at)) {
                    const float x = ax + (bx - ax) * (at - ay) / (by - ay);
                    left = std::min(left, x);
                    right = std::max(right, x);
                }
            }
            if (left < right) {
                const int from = static_cast<int>(std::lround(std::clamp(left, 0.0f, static_cast<float>(m_toW))));
                const int to = static_cast<int>(std::lround(std::clamp(right, 0.0f, static_cast<float>(m_toW))));
                Box(from, y, to - from, 1, Faded(m.fill, m_opacity.ink, 232, 254));
            }
        }
        const int thick = count > 2 ? Edge() : std::max(Edge(), m_toW / 200); // (a line has no inside to be seen by)
        for (size_t i = 0; m.edge >> 24 && i < (count > 2 ? count : 1); i++) {
            const auto &[ax, ay] = m.corners[i];
            const auto &[bx, by] = m.corners[(i + 1) % count];
            const int steps = static_cast<int>(std::min(std::max({std::fabs(bx - ax), std::fabs(by - ay), 1.0f}), 8192.0f));
            for (int s = 0; s <= steps; s++) {
                const float t = static_cast<float>(s) / static_cast<float>(steps);
                const float x = ax + (bx - ax) * t, y = ay + (by - ay) * t;
                if (x > -4 && y > -4 && x < static_cast<float>(m_toW) + 4 && y < static_cast<float>(m_toH) + 4) {
                    Box(static_cast<int>(std::lround(x)) - thick / 2, static_cast<int>(std::lround(y)) - thick / 2, thick, thick, m.edge);
                }
            }
        }
    }
    void Box(int x, int y, int w, int h, uint32_t colour) {
        for (int py = std::max(y, 0); py < std::min(y + h, m_toH); py++) {
            for (int px = std::max(x, 0); px < std::min(x + w, m_toW); px++) {
                m_to[static_cast<size_t>(py) * m_toW + px] = colour;
            }
        }
    }
};

} // namespace port
