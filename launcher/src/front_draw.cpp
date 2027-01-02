// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "front_draw.h"
#include "logo_picture.h"
#include "logo_shape.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>

#include "app.h"
#include "embedded.h"
#include "front_fonts.inc" // (Inter, OFL: launcher/catalog.py)
#include "ui.h"

using ui::px;

namespace mare {

namespace {

ImFont *g_faces[4] = {};
Colours g_colours;

constexpr float kPi = 3.14159265f;

// An SVG path's lines: M L H V A C S Z and their lower-case forms, which is what the icons use
std::vector<std::vector<ImVec2>> outline(const char *path) {
    std::vector<std::vector<ImVec2>> lines;
    ImVec2 at(0, 0), bend(0, 0);
    char command = 0;
    const char *p = path;
    const auto skip = [&] {
        while (*p == ' ' || *p == ',') {
            p++;
        }
    };
    const auto number = [&] {
        skip();
        // (strtod would take "9V11" whole, but "4.5-5" and ".5.5" stop where SVG says they do)
        char *end = nullptr;
        const float value = static_cast<float>(std::strtod(p, &end));
        p = end == p ? p + (*p != 0) : end;
        return value;
    };
    const auto flag = [&] {
        skip();
        return *p ? *p++ == '1' : false;
    };
    const auto add = [&](ImVec2 to) {
        if (lines.empty()) {
            lines.push_back({at});
        }
        lines.back().push_back(to);
        at = to;
    };
    for (skip(); *p; skip()) {
        if (std::isalpha(static_cast<unsigned char>(*p))) {
            command = *p++;
        }
        const bool relative = std::islower(static_cast<unsigned char>(command));
        const ImVec2 from = relative ? at : ImVec2(0, 0);
        switch (std::toupper(static_cast<unsigned char>(command))) {
        case 'M': {
            const float x = number(), y = number();
            at = from + ImVec2(x, y);
            lines.push_back({at});
            command = relative ? 'l' : 'L';
            break;
        }
        case 'L': {
            const float x = number(), y = number();
            add(from + ImVec2(x, y));
            break;
        }
        case 'H':
            add(ImVec2(from.x + number(), at.y));
            break;
        case 'V':
            add(ImVec2(at.x, from.y + number()));
            break;
        case 'C': {
            ImVec2 c[3];
            for (ImVec2 &one : c) {
                const float x = number(), y = number();
                one = from + ImVec2(x, y);
            }
            const ImVec2 a = at;
            for (int i = 1; i <= 12; i++) {
                const float t = i / 12.0f, u = 1 - t;
                add(a * (u * u * u) + c[0] * (3 * u * u * t) + c[1] * (3 * u * t * t) + c[2] * (t * t * t));
            }
            bend = c[1];
            break;
        }
        case 'S': { // (a curve that goes on from the one before: its first point is that one's last, turned around)
            ImVec2 c[2];
            for (ImVec2 &one : c) {
                const float x = number(), y = number();
                one = from + ImVec2(x, y);
            }
            const ImVec2 a = at, first = at * 2 - bend;
            for (int i = 1; i <= 12; i++) {
                const float t = i / 12.0f, u = 1 - t;
                add(a * (u * u * u) + first * (3 * u * u * t) + c[0] * (3 * u * t * t) + c[1] * (t * t * t));
            }
            bend = c[0];
            break;
        }
        case 'A': { // (circles' arcs alone: the icons have no others)
            float r = number();
            number();
            number();
            const bool large = flag(), sweep = flag();
            const float x = number(), y = number();
            const ImVec2 a = at, b = from + ImVec2(x, y), half = (b - a) * 0.5f;
            const float d = std::sqrt(half.x * half.x + half.y * half.y);
            if (d < 0.001f) {
                break;
            }
            r = std::max(r, d);
            const float h = std::sqrt(std::max(0.0f, r * r - d * d)) * (large == sweep ? -1.0f : 1.0f);
            const ImVec2 centre = a + half + ImVec2(-half.y, half.x) * (h / d);
            const float start = std::atan2(a.y - centre.y, a.x - centre.x);
            float sweep_by = std::atan2(b.y - centre.y, b.x - centre.x) - start;
            if (sweep && sweep_by < 0) {
                sweep_by += 2 * kPi;
            } else if (!sweep && sweep_by > 0) {
                sweep_by -= 2 * kPi;
            }
            for (int i = 1; i <= 16; i++) {
                const float angle = start + sweep_by * static_cast<float>(i) / 16;
                add(centre + ImVec2(std::cos(angle), std::sin(angle)) * r);
            }
            break;
        }
        case 'Z':
            if (!lines.empty()) {
                add(lines.back().front());
            }
            break;
        default:
            return lines;
        }
    }
    return lines;
}

} // namespace

#include "icon_paths.inc"

namespace {
// The overlay's retro letters (frontend/overlay_font.cpp)
constexpr unsigned char kJersey10[] = {
#include "../../third_party/jersey10.inc"
};

// A font's own measures, of its em: from its line's top to the letters' foot, a line's height, a capital's height
struct Measures {
    float foot, line, capital;
};
constexpr Measures kInter{.96875f, 1.20996f, .72754f}, kJersey{.80357f, 1.07143f, .53571f};
} // namespace

void add_fonts() {
    const std::string_view regular = blob("font_regular");
    using Data = std::pair<const unsigned char *, size_t>;
    const Data inter[] = {{reinterpret_cast<const unsigned char *>(regular.data()), regular.size()},
                          {kInterMedium, sizeof kInterMedium},
                          {kInterBold, sizeof kInterBold},
                          {kInterBlackItalic, sizeof kInterBlackItalic}};
    const bool retro = saved_font() != "modern"; // (Retro unless the player chose the other)
    const Measures &of = retro ? kJersey : kInter;
    for (int i = 0; i < 4; i++) {
        const Data data = retro ? Data(kJersey10, sizeof kJersey10) : inter[i]; // (it has one weight)
        constexpr float kSize = 14.0f; // (what GlyphOffset is for)
        ImFontConfig config;
        config.FontDataOwnedByAtlas = false;
        config.OversampleH = 2;
        // (either font's capitals as tall, and on the same line, whatever its em: the rows are laid out for kCapital and kFoot)
        config.ExtraSizeScale = kCapital / kEm * of.line / of.capital;
        config.GlyphOffset.y = kSize * (kFoot / kEm - of.foot / of.line);
        g_faces[i] = ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<unsigned char *>(data.first), static_cast<int>(data.second), kSize, &config);
        ui::add_fallback_font(); // (Korean, and what else they lack)
    }
}

