// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The NAOMI 2's Elan: VideoLogic's geometry chip between the SH-4 and the two PowerVR2s, with 32 MB of its own.
//
// The game writes it 32-byte commands, through its window at 0x09000000 (store queues or channel-2 DMA). A command
// whose parameter control word has bit 27 set is the Elan's own (bits 8-11 say which: a projection, a model's matrix
// or a light, the model's global parameters, a list of vertices to transform and light, a model, a wait for a list's
// end, a link). Anything else is the TA's, passed on as it is. A link runs a list of commands in the Elan's RAM, or
// copies textures to video memory; a model runs its vertex lists in the Elan's RAM with its matrix.
//
// Area 2 (physical addresses):
//   0x085F6800-0x085F7CFF  both boards' system registers (written to both)
//   0x085F8000-0x085F9FFF  both PowerVR2s' registers
//   0x08800000-0x088000FF  the Elan's registers
//   0x09000000-            the command window (32 bytes, run when its last word is written)
//   0x0A000000-0x0BFFFFFF  the Elan's RAM
//
// How the commands are laid out (their sizes, the fields used) was read from Flycast's elan.cpp and elan_struct.h
// (GPL-2, reference only: no code taken) and checked against what Initial D writes.
#pragma once

#include "pvr.h"
#include "../runtime/page_track.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <deque>
#include <memory>
#include <vector>

namespace naomicomp {

class Archive;

class Elan {
public:
    static constexpr uint32_t kRamSize = 32u << 20;

    // What the Elan reaches on the board: the TA's polygon path, the list-end interrupts, video memory, main RAM
    struct Host {
        virtual ~Host() = default;
        // 32 bytes into the TA's polygon path
        virtual void ElanTaPacket(const uint32_t *packet) = 0;
        // Room for `count` packets one after another, to be written there in place of as many calls of ElanTaPacket; null: call it
        virtual uint32_t *ElanTaRoom(size_t count) {
            (void)count;
            return nullptr;
        }
        // Whether the TA's next 32 bytes are the second half of a 64-byte parameter (not a command of the Elan's)
        virtual bool ElanTaSecondHalf() const = 0;
        // The TA's open list (its type, as the first polygon after a list's end gave it), or -1 for none open
        virtual int ElanTaListType() const {
            return -1;
        }
        // A list's end interrupt (an ISTNRM bit), as the TA would raise it
        virtual void ElanListEnd(unsigned bit) = 0;
        // `length` bytes into video memory at `address` (a texture copy)
        virtual void ElanToVideo(uint32_t address, const uint8_t *data, uint32_t length) = 0;
        // Main RAM at a physical address (for a copy from it); null if not RAM
        virtual const uint8_t *ElanMainRam(uint32_t address, uint32_t length) = 0;
        // Channel 2's source address (a texture copy from main RAM starts there)
        virtual uint32_t ElanDmaSource() const = 0;
        // A vertex list to be made on the Elan's thread: its TA packets are the polygon header `header` (8 words) and then
        // 32-byte vertices only. True: the host has kept its place in the TA's stream, and takes its packets from
        // TakeLater when it gets there; false: they are made now and given to ElanTaPacket
        // `start`: the TA's place where the list's packets will go, if the host knows it (the Elan's thread steps
        // through them from there: TakeLater's Made)
        virtual bool ElanListLater(const uint32_t *header, Pvr::TaState &start) {
            (void)header;
            (void)start;
            return false;
        }
    };

    Elan();
    ~Elan();
    Elan(const Elan &) = delete;
    Elan &operator=(const Elan &) = delete;

    // Its RAM made and everything as at power on (a NAOMI 2's board only: others leave it empty)
    void Power();

    std::vector<uint8_t> ram;
    DirtyPages ramPages{kRamSize}; // (which of its pages were written: rollback's states, runtime/page_track.h)

    uint32_t ReadRegister(uint32_t offset) const;
    void WriteRegister(uint32_t offset, uint32_t value);
    // A word into the command window: its last word runs the 32 bytes
    void WindowWrite(Host &host, uint32_t offset, uint32_t value);

