// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
//
// Online play's rollback: the game kept and put back (rollback.h)
#include "rollback.h"

#include "../machine/naomi.h"
#include "../runtime/session.h"
#include "../runtime/soundtrack.h"
#include "../runtime/state.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <iterator>
#include <iterator>

namespace naomicomp::rollback {

namespace {
    // Keep's and PutBack's parts after the board's (the board is Naomi::Serialize)
    void Rest(Naomi &naomi, Archive &ar) {
        ar.Pod(naomi.mie.eeprom.data);
        session::State(ar);
        session::RollbackState(ar);
        ar.Pod(TheSoundtrack().state); // (the custom soundtrack's song, where the game is in it)
    }

    // The board read from `ar`, with the pages of translated code that the state has the same kept as they are: one the
    // state has the same is not looked through again, block by block, as SH4::Serialize asks for all of them (a state
    // put back every frame, as run-ahead does, cost 3 ms of it)
    void ReadBoard(Naomi &naomi, Archive &ar) {
        constexpr size_t kPage = 4096;
        SH4 &cpu = naomi.cpu;
        static thread_local std::vector<uint8_t> before;
        before.clear();
        for (size_t page = 0; page < SH4::kPages; page++) {
            if (cpu.codeMark[page]) {
                before.insert(before.end(), naomi.ram.begin() + static_cast<ptrdiff_t>(page * kPage),
                              naomi.ram.begin() + static_cast<ptrdiff_t>((page + 1) * kPage));
            }
        }
        static thread_local std::vector<uint32_t> epochs;
        epochs.assign(std::begin(cpu.pageEpoch), std::end(cpu.pageEpoch));
        naomi.Serialize(ar);
        const uint8_t *was = before.data();
        for (size_t page = 0; page < SH4::kPages; page++) {
            if (cpu.codeMark[page]) {
                if (std::memcmp(was, naomi.ram.data() + page * kPage, kPage) == 0) {
                    cpu.pageEpoch[page] = epochs[page];
                    ++cpu.codeNow;
                }
                was += kPage;
            }
        }
    }

    bool Env(const char *name) {
        const char *v = getenv(name);
        return v && *v && strcmp(v, "0") != 0;
    }

    size_t PageBytes(size_t size, size_t page) {
        return std::min<size_t>(4096, size - (page << 12));
    }

    // The large memories a page at a time (State)
    struct Pager : Archive::Paged {
        explicit Pager(Naomi &n)
            : naomi(n) {}
        Naomi &naomi;
        std::vector<PageTrack> tracks;
        std::vector<State::Memory> *keeping = nullptr;   // (Keep)
        std::vector<Undo::Memory> *undo = nullptr;       // (Keep's, if it can be taken back)
        const std::vector<State::Memory> *from = nullptr; // (PutBack)
        const std::vector<State::Memory> *against = nullptr; // (Same)
        bool same = true;
        size_t next = 0;
        uint64_t pagesCopied = 0;