ImFont *face(Face which) {
    return g_faces[static_cast<int>(which)];
}

ImU32 rgb(unsigned hex, float alpha) {
    return IM_COL32(hex >> 16 & 255, hex >> 8 & 255, hex & 255, static_cast<int>(alpha * 255 + 0.5f));
}

const Colours &colours() {
    return g_colours;
}

void set_colours(bool dark) {
    if (dark) {
        g_colours = {rgb(0x0a0d16), rgb(0x1b2132, .64f), rgb(0x1b2132, .72f), rgb(0x262d3f), rgb(0xeff3fc), rgb(0xc3cbdb), rgb(0xa2abbe),
                     rgb(0xffffff, .08f), rgb(0x323b51), rgb(0xffffff, .14f), rgb(0x98a2ff), rgb(0x0d1020), rgb(0xffc95c), rgb(0x7be0a5), rgb(0xffc46b), true};
    } else {
        g_colours = {rgb(0xdfe5f1), rgb(0xffffff, .62f), rgb(0xffffff, .70f), rgb(0xffffff), rgb(0x171c28), rgb(0x434c5f), rgb(0x5d677b),
                     rgb(0x1b2640, .07f), rgb(0xffffff), rgb(0x1b2640, .14f), rgb(0x3f48c9), rgb(0xffffff), rgb(0xb97700), rgb(0x12784a), rgb(0x8f5600), false};
    }
}

float text(ImDrawList *list, Face font, float size, ImVec2 at, ImU32 colour, const std::string &words, float wrap) {
    list->AddText(face(font), px(size * kEm), ImVec2(std::round(at.x), std::round(at.y)), colour, words.c_str(), words.c_str() + words.size(), wrap);
    return measure(font, size, words, wrap).x;
}