    // The vertex lists made on a thread of the Elan's own (the costly part: each vertex transformed and lit), while the
    // game goes on. Everything the game can see is still done at once, in the order it was given: the commands' effects
    // on the Elan, its status, the list ends' interrupts, the texture copies, and each list's place in the TA's stream
    // (the host's: ElanListLater). Only the lists' vertices come later, and the host takes them (TakeLater, in the order
    // they were given) before anything reads the TA's lists. Off: everything at once, as before
    void SetLater(bool on);
    // The next list's TA packets (8 words each), waited for; valid until the next call. With them the TA's place after
    // them stepped from `start` (Pvr::TaStep), and the list ends among them
    struct Made {
        const std::vector<uint32_t> *packets = nullptr;
        Pvr::TaState start, end;
        unsigned ends = 0;
    };
    Made TakeLater();
    // The lists not taken forgotten (a state loaded, the board reset)
    void DropLater();
    // A write to the Elan's RAM: a list given to the thread is read where it is (not copied), so a write to a page one of
    // those not yet made is in waits for them all first. Such a page's lists are copied from then on (a game rewriting
    // some of its lists each frame: Initial D's)
    void BeforeRamWrite(uint32_t offset) {
        if (const uint32_t page = (offset & (kRamSize - 1)) >> kPinShift; m_pinned[page]) [[unlikely]] {
            m_written[page] = 1; // (its lists are copied from now on, as before)
            UnpinAll();
        }
    }

    // What it has done (checks; NAOMICOMP_ELAN_STATS prints them at the end)
    struct Stats {
        uint64_t commands = 0, taPackets = 0, links = 0, textureCopies = 0, waits = 0, models = 0, vertexLists = 0, vertices = 0,
                 matrices = 0, lights = 0, projections = 0, materials = 0, unknown = 0, drawn = 0, clipped = 0, volumes = 0,
                 later = 0, waited = 0, waitedNs = 0, pinned = 0, pinWaits = 0, pinWaitNs = 0;
        // (the lists made on the Elan's thread: the ones its own makes, added as they are taken)
        void Add(const Stats &o) {
            drawn += o.drawn;
            clipped += o.clipped;
            volumes += o.volumes;
        }
    } stats;
    void PrintStats() const;

    void Serialize(Archive &ar);

