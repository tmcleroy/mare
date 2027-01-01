// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The picture at the game's level, level 1 (docs/VIDEO.md): each frame as the games' graphics library (Kamui2, the
// same build in MvC2 and CvS2) hands it to the board, taken at the library's own routines instead of from the
// PowerVR2 model:
//
//   - Kamui's register write (r4 offset, r5 value): every PVR register the library sets goes through it: the TA list
//     init that opens a scene, the render start's state (PARAM_BASE, REGION_BASE, the frame buffer and clips, the
//     background plane's tag and depth), palette RAM when it writes it a word at a time, the fog table, the flip
//     (FB_R_SOF1/2) and STARTRENDER itself;
//   - the library's copy and clear routines, where they write video memory (texels by the CPU, the region array and
//     background plane, Kamui clearing video memory at start-up) or palette RAM (the dirty banks, 64 bytes each);
//   - its DMA queue: every channel-2 transfer, to the TA (the four RAM vertex-list buffers and the opaque list's end at
//     frame end) or to texture memory (texture loads), taken at the queue from its request (source, bytes, target);
//   - the opaque list, which the game's model code streams to the TA by store queue during the frame: the CPU's writes
//     to the TA's polygon path, 32 bytes at a time (NativeVideo::TaFromCpu).
//
// From those the frame is assembled as the renderers read it (video memory, the register file the library wrote, and
// the scene's parameters in the order the TA took them), without the TA or register model. Each routine is recognised
// by a CRC-32 of its bytes listed in game.cfg (video_* keys); with any one unknown, nothing is taken and the model is
// used as before.
//
// NAOMICOMP_VIDEO_SHADOW=1 builds both every render and compares them (the scene digest, palette, the render
// registers, the background plane and the region array), printing the first differences and the counts at exit.
#pragma once

#include "library_calls.h"
#include "wide.h"
#include "../machine/pvr.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace naomicomp {

class Archive;
class SH4;

namespace video {

class NativeVideo {
public:
    // (called before the scene in state.renderData is replaced: whatever reads it beside the game is done with it)
    std::function<void()> beforeScene;
    // The game's routines (game.cfg's video_* values, "address:bytes:crc32"), set before Install
    std::map<std::string, std::string> config;
    // Recognises the routines in RAM and puts the hooks on them (the board's PVR registers and video memory are the
    // starting point: the state the C++ boot hands over). False (and inactive) if any routine is not the version known
    bool Install(SH4 &cpu, const Pvr &board);
    bool installed = false;
    // game.cfg's `video_source = board`: a game whose graphics library has no such routines to take the frame at (Guilty
    // Gear XX's writes the PVR's registers in line, from a thousand places, and starts its DMAs itself). The same
    // frame is then taken where the library's work reaches the board: every PVR register write (BoardRegister), the
    // TA's polygon path from the store queues and from channel-2 DMA alike (TaFromCpu), and video memory as the bus
    // writes it. Nothing is recognised by its bytes, and no routine is hooked
    bool fromBoard = false;
    void BoardRegister(uint32_t offset, uint32_t value) {
        SetRegister(offset, value);
    }
    // (with the frame taken at the board) a channel-2 DMA about to bring a list from RAM to the TA: where in the scene
    // its words will be, for level 2 to find its calls' RAM output there (as a library's DMA queue routine tells it)
    void BoardListDma(uint32_t source, uint32_t bytes);
    // Whether the next render is drawn from the native frame (once installed; NAOMICOMP_VIDEO_MODEL=1 keeps the model)
    bool drawNative = false;
    bool shadow = false;
    // Video memory here is the board's (the native board in place of the model, machine/naomi.cpp: the bus writes it):
    // the records' own copies into video memory are then left out (the same bytes, written by the bus as the library's
    // code stores them or its DMA moves them)
    bool boardMemory = false;
    // Where the board's registers and video memory are (the model's, or the native board's): what a render the records
    // did not give is followed by, at the next scene
    void SetBoard(const std::array<uint32_t, 0x2000 / 4> &regs, const std::vector<uint8_t> &vram) {
        m_boardRegs = &regs;
        m_boardVram = &vram;
    }
    // A TA list init on the board: whether the records opened a scene for it (Kamui's register write announced it,
    // with the library's routines intact); clears it
    bool TakeListInit() {
        const bool announced = m_listInitAnnounced;
        m_listInitAnnounced = false;
        return announced;
    }

    // The frame as the library handed it over: video memory, the register file Kamui wrote, and at a render the
    // scene's parameters (renderData). A container only: its TA and register model are not used.
    Pvr state;

    // The CPU's writes to the TA's polygon path (store queue), a 32-byte packet at a time
    void TaFromCpu(const uint32_t *packet);
    // (`count` packets one after another, as TaFromCpu on each)
    void TaFromCpu(const uint32_t *packets, size_t count);

