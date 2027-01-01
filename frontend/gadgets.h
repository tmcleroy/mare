// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from spelunkomp.
// The feature "Gadgets": framed panels in the space the picture leaves at its sides in a wide window: the game's
// hidden counters as numbers, meters and a graph over time (the rank graph), the score each stage made, the controls
// held. Drawn on a picture of its own a whole fraction of the window's size (about 360 lines, so a dot is a few of the
// window's pixels and sharp, as the board's own picture is), laid over the whole window by whichever draws it, in the
// place of the touch controls' layer (frontend/touch.h: those and the gadgets want the same sides; the touch controls,
// while shown, come first). Only read from the board (runtime/game.h's Gadget), never written to it. Each gadget is a
// feature of its own (runtime/game.h's GadgetFeatures), on or off by itself.
#pragma once

#include "../recomp-common/text.h"
#include "gadget_panels.h"
#include "hud.h"
#include "stage_bests.h"
#include "stage_scores.h"
#include "../runtime/game.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

namespace port {

class Gadgets : public GadgetPanels {
public:
    // This frame's panels, for a window of ow x oh pixels with the picture at `picture` (its pixels too). (Whether a
    // game is played is each gadget's own: its words empty, its level false, the score -1 otherwise.) `inputs`:
    // player 1's controls held (the board's bits: up 1, down 2, left 4, right 8, the buttons 0x10 on). `speed`: the
    // game's speed over the last second, as the Speed readout has it (the share of the last 60 refreshes the board gave
    // a new picture in, 0 to 100). `features`: every feature's value (AllFeatures' order), for which gadgets are on;
    // `opacity`: the Overlay opacity's; `helped`: the game is not the player's alone just now (rewound, slowed, a
    // replay's, a match's: frontend/main.cpp), so it does not count towards the bests. True if the picture differs from
    // the last (to be handed on again); none to show: pixels empty
    bool Frame(const mare::Game &game, const mare::Board &board, uint32_t inputs, int speed, const SDL_FRect &picture, int ow,
               int oh, const std::vector<int> &features, const OverlayOpacity &opacity, bool helped = false) {
        // (each gadget's feature: the game's own in their order, then the toolkit's by name)
        if (m_featureAt.empty()) {
            for (const mare::GadgetFeature &g : mare::GadgetFeatures()) {
                m_featureAt.push_back(mare::FeatureIndex(g.name));
            }
        }
        auto on = [&](const char *name) {
            const size_t at = mare::FeatureIndex(std::string(name));
            return at < features.size() && features[at] != 0;
        };
        auto ownOn = [&](size_t i) { return i < m_featureAt.size() && m_featureAt[i] < features.size() && features[m_featureAt[i]] != 0; };
        const bool sampled = Tick();

        // (what each gadget shows now: kept, for the graphs and the score by stage, whether or not there is room)
        std::vector<Item> items;
        TakeScores(game, board, helped);
        m_history.resize(game.gadgets.size());
        for (size_t i = 0; i < game.gadgets.size(); i++) {
            const mare::Gadget &g = game.gadgets[i];
            Item item;
            item.title = g.title;
            item.kind = KindOf(g.kind);
            item.colour = g.colour;
            item.right = g.right;
            item.history = &m_history[i];
            if (g.words) {
                item.words = g.words(board);
            }
            if (g.kind == mare::Gadget::Kind::Words) {
                if (item.words.empty()) {
                    continue;
                }
            } else {
                int value = 0, most = 0;
                if (!g.level || !g.level(board, value, most) || most <= 0) {
                    m_history[i].clear();
                    continue;
                }
                item.value = std::clamp(value, 0, most);
                item.most = most;
                if (g.kind == mare::Gadget::Kind::Graph && sampled) {
                    Sample(m_history[i], static_cast<float>(item.value) / most);
                }
                if (item.words.empty()) {
                    item.words = std::to_string(item.value) + " / " + std::to_string(most);
                }
            }
            // (off: not shown, its graph kept going for when it is on again)
            if (ownOn(i)) {
                items.push_back(std::move(item));
            }
        }
        // (the game's scoring readouts, the feature "readouts"'s counters, as one panel: for a game with no gadgets of
        // its own, whose gadgets show the same)
        if (game.gadgets.empty() && on(kCountersGadget)) {
            std::string lines;
            for (const mare::Readout &r : game.readouts) {
                if (const std::string value = r.value(board); !value.empty()) {
                    lines += (lines.empty() ? "" : "\n") + std::string(r.name) + " " + value;
                }
            }
            if (!lines.empty()) {
                Item item;
                item.title = "COUNTERS";
                item.words = lines;
                items.push_back(std::move(item));
            }
        }
        const bool rows = !m_scoreRows.empty() && on("gadget_score_by_stage");
        if (rows) {
            Item item;
            item.title = "SCORE BY STAGE";
            item.kind = Kind::ScoreRows;
            item.right = true;
            items.push_back(std::move(item));
        }
        Common(items, sampled, speed, inputs, on("gadget_speed"), on("gadget_fps"), on("gadget_controls"),
               on(kFrameTimeGadget.name) ? &frameTime : nullptr);
        // (the FPS gadget has the counter's number already)
        if (!fpsLine.empty() && !on("gadget_fps")) {
            Readout(items, kFpsCounter, fpsLine);
        }
        if (!lagLine.empty()) {
            Readout(items, kInputLag, lagLine);
        }
        return Lay(std::move(items), rows ? m_scoreRows : std::vector<Row>{}, picture, ow, oh, opacity);
    }
    // The score by stage, kept with a moment of the game's that can be gone back to (the practice point, a save state
    // made in this run) and put back with it; ScoresLost: the board put to a moment of another run's
    // (`helped`: gone back to by the player, so the game does not count towards the bests from here)
    StageScores Scores() const {
        return m_scores;
    }
    void PutScores(const StageScores &scores, bool helped = false) {
        Over();
        m_scores = scores;
        if (helped) {
            m_scores.Spoil();
        }
    }
    void ScoresLost() {
        Over();
        m_scores.Lost();
    }
    // The game being played is over or left (a reset, the program ended): what it made is taken for the bests
    void Over() {
        m_bestsChanged |= m_bests.End(m_scores, m_mode);
    }
    // The player's bests (frontend/stage_bests.h): read as the program begins, kept by it when they change
    StageBests &Bests() {
        return m_bests;
    }
    bool BestsChanged() {
        return std::exchange(m_bestsChanged, false);
    }
    void ClearBests() {
        m_bests.Clear();
        m_against.Clear();
        m_scores.Spoil(); // (the game being played would put its stages back at once)
        m_bestsChanged = true;
    }
    // The feature off: nothing shown (true if something was)
    bool Off() {
        m_history.clear();
        Over();
        m_scores.Clear();
        m_scoreRows.clear();
        m_runFrame = 0;
        return Clear();
    }