        // (asked again each time: a memory read can be made again at another size)
        const PageTrack *Track(const void *memory, size_t size) {
            tracks = naomi.PageTracks();
            session::PageTracks(tracks);
            for (const PageTrack &t : tracks) {
                if (t.data == memory && t.size == size) {
                    return &t;
                }
            }
            return nullptr;
        }
        bool Save(const void *memory, size_t size, size_t at) override {
            const PageTrack *t = Track(memory, size);
            if (!t) {
                return false;
            }
            if (against) {
                same = same && next < against->size() && IsAs(*t, size, at, (*against)[next]);
                next++;
                return true;
            }
            if (next == keeping->size()) {
                keeping->emplace_back();
            }
            State::Memory &m = (*keeping)[next++];
            t->Fold();
            const size_t pages = t->Pages();
            const bool same = m.id == t->id && m.bytes.size() == size && m.gen.size() == pages;
            Undo::Memory *back = undo && next <= undo->size() ? &(*undo)[next - 1] : nullptr;
            if (back) {
                back->whole = !same;
                back->was.at = m.at;
                back->was.id = m.id;
                if (!same) {
                    back->was = std::move(m);
                    m = {};
                }
            }
            if (same) {
                for (size_t p = 0; p < pages; p++) {
                    if (m.gen[p] != t->gen[p]) {
                        if (back) {
                            const uint8_t *was = m.bytes.data() + (p << 12);
                            if (std::memcmp(was, t->data + (p << 12), PageBytes(size, p)) == 0) {
                                m.gen[p] = t->gen[p]; // (written, with what was there: nothing to keep)
                                continue;
                            }
                            back->pages.push_back(static_cast<uint32_t>(p));
                            back->gen.push_back(m.gen[p]);
                            back->bytes.insert(back->bytes.end(), was, was + PageBytes(size, p));
                        }
                        std::memcpy(m.bytes.data() + (p << 12), t->data + (p << 12), PageBytes(size, p));
                        m.gen[p] = t->gen[p];
                        pagesCopied++;
                    }
                }
            } else {
                m.bytes.assign(t->data, t->data + size);
                m.gen.assign(t->gen, t->gen + pages);
                m.id = t->id;
                pagesCopied += pages;
            }
            m.at = at;
            return true;
        }
        static bool IsAs(const PageTrack &t, size_t size, size_t at, const State::Memory &m) {
            t.Fold();
            const size_t pages = t.Pages();
            if (m.at != at || m.id != t.id || m.bytes.size() != size || m.gen.size() != pages) {
                return false;
            }
            for (size_t p = 0; p < pages; p++) {
                if (m.gen[p] != t.gen[p] && std::memcmp(m.bytes.data() + (p << 12), t.data + (p << 12), PageBytes(size, p)) != 0) {
                    return false;
                }
            }
            return true;
        }
        bool Load(void *memory, size_t size, size_t at, bool whole) override {
            if (next >= from->size() || (*from)[next].at != at || (*from)[next].bytes.size() != size) {
                return false;
            }
            const State::Memory &m = (*from)[next++];
            const PageTrack *t = Track(memory, size);
            if (!t) {
                std::memcpy(memory, m.bytes.data(), size); // (not this board's memory as it was kept: whole)
                return true;
            }
            t->Fold();
            const size_t pages = t->Pages();
            if (!whole && m.id == t->id && m.gen.size() == pages) {
                // (a page restored is written: its count moves on, past any a state has, so no state takes it as its own)
                for (size_t p = 0; p < pages; p++) {
                    if (m.gen[p] != t->gen[p]) {
                        std::memcpy(t->data + (p << 12), m.bytes.data() + (p << 12), PageBytes(size, p));
                        t->gen[p]++;
                        pagesCopied++;
                    }
                }
            } else {
                std::memcpy(t->data, m.bytes.data(), size);
                for (size_t p = 0; p < pages; p++) {
                    t->gen[p]++;
                }
                pagesCopied += pages;
            }
            return true;
        }
    };