ImVec2 measure(Face font, float size, const std::string &words, float wrap) {
    return face(font)->CalcTextSizeA(px(size * kEm), FLT_MAX, wrap, words.c_str(), words.c_str() + words.size());
}

std::string fitted(Face font, float size, const std::string &words, float width) {
    if (measure(font, size, words).x <= width) {
        return words;
    }
    std::string cut = words;
    while (!cut.empty()) {
        do {
            cut.pop_back();
        } while (!cut.empty() && (static_cast<unsigned char>(cut.back()) & 0xc0) == 0x80);
        if (!cut.empty() && static_cast<unsigned char>(cut.back()) >= 0xc0) {
            cut.pop_back(); // (a letter's first byte with the rest gone)
        }
        const std::string with = cut + "…";
        if (measure(font, size, with).x <= width) {
            return with;
        }
    }
    return "…";
}

void logo(ImDrawList *list, ImVec2 at, float side) {
    const float scale = side / kLogoSize;
    std::vector<ImVec2> points;
    int next = 0;
    for (const LogoPart &part : kLogoParts) {
        points.clear();
        for (int i = 0; i < part.points; i++, next++) {
            points.push_back(at + ImVec2(kLogoPoints[next][0], kLogoPoints[next][1]) * scale);
        }
        list->AddConcavePolyFilled(points.data(), part.points, rgb(part.colour, 1));
    }
}

std::vector<unsigned> logo_picture(int side) {
    return LogoPicture(side);
}

// A line with round ends and round corners, which Dear ImGui's own has not: in pieces from corner to corner, a disc at each
static void round_line(ImDrawList *list, std::vector<ImVec2> &points, bool closed, ImU32 colour, float wide) {
    const int n = static_cast<int>(points.size());
    const auto disc = [&](ImVec2 at) { list->AddCircleFilled(at, wide / 2, colour, 16); };
    const auto corner = [&](int i) { // (over some 25 degrees)
        const ImVec2 a = points[i] - points[(i + n - 1) % n], b = points[(i + 1) % n] - points[i];
        return a.x * b.x + a.y * b.y < .9f * std::sqrt(ImLengthSqr(a) * ImLengthSqr(b));
    };
    if (n == 1) {
        disc(points[0]);
        return;
    }
    if (closed) {
        int first = 0;
        while (first < n && !corner(first)) {
            first++;
        }
        if (first == n) { // (a circle)
            list->AddPolyline(points.data(), n, colour, wide, ImDrawFlags_Closed);
            return;
        }
        std::rotate(points.begin(), points.begin() + first, points.end());
        points.push_back(points.front());
    }
    const int last = static_cast<int>(points.size()) - 1;
    int from = 0;
    disc(points[0]);
    for (int i = 1; i <= last; i++) {
        const ImVec2 a = points[i] - points[i - 1], b = i < last ? points[i + 1] - points[i] : a;
        if (i == last || a.x * b.x + a.y * b.y < .9f * std::sqrt(ImLengthSqr(a) * ImLengthSqr(b))) {
            list->AddPolyline(points.data() + from, i - from + 1, colour, wide, ImDrawFlags_None);
            disc(points[i]);
            from = i;
        }
    }
}

void icon(ImDrawList *list, const Icon &what, ImVec2 centre, float side, ImU32 colour, float thickness) {
    static std::map<const char *, std::vector<std::vector<ImVec2>>> known;
    auto it = known.find(what.path);
    if (it == known.end()) {
        it = known.emplace(what.path, outline(what.path)).first;
    }
    const float scale = side / 24;
    std::vector<ImVec2> points;
    for (const auto &line : it->second) {
        points.clear();
        for (const ImVec2 &p : line) {
            const ImVec2 at = centre + (p - ImVec2(12, 12)) * scale;
            if (points.empty() || ImLengthSqr(at - points.back()) > 0.01f) {
                points.push_back(at);
            }
        }
        const bool closed = points.size() > 2 && ImLengthSqr(points.front() - points.back()) < 0.05f;
        if (closed) {
            points.pop_back();
        }
        if (what.filled) {
            list->AddConcavePolyFilled(points.data(), static_cast<int>(points.size()), colour);
        } else {
            round_line(list, points, closed, colour, std::max(1.0f, thickness * scale));
        }
    }
}