    // A STARTRENDER on the board: whether the library's records gave this render's frame (state.renderData and the
    // registers then are it); false: the model's frame is used for this render (counted)
    bool TakeFrame();
    // NAOMICOMP_VIDEO_SHADOW: the native frame against the model's, for the render just started
    void Compare(Pvr &model, uint64_t frame);

    void Serialize(Archive &ar);
    ~NativeVideo();

    // Level 2 (video/library_calls.h): the library's calls in the game's terms, put on while something uses them (a
    // feature, or the check: NAOMICOMP_VIDEO_L2); the calls that made the render just taken, found in its words
    LibraryCalls libraryCalls{*this};
    void UseLibraryCalls(bool on);
    std::vector<LibraryCall> frameCalls;
    // Widescreen (video/wide.h): what the player chose (set before each frame) and the game's rules (game.cfg). Each
    // render the records give is then given its wide view (Pvr::wide) from its calls; the board's otherwise
    WideOptions wideOptions;
    WideRules wideRules;
    // Sets the options and puts level 2 on or off for them (nothing changes in the game's code)
    void SetWide(const WideOptions &options);
    // (for level 2: the scene being built, its words so far)
    bool SceneIsOpen() const {
        return m_sceneOpen;
    }
    const std::vector<uint32_t> *OpenScene() const {
        if (m_sceneOpen && m_lent == m_sceneBase) {
            return &state.renderData; // (rendered, and kept there until wanted again)
        }
        const auto it = m_scenes.find(m_sceneBase);
        return m_sceneOpen && it != m_scenes.end() ? &it->second : nullptr;
    }
    size_t OpenSceneWords() const {
        const std::vector<uint32_t> *scene = OpenScene();
        return scene ? scene->size() : 0;
    }

    // Counts (printed at exit with the shadow)
    uint64_t rendersNative = 0, rendersModel = 0, rendersBeforeHooks = 0, compared = 0, differed = 0;
    uint64_t vramChecks = 0, vramPagesDiffering = 0; // (the shadow's whole-video-memory comparisons, every 256 renders)
    uint64_t untracked = 0; // video memory written in a way the records do not cover (YUV path, unknown targets)

private:
    static bool RegisterWrite(SH4 &cpu, void *self);
    static bool Copy(SH4 &cpu, void *self);
    static bool Clear(SH4 &cpu, void *self);
    static bool DmaQueue(SH4 &cpu, void *self);
    void WriteTarget(SH4 &cpu, uint32_t target, uint32_t source, uint32_t bytes, bool zero);
    void SetRegister(uint32_t offset, uint32_t value);
    // The routines as recognised at install, checked again at each TA list init: code that is no longer the
    // library's (the BIOS's menus after the test switch reload RAM) gives no native frames until it is again
    struct Routine {
        uint32_t address, bytes, crc;
    };
    std::vector<Routine> m_routines;
    std::vector<uint32_t> m_modelTests; // (video_wide_model_tests: video/wide.h, WideModelTest)
    uint32_t m_wideTexture = 0;         // (the last render into a texture, when it was a wide scene's: wide.h, ShowsTexture)
    void UseModelTests();               // (hooked while widescreen is on)
    bool RoutinesIntact() const;
    SH4 *m_cpu = nullptr;
    const std::array<uint32_t, 0x2000 / 4> *m_boardRegs = nullptr;
    const std::vector<uint8_t> *m_boardVram = nullptr;
    bool m_listInitAnnounced = false;
    // A render was drawn from the model (something drew outside the records): at the next scene the native frame
    // starts again from the board's video memory and registers
    bool m_reseed = false;
    void Reseed();
    void Report(const char *fmt, ...);

    // The scenes being built, by TA_ISP_BASE (a scene is built in one place while the last one is drawn from another),
    // each the TA's parameters in arrival order
    std::map<uint32_t, std::vector<uint32_t>> m_scenes;
    uint32_t m_sceneBase = 0;
    bool m_sceneOpen = false; // (a TA list init seen since install: before that a scene's start was missed)
    bool m_rendered = false;  // (the render just started was taken natively)
    // (the scene at this base is in state.renderData, not m_scenes: swapped there at its render, and put back if it is
    // wanted again before its next list init; kNoneLent none)
    static constexpr uint32_t kNoneLent = UINT32_MAX;
    uint32_t m_lent = kNoneLent;
    std::vector<uint32_t> *m_open = nullptr; // (m_scenes[m_sceneBase], kept from its list init: a packet at a time)
    std::vector<uint32_t> &SceneAt(uint32_t base) {
        if (base == m_sceneBase && m_open && m_lent != base) [[likely]] {
            return *m_open;
        }
        return SceneLent(base);
    }
    std::vector<uint32_t> &SceneLent(uint32_t base);
    unsigned m_reported = 0;
};

} // namespace video
} // namespace naomicomp
