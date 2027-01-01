// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from spelunkomp.
// The gadgets' panels, whatever game they are of: laid out in the space the picture leaves at its sides in a wide
// window, framed, laid out in dots a few of the window's pixels each (about 360 lines), the boxes and graphs in those and the
// words over them in the window's own pixels, in the menu's font (menu_letters.h). What each panel shows is the program's: the front
// end's frontend/gadgets.h reads its games' (runtime/game.h's Gadget, the scoring readouts, the score by stage), NAOMI's
// naomi/port/main.cpp its own; the panels every game has (the game's speed, this machine's frame rate, the controls held)
// are this file's, and their rows frontend/gadget_rows.h's, so both programs name them alike.
// Include recomp-common/menu.h and text.h (the program's own copies) before this file: menu_letters.h needs them.
#pragma once

#include "gadget_rows.h"
#include "layer_mix.h"
#include "menu_letters.h"
#include "overlay_opacity.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace port {

class GadgetPanels {
public:
    enum class Kind { Words, Meter, Graph, Controls, ScoreRows, Painted };
    struct Item {
        std::string title, words;
        Kind kind = Kind::Words;
        int value = 0, most = 0;
        uint32_t colour = 0xFFFFC040u;
        bool right = false;
        const std::vector<float> *history = nullptr;
        const std::vector<uint8_t> *drops = nullptr; // (a graph's: a 1 for each sample that was a drop, marked in red)
        // (a Painted one's: the whole panel, frame and title too, drawn by its owner at x, y, w wide and `high` high, on
        // the panels' pixels: the Frame time graph's, recomp-common/frame_time.h's DrawPanel; `version` another number for
        // another picture)
        std::function<void(uint32_t *pixels, int width, int height, int x, int y, int w, const GadgetPanels &panels)> paint;
        int high = 0;
        uint64_t version = 0;
    };
    // (the score by stage's rows: the right one against the panel's right edge; both empty: a thin line across)
    struct Row {
        std::string left, right;
        uint32_t colour;
    };

    std::vector<uint32_t> pixels; // red in the low byte, alpha in the high; width x height, stretched over the whole window
    int width = 0, height = 0;
    LayerParts changed; // (what of it, since the program handed it on last and said so: Handed)
    // A line of words on a panel, for the Painted ones too: where in the panels' dots, and how wide in them
    void Words(float x, float y, const std::string &words, uint32_t colour) const {
        m_lines.push_back({x, y, words, colour});
    }
    float Wide(const std::string &words) const {
        return TheMenuLetters()->Width(words.c_str(), 7.0f * m_fine) / m_fine;
    }
    int bottom[2] = {0, 0}; // (how far down the window the panels reach on the left and the right, in its pixels; 0: none)
    std::vector<std::string> shown; // (the titles of the panels that found room, at the last Lay that drew)
    // The Frame time graph's panel (the feature kFrameTimeGadget, gadget_rows.h): its paint and high set by the program
    // (recomp-common/frame_time.h's DrawPanel and kPanelHeight), its version each frame (the graph's Made); Common shows
    // it when asked. Shown: whether it found room (none: the program draws the small one over the picture instead)
    Item frameTime;
    bool FrameTimeShown() const {
        return std::find(shown.begin(), shown.end(), frameTime.title) != shown.end();
    }
    // The Display page's own readouts, the FPS counter and the input lag's line, as panels under the others where they find
    // room; ReadoutShown says at the next frame whether one did (not: the program writes it over the picture, as ever)
    static constexpr const char *kFpsCounter = "FPS COUNTER", *kInputLag = "INPUT LAG";
    void Readout(std::vector<Item> &items, const char *title, std::string words) const {
        Item item;
        item.title = title;
        item.right = true;
        // (the line's parts, two spaces between them, one under the other; its first is the title's)
        if (words.rfind(item.title + "  ", 0) == 0) {
            words.erase(0, item.title.size() + 2);
        }
        for (size_t at = 0; (at = words.find("  ", at)) != std::string::npos;) {
            words.replace(at, 2, "\n");
        }
        item.words = std::move(words);
        items.push_back(std::move(item));
    }
    bool ReadoutShown(const char *title) const {
        return std::find(shown.begin(), shown.end(), title) != shown.end();
    }
    static inline int s_buttons = 4; // (how many the game has: more than four are shown in two rows)

