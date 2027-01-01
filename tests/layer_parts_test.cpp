// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The gadgets' panels brought up to date by the parts that changed (frontend/gadget_panels.h, frontend/layer_mix.h): after
// each of many changes, what the graphics card would hold is the picture made whole from nothing, alone and over side art,
// at several windows' sizes. Says how much of the layer was sent.
#include "../recomp-common/menu.h"

#include "../frontend/gadget_panels.h"

#include <cstdio>
#include <random>

using port::GadgetPanels;
using port::LayerParts;

static void Send(std::vector<uint32_t> &card, const std::vector<uint32_t> &from, int w, int h, const LayerParts &parts, size_t &sent) {
    if (!parts.Fit(w, h) || card.size() != from.size()) {
        card = from;
        sent += from.size();
        return;
    }
    for (const LayerParts::Part &p : parts.parts) {
        for (int y = p.y; y < p.y + p.h; y++) {
            std::copy_n(&from[static_cast<size_t>(y) * w + p.x], p.w, &card[static_cast<size_t>(y) * w + p.x]);
        }
        sent += static_cast<size_t>(p.w) * p.h;
    }
}

int main() {
    std::mt19937 random(7);
    const auto any = [&](int n) { return static_cast<int>(random() % static_cast<unsigned>(n)); };
    size_t steps = 0;
    uint64_t hash = 1469598103934665603ull; // (of every picture: the same whatever way they are brought up to date)
    const struct {
        int w, h;
        float across; // (the picture's width over its height)
    } windows[] = {{3840, 2160, 0.75f}, {2560, 1440, 0.75f}, {1920, 1080, 4 / 3.0f}, {1280, 800, 4 / 3.0f}, {3840, 2160, 4 / 3.0f}, {1919, 1077, 0.75f}};
    for (const auto &window : windows) {
        GadgetPanels kept;
        std::vector<uint32_t> card, cardMixed, mixed;
        const float pw = static_cast<float>(window.h) * window.across;
        const SDL_FRect place{(static_cast<float>(window.w) - pw) / 2, 0, pw, static_cast<float>(window.h)};
        // (the side art's layer: about 1080 lines, clear in the middle, some of it half seen through)
        const int s = std::max(1, (window.h + 1079) / 1080), aw = (window.w + s - 1) / s, ah = (window.h + s - 1) / s;
        std::vector<uint32_t> art(static_cast<size_t>(aw) * ah);
        for (uint32_t &p : art) {
            p = random() & (any(3) ? 0xFFFFFFFFu : 0x00FFFFFFu);
        }
        std::vector<float> speed, fps;
        std::vector<uint8_t> drops;
        std::string words = "STAGE 1\nCHAIN 12\nMULTIPLIER 3";
        bool wordsOn = true, graphOn = true;
        port::OverlayOpacity opacity = port::kOverlayOpacity[0];
        size_t sent = 0, drawn = 0;
        for (int step = 0; step < 300; step++) {
            if (step % 41 == 40) {
                wordsOn = !wordsOn;
            }
            if (step % 67 == 66) {
                graphOn = !graphOn;
            }
            if (step % 97 == 96) {
                opacity = port::kOverlayOpacity[any(static_cast<int>(std::size(port::kOverlayOpacity)))];
            }
            if (any(3) == 0) {
                words = "STAGE " + std::to_string(any(9)) + "\nCHAIN " + std::to_string(any(100000)) + (any(5) ? "" : "\nA longer line of words that is broken in two \xC3\x89\xC3\x91");
            }
            speed.push_back(static_cast<float>(any(101)) / 100);
            fps.push_back(static_cast<float>(any(101)) / 100);
            drops.push_back(any(20) == 0);
            std::vector<GadgetPanels::Item> items;
            if (wordsOn) {
                GadgetPanels::Item item;
                item.title = "COUNTERS";
                item.words = words;
                items.push_back(item);
            }
            GadgetPanels::Item graph;
            graph.kind = GadgetPanels::Kind::Graph;
            graph.right = true;
            graph.title = "SPEED";
            graph.most = 100;
            graph.value = any(101);
            graph.words = std::to_string(graph.value) + "%";
            graph.colour = 0xFF40FF80u;
            graph.history = &speed;
            items.push_back(graph);
            if (graphOn) {
                graph.title = "FPS";
                graph.words = std::to_string(any(61)) + " FPS";
                graph.history = &fps;
                graph.drops = &drops;
                items.push_back(graph);
            }
            GadgetPanels::Item controls;
            controls.kind = GadgetPanels::Kind::Controls;
            controls.title = "CONTROLS";
            controls.right = true;
            controls.value = any(1024);
            items.push_back(controls);
            GadgetPanels fresh;
            if (!kept.Lay(items, {}, place, window.w, window.h, opacity)) {
                continue;
            }
            fresh.Lay(items, {}, place, window.w, window.h, opacity);
            for (const uint32_t p : fresh.pixels) {
                hash = (hash ^ p) * 1099511628211ull;
            }
            std::vector<uint32_t> whole;
            port::MixLayers(art, aw, ah, fresh.pixels, fresh.width, fresh.height, whole);
            Send(card, kept.pixels, kept.width, kept.height, kept.changed, sent);
            LayerParts parts = kept.changed;
            port::MixLayers(art, aw, ah, kept.pixels, kept.width, kept.height, mixed, &parts);
            size_t notCounted = 0;
            Send(cardMixed, mixed, aw, ah, parts, notCounted);
            kept.changed.Handed();
            drawn += kept.pixels.size();
            steps++;
            if (kept.pixels != fresh.pixels || card != fresh.pixels || mixed != whole || cardMixed != whole) {
                printf("layer parts: %dx%d, change %d: not the picture made whole (the panels %d, sent %d, over side art %d, sent %d)\n", window.w, window.h,
                       step, kept.pixels == fresh.pixels, card == fresh.pixels, mixed == whole, cardMixed == whole);
                return 1;
            }
        }
        printf("layer parts: %dx%d: %.0f%% of the layer sent\n", window.w, window.h, drawn ? 100.0 * static_cast<double>(sent) / static_cast<double>(drawn) : 0.0);
    }
    if (steps < 1000) {
        printf("layer parts: only %zu changes drawn\n", steps);
        return 1;
    }
    printf("layer parts: the same picture as made whole after each of %zu changes (%016llx)\n", steps, static_cast<unsigned long long>(hash));
    return 0;
}
