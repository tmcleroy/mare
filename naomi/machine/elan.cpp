// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The NAOMI 2's Elan (machine/elan.h)
#include "elan.h"
#include "pvr.h"

#include "../runtime/state.h"

#include <algorithm>
#include <bit>
#include <array>
#include <atomic>
#include <cfenv>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <mutex>
#include <thread>

namespace naomicomp {

namespace {
constexpr float kIdentity[12] = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};
constexpr float kIdentityNormal[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    // The Elan's commands (the parameter control word's bits 8-11, with bit 27 set) and their sizes in bytes
    enum Command : unsigned {
        kNull = 0x0,
        kProjection = 0x3,
        kMatrixOrLight = 0x4, // (an instance's matrix, 160 bytes; else a light or the light model, 32)
        kMaterial = 0x5,      // (the model's global parameters: colours, textures, 64)
        kVertexList = 0x7,    // (a header of 32 and its vertices)
        kModel = 0x8,         // (a model: its vertex lists' place in the Elan's RAM and their length)
        kWait = 0xE,          // (wait for a list's end: the TA's interrupt raised)
        kLink = 0xF,          // (run commands in the Elan's RAM, or copy textures to video memory)
    };
    constexpr uint32_t kElanBit = 1u << 27;

    uint32_t Word(const uint8_t *p, unsigned index) {
        uint32_t v;
        std::memcpy(&v, p + 4 * index, 4);
        return v;
    }

    float Float(const uint8_t *p, unsigned byteOffset) {
        float v;
        std::memcpy(&v, p + byteOffset, 4);
        return v;
    }

    // A vertex list's vertex size (its header's word 6, the vertex type); 0: not one known
    uint32_t VertexSize(uint32_t type) {
        switch (type) {
        case 0x002: return 16;  // position
        case 0x00A: return 24;  // position, texture coordinates
        case 0x00E: return 40;  // position, normal, texture coordinates
        case 0x042: return 24;  // position, colours
        case 0x04A: return 32;  // position, texture coordinates, colours
        case 0x10A: return 40;  // position, texture coordinates, bump map
        default: return 0;
        }
    }
} // namespace

void Elan::Power() {
    UnpinAll();
    ram.assign(kRamSize, 0);
    ramPages.MarkAll();
    m_control = m_status = m_irqMask = 0;
    m_tiler = 0x31;
    std::memset(m_window, 0, sizeof m_window);
    stats = {};
    transform = {};
    m_transformTouched = true;
}

uint32_t Elan::ReadRegister(uint32_t offset) const {
    switch (offset & 0xFF) {
    case 0x00: return 0xE1AD0000u; // (the chip's ID)
    case 0x04: return 0x10;        // (its revision)
    case 0x0C: return 1;           // (commands queued: the library waits for fewer than 2 or 3)
    case 0x10: return m_control;
    case 0x14: return 0x2029;      // (SDRAM refresh)
    case 0x1C: return 0x87320961u; // (SDRAM set-up)
    case 0x30: return m_tiler;
    case 0x74: return m_status;
    case 0x78: return m_irqMask;
    default: return 0;
    }
}

void Elan::WriteRegister(uint32_t offset, uint32_t value) {
    switch (offset & 0xFF) {
    case 0x08:
        if (value == 0) {
            m_status = 0; // (a reset's end)
        }
        break;
    case 0x10: m_control = value; break;
    case 0x30: m_tiler = value; break;
    case 0x74: m_status &= ~value; break;
    case 0x78: m_irqMask = value; break;
    default: break;
    }
}

void Elan::WindowWrite(Host &host, uint32_t offset, uint32_t value) {
    const unsigned index = (offset & 31) >> 2;
    m_window[index] = value;
    if (index == 7) {
        // (done at once: a texture copy says so in bit 0, anything else in bit 1; the library's handler counts each as a
        // finished piece of work, and stops the game if one comes it was not waiting for)
        const uint64_t copies = stats.textureCopies;
        Run(host, reinterpret_cast<const uint8_t *>(m_window), 32, 0);
        m_status |= stats.textureCopies != copies ? 1 : 2;
    }
}

const uint8_t *Elan::RamAt(uint32_t offset, uint32_t size) const {
    offset &= kRamSize - 1;
    if (ram.empty() || static_cast<uint64_t>(offset) + size > kRamSize) {
        return nullptr;
    }
    return &ram[offset];
}

void Elan::Run(Host &host, const uint8_t *data, uint32_t size, int depth) {
    if (depth == 0) {
        m_rounding = std::fegetround(); // (the game's thread's, which only the CPU's code changes)
    }
    if (depth > 32) {
        Unknown("depth at", static_cast<uint32_t>(data - ram.data()));
        return;
    }
    while (size >= 32) {
        stats.commands++;
        const uint32_t pcw = Word(data, 0);
        uint32_t used = 32;
        if ((pcw & kElanBit) && !host.ElanTaSecondHalf()) {
            const unsigned command = (pcw >> 8) & 0xF;
            if (command != kVertexList && command != kNull) {
                m_transformTouched = true; // (it may have changed: ListLater looks)
            }
            switch (command) {
            case kNull: break;
            case kProjection:
                stats.projections++;
                transform.fx = Float(data, 8);
                transform.tx = Float(data, 12);
                transform.fy = Float(data, 16);
                transform.ty = Float(data, 20);
                if (getenv("NAOMICOMP_TRACE_ELAN")) {
                    static int told = 0;
                    if (told++ < 12) {
                        fprintf(stderr, "elan: projection fx %g tx %g fy %g ty %g\n", transform.fx, transform.tx, transform.fy, transform.ty);
                    }
                }
                break;
            case kMatrixOrLight:
                // (an instance's matrix says so in words 1 and 2: 0xF and 0x7F)
                if (Word(data, 1) == 0xF && Word(data, 2) == 0x7F) {
                    stats.matrices++;
                    used = 160;
                    // (its model-to-view matrix's twelve terms from byte 104, the near plane before them, the far after)
                    for (int i = 0; i < 12; i++) {
                        transform.m[i] = Float(data, 104 + 4 * i);
                    }
                    transform.nearPlane = Float(data, 100);
                    transform.farPlane = Float(data, 152);
                    transform.haveMatrix = true;
                    transform.envU = Float(data, 36);
                    transform.envV = Float(data, 76);
                    for (int i = 0; i < 9; i++) {
                        transform.normal[i] = Float(data, 40 + 4 * i);
                    }
                } else {
                    stats.lights++;
                    SetLight(data);
                }
                break;
            case kMaterial:
                stats.materials++;
                used = 64;
                transform.gloss = Word(data, 1);
                transform.select = Word(data, 2);
                transform.diffuse0 = Word(data, 3);
                transform.specular0 = Word(data, 4);
                break;
            case kVertexList: {
                const uint32_t vertex = VertexSize(Word(data, 6)), count = Word(data, 7);
                stats.vertexLists++;
                stats.vertices += count;
                if (vertex == 0) {
                    Unknown("vertex type", Word(data, 6));
                    return;
                }
                used = 32 + vertex * count;
                // (a modifier volume's list or polygons as the TA's open list takes them, whatever the list's own
                // type says: its type counts only when no list is open. Virtua Fighter 4's shadows send opaque lists
                // into an open volume list, whose triangles are 64 bytes; drawn as polygons, the TA's stream went
                // out of step with the commands after them)
                const int open = host.ElanTaListType();
                const bool volume = open >= 0 ? (open & 1) != 0 : ((pcw >> 24) & 1) != 0;
                if (used <= size && count != 0) {
                    if (volume) {
                        DrawVolume(host, transform, m_scratch, stats, data, vertex, count);
                    } else if (!ListLater(host, data, vertex, count)) {
                        DrawList(host, transform, m_scratch, stats, data, vertex, count);
                    }
                }
                break;
            }
            case kModel: {
                stats.models++;
                const uint32_t at = Word(data, 4) & 0x1FFFFFF8u, length = Word(data, 6);
                if (const uint8_t *list = RamAt(at, length)) {
                    // (the model's own settings while its lists are drawn: clockwise culling (bit 27 clear: the other
                    // way round) and a TSP word to XOR in)
                    transform.cullReversed = !(Word(data, 1) & (1u << 27));
                    transform.openVolume = Word(data, 1) & (1u << 28);
                    transform.shadowed = Word(data, 0) & (1u << 7);
                    transform.userClip = (Word(data, 0) >> 16) & 3;
                    transform.modelTsp = Word(data, 2);
                    Run(host, list, length, depth + 1);
                    transform.cullReversed = false;
                    transform.openVolume = false;
                    transform.shadowed = false;
                    transform.userClip = 0;
                    transform.modelTsp = 0;
                }
                break;
            }
            case kWait: {
                stats.waits++;
                const uint32_t mask = Word(data, 3);
                if (Word(data, 1) != 0xFFFFFFFFu && mask != 0) {
                    // (a list's end: the matrix, colours and settings start again for the next)
                    // (the end of a list: no instance, no material, no light model, no lights; an instance-less model
                    // is drawn untransformed, and lit by a white ambient light alone)
                    transform.haveMatrix = false;
                    std::copy(std::begin(kIdentity), std::end(kIdentity), transform.m);
                    std::copy(std::begin(kIdentityNormal), std::end(kIdentityNormal), transform.normal);
                    transform.envU = transform.envV = 0;
                    transform.select = 0;
                    transform.gloss = 0;
                    transform.lightModel = false;
                    transform.lightFlags = 0;
                    transform.diffuseMask = transform.specularMask = 0;
                    transform.ambientBase = 0xFFFFFFFFu;
                    transform.ambientOffset = 0;
                    for (auto &light : transform.lights) {
                        light.set = false;
                    }
                }
                if (Word(data, 1) != 0xFFFFFFFFu && mask != 0) {
                    // (the list whose end is waited for: its ISTNRM bit, as the TA raises it)
                    for (unsigned bit = 0; bit < 32; bit++) {
                        if (mask == (1u << bit)) {
                            host.ElanListEnd(bit);
                        }
                    }
                }
                break;
            }
            case kLink: {
                stats.links++;
                const uint32_t at = Word(data, 1), video = Word(data, 2), length = Word(data, 3);
                if (at & 0x80000000u) {
                    // (textures from main RAM, where channel 2's source is)
                    stats.textureCopies++;
                    if (const uint8_t *from = host.ElanMainRam(host.ElanDmaSource(), length)) {
                        host.ElanToVideo(video, from, length);
                    }
                } else if (at & 0x20000000u) {
                    // (textures from the Elan's RAM)
                    stats.textureCopies++;
                    if (const uint8_t *from = RamAt(at, length)) {
                        host.ElanToVideo(video, from, length);
                    }
                } else if (const uint8_t *list = RamAt(at, length)) {
                    // (a list ends with a link to the next: run on there rather than nesting, as the chains are long;
                    // a link in the middle of a list comes back to it)
                    if (size == 32) {
                        data = list;
                        size = length;
                        continue;
                    }
                    Run(host, list, length, depth + 1);
                }
                break;
            }
            default:
                Unknown("command", pcw);
                return;
            }
        } else {
            uint32_t packet[8];
            std::memcpy(packet, data, 32);
            stats.taPackets++;
            host.ElanTaPacket(packet);
        }
        if (used > size) {
            return;
        }
        data += used;
        size -= used;
    }
}

void Elan::SetLight(const uint8_t *data) {
    Transform &t = transform;
    const uint32_t pcw = Word(data, 0), w1 = Word(data, 1), w2 = Word(data, 2);
    if (w1 & 0x10) {
        // (the light model: its flags, the masks of volume 0's lights, its ambient colours)
        t.lightModel = true;
        t.lightFlags = w1;
        t.diffuseMask = static_cast<uint16_t>(Word(data, 2));
        t.specularMask = static_cast<uint16_t>(Word(data, 2) >> 16);
        t.ambientBase = Word(data, 3);
        t.ambientOffset = Word(data, 4);
        return;
    }
    Transform::Light &l = t.lights[w1 & 15];
    l = {};
    l.set = true;
    l.colour[0] = static_cast<float>((w1 >> 24) & 0xFF) / 255.f;
    l.colour[1] = static_cast<float>((w1 >> 16) & 0xFF) / 255.f;
    l.colour[2] = static_cast<float>((w1 >> 8) & 0xFF) / 255.f;
    // (the direction: 12 bits each, the top 8 in word 2 and the low 4 in the control word; the light points along
    // it, so towards the light is its opposite)
    auto component = [&](unsigned high, unsigned lowShift) {
        return static_cast<float>((static_cast<int8_t>((w2 >> high) & 0xFF) * 16) | static_cast<int>((pcw >> lowShift) & 0xF)) / 2047.f;
    };
    l.direction[0] = -component(16, 16);
    l.direction[1] = -component(8, 4);
    l.direction[2] = -component(0, 0);
    l.routing = static_cast<int>((w2 >> 24) & 0xF);
    if (pcw & (1u << 20)) {
        l.parallel = true;
        l.diffuseMode = static_cast<int>((w2 >> 28) & 3);
        return;
    }
    l.diffuseMode = static_cast<int>((w1 >> 5) & 7);
    l.specularMode = static_cast<int>((w2 >> 28) & 3);
    l.distanceTimes = (w2 >> 31) & 1;
    auto half = [&](unsigned byteOffset) {
        uint16_t h;
        std::memcpy(&h, data + byteOffset, 2);
        const uint32_t bits = static_cast<uint32_t>(h) << 16;
        float f;
        std::memcpy(&f, &bits, 4);
        return f;
    };
    l.position[0] = Float(data, 12);
    l.position[1] = Float(data, 16);
    l.position[2] = Float(data, 20);
    const uint32_t raw[4] = {Word(data, 3), Word(data, 4), Word(data, 5), Word(data, 6) & 0, };
    (void)raw;
    const bool none = l.position[0] == 0 && l.position[1] == 0 && l.position[2] == 0 && Word(data, 6) == 0 && Word(data, 7) == 0;
    if (none) {
        l.parallel = true; // (no place and no fall-off: lights as a parallel one)
        return;
    }
    l.parallel = false;
    l.distA = half(24);
    l.distB = half(26);
    l.angleA = half(28);
    l.angleB = half(30);
}

// (the loops over a list's vertices made for AVX2 too, and the CPU asked once which to run: twice the vertices at a time, the
// same sums. Nothing is fused, so each comes out the same to the bit)
#if defined(__x86_64__) && defined(__linux__) && defined(__GNUC__) && !defined(__clang__)
#define NAOMI_WIDE __attribute__((target_clones("avx2", "default")))
#else
#define NAOMI_WIDE
#endif

// The vertex's colours lit (view space: the position p, the normal n), as the light model says
NAOMI_WIDE void Elan::Light(const Transform &t, LitVertices &v, uint32_t count) {
    const float gloss = std::pow(2.f, static_cast<float>((t.gloss >> 5) & 7) - 1.f) * (1.f + static_cast<float>(t.gloss & 31) / 32.f);
    float ambientBase[3], ambientOffset[3];
    for (int k = 0; k < 3; k++) {
        ambientBase[k] = static_cast<float>((t.ambientBase >> (16 - 8 * k)) & 0xFF) / 255.f;
        ambientOffset[k] = static_cast<float>((t.ambientOffset >> (16 - 8 * k)) & 0xFF) / 255.f;
    }
    // (kLitAtOnce at a time, each step over all of them before the next: plain loops the compiler makes SIMD of. Each
    // vertex's sums are added in the lights' order, so the colours are what one vertex at a time gives)
    constexpr uint32_t N = kLitAtOnce;
    float baseCol[4][N], offsetCol[4][N], diffuse[3][N], specular[3][N], diffuseAlpha[N], specularAlpha[N], reflect[3][N];
    float dir[3][N], colour[3][N], f[N];
    for (uint32_t at = 0; at < count; at += N) {
        const uint32_t n = std::min(N, count - at);
        const float *const p[3] = {&v.p[0][at], &v.p[1][at], &v.p[2][at]};
        const float *const normal[3] = {&v.n[0][at], &v.n[1][at], &v.n[2][at]};
        uint32_t *const base = &v.base[at], *const offset = &v.offset[at];
        uint32_t offsetSeen = 0;
        for (uint32_t i = 0; i < n; i++) {
            offsetSeen |= offset[i] & 0x00FFFFFFu;
        }
        for (int k = 0; k < 4; k++) {
            const int shift = k == 3 ? 24 : 16 - 8 * k;
            for (uint32_t i = 0; i < n; i++) {
                baseCol[k][i] = static_cast<float>(static_cast<int32_t>((base[i] >> shift) & 0xFF)) / 255.f;
                offsetCol[k][i] = static_cast<float>(static_cast<int32_t>((offset[i] >> shift) & 0xFF)) / 255.f;
            }
        }
        for (int k = 0; k < 3; k++) {
            std::fill_n(diffuse[k], n, 0.f);
            std::fill_n(specular[k], n, 0.f);
        }
        std::fill_n(diffuseAlpha, n, 0.f);
        std::fill_n(specularAlpha, n, 0.f);
        // (the view direction reflected about the normal, for specular)
        if (t.specularMask) {
            for (uint32_t i = 0; i < n; i++) {
                const float length = std::sqrt(p[0][i] * p[0][i] + p[1][i] * p[1][i] + p[2][i] * p[2][i]);
                f[i] = length > 0 ? length : 1.f;
            }
            for (int k = 0; k < 3; k++) {
                for (uint32_t i = 0; i < n; i++) {
                    reflect[k][i] = p[k][i] / f[i];
                }
            }
            for (uint32_t i = 0; i < n; i++) {
                f[i] = reflect[0][i] * normal[0][i] + reflect[1][i] * normal[1][i] + reflect[2][i] * normal[2][i];
            }
            for (int k = 0; k < 3; k++) {
                for (uint32_t i = 0; i < n; i++) {
                    reflect[k][i] -= 2 * f[i] * normal[k][i];
                }
            }
        }
        for (int which = 0; which < 16; which++) {
            const bool lightsDiffuse = (t.diffuseMask >> which) & 1, lightsSpecular = (t.specularMask >> which) & 1;
            const Transform::Light &l = t.lights[which];
            if ((!lightsDiffuse && !lightsSpecular) || !l.set) {
                continue;
            }
            for (int k = 0; k < 3; k++) {
                std::fill_n(colour[k], n, l.colour[k]);
            }
            if (l.parallel) {
                const float length = std::sqrt(l.direction[0] * l.direction[0] + l.direction[1] * l.direction[1] + l.direction[2] * l.direction[2]);
                for (int k = 0; k < 3; k++) {
                    std::fill_n(dir[k], n, length > 0 ? l.direction[k] / length : l.direction[k]);
                }
            } else {
                // (each step a loop of its own over numbers held here: one long loop is not made SIMD)
                const bool fades = l.distA != 1 || l.distB != 0, spot = l.angleA != 1 || l.angleB != 0;
                float dist[N], by[N], scale[N];
                for (int k = 0; k < 3; k++) {
                    const float from = l.position[k];
                    const float *const to = p[k];
                    for (uint32_t i = 0; i < n; i++) {
                        dir[k][i] = from - to[i];
                    }
                }
                auto lengths = [&](float *out) {
                    for (uint32_t i = 0; i < n; i++) {
                        out[i] = std::sqrt(dir[0][i] * dir[0][i] + dir[1][i] * dir[1][i] + dir[2][i] * dir[2][i]);
                    }
                };
                auto divide = [&] {
                    for (int k = 0; k < 3; k++) {
                        for (uint32_t i = 0; i < n; i++) {
                            dir[k][i] /= by[i];
                        }
                    }
                };
                lengths(dist);
                for (uint32_t i = 0; i < n; i++) {
                    by[i] = dist[i] > 0 ? dist[i] : 1.f;
                }
                divide();
                if (fades) {
                    const float distA = l.distA, distB = l.distB;
                    if (l.distanceTimes) {
                        for (uint32_t i = 0; i < n; i++) {
                            scale[i] = dist[i];
                        }
                    } else {
                        for (uint32_t i = 0; i < n; i++) {
                            const float over = 1.f / by[i];
                            scale[i] = dist[i] > 0 ? over : 0.f;
                        }
                    }
                    for (uint32_t i = 0; i < n; i++) {
                        const float x = distB * scale[i] + distA, low = x > 0.f ? x : 0.f;
                        scale[i] = low < 1.f ? low : 1.f;
                    }
                    for (int k = 0; k < 3; k++) {
                        for (uint32_t i = 0; i < n; i++) {
                            colour[k][i] *= scale[i];
                        }
                    }
                }
                if (spot) {
                    // (`dir` and `direction` both point back towards the light: the same way along the middle of its cone)
                    const float angleA = l.angleA, angleB = l.angleB, d0 = l.direction[0], d1 = l.direction[1], d2 = l.direction[2];
                    for (uint32_t i = 0; i < n; i++) {
                        const float along = dir[0][i] * d0 + dir[1][i] * d1 + dir[2][i] * d2;
                        const float cosine = 1.f - (along > 0.f ? along : 0.f);
                        const float x = cosine * angleB + angleA, low = x > 0.f ? x : 0.f;
                        scale[i] = low < 1.f ? low : 1.f;
                    }
                    for (int k = 0; k < 3; k++) {
                        for (uint32_t i = 0; i < n; i++) {
                            colour[k][i] *= scale[i];
                        }
                    }
                }
                lengths(by);
                for (uint32_t i = 0; i < n; i++) {
                    by[i] = by[i] > 0 ? by[i] : 1.f;
                }
                divide();
            }
            const float sign = (l.routing & 8) ? -2.f : 2.f;
            const int diffuseMode = l.diffuseMode;
            if (lightsDiffuse) {
                for (uint32_t i = 0; i < n; i++) {
                    f[i] = normal[0][i] * dir[0][i] + normal[1][i] * dir[1][i] + normal[2][i] * dir[2][i];
                }
                for (uint32_t i = 0; i < n; i++) {
                    f[i] = sign * (diffuseMode == 0 ? (f[i] > 0.f ? f[i] : 0.f) : diffuseMode == 1 ? std::fabs(f[i]) : 1.f);
                }
                if (l.routing & 4) {
                    for (uint32_t i = 0; i < n; i++) {
                        diffuseAlpha[i] += colour[0][i] * f[i];
                    }
                } else {
                    for (int k = 0; k < 3; k++) {
                        float *const to = (l.routing & 2) ? specular[k] : diffuse[k];
                        for (uint32_t i = 0; i < n; i++) {
                            to[i] += colour[k][i] * f[i] * baseCol[k][i];
                        }
                    }
                }
            }
            // (none where the offset colours it multiplies are all black)
            if (lightsSpecular && ((l.routing & 4) || offsetSeen)) {
                for (uint32_t i = 0; i < n; i++) {
                    const float rl = dir[0][i] * reflect[0][i] + dir[1][i] * reflect[1][i] + dir[2][i] * reflect[2][i];
                    f[i] = l.specularMode == 0 ? std::max(rl, 0.f) : l.specularMode == 1 ? std::fabs(rl) : 1.f;
                }
                for (uint32_t i = 0; i < n; i++) {
                    // (a power, worked out only where the light reaches: the gloss is never 0)
                    const bool reached = f[i] > 0 && (colour[0][i] != 0 || colour[1][i] != 0 || colour[2][i] != 0);
                    f[i] = sign * (l.specularMode > 1 ? 1.f : !reached ? 0.f : f[i] >= 1 ? 1.f : std::pow(f[i], gloss));
                }
                if (l.routing & 4) {
                    for (uint32_t i = 0; i < n; i++) {
                        specularAlpha[i] += colour[0][i] * f[i];
                    }
                } else {
                    for (int k = 0; k < 3; k++) {
                        float *const to = (l.routing & 1) ? specular[k] : diffuse[k];
                        for (uint32_t i = 0; i < n; i++) {
                            to[i] += colour[k][i] * f[i] * offsetCol[k][i];
                        }
                    }
                }
            }
        }
        const bool timesBase = t.lightFlags & (1u << 5), timesOffset = t.lightFlags & (1u << 6), over = t.lightFlags & (1u << 9);
        uint32_t outBase[N] = {}, outOffset[N] = {};
        for (int k = 0; k < 4; k++) {
            const int shift = k == 3 ? 24 : 16 - 8 * k;
            for (uint32_t i = 0; i < n; i++) {
                // (the colours out: 0 to 1 as a byte, rounded)
                const float b = k == 3 ? baseCol[3][i] + diffuseAlpha[i] : diffuse[k][i] + (timesBase ? ambientBase[k] * baseCol[k][i] : ambientBase[k]);
                float o = k == 3 ? offsetCol[3][i] + specularAlpha[i]
                                 : specular[k][i] + (timesOffset ? ambientOffset[k] * offsetCol[k][i] : ambientOffset[k]);
                o += over ? std::max(b - 1.f, 0.f) : 0.f; // (base over: what is past full goes to the offset)
                outBase[i] |= static_cast<uint32_t>(static_cast<int32_t>(std::min(std::max(b, 0.f), 1.f) * 255.f + 0.5f)) << shift;
                outOffset[i] |= static_cast<uint32_t>(static_cast<int32_t>(std::min(std::max(o, 0.f), 1.f) * 255.f + 0.5f)) << shift;
            }
        }
        std::copy_n(outBase, n, base);
        std::copy_n(outOffset, n, offset);
    }
}

// The polygon header: a type 0 (packed colours), textured or not, with the list's ISP, TSP and texture words
void Elan::ListHeader(const Transform &t, const uint8_t *list, uint32_t *packet) {
    const uint32_t pcw = Word(list, 0), type = Word(list, 6);
    const unsigned listType = (pcw >> 24) & 7;
    const bool envMap = (t.select >> 11) & 1;
    const bool textured = envMap || ((type == 0x00A || type == 0x00E || type == 0x04A || type == 0x10A) && (pcw & (1u << 3) || type == 0x10A));
    std::fill(packet, packet + 8, 0u);
    // (the shadow bit: the list's, turned round for a shadowed model: modifier volumes change it where they cover it)
    const uint32_t shadow = ((pcw >> 7) & 1) ^ (t.shadowed ? 1 : 0);
    const uint32_t objectControl = (pcw & (1u << 1)) | (envMap ? 0 : pcw & (1u << 2)) | (textured ? 1u << 3 : 0) | (shadow << 7);
    packet[0] = (4u << 29) | (listType << 24) | (1u << 23) | (pcw & 0x000C0000u) | ((t.userClip ? t.userClip : (pcw >> 16) & 3) << 16) | objectControl;
    uint32_t isp = Word(list, 1);
    // (culling the other way round: the model says so, or the projection mirrors the picture: usually fx and fy have
    // opposite signs, one of the axes flipped from view space to the screen's; the same sign is Initial D's rear-view
    // mirror)
    if (t.cullReversed != (std::signbit(t.fx) != std::signbit(t.fy))) {
        isp ^= 1u << 27;
    }
    packet[1] = isp;
    packet[2] = Word(list, 2) ^ t.modelTsp;
    if (envMap) {
        packet[2] = (packet[2] | (1u << 20)) & ~(1u << 19); // (the texture's alpha used)
    }
    packet[3] = Word(list, 3);
}

NAOMI_WIDE void Elan::DrawList(Host &host, const Transform &t, Scratch &s, Stats &st, const uint8_t *list, uint32_t vertexSize, uint32_t count) {
    const uint32_t pcw = Word(list, 0), type = Word(list, 6);
    if (count == 0) {
        return;
    }
    // (environment mapping, the global parameters' e0: textured, its coordinates from the normal)
    const bool envMap = (t.select >> 11) & 1;
    const bool textured = envMap || ((type == 0x00A || type == 0x00E || type == 0x04A || type == 0x10A) && (pcw & (1u << 3) || type == 0x10A));
    // (lit unless the global parameters give constant colours, b0)
    const bool lit = !((t.select >> 9) & 1);
    const bool coloured = type == 0x042 || type == 0x04A;
    const unsigned uvAt = type == 0x00E ? 32 : 16, colourAt = type == 0x04A ? 24 : 16;

    // Each vertex in view space: a and b across and up the view, w the distance in front (the screen's x and y are
    // fx * a / w + tx and fy * b / w + ty; its depth 1 / w)
    using V = StripVertex;
    std::vector<uint32_t> &strip = s.strip; // (each vertex's number in `made`)
    strip.clear();
    const uint32_t diffuse = (t.select & 1) ? t.diffuse0 : 0xFFFFFFFFu, specular = (t.select & 2) ? t.specular0 : 0;
    bool behind = false, front = false;
    // (every vertex transformed first, then all lit together)
    ListVertices &made = s.made;
    made.Resize(count);
    const bool normals = lit || envMap, placed = textured && !envMap, ownColour = coloured && !(t.select & 1);
    if (normals) {
        s.lit.Resize(count);
    }
    // (kLitAtOnce at a time: their words gathered, then each step over all of them: plain loops the compiler makes SIMD of)
    constexpr uint32_t N = kLitAtOnce;
    for (uint32_t at = 0; at < count; at += N) {
        const uint32_t n = std::min(N, count - at);
        float in[3][N], way[3][N], len[N];
        float *const a = &made.a[at], *const b = &made.b[at], *const w = &made.w[at], *const u = &made.u[at], *const v = &made.v[at];
        uint32_t *const base = &made.base[at];
        const uint8_t *from = list + 32 + static_cast<size_t>(at) * vertexSize;
        for (uint32_t i = 0; i < n; i++, from += vertexSize) {
            in[0][i] = Float(from, 4), in[1][i] = Float(from, 8), in[2][i] = Float(from, 12);
            u[i] = placed ? Float(from, uvAt) : 0.f;
            v[i] = placed ? Float(from, uvAt + 4) : 0.f;
            base[i] = ownColour ? Word(from + colourAt, 0) : diffuse;
            if (normals) {
                const uint32_t h = Word(from, 0);
                for (int k = 0; k < 3; k++) {
                    way[k][i] = static_cast<float>(static_cast<int8_t>((h >> (8 * k)) & 0xFF));
                }
            }
        }
        std::fill_n(&made.offset[at], n, specular);
        for (uint32_t i = 0; i < n; i++) {
            a[i] = t.m[0] * in[0][i] + t.m[3] * in[1][i] + t.m[6] * in[2][i] + t.m[9];
        }
        for (uint32_t i = 0; i < n; i++) {
            b[i] = t.m[1] * in[0][i] + t.m[4] * in[1][i] + t.m[7] * in[2][i] + t.m[10];
        }
        for (uint32_t i = 0; i < n; i++) {
            w[i] = t.m[2] * in[0][i] + t.m[5] * in[1][i] + t.m[8] * in[2][i] + t.m[11];
        }
        const float nearPlane = t.nearPlane;
        uint32_t ahead = 0;
        for (uint32_t i = 0; i < n; i++) {
            ahead += w[i] >= nearPlane ? 1u : 0u;
        }
        front |= ahead != 0;
        behind |= ahead != n;
        if (!normals) {
            continue;
        }
        for (int k = 0; k < 3; k++) {
            for (uint32_t i = 0; i < n; i++) {
                way[k][i] /= 127.f;
            }
        }
        float *const out[3] = {&s.lit.n[0][at], &s.lit.n[1][at], &s.lit.n[2][at]};
        for (int k = 0; k < 3; k++) {
            const float m0 = t.normal[3 * k], m1 = t.normal[3 * k + 1], m2 = t.normal[3 * k + 2];
            float *const to = out[k];
            for (uint32_t i = 0; i < n; i++) {
                to[i] = m0 * way[0][i] + m1 * way[1][i] + m2 * way[2][i];
            }
        }
        for (uint32_t i = 0; i < n; i++) {
            const float length = std::sqrt(out[0][i] * out[0][i] + out[1][i] * out[1][i] + out[2][i] * out[2][i]);
            len[i] = length > 0 ? length : 1.f;
        }
        for (int k = 0; k < 3; k++) {
            float *const to = out[k];
            for (uint32_t i = 0; i < n; i++) {
                to[i] /= len[i];
            }
        }
        // (in the view space lights are given in: x and z the other way round)
        float *const p[3] = {&s.lit.p[0][at], &s.lit.p[1][at], &s.lit.p[2][at]};
        for (uint32_t i = 0; i < n; i++) {
            p[0][i] = -a[i];
        }
        std::copy_n(b, n, p[1]);
        for (uint32_t i = 0; i < n; i++) {
            p[2][i] = -w[i];
        }
        if (envMap) {
            for (uint32_t i = 0; i < n; i++) {
                u[i] = std::clamp(t.envU + out[0][i] / 2 + 0.5f, 0.f, 1.f);
                v[i] = std::clamp(t.envV + out[1][i] / 2 + 0.5f, 0.f, 1.f);
            }
        }
    }
    // (nothing in front of the near plane: no triangle of it is left, and only its header goes to the TA)
    if (lit && front) {
        std::copy_n(made.base.data(), count, s.lit.base.data());
        std::copy_n(made.offset.data(), count, s.lit.offset.data());
        Light(t, s.lit, count);
        std::copy_n(s.lit.base.data(), count, made.base.data());
        std::copy_n(s.lit.offset.data(), count, made.offset.data());
    }
    if (!textured) {
        // (no texture: the offset colour is added to the base)
        uint32_t *const base = made.base.data();
        const uint32_t *const offset = made.offset.data();
        for (uint32_t i = 0; i < count; i++) {
            uint32_t sum = base[i] & 0xFF000000u;
            for (int shift = 0; shift < 24; shift += 8) {
                sum |= std::min(((base[i] >> shift) & 0xFF) + ((offset[i] >> shift) & 0xFF), 0xFFu) << shift;
            }
            base[i] = sum;
        }
    }
    if (!behind) {
        // (where each is on the screen, once for all the places it has in the strip)
        const float *const a = made.a.data(), *const b = made.b.data(), *const w = made.w.data();
        float *const inv = made.inv.data(), *const x = made.x.data(), *const y = made.y.data();
        const float fx = t.fx, fy = t.fy, tx = t.tx, ty = t.ty;
        for (uint32_t i = 0; i < count; i++) {
            inv[i] = 1.f / w[i];
        }
        for (uint32_t i = 0; i < count; i++) {
            x[i] = fx * a[i] * inv[i] + tx;
        }
        for (uint32_t i = 0; i < count; i++) {
            y[i] = fy * b[i] * inv[i] + ty;
        }
    }
    // The list's strips and fans as one strip, joined by repeated vertices (each new piece starts on an even place, so
    // its triangles keep their facing)
    const uint8_t *v = list + 32;
    bool start = true;
    uint32_t centre = 0, last = 0;
    for (uint32_t o = 0; o < count; o++, v += vertexSize) {
        const uint32_t header = Word(v, 0);
        if (start) {
            centre = o;
            if (!strip.empty()) {
                strip.push_back(last);
                strip.push_back(o);
                if (strip.size() & 1) {
                    strip.push_back(o);
                }
            }
            start = false;
        } else if ((header & (3u << 29)) == (2u << 29)) {
            // (a fan's: the centre, the last and this)
            strip.push_back(last);
            strip.push_back(centre);
            if (strip.size() & 1) {
                strip.push_back(centre);
            }
            strip.push_back(centre);
            strip.push_back(last);
        }
        strip.push_back(o);
        last = o;
        if (header & (1u << 31)) {
            start = true;
        }
    }
    if (strip.size() < 3) {
        return;
    }

    uint32_t packet[8];
    ListHeader(t, list, packet);
    host.ElanTaPacket(packet);
    auto send = [&](const V &o, bool last) {
        uint32_t vp[8];
        vp[0] = (7u << 29) | (last ? 1u << 28 : 0);
        const float inv = 1.f / o.w;
        const float x = t.fx * o.a * inv + t.tx, y = t.fy * o.b * inv + t.ty;
        std::memcpy(&vp[1], &x, 4);
        std::memcpy(&vp[2], &y, 4);
        std::memcpy(&vp[3], &inv, 4);
        if (textured) {
            std::memcpy(&vp[4], &o.u, 4);
            std::memcpy(&vp[5], &o.v, 4);
        } else {
            vp[4] = vp[5] = 0;
        }
        vp[6] = o.base;
        vp[7] = o.offset;
        host.ElanTaPacket(vp);
    };
    st.drawn++;
    static const bool traceLists = getenv("NAOMICOMP_TRACE_LISTS") != nullptr;
    if (traceLists) {
        const V f = made.At(strip[0]);
        fprintf(stderr, "list: near %g behind %d pcw %08X isp %08X tsp %08X tcw %08X type %03X n %u matrix %d sel %X lit %d tex %d | a %g b %g w %g -> %g %g base %08X\n", t.nearPlane, behind, pcw,
                packet[1], packet[2], packet[3], type, count, t.haveMatrix, t.select, lit, textured, f.a, f.b, f.w, t.fx * f.a / f.w + t.tx,
                t.fy * f.b / f.w + t.ty, f.base);
    }
    if (!behind) {
        uint32_t *room = host.ElanTaRoom(strip.size());
        const size_t count = strip.size();
        for (size_t i = 0; i < count; i++) {
            const uint32_t o = strip[i];
            // (each word written where it stays: a packet put together here and then copied waits on its writes)
            uint32_t own[8];
            uint32_t *const vp = room ? room + 8 * i : own;
            vp[0] = (7u << 29) | (i + 1 == count ? 1u << 28 : 0);
            vp[1] = std::bit_cast<uint32_t>(made.x[o]);
            vp[2] = std::bit_cast<uint32_t>(made.y[o]);
            vp[3] = std::bit_cast<uint32_t>(made.inv[o]);
            vp[4] = textured ? std::bit_cast<uint32_t>(made.u[o]) : 0;
            vp[5] = textured ? std::bit_cast<uint32_t>(made.v[o]) : 0;
            vp[6] = made.base[o];
            vp[7] = made.offset[o];
            if (!room) {
                host.ElanTaPacket(vp);
            }
        }
        return;
    }

    // Some of it behind the near plane: each triangle cut there (the part in front: none, a triangle or a four-sided
    // piece), and sent as a strip of its own, facing as it did in the strip (odd triangles' first two swapped)
    st.clipped++;
    auto between = [&](const V &p, const V &q) {
        const float f = (t.nearPlane - p.w) / (q.w - p.w);
        auto mix = [f](float x, float y) { return x + (y - x) * f; };
        auto mixColour = [f](uint32_t x, uint32_t y) {
            uint32_t out = 0;
            for (int shift = 0; shift < 32; shift += 8) {
                const float c = static_cast<float>((x >> shift) & 0xFF) + (static_cast<float>((y >> shift) & 0xFF) - static_cast<float>((x >> shift) & 0xFF)) * f;
                out |= static_cast<uint32_t>(c + 0.5f) << shift;
            }
            return out;
        };
        V o;
        o.a = mix(p.a, q.a);
        o.b = mix(p.b, q.b);
        o.w = t.nearPlane;
        o.u = mix(p.u, q.u);
        o.v = mix(p.v, q.v);
        o.base = mixColour(p.base, q.base);
        o.offset = mixColour(p.offset, q.offset);
        return o;
    };
    for (size_t k = 0; k + 2 < strip.size(); k++) {
        const V corners[3] = {made.At(strip[k]), made.At(strip[k + 1]), made.At(strip[k + 2])};
        const V *tri[3] = {&corners[0], &corners[1], &corners[2]};
        if (k & 1) {
            std::swap(tri[0], tri[1]);
        }
        V piece[4];
        int n = 0;
        for (int e = 0; e < 3; e++) {
            const V &p = *tri[e], &q = *tri[(e + 1) % 3];
            const bool pIn = p.w >= t.nearPlane, qIn = q.w >= t.nearPlane;
            if (pIn) {
                piece[n++] = p;
            }
            if (pIn != qIn) {
                piece[n++] = between(p, q);
            }
        }
        if (n == 3) {
            send(piece[0], false);
            send(piece[1], false);
            send(piece[2], true);
        } else if (n == 4) {
            send(piece[1], false);
            send(piece[2], false);
            send(piece[0], false);
            send(piece[3], true);
        }
    }
}

// A modifier volume's list: its strips' triangles, in screen space, as the TA takes them (a 64-byte packet each: three
// corners' x, y and 1/w). Each triangle is cut at the near plane. A list that ends its volume (its PCW's bit 6) gives
// its last triangle the volume's instruction (inside or outside: the ISP word's top bits); the rest have none
void Elan::DrawVolume(Host &host, const Transform &t, Scratch &s, Stats &st, const uint8_t *list, uint32_t vertexSize, uint32_t count) {
    const uint32_t pcw = Word(list, 0), isp = Word(list, 1);
    const unsigned listType = (pcw >> 24) & 7;
    using P = VolumeCorner;
    auto view = [&](const uint8_t *v) {
        const float x = Float(v, 4), y = Float(v, 8), z = Float(v, 12);
        return P{t.m[0] * x + t.m[3] * y + t.m[6] * z + t.m[9], t.m[1] * x + t.m[4] * y + t.m[7] * z + t.m[10],
                 t.m[2] * x + t.m[5] * y + t.m[8] * z + t.m[11]};
    };
    // (the triangles, in the order the strips give them, each facing as the strip has it)
    std::vector<std::array<P, 3>> &tris = s.volumeTris;
    tris.clear();
    const uint8_t *v = list + 32;
    uint32_t start = 0;
    P before[2]{};
    for (uint32_t i = 0; i < count; i++, v += vertexSize) {
        const P here = view(v);
        const uint32_t n = i - start;
        if (n >= 2) {
            tris.push_back((n & 1) ? std::array<P, 3>{before[1], before[0], here} : std::array<P, 3>{before[0], before[1], here});
        }
        before[0] = before[1];
        before[1] = here;
        if (Word(v, 0) & (1u << 31)) {
            start = i + 1;
        }
    }
    // (cut at the near plane: none, one or two triangles in front)
    std::vector<std::array<P, 3>> &front = s.volumeFrontTris;
    front.clear();
    for (const auto &tri : tris) {
        P piece[4];
        int n = 0;
        for (int e = 0; e < 3; e++) {
            const P &p = tri[e], &q = tri[(e + 1) % 3];
            const bool pIn = p.w >= t.nearPlane, qIn = q.w >= t.nearPlane;
            if (pIn) {
                piece[n++] = p;
            }
            if (pIn != qIn) {
                const float f = (t.nearPlane - p.w) / (q.w - p.w);
                piece[n++] = P{p.a + (q.a - p.a) * f, p.b + (q.b - p.b) * f, t.nearPlane};
            }
        }
        if (n >= 3) {
            front.push_back({piece[0], piece[1], piece[2]});
        }
        if (n == 4) {
            front.push_back({piece[0], piece[2], piece[3]});
        }
    }
    st.volumes++;
    const bool ends = pcw & (1u << 6);
    const uint32_t instruction = (isp >> 29) & 3;
    // (culled as the list says only for an open volume; the projection's mirroring turns it round as for polygons)
    uint32_t cull = t.openVolume ? (isp >> 27) & 3 : 0;
    if (cull >= 2 && t.cullReversed != (std::signbit(t.fx) != std::signbit(t.fy))) {
        cull ^= 1;
    }
    auto header = [&](uint32_t mode) {
        uint32_t packet[8] = {};
        packet[0] = (4u << 29) | (listType << 24) | ((t.userClip ? t.userClip : (pcw >> 16) & 3) << 16);
        packet[1] = (mode << 29) | (cull << 27);
        host.ElanTaPacket(packet);
    };
    auto send = [&](const std::array<P, 3> &tri) {
        uint32_t packet[16] = {};
        packet[0] = 7u << 29;
        for (int k = 0; k < 3; k++) {
            const float inv = 1.f / tri[k].w;
            const float x = t.fx * tri[k].a * inv + t.tx, y = t.fy * tri[k].b * inv + t.ty;
            std::memcpy(&packet[1 + 3 * k], &x, 4);
            std::memcpy(&packet[2 + 3 * k], &y, 4);
            std::memcpy(&packet[3 + 3 * k], &inv, 4);
        }
        host.ElanTaPacket(packet);
        host.ElanTaPacket(packet + 8);
    };
    if (front.empty()) {
        if (ends && instruction) {
            // (the volume's end still said, by a triangle of no size)
            header(instruction);
            const P nothing{0, 0, 1};
            send({nothing, nothing, nothing});
        }
        return;
    }
    const size_t last = ends && instruction ? front.size() - 1 : front.size();
    if (last > 0) {
        header(0);
        for (size_t i = 0; i < last; i++) {
            send(front[i]);
        }
    }
    if (last < front.size()) {
        header(instruction);
        send(front.back());
    }
}

// ---------------------------------------------------------------------------------------------------------
// The Elan's thread: vertex lists made while the game goes on (SetLater)

struct Elan::Later {
    struct List {
        std::shared_ptr<const Transform> t;
        std::vector<uint8_t> data; // (the list as it was given, when it was not in the Elan's RAM)
        const uint8_t *from = nullptr; // (the list where it is: data, or the Elan's RAM, pinned while it is read)
        uint32_t ramAt = 0, ramSize = 0, generation = 0; // (pinned there: ramSize bytes from ramAt)
        uint32_t vertexSize = 0, count = 0;
        int rounding = FE_TONEAREST; // (the game's thread's, as the list would have been made there: machine/sh4.cpp sets it)
        std::vector<uint32_t> out;
        Pvr::TaState start, end;
        unsigned ends = 0;
        Stats stats;
    };
    // (where a list's packets go on this thread)
    struct Out final : Host {
        std::vector<uint32_t> *to = nullptr;
        void ElanTaPacket(const uint32_t *packet) override {
            AppendPacket(*to, packet);
        }
        uint32_t *ElanTaRoom(size_t count) override {
            const size_t at = to->size();
            to->resize(at + count * 8);
            return to->data() + at;
        }
        bool ElanTaSecondHalf() const override {
            return false;
        }
        void ElanListEnd(unsigned) override {}
        void ElanToVideo(uint32_t, const uint8_t *, uint32_t) override {}
        const uint8_t *ElanMainRam(uint32_t, uint32_t) override {
            return nullptr;
        }
        uint32_t ElanDmaSource() const override {
            return 0;
        }
    };
    std::mutex mutex;
    std::condition_variable given, made;
    // (in the order given; the first `done` made. The thread takes all those not made at once, and counts each one made
    // without the lock: a waiter for them says so, and is woken)
    std::deque<std::unique_ptr<List>> lists;
    std::atomic<size_t> done{0};
    std::atomic<bool> waiting{false};
    std::atomic<bool> dropping{false}; // (the lists still to make are not wanted: DropLater)
    bool over = false, idle = false;
    std::vector<std::unique_ptr<List>> spare; // (the game's thread's alone)
    std::unique_ptr<List> taken;
    std::thread thread;

