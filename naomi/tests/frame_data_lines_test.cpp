// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// The frame data's lines (runtime/training.h, Frames::PutNumbers) as port/hud.cpp lays them out: none over another, nor over the
// frame meter, at 4:3 and wide, in every size and both fonts of the Overlay text.
#include "../port/hud.h"
#include "../runtime/training.h"

#include <cstdio>

using namespace naomicomp;

int main(int argc, char **argv) {
    const bool told = argc > 1 && argv[1][0] == 'v';
    int failures = 0, looked = 0;
    using recomp::overlay::Size;
    const std::string moves[2] = {"startup 11 active 13 recovery 59", "startup 9 active 6 recovery 4"};
    const std::string far[2] = {"startup 114 projectile recovery 159", "startup 125 active 113 recovery 124"};
    const std::string assist[2] = {"assist: startup 11 active 13 recovery 59", ""}, none[2];
    for (const auto &[width, height] : {std::pair{640, 480}, {960, 720}, {1280, 960}, {1440, 1080}, {853, 480}, {1280, 720}, {1920, 1080}, {3840, 2160}}) {
        for (const Size size : {Size::Small, Size::Medium, Size::Large, Size::ExtraLarge}) {
            for (int way = 0; way < 32; way++) {
                const int side = way & 1;
                SetHudFont((way & 2) != 0);
                SetHudSize(size);
                std::string advantage[2];
                advantage[side] = way & 4 ? "+21 on hit" : "-101 on guard";
                std::vector<HudLine> lines;
                training::Frames::PutNumbers(way & 8 ? far : moves, way & 16 ? assist : none, advantage, lines, 0.72f);
                const size_t wanted = lines.size();
                SetHud(std::move(lines));
                const std::vector<HudPanel> panels = HudPanels(width, height, kHudWords);
                bool bad = panels.size() != wanted;
                float top = 1, foot = 0;
                for (size_t a = 0; a < panels.size(); a++) {
                    const HudPanel &p = panels[a];
                    top = std::min(top, static_cast<float>(p.y) / static_cast<float>(height));
                    foot = std::max(foot, static_cast<float>(p.y + p.height) / static_cast<float>(height));
                    for (size_t b = 0; b < a; b++) {
                        const HudPanel &o = panels[b];
                        bad |= p.x < o.x + o.width && o.x < p.x + p.width && p.y < o.y + o.height && o.y < p.y + p.height;
                    }
                }
                bad |= foot > 0.862f; // (where the meter's cells begin)
                looked++;
                if (bad || (told && way < 2)) {
                    fprintf(stderr, "%s%dx%d size %d way %d: from %.3f to %.3f\n", bad ? "FAILED: " : "", width, height, static_cast<int>(size), way, top, foot);
                    failures += bad;
                }
            }
        }
    }
    printf(failures ? "%d of %d failed\n" : "frame data's lines: passed (%d%.0d)\n", failures ? failures : looked, failures ? looked : 0);
    return failures != 0;
}
