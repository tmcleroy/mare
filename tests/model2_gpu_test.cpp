// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "../boards/model2/video.h"
#include "../boards/model2/romset.h"
#include "../frontend/gpu_picture.h"
#include <algorithm>
#include <cstdio>
namespace mare::model2 {
struct SharpFixture {
    static bool BrightnessB(const Video &v) {
        // Black, the first nonblack level, two midtones and saturation.
        return v.m_gamma[64] == 0 && v.m_gamma[65] == 16 && v.m_gamma[128] == 117 && v.m_gamma[192] == 219 && v.m_gamma[224] == 255;
    }
    static void Scene(Video &v) {
        v.xOffset = v.yOffset = 0;
        unsigned seed = 17;
        auto next = [&]() {
            seed = seed * 1664525 + 1013904223;
            return seed;
        };
        for (auto &p : v.palette) {
            p = next() >> 16;
        }
        for (auto &p : v.translation) {
            p = next() >> 24;
        }
        for (auto &p : v.luma) {
            p = next() >> 24;
        }
        for (auto &sheet : v.textures) {
            for (auto &p : sheet) {
                p = next();
            }
        }
        for (unsigned i = 0; i < 5; ++i) {
            Video::Polygon p{};
            p.count = 4;
            p.next = -1;
            p.depth = i;
            p.viewport[2] = 495;
            p.viewport[3] = 384;
            p.center[1] = 384;
            p.header[0] = std::vector<unsigned>{0xe300, 0x6000, 0x4100, 0x4200, 0}[i];
            p.header[2] = i & 1 ? 0x8000 : 0;
            p.header[3] = i << 6;
            p.luma = 50;
            float x = i * 92.f;
            p.points[0] = {x, -20, 1, 0, 0};
            p.points[1] = {x + 120, -30, 1, 2048, 0};
            p.points[2] = {x + 112, -350, 1, 2048, 2048};
            p.points[3] = {x + 5, -345, 1, 0, 2048};
            v.m_polygons.push_back(p);
        }
    }
};
} // namespace mare::model2
int main() {
    using namespace mare;
    using namespace mare::model2;
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        return 2;
    }
    auto v = std::make_unique<Video>();
    Roms roms{};
    roms.polygons.resize(1);
    roms.textures.resize(1);
    v->Attach(roms);
    if (!SharpFixture::BrightnessB(*v)) {
        return 8;
    }
    SharpFixture::Scene(*v);
    GpuPicture gpu(Video::kWidth, Video::kHeight);
    if (!gpu.Init(nullptr) || !gpu.CanDrawModel2()) {
        return 3;
    }
    std::vector<uint32_t> native(Video::kWidth * Video::kHeight);
    for (int scale : {2, 3, 4}) {
        v->SetSharp(scale);
        v->Draw(native.data(), 0);
        auto ref = v->SharpPicture(), original = native;
        if (ref.size() != native.size() * scale * scale || std::count(ref.begin(), ref.end(), ref.front()) > int(ref.size() / 2)) {
            return 4;
        }
        v->SetSharp(scale, true);
        v->Draw(native.data(), 0);
        if (native != original || !v->CardList() || !gpu.DrawModel2(*v->CardList())) {
            return 5;
        }
        auto out = std::vector<uint32_t>(ref.size());
        gpu.ReadSharpCheck(out.data());
        unsigned errors = 0;
        for (size_t i = 0; i < out.size(); ++i) {
            if (out[i] != ref[i]) {
                if (errors++ < 3) {
                    fprintf(stderr, "%zu expected %08x got %08x\n", i, ref[i], out[i]);
                }
            }
        }
        printf("%dx %u differences in %zu pixels\n", scale, errors, out.size());
        if (errors) {
            return 6;
        }
        v->testMode = true;
        v->Draw(native.data(), 0);
        if (v->CardList()) {
            return 7;
        }
        v->testMode = false;
    }
    gpu.Shutdown();
    SDL_Quit();
}