    // The FPS counter's and the input lag's lines this frame, empty where off (GadgetPanels::Readout)
    std::string fpsLine, lagLine;
    bool FpsShown() const {
        return ReadoutShown(kFpsCounter) || ReadoutShown("FPS");
    }

private:
    static Kind KindOf(mare::Gadget::Kind kind) {
        switch (kind) {
        case mare::Gadget::Kind::Meter: return Kind::Meter;
        case mare::Gadget::Kind::Graph: return Kind::Graph;
        default: return Kind::Words;
        }
    }
    std::vector<size_t> m_featureAt; // (the game's own gadgets' features: runtime/game.h's GadgetFeatures)
    std::vector<std::vector<float>> m_history;

    // The score by stage (frontend/stage_scores.h), and the lines made of it
    StageScores m_scores;
    std::vector<Row> m_scoreRows;
    // The bests, those as the game now began (what its stages are shown against), that game's first frame, its mode,
    // and how many frames ago it was last played
    StageBests m_bests, m_against;
    bool m_bestsChanged = false;
    uint64_t m_runFrame = 0;
    int m_mode = 0, m_away = 0;
    uint64_t m_lastFrame = 0;
    static constexpr int kAwayFrames = 300; // (a game may show no score for a moment: a boss coming)
    long long m_loggedScore = -1;
    int m_loggedStage = -1;
    bool m_loggedHeld = false;