    Later() : thread([this] { Run(); }) {}
    ~Later() {
        {
            std::lock_guard lock(mutex);
            over = true;
        }
        given.notify_all();
        thread.join();
    }
    void Run() {
        Scratch scratch;
        Out out;
        std::vector<List *> batch;
        std::unique_lock lock(mutex);
        for (;;) {
            idle = true;
            given.wait(lock, [&] { return over || done.load() < lists.size(); });
            idle = false;
            if (over) {
                return;
            }
            batch.clear();
            for (size_t i = done.load(); i < lists.size(); i++) {
                batch.push_back(lists[i].get());
            }
            lock.unlock();
            for (List *l : batch) {
                l->out.clear();
                l->stats = {};
                if (dropping.load()) {
                    done.fetch_add(1); // (DropLater is waiting)
                    std::lock_guard woken(mutex);
                    made.notify_all();
                    continue;
                }
                out.to = &l->out;
                if (std::fegetround() != l->rounding) {
                    std::fesetround(l->rounding);
                }
                DrawList(out, *l->t, scratch, l->stats, l->from, l->vertexSize, l->count);
                // (the TA's place through them, here rather than on the game's thread)
                l->end = l->start;
                l->ends = 0;
                for (size_t at = 0; at + 8 <= l->out.size(); at += 8) {
                    l->ends += Pvr::TaStep(l->end, &l->out[at]) >= 0;
                    if (!at && Pvr::TaStays(l->end)) {
                        break; // (the header, and then vertices only: none of them moves it)
                    }
                }
                done.fetch_add(1);
                if (waiting.load()) {
                    std::lock_guard woken(mutex);
                    made.notify_all();
                }
            }
            lock.lock();
        }
    }
    // (until `ready`, with the lock held)
    template <class F> void WaitMade(std::unique_lock<std::mutex> &lock, F ready) {
        waiting.store(true);
        made.wait(lock, ready);
        waiting.store(false);
    }
};

Elan::Elan() = default;
Elan::~Elan() = default;

void Elan::SetLater(bool on) {
    DropLater();
    m_laterOn = on;
}

bool Elan::ListLater(Host &host, const uint8_t *list, uint32_t vertexSize, uint32_t count) {
    // (a modifier volume's list, or one too short to be sure of its header: made now)
    if (!m_laterOn || count < 3 || ((Word(list, 0) >> 24) & 1)) {
        return false;
    }
    uint32_t header[8];
    ListHeader(transform, list, header);
    Pvr::TaState start;
    if (!host.ElanListLater(header, start)) {
        return false;
    }
    if (!m_later) {
        m_later = std::make_unique<Later>();
    }
    Later &l = *m_later;
    // (the transform kept while it is the same, byte for byte)
    if (!m_given || (m_transformTouched && std::memcmp(m_given.get(), &transform, sizeof(Transform)) != 0)) {
        // (one the thread is done with, the oldest given, when nothing holds it now; else a new one)
        std::shared_ptr<Transform> t;
        if (!m_transforms.empty() && m_transforms.front().use_count() == 1) {
            t = std::move(m_transforms.front());
            m_transforms.pop_front();
        } else {
            t = std::make_shared<Transform>();
        }
        std::memcpy(static_cast<void *>(t.get()), &transform, sizeof(Transform));
        m_transforms.push_back(t);
        m_given = std::move(t);
    }
    m_transformTouched = false;
    std::unique_ptr<Later::List> made;
    if (!l.spare.empty()) {
        made = std::move(l.spare.back());
        l.spare.pop_back();
    } else {
        made = std::make_unique<Later::List>();
    }
    made->t = m_given;
    const size_t bytes = 32 + static_cast<size_t>(vertexSize) * count;
    const auto unwritten = [&] {
        const uint32_t at = static_cast<uint32_t>(list - ram.data());
        for (uint32_t p = at >> kPinShift, last = static_cast<uint32_t>((at + bytes - 1) >> kPinShift); p <= last; p++) {
            if (m_written[p]) {
                return false;
            }
        }
        return true;
    };
    if (!ram.empty() && list >= ram.data() && list + bytes <= ram.data() + ram.size() && unwritten()) {
        made->from = list;
        made->ramAt = static_cast<uint32_t>(list - ram.data());
        made->ramSize = static_cast<uint32_t>(bytes);
        made->generation = m_pinGeneration;
        Pin(made->ramAt, made->ramSize, 1);
        stats.pinned++;
    } else {
        made->data.assign(list, list + bytes);
        made->from = made->data.data();
        made->ramSize = 0;
    }
    made->vertexSize = vertexSize;
    made->count = count;
    made->rounding = m_rounding;
    made->start = start;
    bool wake;
    {
        std::lock_guard lock(l.mutex);
        l.lists.push_back(std::move(made));
        wake = l.idle;
    }
    if (wake) {
        l.given.notify_one();
    }
    stats.later++;
    return true;
}

Elan::Made Elan::TakeLater() {
    Later &l = *m_later;
    if (l.taken) {
        l.taken->t.reset();
        l.spare.push_back(std::move(l.taken));
    }
    {
        std::unique_lock lock(l.mutex);
        if (l.done.load() == 0) {
            const auto from = std::chrono::steady_clock::now();
            l.WaitMade(lock, [&] { return l.done.load() > 0; });
            stats.waitedNs += static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - from).count());
            stats.waited++;
        }
        l.taken = std::move(l.lists.front());
        l.lists.pop_front();
        l.done.fetch_sub(1);
    }
    if (l.taken->ramSize && l.taken->generation == m_pinGeneration) {
        Pin(l.taken->ramAt, l.taken->ramSize, -1);
    }
    stats.Add(l.taken->stats);
    return {&l.taken->out, l.taken->start, l.taken->end, l.taken->ends};
}

