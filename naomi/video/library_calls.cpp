// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
#include "library_calls.h"

#include "native_video.h"
#include "wide.h"
#include "../machine/sh4.h"

#include <zlib.h>

#include <bit>
#include <cstdarg>
#include <cstdlib>
#include <cstring>

namespace naomicomp::video {

namespace {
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
    // How many words of the block r4 points at each kind keeps (the sprite record, the descriptor, the quad's vertices)
    constexpr size_t kRecordWords[] = {16, 0, 0, 15, 0, 0};
    constexpr uint32_t kQuadVertexWords = 32;
} // namespace

const char *CallName(CallKind kind) {
    static const char *const names[] = {"sprite", "quad", "model", "texture", "slot", "palette"};
    return kind < CallKind::Count ? names[static_cast<size_t>(kind)] : "?";
}

float LibraryCall::Float(size_t word) const {
    return std::bit_cast<float>(Word(word));
}

uint32_t LibraryCall::Slot() const {
    switch (kind) {
    case CallKind::SpritePut: return Word(0);
    case CallKind::SlotLoad:
    case CallKind::SlotPalette: return r[0];
    default: return 0;
    }
}

LibraryCalls::~LibraryCalls() {
    if (log) {
        fclose(log);
    }
    if (check) {
        fprintf(stderr,
                "video level 2: %llu renders, %llu calls (sprite %llu, quad %llu, model %llu, texture %llu, slot %llu, palette %llu); "
                "%llu calls' output compared with level 1 (%llu words), %llu differ, %llu not found in a scene, %llu never returned; "
                "%llu texture calls checked against their descriptors, %llu differ; %llu of %llu scene words made by the calls\n",
                static_cast<unsigned long long>(renders), static_cast<unsigned long long>(calls),
                static_cast<unsigned long long>(byKind[0]), static_cast<unsigned long long>(byKind[1]),
                static_cast<unsigned long long>(byKind[2]), static_cast<unsigned long long>(byKind[3]),
                static_cast<unsigned long long>(byKind[4]), static_cast<unsigned long long>(byKind[5]),
                static_cast<unsigned long long>(callsChecked), static_cast<unsigned long long>(wordsChecked),
                static_cast<unsigned long long>(callsDiffer), static_cast<unsigned long long>(unmapped),
                static_cast<unsigned long long>(unreturned), static_cast<unsigned long long>(textureCalls),
                static_cast<unsigned long long>(texturesDiffer), static_cast<unsigned long long>(sceneWordsFromCalls),
                static_cast<unsigned long long>(sceneWords));
    }
}

void LibraryCalls::Report(const char *fmt, ...) {
    if (m_reported >= 20) {
        return;
    }
    m_reported++;
    va_list args;
    va_start(args, fmt);
    fprintf(stderr, "video level 2: ");
    vfprintf(stderr, fmt, args);
    fputc('\n', stderr);
    va_end(args);
}

bool LibraryCalls::Install(SH4 &cpu, const std::map<std::string, std::string> &config) {
    if (installed) {
        return true;
    }
    struct Key {
        const char *name;
        CallKind kind;
    } keys[] = {
        {"video_sprite_put", CallKind::SpritePut},     {"video_quad_put", CallKind::QuadPut},
        {"video_model_draw", CallKind::ModelDraw},     {"video_texture_load", CallKind::TextureLoad},
        {"video_slot_load", CallKind::SlotLoad},       {"video_slot_palette", CallKind::SlotPalette},
    };
    m_hooks.clear();
    for (const Key &k : keys) {
        const auto it = config.find(k.name);
        if (it == config.end()) {
            continue;
        }
        // (several routines of a kind: space-separated)
        size_t from = 0;
        uint8_t entry = 0;
        while (from < it->second.size()) {
            size_t end = it->second.find(' ', from);
            if (end == std::string::npos) {
                end = it->second.size();
            }
            uint32_t address = 0, bytes = 0, crc = 0;
            if (end > from && ParseHook(it->second.substr(from, end - from), address, bytes, crc) && SH4::IsRam(address) &&
                static_cast<uint32_t>(crc32(0, cpu.ram + (address & (SH4::kRamSize - 1)), bytes)) == crc) {
                m_hooks.push_back(std::make_unique<Hook>(Hook{this, k.kind, entry, address}));
            }
            entry++;
            from = end + 1;
        }
    }
    if (m_hooks.empty()) {
        return false;
    }
    for (const auto &h : m_hooks) {
        cpu.SetNativeCall(h->address, Entry, h.get());
    }
    m_cpu = &cpu;
    cpu.sqWatch = StoreQueue;
    cpu.sqWatchContext = this;
    check = check || getenv("NAOMICOMP_VIDEO_L2") || getenv("NAOMICOMP_VIDEO_SHADOW");
    if (const char *path = getenv("NAOMICOMP_VIDEO_CALLS"); path && !log) {
        log = fopen(path, "w");
    }
    installed = true;
    return true;
}

void LibraryCalls::Uninstall() {
    RestoreCull();
    if (!installed) {
        return;
    }
    for (const auto &h : m_hooks) {
        m_cpu->ClearNativeCall(h->address);
    }
    Reset();
    m_cpu->sqWatch = nullptr;
    installed = false;
}

void LibraryCalls::Reset() {
    m_cullOpen = 0; // (a saved state loaded: its RAM has its own rectangle)
    m_cullSaved[0] = 0;
    for (const auto &[address, count] : m_returns) {
        (void)count;
        if (m_cpu) {
            m_cpu->ClearNativeCall(address);
        }
    }
    m_returns.clear();
    m_open.clear();
    m_calls.clear();
    m_segments.clear();
}

void LibraryCalls::SceneOpened(uint32_t base) {
    RestoreCull();
    // (anything still open belongs to the scene before: a return that was never seen)
    while (!m_open.empty()) {
        unreturned++;
        Close(m_open.size() - 1);
    }
    m_base = base;
    m_calls[base].clear();
    m_segments[base].clear();
}

void LibraryCalls::ListQueued(uint32_t base, uint32_t ram, uint32_t bytes, uint32_t sceneWord) {
    m_segments[base].push_back({ram & 0x1FFFFFFFu, bytes, sceneWord});
}

void LibraryCalls::VideoMemoryWritten(uint32_t offset, uint32_t bytes) {
    for (const Open &o : m_open) {
        LibraryCall &c = m_calls[o.base][o.index];
        c.vramFirst = std::min(c.vramFirst, offset);
        c.vramEnd = std::max(c.vramEnd, offset + bytes);
    }
}

void LibraryCalls::StoreQueue(void *context, uint32_t address) {
    LibraryCalls &self = *static_cast<LibraryCalls *>(context);
    for (const Open &o : self.m_open) {
        LibraryCall &c = self.m_calls[o.base][o.index];
        c.ramFirst = std::min(c.ramFirst, address);
        c.ramEnd = std::max(c.ramEnd, address + 32);
    }
}

bool LibraryCalls::Entry(SH4 &cpu, void *context) {
    const Hook &h = *static_cast<Hook *>(context);
    LibraryCalls &self = *h.self;
    if (!self.m_video.SceneIsOpen()) {
        return false; // (no scene being built: nothing it draws reaches a frame the records give)
    }
    if (h.kind == CallKind::QuadPut || h.kind == CallKind::SpritePut) {
        self.RestoreCull(); // (a model draw whose return was not seen: the sprites are placed by the board's rectangle)
    }
    std::vector<LibraryCall> &list = self.m_calls[self.m_base];
    LibraryCall c;
    c.kind = h.kind;
    c.entry = h.entry;
    c.caller = cpu.PR;
    c.sp = cpu.R[15];
    for (int i = 0; i < 4; i++) {
        c.r[i] = cpu.R[4 + i];
        c.f[i] = cpu.fr[4 + i];
        c.stack[i] = cpu.Read32(cpu.R[15] + 4u * i);
    }
    size_t words = kRecordWords[static_cast<size_t>(h.kind)];
    uint32_t from = c.r[0];
    if (h.kind == CallKind::QuadPut) {
        // (the vertices the game worked out: r4 when it points at RAM (CvS2), else r5's block (MvC2's text))
        from = SH4::IsRam(c.r[0]) ? c.r[0] : c.r[1];
        words = SH4::IsRam(from) ? kQuadVertexWords : 0;
    }
    if (words && SH4::IsRam(from)) {
        c.record.resize(words);
        for (size_t i = 0; i < words; i++) {
            c.record[i] = cpu.Read32(from + 4u * static_cast<uint32_t>(i));
        }
    }
    if (h.kind == CallKind::ModelDraw) {
        for (int i = 0; i < 16; i++) {
            c.matrix[i] = std::bit_cast<float>(cpu.xf[i]);
        }
        if (self.cullSide > 0 && self.cullRect) {
            if (self.m_cullOpen++ == 0) {
                for (uint32_t i = 0; i < 4; i++) {
                    self.m_cullSaved[i] = cpu.Read32(self.cullRect + 4 * i);
                }
                const float width = std::bit_cast<float>(self.m_cullSaved[0]), left = std::bit_cast<float>(self.m_cullSaved[2]);
                cpu.Write32(self.cullRect, std::bit_cast<uint32_t>(width + 2.0f * static_cast<float>(self.cullSide)));
                cpu.Write32(self.cullRect + 8, std::bit_cast<uint32_t>(left - static_cast<float>(self.cullSide)));
            }
            c.wideCull = true;
        }
    }
    c.opaqueFirst = c.opaqueEnd = static_cast<uint32_t>(self.m_video.OpenSceneWords());
    self.calls++;
    self.byKind[static_cast<size_t>(h.kind)]++;
    list.push_back(std::move(c));
    self.m_open.push_back({self.m_base, list.size() - 1});
    // (its return: the address it goes back to, as a block starts there)
    const uint32_t back = cpu.PR & 0x1FFFFFFFu;
    if (self.m_returns[back]++ == 0) {
        if (cpu.HasNativeCall(back)) {
            // (something native is there already: the call is closed at the next one instead)
            self.m_returns[back] = 1u << 30;
        } else {
            cpu.SetNativeCall(back, Return, &self);
        }
    }
    return false;
}

bool LibraryCalls::Return(SH4 &cpu, void *context) {
    LibraryCalls &self = *static_cast<LibraryCalls *>(context);
    const uint32_t at = cpu.PC & 0x1FFFFFFFu;
    // (the innermost call waiting here whose stack is back where it was)
    for (size_t i = self.m_open.size(); i-- > 0;) {
        const LibraryCall &c = self.m_calls[self.m_open[i].base][self.m_open[i].index];
        if ((c.caller & 0x1FFFFFFFu) == at && c.sp == cpu.R[15]) {
            // (and those opened inside it that never came back)
            while (self.m_open.size() > i + 1) {
                self.unreturned++;
                self.Close(self.m_open.size() - 1);
            }
            self.Close(i);
            break;
        }
    }
    return false;
}

void LibraryCalls::RestoreCull() {
    if (m_cullOpen > 0 || m_cullSaved[0]) {
        if (m_cpu && cullRect && m_cullSaved[0]) {
            for (uint32_t i = 0; i < 4; i++) {
                m_cpu->Write32(cullRect + 4 * i, m_cullSaved[i]);
            }
        }
        m_cullOpen = 0;
        m_cullSaved[0] = 0;
    }
}

void LibraryCalls::Close(size_t open) {
    const Open o = m_open[open];
    m_open.erase(m_open.begin() + static_cast<std::ptrdiff_t>(open));
    LibraryCall &c = m_calls[o.base][o.index];
    c.returned = true;
    if (c.wideCull && m_cullOpen > 0 && --m_cullOpen == 0) {
        RestoreCull();
    }
    const uint32_t back = c.caller & 0x1FFFFFFFu;
    if (const auto it = m_returns.find(back); it != m_returns.end() && it->second < (1u << 30) && --it->second == 0) {
        m_cpu->ClearNativeCall(back);
        m_returns.erase(it);
    }
    c.opaqueEnd = o.base == m_base ? static_cast<uint32_t>(m_video.OpenSceneWords()) : c.opaqueFirst;
    if (check) {
        // (what it wrote, as it is now: level 1 must get these words)
        c.output.clear();
        if (const std::vector<uint32_t> *scene = m_video.OpenScene(); scene && c.opaqueEnd <= scene->size()) {
            c.output.assign(scene->begin() + c.opaqueFirst, scene->begin() + c.opaqueEnd);
        }
        if (c.ramEnd > c.ramFirst && SH4::IsRam(c.ramFirst | 0x80000000u)) {
            for (uint32_t a = c.ramFirst; a < c.ramEnd; a += 4) {
                c.output.push_back(m_cpu->Read32(a | 0x80000000u));
            }
        }
    }
}

void LibraryCalls::TakeFrame(uint32_t base, const std::vector<uint32_t> &renderData, uint64_t frame, std::vector<LibraryCall> &out) {
    RestoreCull();
    out.clear();
    const auto it = m_calls.find(base);
    if (it == m_calls.end()) {
        return;
    }
    out.swap(it->second);
    m_calls.erase(it);
    std::vector<Segment> segments;
    if (const auto s = m_segments.find(base); s != m_segments.end()) {
        segments.swap(s->second);
        m_segments.erase(s);
    }
    renders++;
    uint64_t made = 0;
    for (LibraryCall &c : out) {
        if (c.ramEnd > c.ramFirst) {
            for (const Segment &s : segments) {
                if (c.ramFirst >= s.ram && c.ramEnd <= s.ram + s.bytes) {
                    c.sceneFirst = s.word + (c.ramFirst - s.ram) / 4;
                    c.sceneEnd = c.sceneFirst + (c.ramEnd - c.ramFirst) / 4;
                    c.mapped = c.sceneEnd <= renderData.size();
                    break;
                }
            }
        }
        const uint32_t first = c.opaqueEnd > c.opaqueFirst ? c.opaqueFirst : c.mapped ? c.sceneFirst : ~0u;
        if (first < renderData.size()) {
            const unsigned type = renderData[first] >> 29;
            if (type == 4 || type == 5) {
                c.list = static_cast<int>((renderData[first] >> 24) & 7);
            }
        }
        made += (c.opaqueEnd - c.opaqueFirst) + (c.mapped ? c.sceneEnd - c.sceneFirst : 0);
        if (check) {
            if (c.kind == CallKind::TextureLoad && !c.record.empty()) {
                textureCalls++;
                // (the descriptor's place and size; by DMA a load's bytes are queued whole, by the CPU the copy routine
                // writes them: either way level 1 saw those bytes go there)
                const uint32_t want = c.TextureAddress() & 0x00FFFFFFu, bytes = c.TextureBytes();
                if (c.vramFirst != want || c.vramEnd != want + bytes) {
                    texturesDiffer++;
                    Report("frame %llu: texture load from %08X: descriptor %06X + %X, video memory written %06X..%06X",
                           static_cast<unsigned long long>(frame), c.caller, want, bytes, c.vramFirst, c.vramEnd);
                }
            }
            if (!c.returned) {
                continue;
            }
            const uint32_t opaque = c.opaqueEnd - c.opaqueFirst;
            const uint32_t ram = c.ramEnd > c.ramFirst ? (c.ramEnd - c.ramFirst) / 4 : 0;
            if (!opaque && !ram) {
                continue;
            }
            if (ram && !c.mapped) {
                unmapped++;
                Report("frame %llu: a %s call from %08X wrote RAM %08X..%08X, not in any list handed to the TA",
                       static_cast<unsigned long long>(frame), CallName(c.kind), c.caller, c.ramFirst, c.ramEnd);
                continue;
            }
            callsChecked++;
            wordsChecked += opaque + ram;
            bool same = c.output.size() == opaque + ram && c.opaqueEnd <= renderData.size();
            for (uint32_t i = 0; same && i < opaque; i++) {
                same = renderData[c.opaqueFirst + i] == c.output[i];
            }
            for (uint32_t i = 0; same && i < ram; i++) {
                same = renderData[c.sceneFirst + i] == c.output[opaque + i];
            }
            if (!same) {
                callsDiffer++;
                Report("frame %llu: a %s call from %08X: its output (%u opaque words at %u, %u at %u) is not what level 1 has there",
                       static_cast<unsigned long long>(frame), CallName(c.kind), c.caller, opaque, c.opaqueFirst, ram, c.sceneFirst);
            }
        }
    }
    sceneWords += renderData.size();
    sceneWordsFromCalls += made;
    if (log) {
        fprintf(log, "render %llu: %zu calls, %zu words\n", static_cast<unsigned long long>(frame), out.size(), renderData.size());
        for (const LibraryCall &c : out) {
            fprintf(log, "  %s%u from %08X r4 %08X r5 %08X r6 %08X r7 %08X fr4 %g fr5 %g sp %08X %08X", CallName(c.kind), c.entry, c.caller,
                    c.r[0], c.r[1], c.r[2], c.r[3], std::bit_cast<float>(c.f[0]), std::bit_cast<float>(c.f[1]), c.stack[0], c.stack[1]);
            if (c.opaqueEnd > c.opaqueFirst) {
                fprintf(log, " opaque %u..%u", c.opaqueFirst, c.opaqueEnd);
            }
            if (c.mapped) {
                fprintf(log, " words %u..%u", c.sceneFirst, c.sceneEnd);
            } else if (c.ramEnd > c.ramFirst) {
                fprintf(log, " ram %08X..%08X (not in the scene)", c.ramFirst, c.ramEnd);
            }
            if (c.vramEnd > c.vramFirst) {
                fprintf(log, " vram %06X..%06X", c.vramFirst, c.vramEnd);
            }
            fprintf(log, " list %d", c.list);
            Box box;
            if (c.opaqueEnd > c.opaqueFirst) {
                box.Add(OutputBox(renderData, c.opaqueFirst, c.opaqueEnd));
            }
            if (c.mapped) {
                box.Add(OutputBox(renderData, c.sceneFirst, c.sceneEnd));
            }
            if (!box.empty) {
                fprintf(log, " box %.0f,%.0f..%.0f,%.0f", box.left, box.top, box.right, box.bottom);
            }
            if (!c.record.empty()) {
                fprintf(log, " [");
                for (size_t i = 0; i < c.record.size(); i++) {
                    fprintf(log, i ? " %08X" : "%08X", c.record[i]);
                }
                fprintf(log, "]");
            }
            if (c.kind == CallKind::ModelDraw) {
                fprintf(log, " m %g %g %g %g / %g %g %g %g / %g %g %g %g / %g %g %g %g", c.matrix[0], c.matrix[1], c.matrix[2], c.matrix[3],
                        c.matrix[4], c.matrix[5], c.matrix[6], c.matrix[7], c.matrix[8], c.matrix[9], c.matrix[10], c.matrix[11],
                        c.matrix[12], c.matrix[13], c.matrix[14], c.matrix[15]);
            }
            fputc('\n', log);
        }
    }
}

} // namespace naomicomp::video