    // A frame presented, `ms` after the last one (0: not a frame to count, the pause, the menu, fast forward or a
    // stall of a second or more: the next starts afresh), `targetMs` the time the board gives a frame. The FPS
    // gadget's: the worst frame of each few shown is the graph's point, and a frame later than half again its time a
    // drop. It is the host's, wall-clock between presents: the game's own slowdown (the Speed gadget's) paces the
    // same and shows nothing here.
    void HostFrame(double ms, double targetMs, double fps) {
        m_hostFps = fps;
        if (ms <= 0 || ms >= 1000 || targetMs <= 0) {
            m_hostCount = 0;
            m_hostWorst = 0;
            return;
        }
        m_hostWorst = std::max(m_hostWorst, ms);
        if (++m_hostCount < kGraphEvery) {
            return;
        }
        m_fpsHistory.push_back(static_cast<float>(std::min(1.0, targetMs / m_hostWorst)));
        m_fpsDrops.push_back(m_hostWorst > targetMs * 1.5 ? 1 : 0);
        if (m_fpsHistory.size() > kGraphSamples) {
            m_fpsHistory.erase(m_fpsHistory.begin());
            m_fpsDrops.erase(m_fpsDrops.begin());
        }
        m_hostCount = 0;
        m_hostWorst = 0;
    }

    // A frame of the game's begins: true if its graphs take a sample this time
    bool Tick() {
        return ++m_frame % kGraphEvery == 0;
    }
    // A graph's sample, kept to the last half minute
    static void Sample(std::vector<float> &history, float share) {
        history.push_back(share);
        if (history.size() > kGraphSamples) {
            history.erase(history.begin(), history.begin() + static_cast<long>(history.size() - kGraphSamples));
        }
    }
    // The panels every game has, those switched on, after the game's own in `items`. `speed`: the game's speed over
    // the last second (the share of the last 60 refreshes the board gave a new picture in, 0 to 100); `inputs`: player
    // 1's controls held, up 1, down 2, left 4, right 8, the buttons 0x10 on. `sampled`: Tick's. A speed below 0: none
    // known (the game has shown no new picture the board can see), and no Speed panel
    // `frameTime`: the Frame time graph's panel (the member frameTime: its paint and high), or none
    void Common(std::vector<Item> &items, bool sampled, int speed, uint32_t inputs, bool speedOn, bool fpsOn, bool controlsOn,
                const Item *frameTimePanel = nullptr) {
        {
            // (the game's speed, as a graph: where it slows down)
            Item item;
            item.title = "SPEED";
            item.kind = Kind::Graph;
            item.value = std::clamp(speed, 0, 100);
            item.most = 100;
            item.words = std::to_string(item.value) + "%";
            item.colour = 0xFF40FF80u;
            item.right = true;
            if (sampled) {
                Sample(m_speedHistory, static_cast<float>(item.value) / 100.0f);
            }
            item.history = &m_speedHistory;
            if (speedOn && speed >= 0) {
                items.push_back(std::move(item));
            }
        }
        if (fpsOn) {
            // (the host's frame rate, as a graph: where this machine drops frames, a red bar for each)
            Item item;
            item.title = "FPS";
            item.kind = Kind::Graph;
            item.value = static_cast<int>(std::lround(std::clamp(m_hostFps, 0.0, 999.0)));
            item.most = std::max(item.value, 1);
            item.words = std::to_string(item.value) + " FPS";
            item.colour = 0xFFFFB040u;
            item.right = true;
            item.history = &m_fpsHistory;
            item.drops = &m_fpsDrops;
            items.push_back(std::move(item));
        }
        if (frameTimePanel && frameTimePanel->paint) {
            Item item = *frameTimePanel;
            item.kind = Kind::Painted;
            item.right = true;
            items.push_back(std::move(item));
        }
        if (controlsOn) {
            Item item;
            item.title = "CONTROLS";
            item.kind = Kind::Controls;
            item.value = static_cast<int>(inputs & 0x3FF);
            item.right = true;
            items.push_back(std::move(item));
        }
    }

