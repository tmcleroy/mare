// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp; from cps2recomp: https://github.com/tmcleroy/cps2recomp
//
// Save states: one description of a piece of state serves both to write it and to read it back.
//
//   void Thing::Serialize(Archive &ar) { ar.Pod(m_counter); ar.Vec(m_bytes); }
//
// A state is read back by any build that knows its version (the header carries the game and a version; the sizes of
// everything written must be the same, or read by Archive::version as they were).
#pragma once

#include <cstdint>
#include <cstring>
#include <type_traits>
#include <vector>

namespace naomicomp {

// The save states' version (their files' header, "naomicomp state N", and match replays'): 4 since the board's part
// has the I/O board's controls and the C++ BIOS's interrupt entry (Naomi::Serialize), 5 since it has where the
// controls' last poll was answered. Raised whenever what is written changes for every game
inline constexpr uint32_t kStateVersion = 5;

class Archive {
public:
    Archive(std::vector<uint8_t> &data, bool saving)
        : m_data(data)
        , m_saving(saving) {}

    // The version of the save state being read, where the port knows it (0: as this build writes): a part added
    // since is read only from states that have it
    uint32_t version = 0;

    // Saving: where the large memories (256 KB or more) are in what is written, for who compares states (port/state_ring.h)
    struct Span {
        size_t offset = 0, size = 0;
    };
    std::vector<Span> *large = nullptr;

    // Rollback's states (port/rollback.h): the large memories that are kept a page at a time are handed to `paged`,
    // which takes them (true) or leaves them to be written or read here as usual (false). `at` is where in the bytes
    // the memory would be
    struct Paged {
        virtual bool Save(const void *memory, size_t size, size_t at) = 0;
        // (`whole`: the memory was made again to the state's size, so nothing of it is the state's yet)
        virtual bool Load(void *memory, size_t size, size_t at, bool whole) = 0;
        virtual ~Paged() = default;
    };
    Paged *paged = nullptr;
    // Read from a state kept a page at a time: what put back only the pages that differ has moved their counts on
    // already, so the memories' owners need not count every page as changed
    bool Paging() const {
        return paged != nullptr;
    }

    bool Saving() const {
        return m_saving;
    }
    // False once something read did not fit what was written
    bool Ok() const {
        return m_ok;
    }
    // Reading: nothing is left
    bool AtEnd() const {
        return m_at == m_data.size();
    }
    void Bytes(void *p, size_t size) {
        if (paged && m_saving && size >= 256 * 1024 && paged->Save(p, size, m_data.size())) {
            return;
        }
        if (m_saving) {
            if (large && size >= 256 * 1024) {
                large->push_back({m_data.size(), size});
            }
            const uint8_t *bytes = static_cast<const uint8_t *>(p);
            m_data.insert(m_data.end(), bytes, bytes + size);
        } else if (m_ok && size <= m_data.size() - m_at) { // (after a part that did not fit, nothing more is read)
            memcpy(p, &m_data[m_at], size);
            m_at += size;
        } else {
            m_ok = false;
        }
    }
    // A plain value or structure (no pointers into what is not saved)
    template <typename T>
    void Pod(T &value) {
        static_assert(std::is_trivially_copyable_v<T>);
        Bytes(&value, sizeof(T));
    }
    template <typename T>
    void Vec(std::vector<T> &values) {
        static_assert(std::is_trivially_copyable_v<T>);
        uint64_t count = values.size();
        Pod(count);
        if (!m_saving) {
            // (a memory kept a page at a time is not in the bytes: `paged` puts it back)
            if (m_ok && paged && count * sizeof(T) >= 256 * 1024) {
                const bool resized = count != values.size();
                values.resize(static_cast<size_t>(count));
                if (paged->Load(values.data(), static_cast<size_t>(count) * sizeof(T), m_at, resized)) {
                    return;
                }
            }
            if (!m_ok || count > (m_data.size() - m_at) / sizeof(T)) { // (not count * size: a damaged count can wrap it round)
                m_ok = false;
                return;
            }
            values.resize(static_cast<size_t>(count));
        }
        Bytes(values.data(), static_cast<size_t>(count) * sizeof(T));
    }
    // A mark between parts: reading stops making sense if it is not where it was written
    void Mark(uint32_t mark) {
        uint32_t value = mark;
        Pod(value);
        m_ok = m_ok && value == mark;
    }

private:
    std::vector<uint8_t> &m_data;
    size_t m_at = 0;
    bool m_saving, m_ok = true;
};

} // namespace naomicomp
