// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "gnet.h"

#include "../../runtime/state.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace mare::zn {

// --- The flash chips ---

uint16_t Flash::Read(uint32_t at, uint64_t now) const {
    switch (m_mode) {
    case Mode::kRead: return static_cast<uint16_t>(m_data[at & ~1u] | m_data[at | 1] << 8);
    case Mode::kId:
        switch (at >> 1 & 0xFF) {
        case 0: return m_kind == Kind::k4Mbit ? 0x89 : 0xB0; // (Intel; the 16 Mbit chips say Sharp)
        case 1: return m_kind == Kind::k4Mbit ? 0x4471 : 0xD0;
        default: return 0;
        }
    case Mode::kCount: return 0x80;
    default: return now < m_busy ? 0 : m_status;
    }
}

bool Flash::Write(uint32_t at, uint16_t data, uint64_t now, uint64_t second) {
    const auto put = [&] {
        m_data[at & ~1u] = static_cast<uint8_t>(data);
        m_data[at | 1] = static_cast<uint8_t>(data >> 8);
    };
    const uint8_t command = static_cast<uint8_t>(data);
    switch (m_mode) {
    case Mode::kProgram:
        put();
        m_status = 0x80;
        m_mode = Mode::kStatus;
        return true;
    case Mode::kErase:
        m_mode = Mode::kStatus;
        if (command == 0xD0) {
            uint32_t from = at & ~0xFFFFu, size = 0x10000;
            uint64_t time = second * 64 / 100; // (so that the whole card is copied in as long as a real board took: docs/ZN.md)
            if (m_kind == Kind::k4Mbit) { // (blocks of 16, 8, 8, 96 and then 128 KB)
                from = at < 0x4000 ? 0 : at < 0x8000 ? at & 0x6000 : at < 0x20000 ? 0x8000 : at & 0x60000;
                size = at < 0x4000 ? 0x4000 : at < 0x8000 ? 0x2000 : at < 0x20000 ? 0x18000 : 0x20000;
                time = second * (at < 0x8000 ? 3 : 6) / 10;
            }
            memset(m_data + from, 0xFF, size);
            m_status = 0x80;
            m_busy = now + time;
            return true;
        }
        return false;
    case Mode::kLock: m_mode = Mode::kStatus; return false;
    case Mode::kCount:
        m_left = static_cast<uint16_t>(std::min<int>(data, 15) + 1);
        m_mode = Mode::kBuffer;
        return false;
    case Mode::kBuffer:
        put();
        if (!--m_left) {
            m_mode = Mode::kConfirm;
        }
        return true;
    case Mode::kConfirm:
        m_status = 0x80;
        m_mode = Mode::kStatus;
        return false;
    default: break;
    }
    switch (command) {
    case 0xFF: m_mode = Mode::kRead; break;
    case 0x90: m_mode = Mode::kId; break;
    case 0x40:
    case 0x10: m_mode = Mode::kProgram; break;
    case 0x50:
        m_status = 0x80;
        m_mode = Mode::kStatus;
        break;
    case 0x20: m_mode = Mode::kErase; break;
    case 0x60: m_mode = Mode::kLock; break;
    case 0x70: m_mode = Mode::kStatus; break;
    case 0xE8: m_mode = Mode::kCount; break;
    default: break;
    }
    return false;
}

void Flash::Serialize(Archive &ar) { // (not what it holds: that is written once, before the game)
    ar.Pod(m_mode);
    ar.Pod(m_status);
    ar.Pod(m_left);
    ar.Pod(m_busy);
}

// --- The card ---

void GNetCard::Reset(uint64_t now) {
    m = {};
    m.locked = key.empty() ? 0 : 0x1FF;
    m.error = m.count = m.sector = 1;
    m.busy = now + 25000; // (4 ms)
}

uint32_t GNetCard::Where() const {
    if (m.head & 0x40) {
        return static_cast<uint32_t>((m.head & 15) << 24 | m.high << 16 | m.low << 8 | m.sector);
    }
    return static_cast<uint32_t>(((m.high << 8 | m.low) * Word(3) + (m.head & 15)) * Word(6) + m.sector - 1);
}

void GNetCard::Onward() {
    if (m.head & 0x40) {
        const uint32_t next = Where() + 1;
        m.sector = static_cast<uint8_t>(next);
        m.low = static_cast<uint8_t>(next >> 8);
        m.high = static_cast<uint8_t>(next >> 16);
        m.head = static_cast<uint8_t>((m.head & 0xF0) | (next >> 24 & 15));
        return;
    }
    if (++m.sector > Word(6)) {
        m.sector = 1;
        if ((m.head & 15) + 1 < Word(3)) {
            m.head++;
        } else {
            m.head &= 0xF0;
            if (!++m.low) {
                m.high++;
            }
        }
    }
}