ImU32 accent() {
    return rgb(kAstroPink, 1);
}

ImU32 accent_ink() {
    return rgb(0x0d1016, 1);
}

void shapes(ImDrawList *list, ImVec2 at, ImVec2 size, double time, Motion motion, const ImTextureRef *picture) {
    // (30 mm Sanwa OBSF-30 arcade buttons, all one size, at 96 pixels an inch)
    constexpr float kButton = 113;
    struct Circle {
        float x, across, period, delay, y; // (from the left in hundredths, and how far a still one is moved over; seconds; where a still one is)
        unsigned colour;
    };
    static const Circle kCircles[] = {{4, -40, 54, 0, 12, kAstroGreen},   {15, 30, 68, 41, 64, kAstroPink},  {27, -30, 61, 20, 34, kAstroPink},
                                      {39, 50, 74, 8, 84, kAstroGreen},   {51, -40, 58, 33, 22, kAstroGreen}, {62, 40, 66, 52, 58, kAstroPink},
                                      {73, -50, 71, 14, 90, kAstroGreen}, {84, 30, 56, 27, 40, kAstroPink},  {94, -30, 63, 47, 72, kAstroGreen}};
    const float strength = colours().dark ? .34f : .40f;
    const auto draw = [&](ImVec2 centre, float r, unsigned colour) {
        if (picture) {
            list->AddImage(*picture, at + centre - ImVec2(r, r), at + centre + ImVec2(r, r), ImVec2(0, 0), ImVec2(1, 1), rgb(0xffffff, strength));
            return;
        }
        // (30 mm Sanwa arcade button seen from above: non-overlapping bezel ring, recessed groove ring, inner plunger)
        const ImVec2 c = at + centre;
        const ImU32 base = rgb(colour, 1);
        const ImU32 rim = ui::fade(ui::mix(base, IM_COL32_BLACK, colours().dark ? .22f : .14f), strength * .88f);
        const ImU32 groove = ui::fade(IM_COL32_BLACK, strength * (colours().dark ? .72f : .42f));
        const ImU32 plunger = ui::fade(base, strength);
        const ImU32 sheen = ui::fade(IM_COL32_WHITE, strength * (colours().dark ? .24f : .34f));
        list->AddCircle(c, r * .915f, rim, 64, r * .17f);
        list->AddCircle(c, r * .98f, sheen, 64, std::max(1.0f, r * .02f));
        list->AddCircle(c, r * .795f, groove, 64, r * .07f);
        list->AddCircleFilled(c, r * .76f, plunger, 64);
        list->AddCircle(c, r * .74f, sheen, 64, std::max(1.0f, r * .025f));
    };
    if (motion == Motion::Bounce && time >= 0) {
        // (kept from frame to frame, not worked out from the time: a window made larger or smaller then moves none of them but
        // those outside it)
        struct Ball {
            ImVec2 centre, speed; // (speed: pixels a second, before the display's scale)
            unsigned colour;
        };
        static std::vector<Ball> balls;
        static double before = 0;
        if (balls.empty()) {
            constexpr size_t kBalls = 7; // (of one size, and fewer: they cross each other's ways)
            for (size_t i = 0; i < kBalls; i++) {
                const Circle &one = kCircles[i];
                const float across = 44 + std::fmod(one.period * 7, 34.f), down = 40 + std::fmod(one.period * 11, 30.f);
                balls.push_back({ImVec2(size.x * one.x / 100, size.y * one.y / 100), ImVec2(one.across < 0 ? -across : across, one.delay > 25 ? -down : down), one.colour});
            }
            before = time;
        }
        const float passed = static_cast<float>(std::clamp(time - before, 0.0, 0.1)); // (a launcher that rested goes on from where they were)
        before = time;
        for (size_t i = 0; i < balls.size(); i++) {
            Ball &ball = balls[i];
            const float r = px(kButton) / 2;
            bool turned = false;
            const auto go = [&](float &where, float &speed, float length) {
                where += px(speed) * passed;
                const float last = std::max(r, length - r);
                if ((where < r && speed < 0) || (where > last && speed > 0)) {
                    speed = -speed;
                    turned = true;
                }
                where = std::clamp(where, r, last);
            };
            go(ball.centre.x, ball.speed.x, size.x);
            go(ball.centre.y, ball.speed.y, size.y);
            if (turned) {
                ball.colour = ball.colour == kAstroGreen ? kAstroPink : kAstroGreen;
            }
            draw(ball.centre, r, ball.colour);
        }
        return;
    }
    for (const Circle &one : kCircles) {
        const float r = px(kButton) / 2, left = size.x * one.x / 100, whole = size.y + 2 * r;
        if (time < 0) {
            draw(ImVec2(left + px(one.across) * (1 - one.y / 100), size.y + r - whole * (1 - one.y / 100)), r, one.colour);
            continue;
        }
        // (from one edge to the other and round again)
        const float period = one.period / 1.5f;
        const float through = static_cast<float>(std::fmod(time + one.delay, period) / period);
        if (motion == Motion::Rise) {
            const float sway = px(10) * std::sin(static_cast<float>(std::fmod(time * .8 + one.delay, 2 * 3.14159265358979)));
            draw(ImVec2(left + sway, size.y + r - whole * through), r, one.colour);
        } else {
            draw(ImVec2(left, whole * through * (.35f + .65f * through) - r), r, one.colour);
        }
    }
}