    // The panels `items` (with `rows` for a ScoreRows one), for a window of ow x oh pixels with the picture at `picture`
    // (its pixels too); `opacity`: the Overlay opacity's. True if the picture differs from the last (to be handed on
    // again); none to show: pixels empty
    bool Lay(std::vector<Item> items, const std::vector<Row> &rows, const SDL_FRect &picture, int ow, int oh, const OverlayOpacity &opacity) {
        m_items = std::move(items);
        m_rows = rows;
        // (the layer's size: a whole fraction of the window, about 360 lines)
        // A wide picture filling the screen leaves less than a panel's width at that size (Deathsmiles on a 16:9 screen):
        // smaller dots then, as many as make a panel fit, on the sides' own room
        float s = static_cast<float>(std::max(1, (oh + 180) / 360));
        const float side = std::max(picture.x, ow - picture.x - picture.w); // (the window's pixels beside the picture)
        if (side / s - 2 * kMargin < kLeastWidth) {
            int smaller = static_cast<int>(s);
            while (smaller > 1 && side / smaller - 2 * kMargin < kGoodWidth) {
                smaller--;
            }
            s = side / smaller - 2 * kMargin >= kLeastWidth ? static_cast<float>(smaller) : s;
            if (smaller == 1) {
                // (less than two pixels a dot, a Steam Deck's 128 beside a 4:3 picture: as many as the least panel fills, so
                // the letters are not smaller than they need be)
                s = std::clamp(side / (kLeastWidth + 2 * kMargin + 1), 1.0f, 2.0f);
            }
        }
        const int lw = static_cast<int>(std::ceil(ow / s)), lh = static_cast<int>(std::ceil(oh / s));
        const int px0 = static_cast<int>(std::floor(picture.x / s)), px1 = static_cast<int>(std::ceil((picture.x + picture.w) / s));
        const int leftRoom = px0 - 2 * kMargin, rightRoom = lw - px1 - 2 * kMargin;
        const int leftW = std::min(kMostWidth, leftRoom), rightW = std::min(kMostWidth, rightRoom);
        const bool left = leftW >= kLeastWidth, right = rightW >= kLeastWidth;

        // (the signature of what is drawn: the same as the last frame's, nothing drawn again)
        std::string words = std::to_string(lw) + "x" + std::to_string(lh) + "@" + std::to_string(px0) + "," + std::to_string(px1) +
                            (left ? "L" : "") + (right ? "R" : "") + "/" + std::to_string(opacity.panel) + "," + std::to_string(opacity.ink) + "\n";
        if (left || right) {
            for (const Item &item : m_items) {
                words += item.title + "|" + std::to_string(static_cast<int>(item.kind)) + "|" + item.words + "|" + std::to_string(item.value) +
                         "/" + std::to_string(item.most) + "|" + std::to_string(item.history ? item.history->size() : 0) + "|" +
                         std::to_string(item.history && !item.history->empty() ? item.history->back() : 0.0f) +
                         (item.drops && !item.drops->empty() ? (*item.drops)[item.drops->size() - 1] ? "!" : "." : "") + "|" +
                         std::to_string(item.version) + "\n";
            }
            for (const Row &row : m_rows) {
                words += row.left + "\t" + row.right + "\t" + std::to_string(row.colour) + "\n";
            }
        }
        m_since++;
        if (words == m_wordsBefore) {
            return false;
        }
        // (drawn when what is held changes, or the panels there are, or their place; for the numbers and the graphs alone, each
        // changing on a frame of its own, once in kGraphEvery frames: drawn and handed on every other frame they cost the game time)
        std::string soon = words.substr(0, words.find('\n'));
        for (const Item &item : m_items) {
            soon += "|" + item.title + (item.kind == Kind::Controls ? std::to_string(item.value) : "");
        }
        if (soon == m_soonBefore && m_since < static_cast<int>(kGraphEvery) && !m_wordsBefore.empty()) {
            return false;
        }
        m_soonBefore = std::move(soon);
        m_since = 0;
        m_wordsBefore = std::move(words);
        shown.clear();
        if ((!left && !right) || m_items.empty()) {
            const bool had = !pixels.empty();
            pixels.clear();
            changed.Whole();
            width = height = 0;
            bottom[0] = bottom[1] = 0;
            return had;
        }
        m_dotsW = lw;
        m_dotsH = lh;
        m_dots.assign(static_cast<size_t>(lw) * lh, 0u);
        m_lines.clear();
        m_placed.clear();
        // (the pixels a dot is drawn in: the window's own; past 1440 lines every second one, or third: a 4K one's would be
        // 33 MB to hand on each time)
        const int part = (oh + 1439) / 1440;
        m_fine = s / static_cast<float>(part);
        // (a side too narrow: its gadgets go to the other)
        int y[2] = {kMargin, kMargin};
        for (const Item &item : m_items) {
            const int side = (item.right && right) || !left ? 1 : 0;
            // (no room left on its side: the other side's, if it has some)
            for (const int at : {side, 1 - side}) {
                if (!(at ? right : left)) {
                    continue;
                }
                const int w = at ? rightW : leftW;
                const int x = at ? px1 + kMargin : px0 - kMargin - w;
                if (const int h = Draw(item, x, y[at], w, lh)) {
                    m_placed.push_back({x - 1, y[at] - 1, w + 2, h + 2});
                    y[at] += h + kGap;
                    shown.push_back(item.title);
                    break;
                }
            }
        }
        // (how far down each side the panels reach, in window pixels: side art fits below them, frontend/side_art.h)
        for (int at = 0; at < 2; at++) {
            bottom[at] = y[at] > kMargin ? static_cast<int>(std::ceil((y[at] - kGap + kMargin) * s)) : 0;
        }
        // (the panels as solid as the Overlay opacity has them: Soft as they were drawn)
        FadePixels(m_dots, opacity, true);
        // (drawn where the picture before the last was, cleared where that had something; the last one kept, to tell what differs)
        const int wide = (ow + part - 1) / part, high = (oh + part - 1) / part;
        const size_t all = static_cast<size_t>(wide) * high;
        const bool sameSize = width == wide && height == high && pixels.size() == all;
        if (!sameSize || m_last.size() != all) {
            m_last.assign(all, 0u);
        } else {
            for (const LayerParts::Part &p : m_lastCovers) {
                for (int y = p.y; y < p.y + p.h; y++) {
                    std::fill_n(&m_last[static_cast<size_t>(y) * wide + p.x], p.w, 0u);
                }
            }
        }
        std::swap(pixels, m_last);
        std::swap(m_covers, m_lastCovers);
        m_covers.clear();
        width = wide;
        height = high;
        for (const Placed &p : m_placed) {
            const auto across = [&](int x) { return std::min(static_cast<int>(std::lround(x * m_fine)), width); };
            const auto down = [&](int y) { return std::min(static_cast<int>(std::lround(y * m_fine)), height); };
            const int x0 = std::max(p.x, 0), x1 = std::min(p.x + p.w, lw);
            Cover(across(x0), down(std::max(p.y, 0)), across(x1), down(std::min(p.y + p.h, lh)));
            for (int y = std::max(p.y, 0); y < std::min(p.y + p.h, lh); y++) {
                const uint32_t *from = &m_dots[static_cast<size_t>(y) * lw];
                const int first = down(y), last = down(y + 1);
                for (int py = first; py < last; py++) {
                    uint32_t *to = &pixels[static_cast<size_t>(py) * width];
                    if (py > first) {
                        std::copy(to - width + across(x0), to - width + across(x1), to + across(x0));
                        continue;
                    }
                    for (int x = x0; x < x1; x++) {
                        std::fill(to + across(x), to + across(x + 1), from[x]);
                    }
                }
            }
        }
        for (const Line &line : m_lines) {
            // (its letters' room, with their outlines, and more than they reach)
            Cover(static_cast<int>((line.x - 4) * m_fine), static_cast<int>((line.y - 6) * m_fine),
                  static_cast<int>((line.x + Wide(line.words) + 8) * m_fine) + 1, static_cast<int>((line.y + 16) * m_fine) + 1);
            const bool soft = opacity.panel == kOverlayOpacity[0].panel && opacity.ink == kOverlayOpacity[0].ink;
            TheMenuLetters()->Draw(pixels.data(), width, height, line.x * m_fine, line.y * m_fine, 7.0f * m_fine,
                                   soft ? line.colour : Faded(line.colour, opacity.ink, 232, 255), line.words.c_str());
        }
        if (!sameSize) {
            changed.Whole();
            return true;
        }
        for (const LayerParts::Part &p : m_covers) {
            Differs(p);
        }
        for (const LayerParts::Part &p : m_lastCovers) {
            if (std::find(m_covers.begin(), m_covers.end(), p) == m_covers.end()) {
                Differs(p);
            }
        }
        return true;
    }
    // None shown, the graphs begun again (true if something was shown)
    bool Clear() {
        m_wordsBefore.clear();
        m_speedHistory.clear();
        m_fpsHistory.clear();
        m_fpsDrops.clear();
        m_hostCount = 0;
        m_hostWorst = 0;
        shown.clear();
        const bool had = !pixels.empty();
        pixels.clear();
        changed.Whole();
        width = height = 0;
        bottom[0] = bottom[1] = 0;
        return had;
    }

protected:
    static constexpr size_t kGraphSamples = 240; // (one every kGraphEvery frames shown: the last 32 seconds)
    static constexpr uint64_t kGraphEvery = 8;

private:
    static constexpr int kMargin = 6, kGap = 5, kMostWidth = 156, kLeastWidth = 84;
    static constexpr int kGoodWidth = 94; // (what smaller dots are to give: a stage's name and nine digits on a line)
    static constexpr int kHeader = 11, kPad = 4;
    static constexpr int kGraphHeight = 36, kRule = 4; // (kRule: the thin line between the score by stage's rows)

