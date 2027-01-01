// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from spelunkomp; from cps2recomp: https://github.com/tmcleroy/cps2recomp
//
// Save states: one description of a piece of state serves both to write it and to read it back.
//
//   void Thing::Serialize(Archive &ar) { ar.Pod(m_counter); ar.Vec(m_bytes); }
//
// A state is only read back by the build that wrote it (the header carries the game and a version; the
// sizes of everything written must be the same).
#pragma once

#include <cstdint>
#include <cstring>
#include <type_traits>
#include <vector>

namespace mare {

class Archive {
public:
    Archive(std::vector<uint8_t> &data, bool saving)
        : m_data(data)
        , m_saving(saving) {}

    // The version of the save state being read, where the port knows it (0: as this build writes): a part added
    // since is read only from states that have it
    uint32_t version = 0;

    bool Saving() const {
        return m_saving;
    }
    // Reading, and all of it read: what a later build keeps at the end is not in an older one's state
    bool AtEnd() const {
        return !m_saving && m_at == m_data.size();
    }
    // False once something read did not fit what was written
    bool Ok() const {
        return m_ok;
    }
    void Bytes(void *p, size_t size) {
        if (m_saving) {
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
            if (!m_ok || count > (m_data.size() - m_at) / sizeof(T)) { // (not count * size: a damaged count can wrap it round)
                m_ok = false;
                return;
            }
            values.resize(static_cast<size_t>(count));
        }
        Bytes(values.data(), static_cast<size_t>(count) * sizeof(T));
    }
    // The board's large memories: as Vec, or, for a moment that is put back once and never kept or written out (`aside`), held beside
    // the rest and traded for the memory when it is put back, not copied: whoever holds a pointer into it must take it anew
    struct Aside {
        std::vector<uint8_t> bytes;
        std::vector<uint16_t> words;
    } *aside = nullptr;
    void Large(std::vector<uint8_t> &values) {
        aside ? Trade(values, aside->bytes) : Vec(values);
    }
    void Large(std::vector<uint16_t> &values) {
        aside ? Trade(values, aside->words) : Vec(values);
    }
    // What was read does not make sense
    void Fail() {
        m_ok = false;
    }
    // A mark between parts: reading stops making sense if it is not where it was written
    void Mark(uint32_t mark) {
        uint32_t value = mark;
        Pod(value);
        m_ok = m_ok && value == mark;
    }

private:
    template <typename T>
    void Trade(std::vector<T> &values, std::vector<T> &held) {
        if (m_saving) {
            held = values;
        } else {
            values.swap(held);
        }
    }
    std::vector<uint8_t> &m_data;
    size_t m_at = 0;
    bool m_saving, m_ok = true;
};

} // namespace mare