void GNetCard::Sector() {
    const size_t from = size_t{Where()} * 512;
    if (from + 512 > data.size()) {
        m.status = kReady | kError;
        m.error = 0x10; // (no such sector)
        return;
    }
    const uint8_t *kept = Written(Where());
    memcpy(m.buffer, kept ? kept : &data[from], 512);
    m.at = 0;
    m.status = kReady | kSeek | kData;
    if (m.left > 1) {
        Onward();
    }
}

const uint8_t *GNetCard::Written(uint32_t sector) const {
    for (size_t at = 0; at + kWritten <= written.size(); at += kWritten) {
        const uint8_t *p = &written[at];
        if ((p[0] | p[1] << 8 | p[2] << 16 | static_cast<uint32_t>(p[3]) << 24) == sector) {
            return p + 4;
        }
    }
    return nullptr;
}

// A sector written, all of it here
void GNetCard::Keep() {
    const size_t to = size_t{Where()} * 512;
    m.at = 0;
    if (to + 512 > data.size()) {
        m.status = kReady | kError;
        m.error = 0x10; // (no such sector)
        return;
    }
    const uint32_t sector = Where();
    if (const uint8_t *kept = Written(sector)) {
        memcpy(&written[static_cast<size_t>(kept - written.data())], m.buffer, 512);
    } else {
        for (int i = 0; i < 4; i++) {
            written.push_back(static_cast<uint8_t>(sector >> (i * 8)));
        }
        written.insert(written.end(), m.buffer, m.buffer + 512);
    }
    if (--m.left) {
        Onward();
    } else {
        m.status &= static_cast<uint8_t>(~kData);
    }
}

void GNetCard::Command(uint8_t command, uint64_t now) {
    if (log) {
        fprintf(stderr, "[card] command %02x: feature %02x, count %d, sector %u%s\n", command, m.feature, m.count, Where(), m.locked ? ", locked" : "");
    }
    m.command = command;
    m.error = 0;
    m.at = 0;
    if (m.locked) {
        m.status = kError;
        return;
    }
    m.status = kReady | kSeek;
    m.busy = now + kCommandTime;
    switch (command) {
    case 0x20:
    case 0x21:
    case 0xC4: // (sectors, one after another)
        m.left = m.count ? m.count : 256;
        Sector();
        break;
    case 0xEC:
        std::copy_n(identity.begin(), 512, m.buffer);
        m.left = 1;
        m.status |= kData;
        break;
    case 0x30: // (sectors to be written)
    case 0x31:
    case 0x3C:
    case 0xC5:
        m.left = m.count ? m.count : 256;
        m.status |= kData;
        break;
    case 0x40:
    case 0x41:
    case 0x91:
    case 0x10:
    case 0xC6:
    case 0xE1:
    case 0xE3:
    case 0xEF:
    case 0xE7: break;
    default:
        m.status |= kError;
        m.error = 4; // (given up)
        break;
    }
}

uint16_t GNetCard::Read(uint32_t reg, int size, uint64_t now) {
    if (now < m.busy && reg) {
        return kBusy;
    }
    switch (reg) {
    case 0: {
        if (!(m.status & kData)) {
            return 0xFFFF;
        }
        uint16_t v = m.buffer[m.at++];
        if (size > 1) {
            v = static_cast<uint16_t>(v | m.buffer[m.at++ & 511] << 8);
        }
        if (m.at >= 512) {
            m.at = 0;
            m.status &= static_cast<uint8_t>(~kData);
            if (--m.left) {
                Sector();
                m.busy = now + kSectorTime;
            }
        }
        return v;
    }
    case 1: return m.error;
    case 2: return m.count;
    case 3: return m.sector;
    case 4: return m.low;
    case 5: return m.high;
    case 6: return m.head;
    case 7:
    case 14: return static_cast<uint16_t>(m.status | (m.locked ? 0 : kReady));
    default: return 0xFF;
    }
}

void GNetCard::Write(uint32_t reg, uint16_t value, int size, uint64_t now) {
    const uint8_t v = static_cast<uint8_t>(value);
    switch (reg) {
    case 0:
        if (!(m.status & kData) || !Writing()) {
            break;
        }
        for (int i = 0; i < size && m.at < 512; i++) {
            m.buffer[m.at++] = static_cast<uint8_t>(value >> (i * 8));
        }
        if (m.at >= 512) {
            Keep();
            m.busy = now + kSectorTime;
        }
        break;
    case 1: m.feature = v; break;
    case 2: m.count = v; break;
    case 3: m.sector = v; break;
    case 4: m.low = v; break;
    case 5: m.high = v; break;
    case 6: m.head = v; break;
    case 7: Command(v, now); break;
    case 14:
        if (m.control & 4 && !(v & 4)) { // (started again: it stays open)
            m.status = kReady;
            m.error = m.count = m.sector = 1;
            m.low = m.high = m.head = 0;
            m.busy = now + 12500;
        }
        m.control = v;
        break;
    default:
        if (log) {
            fprintf(stderr, "[card] register %x = %x\n", reg, value);
        }
        break;
    }
}

