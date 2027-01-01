// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#pragma once
// Offscreen only. Compare two independently advancing machines, including
// their held geometry and the board's own picture. Only this test downloads
// the enlarged display texture.
#include "../frontend/gpu_picture.h"
#include <algorithm>
#include <memory>
namespace mare::model2 {
class PictureCheck {
    GpuPicture gpu{Machine::kWidth, Machine::kHeight};
    std::unique_ptr<Machine> card;
    std::vector<uint32_t> shown;
    std::vector<uint8_t> cpuState, gpuState;
    uint64_t frames = 0, pixels = 0, changed = 0, errors = 0, fallback = 0;
    size_t worst = 0;
    // Chip::Serialize writes the DSP's host pointer and restores the
    // machine's own address on load. Check it before normalizing it.
    size_t ramAt = 0;
    bool Normalize(Machine &machine, std::vector<uint8_t> &bytes) const {
        auto ram = machine.soundRam.data();
        if (ramAt + sizeof ram > bytes.size() || memcmp(bytes.data() + ramAt, &ram, sizeof ram)) {
            return false;
        }
        memset(bytes.data() + ramAt, 0, sizeof ram);
        return true;
    }
    static void Save(Machine &machine, std::vector<uint8_t> &bytes) {
        bytes.clear();
        Archive output(bytes, true);
        machine.Serialize(output);
        machine.SerializeHeld(output);
    }

public:
    bool Start(const std::shared_ptr<Roms> &roms, int scale, Machine &initial) {
        if (scale < 1 || scale > 4 || !SDL_Init(SDL_INIT_VIDEO) || !gpu.Init(nullptr) || (scale > 1 && !gpu.CanDrawModel2())) {
            return false;
        }
        card = std::make_unique<Machine>(roms);
        // Give both machines a byte-identical power-on archive, including
        // padding in PODs. From this point on only inputs are shared.
        Save(initial, cpuState);
        auto ram = initial.soundRam.data();
        auto begin = reinterpret_cast<const uint8_t *>(&ram);
        ramAt = std::search(cpuState.begin(), cpuState.end(), begin, begin + sizeof ram) - cpuState.begin();
        Archive in(cpuState, false);
        card->Serialize(in);
        card->SerializeHeld(in);
        if (!in.Ok() || !in.AtEnd()) {
            return false;
        }
        card->video.SetSharp(scale, scale > 1);
        return true;
    }
    bool Frame(Machine &cpu, Machine::Inputs inputs, uint64_t frame, bool compare) {
        card->inputs = inputs;
        card->draw = cpu.draw;
        card->atOnce = cpu.atOnce;
        card->soundOut.clear();
        card->RunFrame();
        if (!compare) {
            return true;
        }
        Save(cpu, cpuState);
        Save(*card, gpuState);
        if (!Normalize(cpu, cpuState) || !Normalize(*card, gpuState)) {
            fprintf(stderr, "invalid DSP RAM link\n");
            return false;
        }
        if (cpuState != gpuState || cpu.picture != card->picture || cpu.soundOut != card->soundOut) {
            const auto diff = std::mismatch(cpuState.begin(), cpuState.end(), gpuState.begin(), gpuState.end());
            if (diff.first != cpuState.end() && diff.second != gpuState.end()) {
                fprintf(stderr, "state byte %zu CPU %u GPU %u\n", size_t(diff.first - cpuState.begin()), *diff.first, *diff.second);
            }
            fprintf(stderr, "frame %llu: state %d, picture %d, sound %d differ\n", (unsigned long long)frame, cpuState != gpuState,
                    cpu.picture != card->picture, cpu.soundOut != card->soundOut);
            return false;
        }
        const auto &large = cpu.video.SharpPicture();
        const auto &reference = large.empty() ? cpu.picture : large;
        shown.resize(reference.size());
        int scale = 1;
        if (const auto *list = card->video.CardList()) {
            scale = list->scale;
            if (large.size() != size_t(Machine::kWidth * Machine::kHeight * scale * scale) || !gpu.DrawModel2(*list)) {
                return false;
            }
            gpu.ReadSharpCheck(shown.data());
        } else {
            if (!large.empty()) {
                return false;
            }
            fallback += cpu.video.Sharp() > 1;
            gpu.Render(card->picture.data());
            gpu.ReadScreen(shown.data());
        }
        const int width = Machine::kWidth * scale;
        size_t delta = 0;
        for (size_t i = 0; i < reference.size(); ++i) {
            if (shown[i] == reference[i]) {
                continue;
            }
            if (!delta) {
                printf("frame %llu first (%zu,%zu) CPU %08x GPU %08x ", (unsigned long long)frame, i % width, i / width, reference[i], shown[i]);
            }
            delta++;
        }
        if (delta) {
            printf("different %zu\n", delta);
        }
        if (delta > worst) {
            worst = delta;
            if (!WritePng("worst-cpu.png", reference.data(), width, Machine::kHeight * scale) ||
                !WritePng("worst-gpu.png", shown.data(), width, Machine::kHeight * scale)) {
                return false;
            }
        }
        frames++;
        pixels += shown.size();
        changed += delta != 0;
        errors += delta;
        if (frames % 300 == 0) {
            printf("checked %llu frames, %llu different pixels\n", (unsigned long long)frames, (unsigned long long)errors);
        }
        return true;
    }
    bool Report() const {
        printf("compared %llu frames and states, %llu native fallbacks, %llu changed frames, %llu different of %llu pixels, worst %zu\n",
               (unsigned long long)frames, (unsigned long long)fallback, (unsigned long long)changed, (unsigned long long)errors, (unsigned long long)pixels,
               worst);
        return frames && !errors;
    }
};
} // namespace mare::model2