    const char *MemoryName(uint64_t id) {
        switch (id & 7) {
        case 1: return "main RAM";
        case 2: return "sound RAM";
        case 3: return "video memory";
        case 4: return "the native video's memory";
        case 6: return "the geometry chip's RAM";
        case 5: return "the training session's round start";
        default: return "?";
        }
    }
} // namespace

void Keep(Naomi &naomi, std::vector<uint8_t> &data, std::vector<Archive::Span> *large) {
    data.clear(); // (its room kept: the next frame's copy goes into it)
    Archive ar(data, true);
    if (large) {
        large->clear();
        ar.large = large;
    }
    naomi.Serialize(ar); // (the controls, the C++ BIOS and the sound driver's time in it, since state version 4)
    Rest(naomi, ar);
}

bool PutBack(Naomi &naomi, const std::vector<uint8_t> &data) {
    std::vector<uint8_t> &from = const_cast<std::vector<uint8_t> &>(data); // (an Archive that reads does not change it)
    Archive ar(from, false);
    ReadBoard(naomi, ar);
    Rest(naomi, ar);
    return ar.Ok();
}

bool Renew(Naomi &naomi, std::vector<uint8_t> &data, uint32_t version) {
    Archive ar(data, false);
    ar.version = version;
    ReadBoard(naomi, ar);
    Rest(naomi, ar);
    if (!ar.Ok() || !ar.AtEnd()) {
        return false;
    }
    if (version != kStateVersion) {
        Keep(naomi, data);
    }
    return true;
}

void KeepAs(Naomi &naomi, std::vector<uint8_t> &data, uint32_t version) {
    data.clear();
    Archive ar(data, true);
    ar.version = version;
    naomi.Serialize(ar);
    Rest(naomi, ar);
}

namespace {
    void KeepInto(Naomi &naomi, State &state, std::vector<Undo::Memory> *undo);
}

void Keep(Naomi &naomi, State &state) {
    KeepInto(naomi, state, nullptr);
}

namespace {
void Begin(State &state, Undo &undo) {
    undo.data.swap(state.data);
    undo.memories.resize(state.memories.size());
    for (Undo::Memory &m : undo.memories) {
        m.whole = false;
        m.was = {};
        m.pages.clear();
        m.gen.clear();
        m.bytes.clear();
    }
}
} // namespace

void Keep(Naomi &naomi, State &state, Undo &undo) {
    Begin(state, undo);
    KeepInto(naomi, state, &undo.memories);
}

void Keep(const State &from, State &state, Undo &undo) {
    Begin(state, undo);
    state.data = from.data;
    const size_t had = state.memories.size(), has = from.memories.size();
    state.memories.resize(std::max(had, has));
    for (size_t k = 0; k < std::max(had, has); k++) {
        State::Memory &m = state.memories[k];
        Undo::Memory *back = k < had ? &undo.memories[k] : nullptr;
        const State::Memory *is = k < has ? &from.memories[k] : nullptr;
        if (!back || !is || m.id != is->id || m.bytes.size() != is->bytes.size() || m.gen.size() != is->gen.size()) {
            if (back) {
                back->whole = true;
                back->was = std::move(m);
            }
            m = is ? *is : State::Memory{};
            continue;
        }
        back->was.at = m.at;
        back->was.id = m.id;
        for (size_t p = 0; p < is->gen.size(); p++) {
            if (m.gen[p] == is->gen[p]) {
                continue;
            }
            uint8_t *const was = m.bytes.data() + (p << 12);
            const uint8_t *const now = is->bytes.data() + (p << 12);
            const size_t n = PageBytes(m.bytes.size(), p);
            if (std::memcmp(was, now, n) != 0) {
                back->pages.push_back(static_cast<uint32_t>(p));
                back->gen.push_back(m.gen[p]);
                back->bytes.insert(back->bytes.end(), was, was + n);
                std::memcpy(was, now, n);
            }
            m.gen[p] = is->gen[p];
        }
        m.at = is->at;
    }
    state.memories.resize(has);
}

bool Same(Naomi &naomi, const State &state) {
    if (state.memories.empty()) {
        return false; // (nothing kept, or kept whole: NAOMICOMP_FULL_STATES)
    }
    static thread_local std::vector<uint8_t> data;
    data.clear();
    Archive ar(data, true);
    Pager pager(naomi);
    pager.against = &state.memories;
    ar.paged = &pager;
    naomi.Serialize(ar);
    Rest(naomi, ar);
    return pager.same && pager.next == state.memories.size() && data == state.data;
}

void Back(State &state, Undo &undo) {
    state.data.swap(undo.data);
    state.memories.resize(undo.memories.size());
    for (size_t k = 0; k < undo.memories.size(); k++) {
        Undo::Memory &from = undo.memories[k];
        State::Memory &m = state.memories[k];
        if (from.whole) {
            m = std::move(from.was);
            continue;
        }
        m.at = from.was.at;
        m.id = from.was.id;
        const uint8_t *bytes = from.bytes.data();
        for (size_t i = 0; i < from.pages.size(); i++) {
            const size_t page = from.pages[i], n = PageBytes(m.bytes.size(), page);
            std::memcpy(m.bytes.data() + (page << 12), bytes, n);
            m.gen[page] = from.gen[i];
            bytes += n;
        }
    }
}

size_t Undo::Bytes() const {
    size_t n = data.size();
    for (const Memory &m : memories) {
        n += m.was.bytes.size() + m.bytes.size() + m.pages.size() * 8;
    }
    return n;
}

namespace {
void KeepInto(Naomi &naomi, State &state, std::vector<Undo::Memory> *undo) {
    static const bool full = Env("NAOMICOMP_FULL_STATES"), verify = Env("NAOMICOMP_ROLLBACK_VERIFY");
    if (full) {
        for (size_t k = 0; undo && k < undo->size(); k++) {
            (*undo)[k].whole = true;
            (*undo)[k].was = std::move(state.memories[k]);
        }
        state.memories.clear();
        Keep(naomi, state.data);
        return;
    }
    state.data.clear();
    Archive ar(state.data, true);
    Pager pager(naomi);
    pager.keeping = &state.memories;
    pager.undo = undo;
    ar.paged = &pager;
    naomi.Serialize(ar);
    Rest(naomi, ar);
    for (size_t k = pager.next; undo && k < undo->size(); k++) { // (memories this state has not)
        (*undo)[k].whole = true;
        (*undo)[k].was = std::move(state.memories[k]);
    }
    state.memories.resize(pager.next);
    if (verify) {
        static std::vector<uint8_t> whole, mine;
        Keep(naomi, whole);
        Whole(state, mine);
        static int told = 0;
        if (mine != whole && told < 3) {
            told++;
            size_t at = 0;
            while (at < mine.size() && at < whole.size() && mine[at] == whole[at]) {
                at++;
            }
            fprintf(stderr, "rollback verify: frame %llu: a state kept a page at a time differs from the whole one at byte %zu (sizes %zu, %zu)\n",
                    static_cast<unsigned long long>(naomi.frame), at, mine.size(), whole.size());
            size_t inserted = 0;
            for (const State::Memory &m : state.memories) {
                const size_t first = m.at + inserted;
                if (at >= first && at < first + m.bytes.size()) {
                    fprintf(stderr, "  in %s, offset %08zX (page %zu): a write that did not mark its page\n", MemoryName(m.id), at - first,
                            (at - first) >> 12);
                }
                inserted += m.bytes.size();
            }
        }
    }
}
} // namespace

bool PutBack(Naomi &naomi, const State &state) {
    if (state.memories.empty()) {
        return PutBack(naomi, state.data);
    }
    static const bool verify = Env("NAOMICOMP_ROLLBACK_VERIFY");
    std::vector<uint8_t> &from = const_cast<std::vector<uint8_t> &>(state.data); // (an Archive that reads does not change it)
    Archive ar(from, false);
    Pager pager(naomi);
    pager.from = &state.memories;
    ar.paged = &pager;
    ReadBoard(naomi, ar);
    Rest(naomi, ar);
    if (verify) {
        static int told = 0;
        for (const State::Memory &m : state.memories) {
            std::vector<PageTrack> tracks = naomi.PageTracks();
            session::PageTracks(tracks);
            for (const PageTrack &t : tracks) {
                if (t.id == m.id && t.size == m.bytes.size() && std::memcmp(t.data, m.bytes.data(), t.size) != 0 && told < 3) {
                    told++;
                    size_t at = 0;
                    while (t.data[at] == m.bytes[at]) {
                        at++;
                    }
                    fprintf(stderr, "rollback verify: frame %llu: put back a page at a time, %s differs from the state at offset %08zX (page %zu)\n",
                            static_cast<unsigned long long>(naomi.frame), MemoryName(m.id), at, at >> 12);
                }
            }
        }
    }
    return ar.Ok() && pager.next == state.memories.size();
}

void Whole(const State &state, std::vector<uint8_t> &data) {
    data.clear();
    size_t from = 0;
    for (const State::Memory &m : state.memories) {
        data.insert(data.end(), state.data.begin() + static_cast<ptrdiff_t>(from), state.data.begin() + static_cast<ptrdiff_t>(m.at));
        data.insert(data.end(), m.bytes.begin(), m.bytes.end());
        from = m.at;
    }
    data.insert(data.end(), state.data.begin() + static_cast<ptrdiff_t>(from), state.data.end());
}

namespace {
uint32_t HashOf(const Naomi &naomi, uint32_t part, uint32_t parts) {
    // (two lanes of 64-bit words, for speed: 40 MB a hash)
    uint64_t a = 0x9E3779B97F4A7C15ull, b = 0xC2B2AE3D27D4EB4Full;
    for (const std::vector<uint8_t> *memory : {&naomi.ram, &naomi.soundRam}) {
        const uint64_t *w = reinterpret_cast<const uint64_t *>(memory->data());
        const size_t words = memory->size() / 8 / parts;
        for (size_t i = words * part; i + 1 < words * (part + 1); i += 2) {
            a = (a ^ w[i]) * 0x9E3779B97F4A7C15ull;
            b = (b ^ w[i + 1]) * 0xC2B2AE3D27D4EB4Full;
        }
    }
    uint64_t h = a ^ (b << 1) ^ (b >> 63);
    const auto mix = [&h](uint64_t v) { h = (h ^ v) * 0x100000001B3ull; };
    for (const uint32_t r : naomi.cpu.R) {
        mix(r);
    }
    mix(naomi.cpu.PC);
    mix(naomi.cpu.cycles);
    mix(naomi.frame);
    return static_cast<uint32_t>(h ^ (h >> 32));
}
} // namespace

uint32_t Hash(const Naomi &naomi) {
    return HashOf(naomi, 0, 1);
}

uint32_t HashPart(const Naomi &naomi, uint32_t part) {
    return HashOf(naomi, part % kHashParts, kHashParts);
}

void Copy(const State &from, State &to) {
    to.data = from.data;
    to.memories.resize(from.memories.size());
    for (size_t k = 0; k < from.memories.size(); k++) {
        const State::Memory &a = from.memories[k];
        State::Memory &b = to.memories[k];
        if (a.id != b.id || a.bytes.size() != b.bytes.size() || a.gen.size() != b.gen.size()) {
            b = a;
            continue;
        }
        b.at = a.at;
        for (size_t p = 0; p < a.gen.size(); p++) {
            if (a.gen[p] != b.gen[p]) {
                std::memcpy(b.bytes.data() + (p << 12), a.bytes.data() + (p << 12), PageBytes(a.bytes.size(), p));
                b.gen[p] = a.gen[p];
            }
        }
    }
}

std::vector<uint8_t> BoardMemories(Naomi &naomi) {
    std::vector<uint8_t> out;
    const auto put = [&out](const uint8_t *data, size_t size) {
        for (int i = 0; i < 4; i++) {
            out.push_back(static_cast<uint8_t>(size >> (i * 8)));
        }
        out.insert(out.end(), data, data + size);
    };
    put(naomi.mainEeprom.data.data(), naomi.mainEeprom.data.size());
    put(naomi.mie.eeprom.data.data(), naomi.mie.eeprom.data.size());
    put(naomi.sram.data(), naomi.sram.size());
    return out;
}

bool TakeBoardMemories(Naomi &naomi, const std::vector<uint8_t> &memories) {
    uint8_t *const into[3] = {naomi.mainEeprom.data.data(), naomi.mie.eeprom.data.data(), naomi.sram.data()};
    const size_t sizes[3] = {naomi.mainEeprom.data.size(), naomi.mie.eeprom.data.size(), naomi.sram.size()};
    // (checked whole first, then taken)
    size_t at = 0;
    for (int part = 0; part < 3; part++) {
        if (at + 4 > memories.size()) {
            return false;
        }
        const size_t size = memories[at] | memories[at + 1] << 8 | memories[at + 2] << 16 | static_cast<size_t>(memories[at + 3]) << 24;
        if (size != sizes[part] || at + 4 + size > memories.size()) {
            return false;
        }
        at += 4 + size;
    }
    at = 0;
    for (int part = 0; part < 3; part++) {
        std::memcpy(into[part], memories.data() + at + 4, sizes[part]);
        at += 4 + sizes[part];
    }
    return true;
}

} // namespace naomicomp::rollback