uint8_t GNetCard::Attribute(uint32_t reg) const {
    switch (reg) {
    case 0x100: return m.option;
    case 0x101: return m.configuration;
    case 0x102: return 0x2E;
    case 0x201: return m.locked != 0;
    default: return reg < about.size() ? about[reg] : 0xFF;
    }
}

void GNetCard::WriteAttribute(uint32_t reg, uint8_t value) {
    if (reg >= 0x280 && reg <= 0x288) { // (the key, a byte in each)
        const uint32_t n = reg - 0x280;
        const uint16_t bit = static_cast<uint16_t>(1 << n);
        const uint8_t right = n < key.size() ? key[n] : 0;
        m.locked = static_cast<uint16_t>(value == right ? m.locked & ~bit : m.locked | bit);
        if (log && !m.locked) {
            fprintf(stderr, "[card] open\n");
        }
    } else if (reg == 0x100) {
        m.option = value;
    } else if (reg == 0x101) {
        m.configuration = value;
    }
}

void GNetCard::Serialize(Archive &ar) {
    ar.Pod(m);
}

// (a file: "MARECARD", the card's mark, the sectors)
constexpr size_t kFileHead = 12;

std::vector<uint8_t> GNet::Written() const {
    std::vector<uint8_t> file;
    if (!m_card.written.empty()) {
        file.assign({'M', 'A', 'R', 'E', 'C', 'A', 'R', 'D'});
        for (int i = 0; i < 4; i++) {
            file.push_back(static_cast<uint8_t>(m_card.mark >> (i * 8)));
        }
        file.insert(file.end(), m_card.written.begin(), m_card.written.end());
    }
    return file;
}

bool GNet::PutWritten(const std::vector<uint8_t> &file) {
    if (file.size() < kFileHead || (file.size() - kFileHead) % GNetCard::kWritten || memcmp(file.data(), "MARECARD", 8)) {
        return false;
    }
    for (int i = 0; i < 4; i++) {
        if (file[8 + static_cast<size_t>(i)] != static_cast<uint8_t>(m_card.mark >> (i * 8))) {
            return false;
        }
    }
    m_card.written.assign(file.begin() + kFileHead, file.end());
    return true;
}

// --- The board ---

GNet::GNet(std::vector<uint8_t> &first, std::vector<uint8_t> &program, std::vector<uint8_t> &samples, GNetCard card, bool zoom)
    : m_card(std::move(card))
    , m_sound(program, samples)
    , m_zoom(zoom) {
    m_first.Set(first.data(), 0x200000, Flash::Kind::k16Mbit);
    m_program.Set(program.data(), 0x80000, Flash::Kind::k4Mbit);
    for (uint32_t i = 0; i < 3; i++) {
        m_wave[i].Set(samples.data() + i * 0x200000, 0x200000, Flash::Kind::k16Mbit);
    }
    Reset();
}

void GNet::Reset() {
    for (Flash *chip : {&m_first, &m_program, &m_wave[0], &m_wave[1], &m_wave[2]}) {
        chip->Reset();
    }
    m_control = 0x10;
    m_control3 = m_ricoh = 0;
    m_now = m_from = m_changed = 0;
    m_card.Reset(0);
    m_sound.Reset();
}

void GNet::RunTo(uint64_t cycles) {
    m_now = std::max(m_now, cycles);
    if (m_zoom && !(m_control & 0x10)) {
        m_sound.RunTo(m_now - m_from);
    }
}

void GNet::Sample(uint64_t cycles, int32_t &left, int32_t &right) const {
    left = right = 0;
    if (m_zoom && !(m_control & 0x10)) {
        m_sound.Sample(cycles - m_from, left, right);
    }
}

Flash *GNet::Chip(uint32_t &offset) {
    if (m_control & 4) {
        if (offset < 0x600000) {
            Flash *chip = &m_wave[offset >> 21];
            offset &= 0x1FFFFF;
            return chip;
        }
    } else if (offset < 0x200000) {
        return &m_first;
    } else if (offset >= 0x300000 && offset < 0x380000) {
        offset -= 0x300000;
        return &m_program;
    }
    return nullptr;
}