    static std::string Grouped(long long n) {
        std::string digits = std::to_string(n < 0 ? 0 : n), out;
        for (size_t i = 0; i < digits.size(); i++) {
            if (i && (digits.size() - i) % 3 == 0) {
                out += ',';
            }
            out += digits[i];
        }
        return out;
    }
    void TakeScores(const mare::Game &game, const mare::Board &board, bool helped) {
        if (!game.score || !game.stage) {
            return;
        }
        const long long score = game.score(board);
        const int stage = game.stage(board);
        const bool held = game.stagePaying && game.stagePaying(board);
        // (a game over, a new one beginning, or help beginning: what was made until then counts, frontend/stage_bests.h)
        m_away = score < 0 ? m_away + 1 : 0;
        if (m_away == kAwayFrames || helped || (score >= 0 && score < m_scores.Score() && board.frame > m_lastFrame)) {
            Over();
        }
        m_lastFrame = board.frame;
        m_scores.Take(board.frame, score, stage, held);
        if (helped) {
            m_scores.Spoil();
        }
        if (score >= 0) {
            m_mode = game.mode ? std::max(game.mode(board), 0) : 0;
        }
        if (const auto lines = m_scores.Lines(); !lines.empty() && lines.front().frame != m_runFrame) {
            m_runFrame = lines.front().frame;
            m_against = m_bests;
        }
        m_bestsChanged |= m_bests.Follow(m_scores, board.frame, m_mode);
        // (MARE_SCORE_LOG: each change, to see what a stage's end does: docs/TRAINING.md)
        static const bool log = getenv("MARE_SCORE_LOG") != nullptr;
        if (log && (score != m_loggedScore || stage != m_loggedStage || held != m_loggedHeld)) {
            fprintf(stderr, "score: frame %llu score %lld stage %d%s\n", static_cast<unsigned long long>(board.frame), score, stage, held ? " paying" : "");
            m_loggedScore = score;
            m_loggedStage = stage;
            m_loggedHeld = held;
        }
        if (m_scores.Lines().empty()) {
            m_scoreRows.clear();
            return;
        }
        MakeScoreRows(game);
    }
    // The gadget's rows: the stage now and the score, the best total ever, then the loop's stages: what each made and
    // under a finished one how that stands against the best before this game
    void MakeScoreRows(const mare::Game &game) {
        static constexpr uint32_t kWhite = 0xFFFFFFFFu, kNow = 0xFF60E8FFu, kBest = 0xFF30A0FFu, kLess = 0xFF6060FFu, kGrey = 0xFF909090u;
        const std::vector<StageScores::Entry> lines = m_scores.Lines();
        const std::vector<int> places = StageBests::Places(lines);
        const int now = places.back();
        // (a place's name: the game's own, "Stage 3" shown as 3, with the loop before it where the game counts from 1 again)
        auto name = [&](int place) {
            const int stage = place % StageBests::kLoop, loop = place / StageBests::kLoop;
            std::string s = stage < static_cast<int>(game.stageNames.size()) ? game.stageNames[static_cast<size_t>(stage)] : std::to_string(stage + 1);
            if (s.rfind("Stage ", 0) == 0) {
                s = s.substr(6);
            }
            // ("1 (Valley)": the number alone, the panel being narrow)
            if (const size_t named = s.find(" ("); named != std::string::npos) {
                s.resize(named);
            }
            return loop ? std::to_string(loop + 1) + "-" + s : s;
        };
        auto loopOf = [&](int place) {
            const std::string s = name(place);
            const size_t dash = s.find('-');
            return dash == std::string::npos ? std::string() : s.substr(0, dash);
        };
        m_scoreRows.clear();
        m_scoreRows.push_back({name(now), Grouped(m_scores.Score()), kWhite});
        const long long best = m_bests.Total(m_mode);
        m_scoreRows.push_back({"PB", best < 0 ? "-" : Grouped(best), kBest});
        m_scoreRows.push_back({"", "", 0xFF6A5A48u});
        // (this loop's: those played, and those to come where the game's stages are known)
        const int base = now / StageBests::kLoop * StageBests::kLoop;
        const int to = std::max(now, base + static_cast<int>(game.stageNames.size()) - 1);
        for (int place = base; place <= to; place++) {
            if (loopOf(place) != loopOf(now)) {
                continue;
            }
            size_t at = lines.size();
            for (size_t i = 0; i < lines.size(); i++) {
                at = places[i] == place ? i : at;
            }
            if (at == lines.size()) {
                m_scoreRows.push_back({name(place), "-", kGrey});
                continue;
            }
            const bool last = at + 1 == lines.size();
            const long long made = std::max((last ? m_scores.Score() : lines[at + 1].score) - lines[at].score, 0LL);
            m_scoreRows.push_back({name(place), Grouped(made), last ? kNow : kWhite});
            // (the last one's only when the game is over; none for a stage never made before)
            const long long before = m_against.Stage(m_mode, place);
            if (before >= 0 && (!last || m_away >= kAwayFrames)) {
                m_scoreRows.push_back({"", (made < before ? "-" : "+") + Grouped(std::abs(made - before)), made < before ? kLess : kNow});
            }
        }
    }

};

} // namespace port