namespace {
unsigned hash(const std::string &text) {
    unsigned h = 7;
    for (unsigned char c : text) {
        h = h * 31 + c;
    }
    return h % 997;
}
} // namespace

void poster(ImDrawList *list, ImVec2 at, ImVec2 size, const std::string &id, const std::string &title, const char *board, ImU32 colour,
            float alpha, float rounding, ImDrawFlags corners) {
    const unsigned h = hash(id);
    ImVec4 c = ImGui::ColorConvertU32ToFloat4(colour);
    float hue, sat, val;
    ImGui::ColorConvertRGBtoHSV(c.x, c.y, c.z, hue, sat, val);
    hue = std::fmod(hue + (static_cast<float>(h % 61) - 30) / 360 + 1, 1.0f);
    const ImU32 ground = ImGui::ColorConvertFloat4ToU32(ImColor::HSV(hue, std::max(sat, .42f), std::clamp(val, .42f, .74f), alpha));
    const ImU32 light = IM_COL32(255, 255, 255, static_cast<int>(66 * alpha));
    list->AddRectFilled(at, at + size, ground, rounding, corners);
    const ImVec2 inset(rounding * .3f, rounding * .3f);
    list->PushClipRect(at + inset, at + size - (corners == ImDrawFlags_RoundCornersTop ? ImVec2(inset.x, 0) : inset), true);
    switch (h % 4) {
    case 0:
        list->AddCircleFilled(at + size * ImVec2(.78f, .72f), size.y * .33f, light, 64);
        break;
    case 1:
        list->AddTriangleFilled(at + ImVec2(size.x, size.y * .42f), at + size, at + ImVec2(0, size.y), light);
        break;
    case 2:
        for (int i = 6; i < 11; i++) {
            list->AddRectFilled(at + ImVec2(0, size.y * .09f * static_cast<float>(i)), at + ImVec2(size.x, size.y * (.09f * static_cast<float>(i) + .03f)), light);
        }
        break;
    default:
        for (int i = 0; i < 6; i++) {
            const float a = kPi + kPi * (static_cast<float>(i) + .2f) / 6, b = a + kPi * .5f / 6, far = size.y * 1.4f;
            const ImVec2 foot = at + ImVec2(size.x / 2, size.y);
            list->AddTriangleFilled(foot, foot + ImVec2(std::cos(a), std::sin(a)) * far, foot + ImVec2(std::cos(b), std::sin(b)) * far, light);
        }
    }
    // (the name as large as its longest word lets it be)
    const float scale = ui::scale(), room = size.x * .85f;
    float longest = 0;
    size_t start = 0;
    while (start < title.size()) {
        const size_t end = std::min(title.find(' ', start), title.size());
        longest = std::max(longest, measure(Face::Logo, 100, title.substr(start, end - start)).x);
        start = end + 1;
    }
    float points = std::min(size.x * .19f / scale, 100 * room / std::max(1.0f, longest) * .98f);
    const bool small = size.x < px(80);
    while (points > 7 && measure(Face::Logo, points, title, room).y > size.y * (small ? .8f : .58f)) {
        points *= .92f;
    }
    const ImU32 ink = IM_COL32(255, 255, 255, static_cast<int>(255 * alpha));
    text(list, Face::Logo, points, at + ImVec2(size.x * .08f, small ? size.y * .1f : size.y * .19f), ink, title, room);
    if (!small && board) {
        const float label = std::clamp(size.x * .065f / scale, 10.0f, 16.0f);
        text(list, Face::Bold, label, at + ImVec2(size.x * .08f, size.y - px(label) * 1.900f), ink, fitted(Face::Bold, label, board, room));
    }
    list->PopClipRect();
}

