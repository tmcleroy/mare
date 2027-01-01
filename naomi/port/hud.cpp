// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The readout over the picture (hud.h)
#include "hud.h"

#include "../recomp-common/text.h"
#include "../../frontend/overlay_font.h"
#include "../runtime/game.h"
#include "hud_cover.h"
#include "turn.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>
#include <unordered_map>

namespace naomicomp {

namespace {
    struct Opacity {
        uint32_t panel, ink;
    };
    constexpr Opacity kOpacity[] = {{112, 232}, {64, 190}, {220, 255}};
    Opacity g_opacity = kOpacity[0];
    recomp::overlay::Size g_size = recomp::overlay::Size::Medium; // (SetHudSize)
    bool g_retro = true;                                         // (SetHudFont)
    int g_turn = 0, g_boxTurn = 0; // (the words', the hit boxes')
    int g_panelTurn = 0;           // (that of the panels being laid out: TurnedPanels)
    uint64_t g_laidOut = 0;        // (how many times panels have been)
    constexpr uint32_t kPlate = (30u << 16) | (22u << 8) | 20u; // (the boxes behind the words)
} // namespace

void SetHudOpacity(int choice) {
    g_opacity = kOpacity[std::clamp(choice, 0, 2)];
}

// (an Overlay text size's capitals, in dots: each size its own step, as the front end's frontend/hud.h TextSize)
static float SizeSteps(recomp::overlay::Size size) {
    using recomp::overlay::Size;
    return size == Size::Small ? 4.5f : size == Size::Medium ? 7.0f : size == Size::Large ? 10.5f : 14.0f;
}

void SetHudFont(bool retro) {
    g_retro = retro;
}

void SetHudSize(recomp::overlay::Size size) {
    g_size = size;
}

float HudCapital(int height) {
    return SizeSteps(g_size) * static_cast<float>(std::max((height + 112) / 224, 1));
}

bool HudRetro() {
    return g_retro;
}

namespace {
    std::function<bool()> g_extraShown;
    std::function<void(std::vector<HudPanel> &, int, int)> g_extra;
} // namespace

void SetHudExtra(std::function<bool()> shown, std::function<void(std::vector<HudPanel> &, int, int)> panels) {
    g_extraShown = std::move(shown);
    g_extra = std::move(panels);
}

bool AnyHud() {
    return !Hud().empty() || !Boxes().empty() || !MeterBoxes().empty() || (g_extraShown && g_extraShown());
}

void SetHudTurn(int quarters) {
    g_turn = quarters & 3;
}

void SetBoxTurn(int quarters) {
    g_boxTurn = quarters & 3;
}

int BoxTurn() {
    return g_boxTurn;
}

namespace {
    // What the replay viewer's bar covers of the picture's height, in the panels being laid out
    float g_barTop = 0, g_barBottom = 0;
    std::vector<HudPanel> UprightPanels(int width, int height, unsigned parts, int side);

