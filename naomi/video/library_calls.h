// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The picture at the game's level, level 2 (docs/VIDEO.md): the graphics library's calls in the game's terms, above
// the board boundary level 1 takes (video/native_video.h). Sega's NL layer and its sprite library (the same SDK in
// MvC2 and CvS2, later builds in CvS2) draw everything the games show through a few entries:
//
//   - NL's sprite put (r4 a sprite record: texture slot, place, size, rotation, colour, mode), MvC2's fighters;
//   - NLSPRITE's quad put (four vertices the game worked out, or a prebuilt block and a place), text and the 2D HUD,
//     CvS2's fighters;
//   - NL's model draws (r4 a model in RAM; drawn with NL's current matrix, XMTRX), the stages and the HUD's bars;
//   - NL's texture loader (r4 a texture descriptor, r5 the texels) and slot reload (r4 a slot, r5 the texels), and the
//     slot palette select (r4 a slot, r5 a palette bank).
//
// Each is an SH-4 native call at the routine's entry that records the call and declines (the library's code runs as
// before), and one at the return address that closes the record: what it produced at level 1 is what came out
// between the two, the TA stream's words (the opaque list, by store queue), the vertex buffer in RAM it wrote by store
// queue (the other lists, handed to the TA by DMA at the frame's end), and video memory (textures). At the render the
// RAM output is found in the scene (where its buffer's DMA put it), so each call names the words of renderData it
// made: what a feature needs to treat a HUD element or a sprite as a whole.
//
// The routines are recognised by CRC-32 like level 1's (game.cfg video_sprite_put, video_quad_put, video_model_draw,
// video_texture_load, video_slot_load, video_slot_palette). Installed only when something uses the records (the
// widescreen feature, or the check), so with features off nothing is hooked.
//
// The check (NAOMICOMP_VIDEO_L2=1, or with NAOMICOMP_VIDEO_SHADOW=1): each call's output, copied at its return, must
// be the words level 1 has at the place the call was mapped to, for every call of every render; a texture call's video
// memory writes must be the descriptor's (address, bytes); the counts are printed at exit.
#pragma once

#include <array>
#include <cstdint>
#include <cstdio>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace naomicomp {

class SH4;

namespace video {

enum class CallKind : uint8_t { SpritePut, QuadPut, ModelDraw, TextureLoad, SlotLoad, SlotPalette, Count };
const char *CallName(CallKind kind);

struct LibraryCall {
    CallKind kind{};
    uint8_t entry = 0;   // which of the kind's routines (game.cfg's order: the model draws have several)
    uint32_t caller = 0; // the return address: where in the game's code it was called from
    uint32_t sp = 0;     // (the stack pointer at the call: its return is where it is back)
    // The arguments as passed: r4-r7, fr4-fr7 (bits), the first stack words
    std::array<uint32_t, 4> r{}, f{}, stack{};
    // The block r4 points at, as it was at the call (the sprite record, 64 bytes; the texture descriptor, 60 bytes; the
    // quad's vertices, 4 x 8 words): the call in the game's terms, read with the accessors below
    std::vector<uint32_t> record;
    // Model draws: NL's current matrix at the call (XMTRX, the back bank: NL keeps the current matrix there)
    std::array<float, 16> matrix{};

    // What it produced at level 1
    uint32_t opaqueFirst = 0, opaqueEnd = 0; // words of the scene the TA stream got (the opaque list)
    uint32_t ramFirst = ~0u, ramEnd = 0;     // the RAM it wrote by store queue (physical): the vertex buffers
    uint32_t vramFirst = ~0u, vramEnd = 0;   // video memory it wrote (textures: the copy routine, or DMA it queued)
    bool returned = false;
    bool wideCull = false; // (it ran with widescreen's rectangle: put back at its return)
    // In the frame (found at the render): where its RAM output is in renderData, and the list it is in (the first
    // polygon header's list type: 0 opaque, 2 translucent, 4 punch-through...; -1 none)
    uint32_t sceneFirst = 0, sceneEnd = 0;
    bool mapped = false;
    int list = -1;
    // (the check) its output words as at its return: the opaque ones, then the RAM ones
    std::vector<uint32_t> output;