    // What the vertex lists are drawn with: the instance's matrix (model to view), the projection, the model's global
    // parameters (its colours) and the model's own settings, as the last commands set them. Part of the save state
    struct Transform {
        float m[12] = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0}; // (tm00 tm01 tm02, tm10 ..., tm30 tm31 tm32)
        float nearPlane = 0.001f, farPlane = 100000.f;
        float fx = 579.411194f, tx = -320.f, fy = -579.411194f, ty = -240.f;
        bool haveMatrix = false;
        uint32_t select = 0;                       // (the global parameters' select word: which colours they give)
        uint32_t diffuse0 = 0, specular0 = 0;      // (ARGB)
        uint32_t modelTsp = 0;                     // (XORed into the lists' TSP words)
        bool cullReversed = false;
        bool openVolume = false;                   // (the model's volumes are open: culled as their lists say)
        bool shadowed = false;                     // (the model's polygons are shadowed: XORed into their shadow bit)
        uint32_t userClip = 0;                     // (the model's user tile clip, PCW bits 16-17: its lists drawn inside or
                                                   // outside the last user tile clip given, as the rear-view mirror is)
        float normal[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1}; // (the instance's matrix for normals: lm00 lm10 lm20, lm01 ...)
        float envU = 0, envV = 0;                  // (environment mapping's offsets)
        uint32_t gloss = 0;                        // (the global parameters' specular power)
        // The light model: which lights light the model (diffuse and specular, volume 0) and the ambient colours
        bool lightModel = false;
        uint32_t lightFlags = 0;                   // (bit 5 ambient base times the colour, 6 the same for the offset, 9 base over)
        uint16_t diffuseMask = 0, specularMask = 0;
        uint32_t ambientBase = 0xFFFFFFFFu, ambientOffset = 0;
        // The lights (up to 16), in view space
        struct Light {
            bool set = false, parallel = true;
            float colour[3] = {};
            float direction[3] = {}; // (towards the light)
            float position[3] = {};
            int routing = 0, diffuseMode = 0, specularMode = 0;
            bool distanceTimes = false;
            float distA = 1, distB = 0, angleA = 1, angleB = 0;
        } lights[16];
    } transform;

private:
    uint32_t m_control = 0;   // +0x10 (bit 2: the second PowerVR2 on)
    uint32_t m_tiler = 0x31;  // +0x30 (how the picture is split between the two boards)
    uint32_t m_status = 0;    // +0x74 (bit 0 a copy done, bit 1 a command done; written ones clear)
    uint32_t m_irqMask = 0;   // +0x78
    uint32_t m_window[8] = {};
    struct StripVertex {
        float a, b, w, u, v;
        uint32_t base, offset;
    };
    // A vertex list's vertices to light: where they are and their normals, in the view space lights are given in, and
    // their colours, which the lighting changes. By coordinate, for SIMD
    static constexpr uint32_t kLitAtOnce = 64;
    struct LitVertices {
        std::vector<float> p[3], n[3];
        std::vector<uint32_t> base, offset;
        void Resize(size_t count) {
            if (base.size() < count) { // (as ListVertices')
                for (int k = 0; k < 3; k++) {
                    p[k].resize(count);
                    n[k].resize(count);
                }
                base.resize(count);
                offset.resize(count);
            }
        }
    };
    // ... and the rest of them: in view space (StripVertex), and where they are on the screen
    struct ListVertices {
        std::vector<float> a, b, w, u, v, x, y, inv;
        std::vector<uint32_t> base, offset;
        void Resize(size_t count) {
            if (a.size() < count) { // (only ever more room: nothing in it is read before it is written)
                for (std::vector<float> *to : {&a, &b, &w, &u, &v, &x, &y, &inv}) {
                    to->resize(count);
                }
                base.resize(count);
                offset.resize(count);
            }
        }
        StripVertex At(size_t i) const {
            return {a[i], b[i], w[i], u[i], v[i], base[i], offset[i]};
        }
    };
    struct VolumeCorner {
        float a, b, w;
    };
    // What making a list works in (the game's thread has one, the Elan's thread another)
    struct Scratch {
        ListVertices made;             // (a vertex list's vertices, made again for each)
        std::vector<uint32_t> strip;   // (its strip: their numbers)
        LitVertices lit;
        std::vector<std::array<VolumeCorner, 3>> volumeTris, volumeFrontTris;
    } m_scratch;
    struct Later;
    std::unique_ptr<Later> m_later;
    std::shared_ptr<const Transform> m_given; // (the transform the last list given to the thread was made with)
    std::deque<std::shared_ptr<Transform>> m_transforms; // (those given, oldest first: made again when nothing else holds one)
    bool m_transformTouched = true;           // (a command that can change it has run since ListLater last looked)
    bool m_laterOn = false;
    int m_rounding = 0; // (the game's thread's rounding, read at each Run from outside: the lists made with it)
    // (of the Elan's RAM's 4 KB pages, how many lists given to the thread and not yet taken are in each: m_pinGeneration
    // names those counted, as UnpinAll lets them all go at once)
    static constexpr unsigned kPinShift = 12;
    std::vector<uint16_t> m_pinned = std::vector<uint16_t>(kRamSize >> kPinShift);
    std::vector<uint8_t> m_written = std::vector<uint8_t>(kRamSize >> kPinShift); // (pages the game writes while drawn from)
    uint32_t m_pinGeneration = 0;
    bool m_anyPinned = false;
    void Pin(uint32_t offset, uint32_t size, int by);
    void UnpinAll();

    // Runs `size` bytes of commands at `data` (the window's, or the Elan's RAM's through a link or a model)
    void Run(Host &host, const uint8_t *data, uint32_t size, int depth);
    const uint8_t *RamAt(uint32_t offset, uint32_t size) const;
    void Unknown(const char *what, uint32_t value);
    void SetLight(const uint8_t *data);
    // (these make a list from `t` alone, and write only to `s` and `st`: the Elan's thread runs them too)
    static void DrawVolume(Host &host, const Transform &t, Scratch &s, Stats &st, const uint8_t *list, uint32_t vertexSize, uint32_t count);
    static void Light(const Transform &t, LitVertices &vertices, uint32_t count);
    // A vertex list's polygon header for the TA (8 words)
    static void ListHeader(const Transform &t, const uint8_t *list, uint32_t *packet);
    // A vertex list (its 32-byte header at `list`, its vertices after) transformed and sent to the TA as one strip
    static void DrawList(Host &host, const Transform &t, Scratch &s, Stats &st, const uint8_t *list, uint32_t vertexSize, uint32_t count);
    // A vertex list given to the Elan's thread, if it can be (true), else made now
    bool ListLater(Host &host, const uint8_t *list, uint32_t vertexSize, uint32_t count);
};

} // namespace naomicomp