    // The panels of `parts` laid out on the game standing, then each turned `turn` quarters with the picture
    void TurnedPanels(std::vector<HudPanel> &to, int width, int height, unsigned parts, int turn, int side = 0) {
        const int uw = turn % 2 ? height : width, uh = turn % 2 ? width : height;
        g_panelTurn = turn;
        g_laidOut++;
        std::vector<HudPanel> extra;
        if ((parts & kHudWords) && g_extra && g_extraShown && g_extraShown()) {
            g_extra(extra, uw, uh);
        }
        g_barTop = g_barBottom = 0;
        for (const HudPanel &p : extra) {
            if (p.bar && static_cast<float>(p.height) / static_cast<float>(uh) > g_barBottom - g_barTop) {
                g_barTop = static_cast<float>(p.y) / static_cast<float>(uh), g_barBottom = static_cast<float>(p.y + p.height) / static_cast<float>(uh);
            }
        }
        std::vector<HudPanel> panels = UprightPanels(uw, uh, parts, turn ? 0 : side);
        panels.insert(panels.end(), std::make_move_iterator(extra.begin()), std::make_move_iterator(extra.end())); // (over the words)
        for (HudPanel &p : panels) {
            if (turn != 0) {
                int x = 0, y = 0;
                switch (turn) {
                case 1: x = uh - (p.y + p.height); y = p.x; break;
                case 2: x = uw - (p.x + p.width); y = uh - (p.y + p.height); break;
                default: x = p.y; y = uw - (p.x + p.width); break;
                }
                int w = p.width, h = p.height;
                if (!p.pixels.empty()) { // (kept ones were turned as they were made: KeptPixels)
                    p.pixels = port::Turned(p.pixels.data(), w, h, turn);
                } else if (turn % 2) {
                    std::swap(w, h);
                }
                p.x = x;
                p.y = y;
                p.width = w;
                p.height = h;
            }
            to.push_back(std::move(p));
        }
    }
} // namespace

std::vector<HudPanel> HudPanels(int width, int height, unsigned parts, int side) {
    std::vector<HudPanel> panels;
    if (parts & kHudBoxes) {
        TurnedPanels(panels, width, height, kHudBoxes, g_boxTurn, side);
    }
    if (parts & kHudWords) {
        TurnedPanels(panels, width, height, kHudWords, g_turn);
    }
    return panels;
}

namespace {
// What was drawn once, kept while it is asked for: `key` says all that the pixels depend on, `make` draws them
// (`width` x `height`, upright; kept turned as the panels being laid out are). What no recent picture had is let go
template <typename Make>
std::shared_ptr<const std::vector<uint32_t>> KeptPixels(std::string key, int width, int height, Make make) {
    struct Entry {
        std::shared_ptr<const std::vector<uint32_t>> pixels;
        uint64_t lastUsed = 0; // (g_laidOut then)
    };
    static std::unordered_map<std::string, Entry> all;
    static uint64_t looked = 0;
    key.push_back(static_cast<char>(g_panelTurn));
    Entry &entry = all[std::move(key)];
    if (!entry.pixels) {
        std::vector<uint32_t> made = make();
        entry.pixels = std::make_shared<const std::vector<uint32_t>>(g_panelTurn ? port::Turned(made.data(), width, height, g_panelTurn) : std::move(made));
    }
    entry.lastUsed = g_laidOut;
    const std::shared_ptr<const std::vector<uint32_t>> pixels = entry.pixels;
    if (all.size() > 256 && g_laidOut - looked >= 8) {
        looked = g_laidOut;
        std::erase_if(all, [](const auto &e) { return g_laidOut - e.second.lastUsed > 8; });
    }
    return pixels;
}
template <typename... T>
std::string KeyOf(const T &...values) {
    std::string key;
    (key.append(reinterpret_cast<const char *>(&values), sizeof(values)), ...);
    return key;
}

uint32_t InkOf(const HudBox &box) {
    return (g_opacity.ink << 24) | (static_cast<uint32_t>(box.b) << 16) | (static_cast<uint32_t>(box.g) << 8) | box.r;
}

// A line (HudBox::line): small panels along it, each clear but for its part of the line (one panel as large as a long
// line's box would be nearly all clear, and large)
void AddLine(std::vector<HudPanel> &panels, const HudBox &box, int width, int height, float thick, int side) {
    constexpr float kPiece = 32;
    const float ax = box.left * static_cast<float>(width), ay = box.top * static_cast<float>(height);
    const float dx = box.right * static_cast<float>(width) - ax, dy = box.bottom * static_cast<float>(height) - ay;
    const float most = std::max(std::abs(dx), std::abs(dy)), reach = 0.5f * thick + 0.25f;
    const float length2 = std::max(dx * dx + dy * dy, 1e-6f);
    const int pieces = static_cast<int>(most / kPiece) + 1;
    for (int n = 0; n < pieces; n++) {
        // (each pixel in one piece only, so that none is drawn twice)
        const float t0 = static_cast<float>(n) / static_cast<float>(pieces), t1 = static_cast<float>(n + 1) / static_cast<float>(pieces);
        const float px0 = ax + dx * t0, px1 = ax + dx * t1, py0 = ay + dy * t0, py1 = ay + dy * t1;
        const int x0 = std::max(static_cast<int>(std::floor(std::min(px0, px1) - reach)), -side);
        const int x1 = std::min(static_cast<int>(std::ceil(std::max(px0, px1) + reach)), width + side);
        const int y0 = std::max(static_cast<int>(std::floor(std::min(py0, py1) - reach)), 0);
        const int y1 = std::min(static_cast<int>(std::ceil(std::max(py0, py1) + reach)), height);
        if (x0 >= x1 || y0 >= y1) {
            continue;
        }
        const int w = x1 - x0, h = y1 - y0;
        const float fromX = static_cast<float>(x0) - ax, fromY = static_cast<float>(y0) - ay;
        const uint32_t colour = InkOf(box);
        HudPanel panel{x0, y0, w, h};
        panel.kept = KeptPixels(KeyOf('l', w, h, fromX, fromY, dx, dy, n, reach, colour), w, h, [&] {
            std::vector<uint32_t> pixels(static_cast<size_t>(w) * h, 0);
            for (int y = 0; y < h; y++) {
                for (int x = 0; x < w; x++) {
                    const float px = fromX + static_cast<float>(x) + 0.5f, py = fromY + static_cast<float>(y) + 0.5f;
                    const float along = (px * dx + py * dy) / length2;
                    if ((along < t0 && n > 0) || (along >= t1 && n + 1 < pieces)) {
                        continue;
                    }
                    const float at = std::clamp(along, 0.0f, 1.0f), ex = px - at * dx, ey = py - at * dy;
                    if (ex * ex + ey * ey <= reach * reach) {
                        pixels[static_cast<size_t>(y) * w + x] = colour;
                    }
                }
            }
            return pixels;
        });
        panels.push_back(std::move(panel));
    }
}

std::vector<HudPanel> UprightPanels(int width, int height, unsigned parts, int side) {
    using namespace recomp::text;
    std::vector<HudPanel> panels;
    // A font dot: a line of a 224-line picture (cps2recomp's: 2 pixels of a 480-line picture, 4 of a 960-line one)
    const float d = static_cast<float>(std::max((height + 112) / 224, 1));
    const int pad = static_cast<int>(3 * d);
    // The boxes first (under the text): each edge a thin panel of its colour
    const int thick = std::max(1, height / 320);
    std::vector<HudBox> boxes;
    if (parts & kHudBoxes) {
        boxes = Boxes();
    }
    if (parts & kHudWords) {
        boxes.insert(boxes.end(), MeterBoxes().begin(), MeterBoxes().end());
    }
    // (the insides under every box's lines)
    std::vector<HudBox> insides;
    for (const HudBox &box : boxes) {
        if (box.inside && !box.line && !box.fill) {
            insides.push_back(box);
            insides.back().fill = 255;
        }
    }
    boxes.insert(boxes.begin(), insides.begin(), insides.end());
    for (const HudBox &box : boxes) {
        const int l = static_cast<int>(std::floor(box.left * static_cast<float>(width))), r = static_cast<int>(std::floor(box.right * static_cast<float>(width)));
        const int t = static_cast<int>(box.top * static_cast<float>(height)), b = static_cast<int>(box.bottom * static_cast<float>(height));
        const float ownThick = box.thick > 0 ? std::max(1.0f, box.thick * static_cast<float>(height)) : static_cast<float>(thick);
        if (box.line) {
            AddLine(panels, box, width, height, ownThick, side);
            continue;
        }
        const int first = -side, end = width + side; // (the columns there are)
        const int x0 = std::clamp(l, first, end - 1), x1 = std::clamp(r, first, end - 1);
        const int y0 = std::clamp(t, 0, height - 1), y1 = std::clamp(b, 0, height - 1);
        if (x1 - x0 < 1 || y1 - y0 < 1) {
            continue;
        }
        const uint32_t ink = InkOf(box), colour = box.fill && box.inside ? (ink & 0xFFFFFFu) | (g_opacity.ink * box.inside / 255) << 24 : ink;
        if (box.round) {
            // (a circle: one panel the box's size, clear but for the disc or its ring)
            const int w = std::min(x1 - x0 + 1, end - x0), h = std::min(y1 - y0 + 1, height - y0);
            const float cx = 0.5f * static_cast<float>(r + l) - static_cast<float>(x0), cy = 0.5f * static_cast<float>(b + t) - static_cast<float>(y0);
            const float radius = 0.5f * static_cast<float>(r - l), inner = std::max(0.0f, radius - ownThick);
            HudPanel panel{x0, y0, w, h};
            panel.kept = KeptPixels(KeyOf('o', w, h, cx, cy, radius, inner, colour, box.fill), w, h, [&] {
                std::vector<uint32_t> pixels(static_cast<size_t>(w) * h, 0);
                for (int y = 0; y < h; y++) {
                    for (int x = 0; x < w; x++) {
                        const float dx = static_cast<float>(x) + 0.5f - cx, dy = static_cast<float>(y) + 0.5f - cy;
                        const float d2 = dx * dx + dy * dy;
                        if (d2 <= radius * radius && (box.fill || d2 >= inner * inner)) {
                            pixels[static_cast<size_t>(y) * w + x] = colour;
                        }
                    }
                }
                return pixels;
            });
            panels.push_back(std::move(panel));
            continue;
        }
        if (box.fill) {
            // (filled: one panel of its colour)
            const int w = std::min(x1 - x0 + 1, end - x0), h = std::min(y1 - y0 + 1, height - y0);
            panels.push_back({x0, y0, w, h, colour});
            continue;
        }
        auto edge = [&](int x, int y, int w, int h) {
            w = std::min(w, end - x);
            h = std::min(h, height - y);
            if (w > 0 && h > 0) {
                panels.push_back({x, y, w, h, colour});
            }
        };
        const int lines = box.thick > 0 ? std::max(1, static_cast<int>(std::lround(ownThick))) : thick;
        edge(x0, y0, x1 - x0 + 1, lines);
        edge(x0, y1 - lines + 1, x1 - x0 + 1, lines);
        edge(x0, y0, lines, y1 - y0 + 1);
        edge(x1 - lines + 1, y0, lines, y1 - y0 + 1);
    }
    struct Place {
        int x, y, width, height;
    };
    std::vector<Place> own; // (where the program's own lines are so far)
    for (const HudLine &line : ClearOfBar(Hud(), g_barTop, g_barBottom)) {
        if (line.text.empty() || !(parts & kHudWords)) {
            continue;
        }
        HudPanel panel;
        // (small: the program's own, in the Overlay text size, recomp-common's overlay_text.h, or the largest under it that
        // fits the picture; a line of a game's readouts in its smallest with Overlay text on Small, or where it is too wide
        // for the picture, as the input lag readout's with run-ahead over a game stood up)
        // (a large line, HudLine::size: its dots that many times the usual, fewer while it is wider than the picture; never
        // small)
        float bd = d * static_cast<float>(std::max(line.size, 1));
        while (bd > d && TextWidth(line.text.c_str(), bd) + 2 * pad > static_cast<float>(width)) {
            bd -= 1;
        }
        namespace overlay = recomp::overlay;
        const bool small = line.size <= 1 && (line.small || g_size == overlay::Size::Small || TextWidth(line.text.c_str(), bd) + 2 * pad > static_cast<float>(width));
        int dot = std::max(static_cast<int>(d), 1); // (and its dots smaller still while it is wider than the picture)
        const overlay::Size size = line.small ? overlay::Fitting(line.text, g_size, width / dot - 6) : overlay::Size::Small;
        while (small && dot > 1 && (overlay::Width(line.text, size) + 6) * dot > width) {
            dot--;
        }
        const int padX = small ? 3 * dot : static_cast<int>(pad * bd / d), padY = small ? dot : padX;
        // (the letters the Overlay font's, frontend/overlay_font.h, their capitals as tall as the dots' would be)
        port::OverlayFont &font = port::TheOverlayFont();
        font.Retro(g_retro);
        // (each size its own step, as the front end's frontend/hud.h TextSize: Small, Medium, Large, Extra large)
        const float steps = SizeSteps(size);
        const float capital = small ? steps * static_cast<float>(dot) : 7 * bd;
        panel.width = static_cast<int>(font.Width(line.text, capital)) + 2 * padX;
        panel.height = static_cast<int>(font.Tall(capital)) + 2 * padY;
        const int at = static_cast<int>(line.x * static_cast<float>(width));
        panel.x = line.align < 0 ? at : line.align > 0 ? at - panel.width : at - panel.width / 2;
        panel.y = static_cast<int>(line.y * static_cast<float>(height));
        if (panel.width > width || panel.height > height) {
            continue;
        }
        panel.x = std::clamp(panel.x, 0, width - panel.width);
        panel.y = std::clamp(panel.y, 0, height - panel.height);
        if (line.small) {
            // (one of the program's own that would be over another, as a match's readings and long names in large letters: a row
            // further from the picture's edge, up from the bottom or down from the top)
            const bool low = panel.y + panel.height / 2 >= height / 2;
            for (size_t n = 0; n < own.size(); n++) {
                const Place &o = own[n];
                const int y = low ? o.y - panel.height : o.y + o.height;
                if (panel.x < o.x + o.width && o.x < panel.x + panel.width && panel.y < o.y + o.height && o.y < panel.y + panel.height &&
                    y >= 0 && y + panel.height <= height) {
                    panel.y = y;
                    n = static_cast<size_t>(-1); // (and there over none of the others)
                }
            }
            own.push_back({panel.x, panel.y, panel.width, panel.height});
        }
        const int w = panel.width, h = panel.height;
        panel.kept = KeptPixels(KeyOf(g_retro ? 't' : 'u', w, h, capital, line.r, line.g, line.b, g_opacity.panel, g_opacity.ink) + line.text, w, h, [&] {
            std::vector<uint32_t> pixels(static_cast<size_t>(w) * h, (g_opacity.panel << 24) | kPlate);
            font.Draw(pixels.data(), w, h, static_cast<float>(padX), static_cast<float>(padY), capital,
                      0xFF000000u | static_cast<uint32_t>(line.b) << 16 | static_cast<uint32_t>(line.g) << 8 | line.r, line.text);
            for (uint32_t &p : pixels) {
                // (the words' pixels, whatever alpha they were drawn with, as solid as the choice says)
                p = (p & 0xFFFFFFu) == kPlate ? p : (g_opacity.ink << 24) | (p & 0xFFFFFFu);
            }
            return pixels;
        });
        panels.push_back(std::move(panel));
    }
    return panels;
}
} // namespace

HudPanel FrameTimePanel(const recomp::FrameTimeGraph &graph, int width, int height, bool underFps) {
    constexpr int kW = recomp::FrameTimeGraph::kSmallWidth, kH = recomp::FrameTimeGraph::kSmallHeight;
    constexpr int kRows = 21; // (the bars' rows of DrawSmall's picture: its words, in recomp-common's dots, under them)
    std::vector<uint32_t> dots(static_cast<size_t>(kW) * kH, 0xFF000000u | kPlate);
    graph.DrawSmall({dots.data(), kW, kH}, 0, 0, 255);
    // (a dot as UprightPanels has it, fewer pixels on a picture too narrow)
    const int d = std::clamp((height + 112) / 224, 1, std::max(width / kW, 1));
    // (its words under the bars in the Overlay font, as large as the FPS counter's line: the longest that fits)
    port::OverlayFont &font = port::TheOverlayFont();
    font.Retro(g_retro);
    const float steps = SizeSteps(recomp::overlay::Fitting("00 FPS", g_size, width / d - 6));
    const float capital = steps * static_cast<float>(d); // (the FPS line's)
    // (the graph's own dots as much larger as the Overlay text makes the FPS line, so its words fit under it)
    const int g = std::clamp(static_cast<int>(std::lround(static_cast<float>(d) * steps / 7)), 1, std::max(width / kW, 1));
    const int wordsTall = static_cast<int>(font.Tall(capital)) + 2 * d;
    std::string words;
    for (int chars = 20; chars >= 4; chars--) {
        words = graph.Words(chars, kW - 4);
        if (font.Width(words, capital) <= static_cast<float>((kW - 4) * g)) {
            break;
        }
    }
    HudPanel panel{0, 0, kW * g, kRows * g + wordsTall};
    panel.x = std::max(static_cast<int>(0.995f * static_cast<float>(width)) - panel.width, 0);
    // (under the FPS counter's line: as tall as UprightPanels makes it, in the Overlay font)
    panel.y = static_cast<int>(0.005f * static_cast<float>(height)) + (underFps ? static_cast<int>(font.Tall(capital)) + 2 * d : 0);
    panel.pixels.assign(static_cast<size_t>(panel.width) * panel.height, 0xFF000000u | kPlate); // (solid while drawn: the letters' edges mixed with the box)
    for (int y = 0; y < kRows * g; y++) {
        for (int x = 0; x < panel.width; x++) {
            panel.pixels[static_cast<size_t>(y) * panel.width + x] = dots[static_cast<size_t>(y / g) * kW + static_cast<size_t>(x / g)] | 0xFF000000u;
        }
    }
    font.Draw(panel.pixels.data(), panel.width, panel.height, static_cast<float>(2 * g), static_cast<float>(kRows * g + d), capital, 0xFFFFFFFFu, words);
    for (uint32_t &p : panel.pixels) {
        const uint32_t c = p & 0xFFFFFFu;
        p = (c == kPlate ? g_opacity.panel : g_opacity.ink) << 24 | c;
    }
    return panel;
}

// (both clipped to the picture: a panel is made to fit one of the size it was laid out for)
void BlendPanels(const std::vector<HudPanel> &panels, uint32_t *pixels, int width, int height, int stride, int side) {
    for (const HudPanel &panel : panels) {
        const uint32_t *const all = panel.Pixels();
        const int x0 = std::max(0, -side - panel.x), x1 = std::min(panel.width, width + side - panel.x);
        for (int row = std::max(0, -panel.y); row < panel.height && panel.y + row < height; row++) {
            const uint32_t *const from = all ? all + static_cast<size_t>(row) * panel.width : nullptr;
            uint32_t *to = pixels + static_cast<size_t>(panel.y + row) * stride + panel.x;
            for (int x = x0; x < x1; x++) {
                const uint32_t over = from ? from[x] : panel.colour, a = over >> 24, under = to[x];
                uint32_t mixed = 0xFF000000u;
                for (int shift = 0; shift < 24; shift += 8) {
                    mixed |= ((((over >> shift) & 0xFF) * a + ((under >> shift) & 0xFF) * (255 - a) + 127) / 255) << shift;
                }
                to[x] = mixed;
            }
        }
    }
}

void CopyPanels(const std::vector<HudPanel> &panels, uint32_t *pixels, int width, int height, int stride, int side) {
    for (const HudPanel &panel : panels) {
        const uint32_t *const all = panel.Pixels();
        const int x0 = std::max(0, -side - panel.x), x1 = std::min(panel.width, width + side - panel.x);
        for (int row = std::max(0, -panel.y); x1 > x0 && row < panel.height && panel.y + row < height; row++) {
            uint32_t *const to = pixels + static_cast<size_t>(panel.y + row) * stride + panel.x + x0;
            if (all) {
                std::copy_n(all + static_cast<size_t>(row) * panel.width + x0, x1 - x0, to);
            } else {
                std::fill_n(to, x1 - x0, panel.colour);
            }
        }
    }
}

void DrawHud(uint32_t *pixels, int width, int height, int stride, int side) {
    BlendPanels(HudPanels(width, height, kHudAll, side), pixels, width, height, stride > 0 ? stride : width, side);
}

void DrawHudOverlay(uint32_t *pixels, int width, int height, int stride, unsigned parts) {
    CopyPanels(HudPanels(width, height, parts), pixels, width, height, stride > 0 ? stride : width);
}

} // namespace naomicomp