float board(ImDrawList *list, const std::string &key, ImVec2 at, float height, ImU32 colour) {
    const float s = height / 48;
    const auto p = [&](float x, float y) { return at + ImVec2(x * s, y * s); };
    const auto box = [&](float x, float y, float w, float h, ImU32 c, float r = 0) { list->AddRectFilled(p(x, y), p(x + w, y + h), c, r * s); };
    const ImU32 dark = ui::mix(colour, IM_COL32_BLACK, .3f), light = ui::mix(colour, IM_COL32_WHITE, .3f), white = IM_COL32_WHITE, black = rgb(0x1a1d24);
    if (key == "naomi-gd" || key == "disc") {
        const ImVec2 c = p(20, 24);
        list->AddCircleFilled(c, 18 * s, colour, 48);
        for (float a : {-2.45f, .68f}) {
            list->PathLineTo(c);
            list->PathArcTo(c, 18 * s, a, a + .93f);
            list->PathFillConvex(light);
        }
        list->AddCircleFilled(c, 6.5f * s, white);
        list->AddCircleFilled(c, 2.600f * s, dark);
        return 40 * s;
    }
    if (key == "naomi" || key == "atomiswave" || key == "stv") { // (a cartridge)
        for (int i = 0; i < 5; i++) {
            box(8 + 5 * static_cast<float>(i), 43, 3, 4, rgb(0xe8c04a));
        }
        box(3, 4, 34, 40, colour, 3);
        box(33, 4, 4, 40, dark, 2);
        box(8, 11, 22, 20, white, 1.5f);
        list->AddTriangleFilled(p(9, 30), p(16, 18), p(23, 30), light);
        list->AddTriangleFilled(p(17, 30), p(24, 22), p(29, 30), light);
        box(8, 35, 22, 1.6f, dark);
        box(8, 38.5f, 22, 1.6f, dark);
        return 40 * s;
    }
    for (int i = 0; i < 5; i++) {
        box(8 + 5 * static_cast<float>(i), 43, 3, 4, rgb(0xe8c04a));
    }
    box(2, 3, 36, 41, colour, 2);
    box(7, 8, 13, 13, black, 1);
    box(24, 8, 9, 5, black, 1);
    box(24, 16, 9, 5, black, 1);
    box(7, 26, 26, 5, dark, 1);
    box(7, 34, 26, 5, dark, 1);
    list->AddCircleFilled(p(10, 11), 1.2f * s, white);
    return 40 * s;
}

ImU32 system_colour(const std::string &family) {
    static const std::map<std::string, unsigned> known = {{"sega-naomi", 0xc8501e}, {"sony-zn", 0x4b5563}, {"namco", 0xb0304f}, {"sega-stv", 0x2f62b5}, {"sega-model2", 0x2a7f9e},
                                                          {"taito", 0x19708f}, {"capcom-cps", 0x1f5fbf}, {"snk-neogeo", 0xb3261e}, {"cave", 0x7a3fa8}, {"kaneko", 0x2f7d4a}};
    const auto it = known.find(family);
    return rgb(it == known.end() ? 0x3b4657 : it->second);
}

} // namespace mare