void Elan::DropLater() {
    if (!m_later) {
        return;
    }
    Later &l = *m_later;
    {
        std::unique_lock lock(l.mutex);
        l.dropping.store(true);
        l.WaitMade(lock, [&] { return l.done.load() == l.lists.size(); });
        l.dropping.store(false);
        for (auto &list : l.lists) {
            list->t.reset();
            l.spare.push_back(std::move(list));
        }
        l.lists.clear();
        l.done.store(0);
    }
    UnpinAll();
}

void Elan::Pin(uint32_t offset, uint32_t size, int by) {
    for (uint32_t p = offset >> kPinShift, last = (offset + size - 1) >> kPinShift; p <= last; p++) {
        m_pinned[p] = static_cast<uint16_t>(m_pinned[p] + by);
    }
    m_anyPinned |= by > 0;
}

// (every list given made: none reads the RAM any more. Those not yet taken are no longer counted)
void Elan::UnpinAll() {
    if (m_later) {
        Later &l = *m_later;
        std::unique_lock lock(l.mutex);
        if (l.done.load() != l.lists.size()) {
            stats.pinWaits++;
            const auto from = std::chrono::steady_clock::now();
            l.WaitMade(lock, [&] { return l.done.load() == l.lists.size(); });
            stats.pinWaitNs += static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - from).count());
        }
    }
    if (m_anyPinned) {
        std::fill(m_pinned.begin(), m_pinned.end(), 0);
        m_anyPinned = false;
    }
    m_pinGeneration++;
}