    std::vector<uint32_t> m_dots; // (the boxes and graphs, m_dotsW x m_dotsH)
    int m_dotsW = 0, m_dotsH = 0;
    float m_fine = 1;
    std::string m_soonBefore; // (what is shown the frame it changes: the panels there are, the controls held)
    int m_since = 0;          // (frames since the last drawn)
    struct Placed {
        int x, y, w, h;
    };
    std::vector<Placed> m_placed;
    struct Line {
        float x, y;
        std::string words;
        uint32_t colour;
    };
    mutable std::vector<Line> m_lines;
    std::vector<Item> m_items;
    std::vector<Row> m_rows;
    std::vector<float> m_speedHistory, m_fpsHistory;
    std::vector<uint8_t> m_fpsDrops;
    double m_hostFps = 0, m_hostWorst = 0;
    uint64_t m_hostCount = 0;
    std::string m_wordsBefore;
    uint64_t m_frame = 0;

    // Where `pixels` has something, and the same of the picture before it (m_last)
    std::vector<uint32_t> m_last;
    std::vector<LayerParts::Part> m_covers, m_lastCovers;
    // The pixels from x0, y0 up to x1, y1 may have something: with the part they touch, or a part of their own
    void Cover(int x0, int y0, int x1, int y1) {
        x0 = std::max(x0, 0), y0 = std::max(y0, 0), x1 = std::min(x1, width), y1 = std::min(y1, height);
        if (x0 >= x1 || y0 >= y1) {
            return;
        }
        for (LayerParts::Part &p : m_covers) {
            if (x0 < p.x + p.w && x1 > p.x && y0 < p.y + p.h && y1 > p.y) {
                const int right = std::max(x1, p.x + p.w), low = std::max(y1, p.y + p.h);
                p.x = std::min(p.x, x0), p.y = std::min(p.y, y0);
                p.w = right - p.x, p.h = low - p.y;
                return;
            }
        }
        m_covers.push_back({x0, y0, x1 - x0, y1 - y0});
    }
    // What of a part differs from the last picture: the least rectangle with all of it, added to `changed`
    void Differs(const LayerParts::Part &p) {
        int left = p.w, right = 0, top = p.h, low = 0;
        for (int y = 0; y < p.h; y++) {
            const size_t at = static_cast<size_t>(p.y + y) * width + p.x;
            const uint32_t *now = &pixels[at], *was = &m_last[at];
            if (std::equal(now, now + p.w, was)) {
                continue;
            }
            top = std::min(top, y);
            low = y + 1;
            for (int x = 0; x < left; x++) {
                if (now[x] != was[x]) {
                    left = x;
                }
            }
            for (int x = p.w; x > right; x--) {
                if (now[x - 1] != was[x - 1]) {
                    right = x;
                }
            }
        }
        if (low > top) {
            changed.Add({p.x + left, p.y + top, right - left, low - top});
        }
    }