bool GNet::Filled() const {
    const uint8_t *note = m_first.Data() + 0x50000;
    return m_changed && m_now > m_changed + kHz && std::any_of(note, note + 16, [](uint8_t v) { return v != 0xFF; });
}

const uint8_t *GNet::At(uint32_t offset, uint32_t &room) const {
    const Flash *chip = const_cast<GNet *>(this)->Chip(offset);
    if (!chip || !chip->Plain()) {
        return nullptr;
    }
    room = chip->Size() - offset;
    return chip->Data() + offset;
}

uint16_t GNet::ReadWindow(uint32_t offset) {
    if (const Flash *chip = Chip(offset)) {
        return chip->Read(offset, m_now);
    }
    if (!(m_control & 4) && offset >= 0x200000 && offset < 0x300000) {
        return m_card.Attribute((offset & 0xFFFFF) >> 1);
    }
    return 0xFFFF;
}

bool GNet::GameRead(uint32_t address, uint32_t &value, int size) {
    value = 0;
    if (address >= 0x1F000000 && address < 0x1F800000) {
        if (size == 1) {
            value = ReadWindow(address & 0x7FFFFE) >> ((address & 1) * 8) & 0xFF;
            return true;
        }
        for (int i = 0; i < size; i += 2) {
            value |= static_cast<uint32_t>(ReadWindow((address & 0x7FFFFF) + static_cast<uint32_t>(i))) << (i * 8);
        }
        return true;
    }
    if (address >= 0x1FB00000 && address < 0x1FB10000) {
        const uint32_t reg = address & 0xFFFF;
        if (reg == 0x3E0 || reg == 0x3E1) {
            value = reg == 0x3E0 ? m_ricoh : 0;
            return true;
        }
        for (int i = 0; i < size; i += 2) {
            value |= static_cast<uint32_t>(m_card.Read(reg + static_cast<uint32_t>(i), size, m_now)) << (i * 8);
        }
        value &= 0xFFFFFFFFu >> (32 - size * 8);
        return true;
    }
    switch (address & ~3u) {
    case 0x1FB40000: value = m_control; return true;
    case 0x1FB70000: value = 2; return true; // (looked at as it starts, and never seen to want another)
    default: return m_sound.GameRead(address, value, size);
    }
}

bool GNet::GameWrite(uint32_t address, uint32_t value, int size) {
    if (address >= 0x1F000000 && address < 0x1F800000) {
        for (int i = 0; i < size; i += 2) {
            uint32_t offset = (address & 0x7FFFFE) + static_cast<uint32_t>(i);
            const uint16_t v = static_cast<uint16_t>(value >> (i * 8));
            if (Flash *chip = Chip(offset)) {
                if (chip->Write(offset, v, m_now, quick ? 0 : kHz)) {
                    m_changed = std::max<uint64_t>(m_now, 1);
                }
            } else if (!(m_control & 4) && offset >= 0x200000 && offset < 0x300000) {
                m_card.WriteAttribute((offset & 0xFFFFF) >> 1, static_cast<uint8_t>(v));
            }
        }
        return true;
    }
    if (address >= 0x1FB00000 && address < 0x1FB10000) {
        const uint32_t reg = address & 0xFFFF;
        if (reg == 0x3E0) {
            m_ricoh = static_cast<uint8_t>(value);
        } else if (reg == 0x3E1) {
            if (m_ricoh == 3 && !(value & 0x40)) {
                m_card.Reset(m_now);
            }
        } else {
            m_card.Write(reg, static_cast<uint16_t>(value), size, m_now);
        }
        return true;
    }
    switch (address & ~3u) {
    case 0x1FB40000: {
        const uint8_t v = static_cast<uint8_t>(value);
        if (m_control & 0x10 && !(v & 0x10)) {
            m_sound.Reset();
            m_from = m_now;
            for (Flash *chip : {&m_program, &m_wave[0], &m_wave[1], &m_wave[2]}) {
                chip->Reset();
            }
        }
        m_control = v;
        return false; // (the watchdog's bit is the Board's)
    }
    case 0x1FB60000:
    case 0x1FB70000: return true;
    default: return m_sound.GameWrite(address, value, size);
    }
}

void GNet::Serialize(Archive &ar) {
    for (Flash *chip : {&m_first, &m_program, &m_wave[0], &m_wave[1], &m_wave[2]}) {
        chip->Serialize(ar);
    }
    m_card.Serialize(ar);
    m_sound.Serialize(ar);
    ar.Pod(m_control);
    ar.Pod(m_control3);
    ar.Pod(m_ricoh);
    ar.Pod(m_now);
    ar.Pod(m_from);
}

} // namespace mare::zn