void Elan::Unknown(const char *what, uint32_t value) {
    stats.unknown++;
    static const bool trace = getenv("NAOMICOMP_TRACE_ELAN") != nullptr;
    static int told = 0;
    if (trace && told++ < 40) {
        fprintf(stderr, "elan: %s %08X not known\n", what, value);
    }
}

void Elan::PrintStats() const {
    fprintf(stderr,
            "elan: %llu commands, %llu TA packets, %llu links (%llu texture copies), %llu waits, %llu models, %llu vertex lists "
            "(%llu vertices, %llu lists drawn, %llu clipped, %llu volumes), %llu matrices, %llu lights, %llu projections, %llu materials, %llu not known\n",
            (unsigned long long)stats.commands, (unsigned long long)stats.taPackets, (unsigned long long)stats.links,
            (unsigned long long)stats.textureCopies, (unsigned long long)stats.waits, (unsigned long long)stats.models,
            (unsigned long long)stats.vertexLists, (unsigned long long)stats.vertices, (unsigned long long)stats.drawn, (unsigned long long)stats.clipped, (unsigned long long)stats.volumes, (unsigned long long)stats.matrices,
            (unsigned long long)stats.lights, (unsigned long long)stats.projections, (unsigned long long)stats.materials,
            (unsigned long long)stats.unknown);
    fprintf(stderr, "elan: %llu vertex lists made on the Elan's thread; waited for %llu of them, %.1f ms in all\n", (unsigned long long)stats.later,
            (unsigned long long)stats.waited, static_cast<double>(stats.waitedNs) / 1e6);
    fprintf(stderr, "elan: %llu of them read where they are in its RAM; a write there waited for them %llu times, %.1f ms in all\n",
            (unsigned long long)stats.pinned, (unsigned long long)stats.pinWaits, static_cast<double>(stats.pinWaitNs) / 1e6);
}

void Elan::Serialize(Archive &ar) {
    ar.Mark(0x454C414E);
    ar.Vec(ram);
    if (!ar.Saving() && !ar.Paging()) {
        ramPages.MarkAll(); // (read whole: every page differs from what any rollback state has of it)
    }
    ar.Pod(m_control);
    ar.Pod(m_tiler);
    ar.Pod(m_status);
    ar.Pod(m_irqMask);
    ar.Pod(m_window);
    ar.Pod(transform);
    m_transformTouched = true;
}

} // namespace naomicomp