    // A box of colour (red in the low byte) put in, not blended
    void Box(int x, int y, int w, int h, uint32_t colour) {
        for (int py = std::max(y, 0); py < std::min(y + h, m_dotsH); py++) {
            for (int px = std::max(x, 0); px < std::min(x + w, m_dotsW); px++) {
                m_dots[static_cast<size_t>(py) * m_dotsW + px] = colour;
            }
        }
    }
    // The most of a line's bytes, whole letters, that fit `room` dots (one letter at the least)
    size_t Fits(const std::string &s, float room) const {
        size_t end = s.size();
        while (end > 1 && Wide(s.substr(0, end)) > room) {
            do {
                end--;
            } while (end > 1 && (static_cast<unsigned char>(s[end]) & 0xC0) == 0x80);
        }
        return end;
    }
    // Lines broken at '\n', and those wider than `room` dots at their last space before it (or cut), the rest of one indented
    std::vector<std::string> Wrapped(const std::string &s, float room) const {
        std::vector<std::string> out;
        size_t at = 0;
        while (at <= s.size()) {
            const size_t end = std::min(s.find('\n', at), s.size());
            std::string line = s.substr(at, end - at);
            for (size_t fits = Fits(line, room); fits < line.size() && fits > 1; fits = Fits(line, room)) {
                size_t cut = line.rfind(' ', fits);
                if (cut == std::string::npos || cut < 2) {
                    cut = fits;
                }
                out.push_back(line.substr(0, cut));
                line = " " + line.substr(line[cut] == ' ' ? cut + 1 : cut);
            }
            out.push_back(line);
            at = end + 1;
        }
        return out;
    }
    // One gadget at x, y, w wide; its height
    int Draw(const Item &item, int x, int y, int w, int most) {
        int body = 0;
        const int bx = x + kPad, by = y + kHeader + kPad, bw = w - 2 * kPad;
        // (a meter's or a graph's one line, cut to the panel)
        auto fit = [&](std::string s) {
            s.resize(Fits(s, static_cast<float>(bw)));
            return s;
        };
        const std::vector<std::string> lines = item.kind == Kind::Words ? Wrapped(item.words, static_cast<float>(bw))
                                                                        : std::vector<std::string>();
        switch (item.kind) {
        case Kind::Words: body = static_cast<int>(lines.size()) * recomp::text::kLineHeight; break;
        case Kind::ScoreRows: body = (static_cast<int>(m_rows.size()) - 1) * recomp::text::kLineHeight + kRule; break;
        case Kind::Meter: body = recomp::text::kLineHeight + 9; break;
        case Kind::Graph: body = kGraphHeight + 2 + recomp::text::kLineHeight; break;
        case Kind::Controls: body = 3 * 8 + 2; break;
        case Kind::Painted: break;
        }
        const int h = item.kind == Kind::Painted ? item.high : kHeader + 2 * kPad + body;
        if (y + h > most) {
            return 0; // (no room left on this side)
        }
        if (item.kind == Kind::Painted) {
            item.paint(m_dots.data(), m_dotsW, m_dotsH, x, y, w, *this);
            return h;
        }
        // (the frame: a dark panel, its title on a band)
        Box(x - 1, y - 1, w + 2, h + 2, 0xFF6A5A48u);
        Box(x, y, w, h, 0xD8180F0Au);
        Box(x, y, w, kHeader, 0xF0583C24u);
        Words(x + 3, y + 2, item.title, 0xFFE8E0D8u);
        switch (item.kind) {
        case Kind::Words: {
            for (size_t line = 0; line < lines.size(); line++) {
                // (">" marks the line now: the stage being played)
                const bool now = !lines[line].empty() && lines[line][0] == '>';
                Words(bx, by + static_cast<int>(line) * recomp::text::kLineHeight, lines[line], now ? 0xFF60E8FFu : 0xFFFFFFFFu);
            }
            break;
        }
        case Kind::ScoreRows: {
            int ry = by;
            for (const Row &row : m_rows) {
                if (row.left.empty() && row.right.empty()) {
                    Box(bx, ry + 1, bw, 1, row.colour);
                    ry += kRule;
                    continue;
                }
                // (a long score beside its name in a narrow panel: without its commas)
                std::string right = row.right;
                if (Wide(row.left) + 6 + Wide(right) > bw) {
                    right.erase(std::remove(right.begin(), right.end(), ','), right.end());
                }
                Words(bx, ry, row.left, row.colour);
                Words(bx + bw - Wide(right), ry, right, row.colour);
                ry += recomp::text::kLineHeight;
            }
            break;
        }
        case Kind::Meter: {
            Words(bx, by, fit(item.words), 0xFFFFFFFFu);
            const int my = by + recomp::text::kLineHeight + 1;
            Box(bx, my, bw, 7, 0xFF402820u);
            Box(bx + 1, my + 1, (bw - 2) * item.value / item.most, 5, item.colour);
            break;
        }
        case Kind::Graph: {
            // (the line over the last half minute, filled under, newest at the right; a grid at the quarters)
            Box(bx, by, bw, kGraphHeight, 0xFF301E14u);
            for (int q = 1; q < 4; q++) {
                Box(bx, by + kGraphHeight * q / 4, bw, 1, 0xFF4A3426u);
            }
            const std::vector<float> &hist = *item.history;
            const uint32_t under = (item.colour & 0x00FFFFFFu) | 0x70000000u;
            const int n = static_cast<int>(hist.size());
            for (int col = 0; col < bw; col++) {
                const int i = n - bw + col;
                if (i < 0) {
                    continue;
                }
                const int top = by + kGraphHeight - 1 - static_cast<int>(std::lround(hist[i] * (kGraphHeight - 1)));
                Box(bx + col, top + 1, 1, by + kGraphHeight - top - 1, under);
                Box(bx + col, top, 1, 1, item.colour);
                if (item.drops && static_cast<size_t>(i) < item.drops->size() && (*item.drops)[i]) {
                    Box(bx + col, by, 1, kGraphHeight, 0xFF2020F0u); // (a drop: the whole column red)
                }
            }
            char pct[16];
            snprintf(pct, sizeof pct, "  %d%%", item.value * 100 / item.most);
            if (item.drops) {
                pct[0] = 0; // (the FPS graph's words are its number)
            }
            // (the share of its most, unless the words give one)
            Words(bx, by + kGraphHeight + 2, fit(item.words.find('%') == std::string::npos ? item.words + pct : item.words), 0xFFFFFFFFu);
            break;
        }
        case Kind::Controls: {
            // (the stick as a 3 x 3 grid with the way it leans lit, then the four buttons, or six in two rows; four in two as well where the
            // panel is too narrow for them in one)
            const int cell = 7, gap = 1;
            const int bits = item.value;
            const int sx = (bits & 0x08 ? 1 : 0) - (bits & 0x04 ? 1 : 0), sy = (bits & 0x02 ? 1 : 0) - (bits & 0x01 ? 1 : 0);
            for (int gy = -1; gy <= 1; gy++) {
                for (int gx = -1; gx <= 1; gx++) {
                    Box(bx + (gx + 1) * (cell + gap), by + (gy + 1) * (cell + gap), cell, cell, gx == sx && gy == sy ? 0xFF40E0FFu : 0xFF403020u);
                }
            }
            for (int b = 0; b < (s_buttons > 4 ? 6 : 4); b++) {
                const int across = s_buttons > 4 ? 3 : 3 * (cell + gap) + 8 + 4 * 14 > bw + 3 ? 2 : 4;
                const bool held = bits & (0x10 << b), rows = across < 4;
                const int x0 = bx + 3 * (cell + gap) + 8 + b % across * 14, y0 = rows ? by + b / across * 12 : by + 6;
                Box(x0, y0, 11, 11, held ? 0xFF60FF60u : 0xFF403020u);
                const char digit[2] = {static_cast<char>('1' + b), 0};
                Words(x0 + (11 - Wide(digit)) / 2, y0 + 2, digit, held ? 0xFF000000u : 0xFFB0B0B0u);
            }
            break;
        }
        }
        return h;
    }
};

} // namespace port
