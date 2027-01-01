// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
//
// Online play's game (netplay.h's NetGame) made of the program's own pieces: the board, its features, and how a
// frame is run (the game program's and the headless runner's, each with its own).
#pragma once

#include "../runtime/state.h"
#include "netplay.h"
#include "rollback.h"

#include "../machine/naomi.h"
#include "../runtime/game.h"
#include "../../runtime/online_build.h"

#include <zlib.h>
#include <algorithm>
#include <cstring>
#include <functional>
#include <memory>

namespace naomicomp {

class BoardNetGame : public NetGame {
public:
    std::unique_ptr<Naomi> *naomi = nullptr;  // (the board: a reset puts a new one in its place)
    std::vector<int> *features = nullptr;     // each feature's value, AllFeatures()'s order
    std::function<void(const uint16_t players[2], bool drawing)> step;
    // (match replays: NetGame's WantStates and Confirmed, match_replay.h)
    std::function<bool()> wantStates;
    std::function<void(uint64_t at, const uint16_t players[2], bool hashed, uint32_t hash, const rollback::State *before)> confirmed;
    std::string id, name, set;

    uint64_t Frame() const override {
        return (*naomi)->frame;
    }
    void Keep(rollback::State &state) override {
        rollback::Keep(**naomi, state);
    }
    void PutBack(const rollback::State &state) override {
        rollback::PutBack(**naomi, state);
    }
    bool PutBackWhole(const std::vector<uint8_t> &state) override {
        return rollback::PutBack(**naomi, state);
    }
    void Step(const uint16_t players[2], bool drawing) override {
        step(players, drawing);
    }
    uint32_t StateHash() override {
        return rollback::Hash(**naomi);
    }
    size_t SoundHeld() const override {
        return (*naomi)->aica.audio.size();
    }
    void SoundCut(size_t samples) override {
        (*naomi)->aica.audio.resize(std::min(samples, (*naomi)->aica.audio.size()));
    }
    std::vector<uint8_t> BoardMemories() override {
        return rollback::BoardMemories(**naomi);
    }
    bool TakeBoardMemories(const std::vector<uint8_t> &memories) override {
        return rollback::TakeBoardMemories(**naomi, memories);
    }
    std::string GameId() const override {
        return id;
    }
    std::string GameName() const override {
        return name;
    }
    std::string SetName() const override {
        return set;
    }
    uint32_t BuildHash() const override {
        // (the game's id, the sources and the translation its program is made of, whatever release that is from
        // (tools/online_build.py), what its states hold, and the game's data: the cartridge's or the disc's, and the BIOS)
        uLong h = crc32(0, nullptr, 0);
        h = crc32(h, reinterpret_cast<const Bytef *>(id.data()), static_cast<uInt>(id.size()));
        for (int at = 0; at < 4; at++) {
            const auto byte = static_cast<Bytef>(mare::OnlineBuild() >> (8 * at));
            h = crc32(h, &byte, 1);
        }
        const Bytef states = static_cast<Bytef>(kStateVersion);
        h = crc32(h, &states, 1);
        for (const std::vector<uint8_t> *data : {&(*naomi)->cart.rom, &(*naomi)->bios}) {
            for (size_t at = 0; at < data->size(); at += 1u << 30) {
                h = crc32(h, data->data() + at, static_cast<uInt>(std::min<size_t>(data->size() - at, 1u << 30)));
            }
        }
        return static_cast<uint32_t>(h);
    }
    int Feature(const std::string &feature) const override {
        const size_t at = FeatureIndex(feature);
        return at < features->size() ? (*features)[at] : 0;
    }
    bool WantStates() override {
        return wantStates && wantStates();
    }
    void Confirmed(uint64_t at, const uint16_t players[2], bool hashed, uint32_t hash, const rollback::State *before) override {
        if (confirmed) {
            confirmed(at, players, hashed, hash, before);
        }
    }
    void SetFeatureForNow(const std::string &feature, int value) override {
        const size_t at = FeatureIndex(feature);
        if (at < features->size()) {
            (*features)[at] = value;
        }
    }
    bool CountsSets() const override {
        return ThisGame().matchResult && ThisGame().versus;
    }
    int MatchResult() override {
        return ThisGame().matchResult ? ThisGame().matchResult(**naomi) : -1;
    }
    bool Versus() override {
        return ThisGame().versus && ThisGame().versus(**naomi);
    }
};

} // namespace naomicomp
