// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
#include "native_video.h"

#include "frame_digest.h"
#include "ta_scene.h"
#include "../machine/sh4.h"
#include "../runtime/state.h"

#include <bit>
#include <zlib.h>

#include <cstdarg>
#include <cstdlib>
#include <cstring>

namespace naomicomp::video {

namespace {
    enum : uint32_t {
        kStartRender = 0x014,
        kParamBase = 0x020,
        kRegionBase = 0x02C,
        kIspBackgroundTag = 0x08C,
        kTaIspBase = 0x128,
        kGlobTileClip = 0x13C,
        kTaListInit = 0x144,
        kTaListCont = 0x160,
        kFpuParamCfg = 0x07C,
    };
    // Registers a render reads (the renderers, and what Kamui's render start sets): these must agree
    constexpr uint32_t kRenderRegisters[] = {
        0x020, 0x02C, 0x030, 0x044, 0x048, 0x04C, 0x050, 0x054, 0x060, 0x064, 0x068, 0x06C, 0x074, 0x078, 0x07C,
        0x080, 0x084, 0x088, 0x08C, 0x098, 0x0B0, 0x0B4, 0x0B8, 0x0BC, 0x0E4, 0x0F4, 0x108, 0x110, 0x114, 0x118,
        0x11C, 0x13C,
    };
    bool ParseHook(const std::string &value, uint32_t &address, uint32_t &bytes, uint32_t &crc) {
        unsigned long a = 0, n = 0, c = 0;
        if (sscanf(value.c_str(), "%lx:%lx:%lx", &a, &n, &c) != 3 || !n || n > 0x1000) {
            return false;
        }
        address = static_cast<uint32_t>(a);
        bytes = static_cast<uint32_t>(n);
        crc = static_cast<uint32_t>(c);
        return true;
    }
    bool InRam(uint32_t a, uint32_t bytes) {
        return SH4::IsRam(a) && (a & (SH4::kRamSize - 1)) + bytes <= SH4::kRamSize;
    }
} // namespace

NativeVideo::~NativeVideo() {
    if (shadow || getenv("NAOMICOMP_VIDEO_SHADOW") || getenv("NAOMICOMP_VIDEO_STATS")) {
        fprintf(stderr,
                "video shadow: %llu renders compared, %llu differ; %llu renders from the library's records, %llu from the model "
                "(no native frame) and %llu before the hooks went on; %llu video memory writes the records do not cover; video memory "
                "compared whole %llu times, %llu pages differing\n",
                static_cast<unsigned long long>(compared), static_cast<unsigned long long>(differed),
                static_cast<unsigned long long>(rendersNative), static_cast<unsigned long long>(rendersModel),
                static_cast<unsigned long long>(rendersBeforeHooks),
                static_cast<unsigned long long>(untracked), static_cast<unsigned long long>(vramChecks),
                static_cast<unsigned long long>(vramPagesDiffering));
    }
}

void NativeVideo::Report(const char *fmt, ...) {
    if (m_reported >= 20) {
        return;
    }
    m_reported++;
    va_list args;
    va_start(args, fmt);
    fprintf(stderr, "video shadow: ");
    vfprintf(stderr, fmt, args);
    fputc('\n', stderr);
    va_end(args);
}

bool NativeVideo::Install(SH4 &cpu, const Pvr &board) {
    if (installed || config.empty()) {
        return installed;
    }
    struct Want {
        const char *key;
        SH4::NativeCall fn;
        uint32_t address = 0;
    } wants[] = {
        {"video_register_write", RegisterWrite},
        {"video_copy", Copy},
        {"video_clear", Clear},
        {"video_dma_queue", DmaQueue},
    };
    const auto source = config.find("video_source");
    fromBoard = source != config.end() && source->second == "board";
    for (Want &w : wants) {
        if (fromBoard) {
            break; // (the frame is taken at the board: no routine to know)
        }
        const auto it = config.find(w.key);
        uint32_t bytes = 0, crc = 0;
        if (it == config.end() || !ParseHook(it->second, w.address, bytes, crc) || !InRam(w.address, bytes)) {
            return false;
        }
        const uint32_t got = static_cast<uint32_t>(crc32(0, cpu.ram + (w.address & (SH4::kRamSize - 1)), bytes));
        if (got != crc) {
            return false; // (not the game's code yet, or another version: the model draws)
        }
    }
    m_routines.clear();
    for (const Want &w : wants) {
        if (fromBoard) {
            break;
        }
        cpu.SetNativeCall(w.address, w.fn, this);
        uint32_t bytes = 0, crc = 0, address = 0;
        ParseHook(config.at(w.key), address, bytes, crc);
        m_routines.push_back({address, bytes, crc});
    }
    m_cpu = &cpu;
    SetBoard(board.regs, board.vram);
    // (the board as the C++ boot handed it over: the registers it set and video memory, all zero then)
    state.regs = board.regs;
    state.vram = board.vram;
    shadow = getenv("NAOMICOMP_VIDEO_SHADOW") != nullptr;
    // (the native frame draws: the shadow is at zero over both games' recipes, docs/VIDEO.md; NAOMICOMP_VIDEO_MODEL=1
    // keeps the model's lists as the renderers' input, and the shadow draws from the model while it compares)
    drawNative = !getenv("NAOMICOMP_VIDEO_MODEL") && !shadow;
    installed = true;
    wideRules = WideRules::Parse(config);
    if (const auto it = config.find("video_wide_cull"); it != config.end()) {
        libraryCalls.cullRect = static_cast<uint32_t>(strtoul(it->second.c_str(), nullptr, 0));
    }
    libraryCalls.cullSide = wideOptions.on ? kWideSide : 0;
    m_modelTests.clear();
    if (const auto it = config.find("video_wide_model_tests"); it != config.end()) {
        for (const char *p = it->second.c_str(); *p;) {
            char *end = nullptr;
            const unsigned long address = strtoul(p, &end, 0);
            if (end == p) {
                break;
            }
            m_modelTests.push_back(static_cast<uint32_t>(address));
            p = end;
        }
    }
    UseModelTests();
    if (getenv("NAOMICOMP_VIDEO_L2") || getenv("NAOMICOMP_VIDEO_CALLS") || wideOptions.on) {
        UseLibraryCalls(true);
    }
    return true;
}

void NativeVideo::SetWide(const WideOptions &options) {
    wideOptions = options;
    libraryCalls.cullSide = options.on ? kWideSide : 0;
    if (!options.on) {
        libraryCalls.RestoreCull();
    }
    UseModelTests();
    // (level 2 is on while widescreen is, or for the check)
    static const bool asked = getenv("NAOMICOMP_VIDEO_L2") || getenv("NAOMICOMP_VIDEO_CALLS");
    UseLibraryCalls(options.on || asked);
}

void NativeVideo::UseModelTests() {
    for (uint32_t address : m_modelTests) {
        if (wideOptions.on) {
            m_cpu->SetNativeCall(address, WideModelTest, nullptr);
        } else {
            m_cpu->ClearNativeCall(address);
        }
    }
}

void NativeVideo::UseLibraryCalls(bool on) {
    if (on == libraryCalls.installed || !installed) {
        return;
    }
    if (on) {
        libraryCalls.Install(*m_cpu, config);
    } else {
        libraryCalls.Uninstall();
        frameCalls.clear();
    }
}

bool NativeVideo::RoutinesIntact() const {
    for (const Routine &r : m_routines) {
        if (static_cast<uint32_t>(crc32(0, m_cpu->ram + (r.address & (SH4::kRamSize - 1)), r.bytes)) != r.crc) {
            return false;
        }
    }
    return true;
}

void NativeVideo::Reseed() {
    state.regs = *m_boardRegs;
    if (m_boardVram != &state.vram) {
        state.vram = *m_boardVram;
    }
    for (uint32_t &g : state.pageGen) {
        g++;
    }
    state.paletteGen++;
    m_scenes.clear();
    m_lent = kNoneLent;
    m_open = nullptr;
}

void NativeVideo::SetRegister(uint32_t offset, uint32_t value) {
    offset &= 0x1FFC;
    switch (offset) {
    case 0x000: case 0x004: case 0x10C: return; // (read-only)
    case kStartRender:
        // (the render takes the scene built at PARAM_BASE)
        if (m_sceneOpen) {
            const uint32_t base = state.regs[kParamBase >> 2] & 0x00F00000u;
            // (the scene before is let go by what reads it beside the game; this one swapped in, not copied: a NAOMI 2
            // scene is megabytes. The one lent before goes back by a swap too, nothing reading it now. Rendered again
            // with no list init between, it is there already)
            if (beforeScene) {
                beforeScene();
            }
            if (m_lent != base) {
                if (m_lent != kNoneLent) {
                    state.renderData.swap(m_scenes[m_lent]);
                }
                state.renderData.swap(m_scenes[base]);
                m_lent = base;
            }
            state.renders++;
            state.wide = {};
            if (static const char *dump = getenv("NAOMICOMP_SCENE_DUMP"); dump) {
                // (FILE:RENDER: that render's pieces (RENDER 0: the last render's), a line each: its words, list, first header's TSP and TCW, the
                // first vertex's depth and its box; for finding what tells a game's HUD from its world)
                static const unsigned long long want = strtoull(strchr(dump, ':') ? strchr(dump, ':') + 1 : "0", nullptr, 0);
                if (state.renders == want || want == 0) { // (0: every render, the file left with the last)
                    if (FILE *f = fopen(std::string(dump, strcspn(dump, ":")).c_str(), "w")) {
                        const std::vector<uint32_t> &w = state.renderData;
                        uint32_t header = 0;
                        for (const Piece &p : OutputPieces(w, 0, static_cast<uint32_t>(w.size()))) {
                            uint32_t depth = 0;
                            for (uint32_t at = p.first; at + 8 <= p.end; at += 8) {
                                const unsigned type = w[at] >> 29;
                                if (type == 4 || type == 5) {
                                    header = at;
                                } else if (type == 7) {
                                    depth = w[at + 3];
                                    break;
                                }
                            }
                            fprintf(f, "%u %u list %u pcw %08X tsp %08X tcw %08X z %g box %g %g %g %g\n", p.first, p.end, (w[header] >> 24) & 7, w[header],
                                    w[header + 2], w[header + 3], std::bit_cast<float>(depth), p.box.left, p.box.top, p.box.right, p.box.bottom);
                        }
                        fclose(f);
                    }
                }
            }
            if (libraryCalls.installed) {
                libraryCalls.TakeFrame(base, state.renderData, state.renders, frameCalls);
            } else {
                frameCalls.clear();
            }
            size_t solid = 0;
            if (wideOptions.on && wideRules.pieceDepth) {
                frameCalls = PieceCalls(state.renderData, wideRules, solid);
            }
            if (wideOptions.on) {
                const uint32_t target = state.regs[0x60 >> 2]; // (FB_W_SOF1; bit 24: into a texture)
                const bool wide = wideRules.WideScene(*m_cpu, frameCalls, solid) || (m_wideTexture && ShowsTexture(state.renderData, m_wideTexture));
                MakeWideView(frameCalls, state, wideRules, wide, wideOptions, state.wide, wideRules.Slide(*m_cpu));
                if (target & 0x01000000u) {
                    m_wideTexture = wide ? target : 0;
                }
            }
            m_rendered = true;
        }
        return;
    case kTaListInit:
        if (value & 0x80000000u) {
            if (!RoutinesIntact()) {
                m_sceneOpen = false;
                m_reseed = true;
                return;
            }
            if (m_reseed) {
                Reseed();
                m_reseed = false;
            }
            m_sceneBase = state.regs[kTaIspBase >> 2] & 0x00F00000u;
            if (m_lent == m_sceneBase) {
                m_lent = kNoneLent; // (its scene is made again from nothing: nothing to put back)
            }
            m_open = &m_scenes[m_sceneBase];
            m_open->clear();
            m_sceneOpen = true;
            if (libraryCalls.installed) {
                libraryCalls.SceneOpened(m_sceneBase);
            }
            m_listInitAnnounced = true;
        }
        return;
    case kTaListCont:
        if ((value & 0x80000000u) && m_sceneOpen) {
            ta::MarkPass(SceneAt(m_sceneBase), state.regs);
        }
        return;
    default:
        if (offset >= 0x1000) {
            state.paletteGen++;
        }
        state.regs[offset >> 2] = value;
        return;
    }
}

void NativeVideo::BoardListDma(uint32_t source, uint32_t bytes) {
    if (m_sceneOpen && libraryCalls.installed) {
        libraryCalls.ListQueued(m_sceneBase, (source & 0x1FFFFFFFu) | 0x80000000u, bytes, static_cast<uint32_t>(SceneAt(m_sceneBase).size()));
    }
}

void NativeVideo::TaFromCpu(const uint32_t *packet) {
    if (m_sceneOpen) {
        AppendPacket(SceneAt(m_sceneBase), packet);
    }
}

void NativeVideo::TaFromCpu(const uint32_t *packets, size_t count) {
    if (m_sceneOpen && count) {
        std::vector<uint32_t> &scene = SceneAt(m_sceneBase);
        scene.insert(scene.end(), packets, packets + 8 * count);
    }
}

// Bytes from `source` (main RAM, or video memory as the library sees it) into `target` as the library's routines
// put them there: video memory by either path, the TA's texture path, palette RAM and the other PVR registers. The
// TA's polygon path is not done here: those writes reach TaFromCpu as the CPU makes them.
void NativeVideo::WriteTarget(SH4 &cpu, uint32_t target, uint32_t source, uint32_t bytes, bool zero) {
    const uint32_t t = target & 0x1FFFFFFFu, s = source & 0x1FFFFFFFu;
    const unsigned area = t >> 26;
    auto sourceByte = [&](uint32_t i, bool &ok) -> uint8_t {
        if (zero) {
            return 0;
        }
        const uint32_t a = s + i;
        if (SH4::IsRam(a | 0x80000000u)) {
            return cpu.ram[a & (SH4::kRamSize - 1)];
        }
        if ((a >> 26) == 1) {
            const uint32_t o = a & 0xFFFFFF;
            return (a & 0x01000000u) ? state.vram[Pvr::Map32(o) + (o & 3)] : state.vram[o];
        }
        ok = false;
        return 0;
    };
    bool ok = true;
    bool videoMemory = area == 1;
    if (area == 4) {
        const uint32_t path = t & 0x03FFFFFFu;
        if (path < 0x00800000u || (path >= 0x02000000u && path < 0x02800000u)) {
            return; // (the polygon path: TaFromCpu)
        }
        if ((path & 0x01FFFFFFu) < 0x01000000u) {
            untracked++; // (the YUV converter)
            return;
        }
        videoMemory = true; // (the texture path)
    }
    if (videoMemory && libraryCalls.installed) {
        libraryCalls.VideoMemoryWritten(t & 0xFFFFFF, bytes);
    }
    if (videoMemory && boardMemory) {
        return; // (the bus writes it)
    }
    if (videoMemory) {
        // (video memory: the 32-bit path at 0x05000000, else the 64-bit one; the TA's texture path as the 64-bit one,
        // the mode Kamui leaves LMMODE in)
        const bool path32 = area == 1 && (t & 0x01000000u);
        for (uint32_t i = 0; i < bytes; i++) {
            const uint32_t o = (t + i) & 0xFFFFFF;
            const uint8_t b = sourceByte(i, ok);
            if (path32) {
                state.vram[Pvr::Map32(o) + (o & 3)] = b;
            } else {
                state.vram[o] = b;
            }
        }
        if (path32) {
            for (uint32_t i = 0; i < bytes; i += 4) {
                state.Touch32((t + i) & 0xFFFFFF);
            }
        } else {
            state.Touch(t & 0xFFFFFF, bytes);
        }
    } else if (area == 0 && t >= 0x005F8000u && t < 0x005FA000u) {
        for (uint32_t i = 0; i + 4 <= bytes; i += 4) {
            uint32_t v = 0;
            for (uint32_t k = 0; k < 4; k++) {
                v |= static_cast<uint32_t>(sourceByte(i + k, ok)) << (8 * k);
            }
            SetRegister(t + i - 0x005F8000u, v);
        }
    } else {
        return; // (main RAM, the TA's polygon path, the store queues: not video memory)
    }
    if (!ok) {
        untracked++;
    }
}

bool NativeVideo::RegisterWrite(SH4 &cpu, void *self) {
    static_cast<NativeVideo *>(self)->SetRegister(cpu.R[4], cpu.R[5]);
    return false; // (the library's own code goes on to write the register)
}

bool NativeVideo::Copy(SH4 &cpu, void *self) {
    const uint32_t bytes = cpu.R[6];
    if (bytes && bytes <= Pvr::kVramSize) {
        static_cast<NativeVideo *>(self)->WriteTarget(cpu, cpu.R[4], cpu.R[5], bytes, false);
    }
    return false;
}

bool NativeVideo::Clear(SH4 &cpu, void *self) {
    const uint32_t bytes = cpu.R[5];
    if (bytes && bytes <= Pvr::kVramSize) {
        static_cast<NativeVideo *>(self)->WriteTarget(cpu, cpu.R[4], 0, bytes, true);
    }
    return false;
}

// A channel-2 DMA request queued: +12 bytes, +16 source, +20 target (Kamui's request block, MvC2 0x0C2252A0 for the
// lists and 0x0C216DC0 for textures fill it)
bool NativeVideo::DmaQueue(SH4 &cpu, void *self) {
    NativeVideo &v = *static_cast<NativeVideo *>(self);
    const uint32_t request = cpu.R[4];
    if (!InRam(request, 32)) {
        v.untracked++;
        return false;
    }
    const uint32_t bytes = cpu.Read32(request + 12), source = cpu.Read32(request + 16), target = cpu.Read32(request + 20);
    const uint32_t t = target & 0x1FFFFFFFu;
    if ((t >> 26) == 4 && ((t & 0x03FFFFFFu) < 0x00800000u || ((t & 0x03FFFFFFu) >= 0x02000000u && (t & 0x03FFFFFFu) < 0x02800000u))) {
        // (a list to the TA: its parameters as they are in RAM now, which is what the transfer will read: the library
        // queues a frame's lists at its end and does not touch them again before the render; the shadow checks it)
        const uint32_t s = (source & 0x1FFFFFFFu) | 0x80000000u;
        if (!InRam(s, bytes) || (bytes & 31)) {
            v.untracked++;
            return false;
        }
        if (v.m_sceneOpen) {
            const uint32_t *words = reinterpret_cast<const uint32_t *>(cpu.ram + (s & (SH4::kRamSize - 1)));
            std::vector<uint32_t> &scene = v.SceneAt(v.m_sceneBase);
            if (v.libraryCalls.installed) {
                v.libraryCalls.ListQueued(v.m_sceneBase, s, bytes, static_cast<uint32_t>(scene.size()));
            }
            scene.insert(scene.end(), words, words + bytes / 4);
        }
        return false;
    }
    v.WriteTarget(cpu, target, source, bytes, false);
    return false;
}

std::vector<uint32_t> &NativeVideo::SceneLent(uint32_t base) {
    if (m_lent == base) {
        m_scenes[base] = state.renderData;
        m_lent = kNoneLent;
    }
    std::vector<uint32_t> &scene = m_scenes[base];
    if (base == m_sceneBase) {
        m_open = &scene; // (std::map's values stay where they are)
    }
    return scene;
}

bool NativeVideo::TakeFrame() {
    if (!installed) {
        rendersBeforeHooks++;
        return false;
    }
    const bool taken = m_rendered;
    m_rendered = false;
    if (!taken) {
        m_reseed = true;
    }
    (taken ? rendersNative : rendersModel)++;
    return taken;
}

void NativeVideo::Compare(Pvr &model, uint64_t frame) {
    compared++;
    bool same = true;
    // The scene: its triangles, their state and vertices, and their textures' contents (frame_digest.h)
    ta::Scene modelScene(model), nativeScene(state);
    modelScene.Parse(model.renderData);
    nativeScene.Parse(state.renderData);
    const FrameDigest m = DigestScene(modelScene), n = DigestScene(nativeScene);
    // (and the parameters word for word: the digest leaves out the modifier volumes, which are not drawn yet)
    if (m == n && model.renderData != state.renderData) {
        same = false;
        Report("frame %llu: the same scene but its parameter words differ (%zu / %zu)", static_cast<unsigned long long>(frame),
               model.renderData.size(), state.renderData.size());
    }
    if (!(m == n)) {
        same = false;
        size_t at = 0;
        while (at < model.renderData.size() && at < state.renderData.size() && model.renderData[at] == state.renderData[at]) {
            at++;
        }
        Report("frame %llu: scene differs (triangles model %u/%u/%u/%u/%u, native %u/%u/%u/%u/%u; parameter words %zu / %zu, "
               "first different at word %zu)",
               static_cast<unsigned long long>(frame), m.triangles[0], m.triangles[1], m.triangles[2], m.triangles[3], m.triangles[4],
               n.triangles[0], n.triangles[1], n.triangles[2], n.triangles[3], n.triangles[4], model.renderData.size(),
               state.renderData.size(), at);
    }
    // Palette RAM and the registers a render reads, the fog table among them
    for (uint32_t o = 0x1000; o < 0x2000; o += 4) {
        if (model.regs[o >> 2] != state.regs[o >> 2]) {
            same = false;
            Report("frame %llu: palette %u: model %08X, native %08X", static_cast<unsigned long long>(frame), (o - 0x1000) / 4,
                   model.regs[o >> 2], state.regs[o >> 2]);
            break;
        }
    }
    auto reg = [&](uint32_t o) {
        if (model.regs[o >> 2] != state.regs[o >> 2]) {
            same = false;
            Report("frame %llu: register %03X: model %08X, native %08X", static_cast<unsigned long long>(frame), o, model.regs[o >> 2],
                   state.regs[o >> 2]);
        }
    };
    for (uint32_t o : kRenderRegisters) {
        reg(o);
    }
    for (uint32_t o = 0x200; o < 0x400; o += 4) {
        reg(o);
    }
    // The background plane (the polygon ISP_BACKGND_T points at, in video memory) and the region array
    const uint32_t tag = model.regs[kIspBackgroundTag >> 2];
    const uint32_t bgAt = ta::BackgroundAt(model.regs[kParamBase >> 2], tag);
    for (uint32_t i = 0; i < 16; i++) {
        if (model.Read32(bgAt + 4 * i) != state.Read32(bgAt + 4 * i)) {
            same = false;
            Report("frame %llu: background plane word %u (at %06X): model %08X, native %08X", static_cast<unsigned long long>(frame), i,
                   bgAt + 4 * i, model.Read32(bgAt + 4 * i), state.Read32(bgAt + 4 * i));
            break;
        }
    }
    const uint32_t tiles = model.regs[kGlobTileClip >> 2];
    const uint32_t regionWords = ((tiles & 0x3F) + 1) * (((tiles >> 16) & 0xF) + 1) * 6;
    const uint32_t regionBase = model.regs[kRegionBase >> 2] & 0x00FFFFFCu;
    for (uint32_t i = 0; i < regionWords; i++) {
        if (model.Read32(regionBase + 4 * i) != state.Read32(regionBase + 4 * i)) {
            same = false;
            Report("frame %llu: region array word %u: model %08X, native %08X", static_cast<unsigned long long>(frame), i,
                   model.Read32(regionBase + 4 * i), state.Read32(regionBase + 4 * i));
            break;
        }
    }
    // (now and then all of video memory, beyond what this frame reads: where it differs, a later frame could)
    if (compared % 256 == 1) {
        vramChecks++;
        for (uint32_t page = 0; page < Pvr::kVramSize; page += 0x1000) {
            if (std::memcmp(&model.vram[page], &state.vram[page], 0x1000) != 0) {
                vramPagesDiffering++;
                Report("frame %llu: video memory differs in the page at %06X (not read by this frame)", static_cast<unsigned long long>(frame), page);
            }
        }
    }
    if (!same) {
        differed++;
    }
}

void NativeVideo::Serialize(Archive &ar) {
    ar.Mark(0x4E564944); // "NVID"
    uint8_t on = installed;
    ar.Pod(on);
    if (!on) {
        return;
    }
    ar.Vec(state.vram);
    ar.Pod(state.regs);
    ar.Vec(state.renderData);
    uint64_t count = m_scenes.size();
    ar.Pod(count);
    if (ar.Saving()) {
        for (auto &[base, words] : m_scenes) {
            uint32_t b = base;
            ar.Pod(b);
            // (the scene lent to the render is saved from where it is, as if put back: no copy of it)
            ar.Vec(base == m_lent ? state.renderData : words);
        }
    } else {
        m_scenes.clear();
        m_lent = kNoneLent;
        m_open = nullptr;
        for (uint64_t i = 0; i < count && ar.Ok(); i++) {
            uint32_t b = 0;
            ar.Pod(b);
            ar.Vec(m_scenes[b]);
        }
        // (the calls being recorded are dropped: level 2 starts again at the next scene)
        libraryCalls.Reset();
        // (whatever a renderer cached from video memory is stale now; as Pvr::Serialize, not after a paged rollback state)
        if (!ar.Paging()) {
            for (uint32_t &g : state.pageGen) {
                g++;
            }
        }
        state.paletteGen++;
    }
    ar.Pod(m_sceneBase);
    ar.Pod(m_sceneOpen);
    ar.Pod(m_rendered);
    ar.Pod(m_reseed);
    ar.Pod(m_listInitAnnounced);
}

} // namespace naomicomp::video
