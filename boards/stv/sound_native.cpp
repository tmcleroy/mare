// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Which translated unit of the sound driver is at the program counter (sound_native.h).
#include "sound_native.h"

#include <cstring>

namespace mare::stv::sound {

bool SoundCode::Same(const SoundUnit &unit) const {
    if (unit.start + unit.count * 2 > kRam) {
        return false;
    }
    for (uint32_t n = 0; n < unit.count; n++) {
        if (unit.shape[n] != '?' && memcmp(m_ram + unit.start + n * 2, unit.words + n, 2)) {
            return false;
        }
    }
    return true;
}

const SoundUnit *SoundCode::Look(uint32_t pc) {
    for (size_t i = 0; i < kSoundUnitCount; i++) {
        const SoundUnit &unit = kSoundUnits[i];
#ifdef MEMORY_CHECK // (some are left to the interpreter, for places with no unit to be looked up too)
        if (i % 5 == 4) {
            continue;
        }
#endif
        if (pc - unit.start < unit.count * 2 && unit.shape[(pc - unit.start) >> 1] == 'i' && Same(unit)) {
            for (uint32_t n = 0; n < unit.count; n++) {
                if (unit.shape[n] == 'i') {
                    m_unitAt[(unit.start >> 1) + n] = static_cast<uint32_t>(i + 1) << 1;
                }
            }
            memset(&m_watched[unit.start >> 2], 1, ((unit.start + unit.count * 2 - 1) >> 2) - (unit.start >> 2) + 1);
            m_right[i] = m_age;
            return &unit;
        }
    }
    m_unitAt[pc >> 1] = m_age << 1 | 1;
    m_watched[pc >> 2] = 1;
    return nullptr;
}

void SoundCode::Written(uint32_t place) {
    m_watched[place] = 0;
    for (const uint32_t n : {place * 2, place * 2 + 1}) {
        if (m_unitAt[n] & 1) {
            m_unitAt[n] = 0;
        }
    }
    for (size_t i = 0; i < kSoundUnitCount; i++) {
        if (place * 4 + 3 >= kSoundUnits[i].start && place * 4 < kSoundUnits[i].start + kSoundUnits[i].count * 2) {
            m_right[i] = 0;
        }
    }
    changes++;
}

} // namespace mare::stv::sound