    // --- the arguments in the game's terms ---
    float Float(size_t word) const;
    uint32_t Word(size_t word) const {
        return word < record.size() ? record[word] : 0;
    }
    // Sprite put (record): the texture slot (+0) and the mode (+48) and flags (+52); x and y as the record has them
    // (+4, +8). Quad put: the vertices' x, y (CvS2: r4 = four vertices of 8 words; MvC2: x, y on the stack)
    uint32_t Slot() const;
    // Texture load (descriptor): the video memory address (+28), its bytes (+20), width and height (+12, +16), TCW (+52)
    uint32_t TextureAddress() const { return Word(7); }
    uint32_t TextureBytes() const { return Word(5); }
};

class NativeVideo;

class LibraryCalls {
public:
    explicit LibraryCalls(NativeVideo &video)
        : m_video(video) {}
    ~LibraryCalls();
    // Recognises the routines (game.cfg's video_* level-2 keys) and puts the hooks on; false if none is known
    bool Install(SH4 &cpu, const std::map<std::string, std::string> &config);
    void Uninstall();
    bool installed = false;
    bool check = false;
    FILE *log = nullptr; // (NAOMICOMP_VIDEO_CALLS=file: every call of every render, a line each)

    // From level 1: a scene opened at `base` (calls from now on are its); a list buffer queued to the TA (its RAM, physical,
    // and where its words start in the scene); video memory written
    void SceneOpened(uint32_t base);
    void ListQueued(uint32_t base, uint32_t ram, uint32_t bytes, uint32_t sceneWord);
    void VideoMemoryWritten(uint32_t offset, uint32_t bytes);
    // At a render: the calls that made the scene at `base`, found in its words (and checked with `check`)
    void TakeFrame(uint32_t base, const std::vector<uint32_t> &renderData, uint64_t frame, std::vector<LibraryCall> &calls);
    // (a saved state loaded: the calls being recorded are dropped; the next scene starts clean)
    void Reset();

    // Widescreen's culling: NL tests each model against its screen rectangle (game.cfg's video_wide_cull: the address of
    // its four floats, width, height, left, top: 640, 480, 0, 0) and leaves out what lies past the board's edges, so a
    // stage's moving pieces vanished at the 4:3 edges of the wide picture. With `cullSide` set, the rectangle is the
    // wide picture's (`cullSide` more columns each side) while a model draw runs, and the board's again when it returns
    // (or at the next sprite or quad put, or the frame's end): the sprites, placed by the same rectangle, are not moved.
    uint32_t cullRect = 0;
    int cullSide = 0;
    void RestoreCull();

    // Counts (printed at exit with the check)
    uint64_t calls = 0, callsChecked = 0, callsDiffer = 0, wordsChecked = 0, unmapped = 0, unreturned = 0;
    uint64_t textureCalls = 0, texturesDiffer = 0, sceneWords = 0, sceneWordsFromCalls = 0, renders = 0;
    uint64_t byKind[static_cast<size_t>(CallKind::Count)] = {};

private:
    struct Hook {
        LibraryCalls *self;
        CallKind kind;
        uint8_t entry;
        uint32_t address;
    };
    struct Segment {
        uint32_t ram, bytes, word;
    };
    static bool Entry(SH4 &cpu, void *hook);
    static bool Return(SH4 &cpu, void *self);
    static void StoreQueue(void *self, uint32_t address);
    void Close(size_t open);
    void Report(const char *fmt, ...);

    NativeVideo &m_video;
    SH4 *m_cpu = nullptr;
    // (the board's rectangle while a model draw has the wide one; how many draws are open with it)
    uint32_t m_cullSaved[4] = {};
    int m_cullOpen = 0;
    std::vector<std::unique_ptr<Hook>> m_hooks;
    // The calls of each scene being built (by TA_ISP_BASE, as level 1's scenes), the list buffers queued for it
    std::map<uint32_t, std::vector<LibraryCall>> m_calls;
    std::map<uint32_t, std::vector<Segment>> m_segments;
    uint32_t m_base = 0;
    // Calls not yet returned (indexes into m_calls[m_open[i].base]); the return addresses hooked, with how many wait there
    struct Open {
        uint32_t base;
        size_t index;
    };
    std::vector<Open> m_open;
    std::map<uint32_t, unsigned> m_returns;
    unsigned m_reported = 0;
};

} // namespace video
} // namespace naomicomp
