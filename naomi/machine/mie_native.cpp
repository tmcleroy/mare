// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The MIE in C++ (mie_native.h). Every reply here is the one the firmware gives, as logged (docs/NATIVE.md).
#include "mie_native.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace naomicomp {

namespace {
    // A maple frame's header word: command, destination, source, length (words after the header)
    uint32_t Header(uint8_t command, uint8_t to, uint8_t from, uint32_t length) {
        return command | (static_cast<uint32_t>(to) << 8) | (static_cast<uint32_t>(from) << 16) | (length << 24);
    }
    // Bytes, padded to whole words (little-endian, as the SH-4 reads them)
    void PutBytes(const std::vector<uint8_t> &bytes, std::vector<uint32_t> &out) {
        for (size_t i = 0; i < bytes.size(); i += 4) {
            uint32_t w = 0;
            for (size_t k = 0; k < 4 && i + k < bytes.size(); k++) {
                w |= static_cast<uint32_t>(bytes[i + k]) << (8 * k);
            }
            out.push_back(w);
        }
    }
    // A JVS reply as the firmware hands it to the game: E0, the bytes, their sum. The board's escapes (D0, then the byte
    // less one, for an E0 or a D0) are taken out by the firmware as it reads the line: it passes an E0 or a D0 among the
    // bytes on as it is, with the count of bytes unescaped (NAOMICOMP_MIE_SHADOW, 2026-12-27: a sum of E0 came from the
    // firmware as E0 in a reply of 0x21 bytes, from this as D0 DF in 0x22. A button byte of D0 or E0, buttons 3, 4 and 5
    // or 6 held together, put the game's reading of the reply out by one: Project Justice went to the system menu)
    std::vector<uint8_t> Encode(const std::vector<uint8_t> &bytes) {
        std::vector<uint8_t> out{0xE0};
        uint8_t sum = 0;
        for (uint8_t v : bytes) {
            sum = static_cast<uint8_t>(sum + v);
            out.push_back(v);
        }
        out.push_back(sum);
        return out;
    }
    // The MIE's name (maple 0x82), as its firmware answers
    // The programs the MIE runs once a game has uploaded and started one (its hash: FNV-1a over the uploaded bytes)
    // (kOwnProgram: Crazy Taxi's, uploaded by the game, not the BIOS: the JVS messages and the poll under other numbers;
    // kOwnBiosNumbers: Zombie Revenge's, the BIOS's numbers and replies, and 0x19 sending the periodic request, as
    // Crazy Taxi's does. Both as logged from the real firmware running them: NAOMICOMP_MIE_FIRMWARE=1
    // NAOMICOMP_LOG_MAPLE=file)
    enum Program : uint8_t { kBiosProgram, kOwnProgram, kOwnBiosNumbers, kOwnLamps };
    struct OwnProgramHash { uint32_t hash; Program program; };
    // (Crazy Taxi's; Zombie Revenge's; Initial D's, on the NAOMI 2: the BIOS's but for its 0x21, the lamps' message joined
    // to the periodic request as Crazy Taxi's, its reply giving the board's status after it)
    // The House of the Dead 2's (BA60C198) answers as Crazy Taxi's (Flycast's "crazy mode" has both)
    constexpr OwnProgramHash kOwnPrograms[] = {{0x0A714E36u, kOwnProgram}, {0xAC6F497Eu, kOwnBiosNumbers}, {0x775B1B12u, kOwnLamps},
                                               {0xBA60C198u, kOwnProgram}};
    constexpr uint32_t kName[] = {0x07200083, 0x2D353133, 0x39343136, 0x20202020, 0x59504F43, 0x48474952, 0x45532054, 0x45204147,
                                  0x05200083, 0x5245544E, 0x53495250, 0x43205345, 0x544C2C4F, 0x20202E44, 0x38393931, 0x20202020};
} // namespace

void MieNative::Reset() {
    m_jvs.Reset();
    m_periodicSize = 0;
    m_sentSize = m_polledSize = 0;
    m_lastReply.clear();
    m_answered = false;
    m_flag = 0;
    m_status = 0x8C;
    m_patched = false;
    m_upload = 2166136261u;
    m_program = kBiosProgram;
}

void MieNative::Send(const uint8_t *message, uint32_t size, JvsInputs &inputs, bool keep) {
    m_jvs.inputs = &inputs;
    std::vector<uint8_t> reply;
    m_jvs.Message(message, size, reply);
    if (keep) {
        m_coinsAtSend = static_cast<uint32_t>(inputs.coins[0] + inputs.coins[1]);
        m_lastDest = size ? message[0] : 0xFF;
        m_answered = !reply.empty();
        m_lastReply = reply.empty() ? std::vector<uint8_t>{} : Encode(reply);
        m_sentSize = size <= sizeof m_sent ? size : 0;
        std::memcpy(m_sent, message, m_sentSize);
    }
    // (0x8E while the board has its address: a reset (F0) takes it away)
    m_status = m_jvs.AddressSet() ? 0x8E : 0x8C;
}

void MieNative::Frame(const uint32_t *data, uint32_t words, JvsInputs &inputs, std::vector<uint32_t> &reply) {
    reply.clear();
    if (!words) {
        return;
    }
    const uint8_t command = data[0] & 0xFF, to = (data[0] >> 8) & 0xFF, from = (data[0] >> 16) & 0xFF;
    // (the request's bytes after its header)
    std::vector<uint8_t> b;
    for (uint32_t i = 1; i < words; i++) {
        for (int k = 0; k < 4; k++) {
            b.push_back(static_cast<uint8_t>(data[i] >> (8 * k)));
        }
    }
    switch (command) {
    case 0x01: // the BIOS asking whether the MIE is done: the firmware says "send again" (0xFC) while it works (an
               // EEPROM write: about 8 asks), then "unknown command" (0xFD). Here everything is done at once
        // (the game's own program, started: 0x05)
        reply.push_back(Header(m_program != kBiosProgram ? 0x05 : 0xFD, from, to, 0));
        return;
    case 0x03: // reset
        reply.push_back(Header(0x07, from, to, 0));
        return;
    case 0x80: { // code into the MIE's RAM: the address word back, its low byte the sum of the request's bytes (not the header)
        if (words == 2 && data[1] == 0xFFFFFFFFu) {
            // (the code uploaded is started: acknowledged as a reset is)
            m_patched = true;
            m_program = kBiosProgram;
            for (const OwnProgramHash &own : kOwnPrograms) {
                if (own.hash == m_upload) {
                    m_program = own.program;
                }
            }
            if (getenv("NAOMICOMP_TRACE_MIE")) {
                fprintf(stderr, "mie: program %08X started (%s)\n", m_upload, m_program != kBiosProgram ? "the game's own" : "the BIOS's");
            }
            m_upload = 2166136261u;
            reply.push_back(Header(0x07, from, to, 0));
            return;
        }
        uint8_t sum = 0;
        for (uint32_t i = 1; i < words; i++) {
            for (int k = 0; k < 4; k++) {
                const uint8_t v = static_cast<uint8_t>(data[i] >> (8 * k));
                sum = static_cast<uint8_t>(sum + v);
                m_upload = (m_upload ^ v) * 16777619u;
            }
        }
        reply.push_back(Header(0x81, from, to, 1));
        reply.push_back((words > 1 ? data[1] & 0xFFFFFF00u : 0) | sum);
        return;
    }
    case 0x82: // its name (the firmware's last word is what its buffer held: spaces or 0)
        reply.assign(std::begin(kName), std::end(kName));
        return;
    case 0x86:
        break;
    default:
        return;
    }
    if (b.empty()) {
        return;
    }
    const uint8_t sub = b[0];
    if (sub == 0x15 || sub == 0x33) { // (a poll: it hands over the answer to this message)
        std::memcpy(m_polled, m_sent, sizeof m_polled);
        m_polledSize = m_sentSize;
    }
    if (m_program == kOwnProgram && OwnProgram(sub, b, to, from, inputs, reply)) {
        return;
    }
    if (m_program == kOwnLamps && sub == 0x21 && OwnProgram(sub, b, to, from, inputs, reply)) {
        reply.back() = (reply.back() & ~0x00FF0000u) | (static_cast<uint32_t>(m_status) << 16);
        return;
    }
    if (m_program == kOwnBiosNumbers && sub == 0x19) { // the periodic request, sent now
        if (m_periodicSize) {
            Send(m_periodic, m_periodicSize, inputs);
        }
        reply.push_back(Header(0x87, from, to, 1));
        reply.push_back(0x18u | (static_cast<uint32_t>(m_status) << 16));
        return;
    }
    switch (sub) {
    case 0x01: // version
        reply = {Header(0x87, from, to, 2), 0x00000002};
        return;
    case 0x03: { // the 93C46, 128 bytes
        reply.push_back(Header(0x87, from, to, 0x20));
        std::vector<uint8_t> bytes(128, 0xFF);
        if (eeprom) {
            std::memcpy(bytes.data(), eeprom->data.data(), 128);
        }
        PutBytes(bytes, reply);
        return;
    }
    case 0x0B: { // 16 bytes into the 93C46 at the offset in byte 1
        const uint8_t offset = b[1];
        if (eeprom && b.size() >= 4 + 16) {
            for (int i = 0; i < 16 && offset + i < 128; i++) {
                eeprom->data[offset + i] = b[4 + i];
            }
            eeprom->changed = true;
        }
        // (the reply: the 93C46's first word after the write)
        reply.push_back(Header(0x87, from, to, 1));
        uint32_t first = 0;
        if (eeprom) {
            std::memcpy(&first, eeprom->data.data(), 4);
        }
        reply.push_back(first);
        return;
    }
    case 0x13: { // the periodic JVS request: destination (byte 1), length (byte 2), the request
        const uint8_t length = b.size() > 2 ? b[2] : 0;
        m_periodicSize = 0;
        if (b.size() >= 3u + length && length + 2u <= sizeof m_periodic) {
            // (as JVS sends it: destination, the length with the checksum, the request)
            m_periodic[0] = b[1];
            m_periodic[1] = static_cast<uint8_t>(length + 1);
            std::memcpy(m_periodic + 2, &b[3], length);
            m_periodicSize = length + 2u;
        }
        reply.push_back(Header(0x87, from, to, 1));
        reply.push_back(0x14u | (static_cast<uint32_t>(m_status) << 8) | (static_cast<uint32_t>(length + 1u) << 16));
        return;
    }
    case 0x17: { // one JVS message: destination (byte 6), count (byte 7), the bytes
        const uint8_t before = m_status; // (the reply says the board's status from before this message)
        if (b.size() >= 8) {
            const uint8_t dest = b[6], count = b[7];
            std::vector<uint8_t> message{dest, static_cast<uint8_t>(count + 1)};
            for (uint32_t i = 0; i < count && 8u + i < b.size(); i++) {
                message.push_back(b[8 + i]);
            }
            Send(message.data(), static_cast<uint32_t>(message.size()), inputs);
        }
        // (Zombie Revenge's program hands back the request's tag, byte 5)
        const uint32_t tag = m_program == kOwnBiosNumbers && b.size() > 5 ? b[5] : 0;
        reply.push_back(Header(0x87, from, to, 1));
        reply.push_back(0x18u | (tag << 8) | (static_cast<uint32_t>(before) << 16));
        return;
    }
    case 0x21:
    case 0x27: { // the periodic request, sent now
        if (m_periodicSize) {
            Send(m_periodic, m_periodicSize, inputs);
        }
        reply.push_back(Header(0x87, from, to, 1));
        reply.push_back((sub == 0x21 ? 0x18u : 0x26u) | (static_cast<uint32_t>(m_status) << 16));
        return;
    }
    case 0x33: // the poll, then the periodic request sent for the next one (Melty Blood's: one message a frame)
    case 0x15: { // the poll: a status block, then the last JVS reply as on the wire
        // (the flag: a coin seen. As the firmware reports it: from the fourth poll after the JVS reply first shows the
        // new count, for six polls)
        if (m_coinsAtSend > m_coinsSeen) {
            m_flagDelay = sub == 0x33 ? 6 : 4; // (with 0x33, two polls later: logged from the firmware)
        }
        m_coinsSeen = m_coinsAtSend;
        if (m_flagDelay && --m_flagDelay == 0) {
            m_flagPolls = 6;
        }
        m_flag = m_flagPolls && m_program != kOwnBiosNumbers ? 1 : 0; // (Zombie Revenge's program never raises it)
        if (m_flagPolls) {
            m_flagPolls--;
        }
        // (the status word: the last request's destination in its top byte, the board's status below it)
        // (the second word: the MIE's own pins in its third byte, the board's test and service switches pulling bits
        // 0x10 and 0x20 low; the coin flag in its low byte)
        const uint32_t pins = 0xFFu & ~(inputs.testSwitch ? 0x10u : 0u) & ~(inputs.serviceSwitch ? 0x20u : 0u);
        // (Zombie Revenge's program: the poll's tag, byte 1, below the status)
        const uint32_t tag = m_program == kOwnBiosNumbers && b.size() > 1 ? b[1] : 0;
        std::vector<uint32_t> body = {0xFFFFFF16u, 0xFF00FF00u | (pins << 16) | m_flag, 0, 0,
                                      (static_cast<uint32_t>(m_lastDest) << 24) | (static_cast<uint32_t>(m_status) << 16) | (tag << 8)};
        if (!m_lastReply.empty()) {
            // (0, the count, the reply; then a 0 before the padding to whole words, as the firmware leaves it)
            std::vector<uint8_t> bytes{0x00, static_cast<uint8_t>(m_lastReply.size())};
            bytes.insert(bytes.end(), m_lastReply.begin(), m_lastReply.end());
            bytes.push_back(0);
            PutBytes(bytes, body);
        }
        reply.push_back(Header(0x87, from, to, static_cast<uint32_t>(body.size())));
        reply.insert(reply.end(), body.begin(), body.end());
        if (sub == 0x33) {
            // (a message of its own may come with it, destination (byte 6), count (byte 7), the bytes: the lamps', each
            // frame. The firmware sends it joined before the periodic request, and the next poll's reply answers both)
            const uint32_t count = b.size() >= 8 ? b[7] : 0;
            if (count) {
                std::vector<uint8_t> message{b[6], 0};
                message.insert(message.end(), b.begin() + 8, b.begin() + std::min<size_t>(8 + count, b.size()));
                if (m_periodicSize > 2 && m_periodic[0] == b[6]) {
                    message.insert(message.end(), m_periodic + 2, m_periodic + m_periodicSize);
                }
                message[1] = static_cast<uint8_t>(message.size() - 1);
                Send(message.data(), static_cast<uint32_t>(message.size()), inputs);
            } else if (m_periodicSize) {
                Send(m_periodic, m_periodicSize, inputs);
            }
        }
        return;
    }
    case 0x31: // status (a word that changes: not yet known; 0 once a game's own program runs)
        reply = {Header(0x87, from, to, 5), 0xFFFFFF32u, 0xFFFFFF00u, 0, 0, m_program == kOwnBiosNumbers ? 0u : 0x96239600u};
        return;
    default:
        return;
    }
}

bool MieNative::AskAgain(const uint8_t *message, uint32_t size, JvsInputs &inputs, std::vector<uint8_t> &answer) const {
    // (only what reads the board: switches, coins, analog; the lamps' outputs change nothing here. Asked twice, a coin
    // counted down would be counted down twice)
    if (size < 3) {
        return false;
    }
    for (uint32_t at = 2; at < size;) {
        const uint8_t c = message[at];
        at += c == 0x20 ? 3 : c == 0x21 || c == 0x22 ? 2 : c == 0x32 && at + 1 < size ? 2u + message[at + 1] : size + 1;
        if (at > size) {
            return false;
        }
    }
    JvsBoard board = m_jvs; // (its own state left as it is)
    board.inputs = &inputs;
    board.Message(message, size, answer);
    return !answer.empty();
}

void MieNative::FreshReply(JvsInputs &inputs) {
    std::vector<uint8_t> answer;
    if (!m_lastReply.empty() && AskAgain(m_sent, m_sentSize, inputs, answer)) {
        m_lastReply = Encode(answer);
    }
}

uint32_t MieNative::Refresh(uint32_t *reply, uint32_t most, JvsInputs &inputs) const {
    constexpr uint32_t kStatus = 6; // (the header, then the status block: the JVS reply comes after)
    if (most < kStatus + 2 || (reply[0] & 0xFF) != 0x87 || reply[1] != 0xFFFFFF16u) {
        return 0;
    }
    const uint32_t words = std::min(reply[0] >> 24, most - 1) + 1;
    // (the answer's length comes after a 0, which Crazy Taxi's own program leaves out)
    const uint32_t lead = m_program == kOwnProgram ? 0 : 1;
    const uint8_t *old = reinterpret_cast<const uint8_t *>(reply + kStatus) + lead;
    const uint32_t count = words > kStatus ? old[0] : 0, room = words > kStatus ? (words - kStatus) * 4 - lead : 0;
    if (count < 4 || count + 1 > room || old[1] != 0xE0) {
        return 0; // (no reply of the JVS board's in it)
    }
    const uint32_t length = count - 1; // (the old reply's bytes after its E0, its sum with them: Encode)
    std::vector<uint8_t> answer;
    if (!AskAgain(m_polled, m_polledSize, inputs, answer) || answer.size() + 1 != length) {
        return 0; // (the old reply answered something else)
    }
    const std::vector<uint8_t> wire = Encode(answer);
    std::vector<uint8_t> bytes(lead, 0x00);
    bytes.push_back(static_cast<uint8_t>(wire.size()));
    bytes.insert(bytes.end(), wire.begin(), wire.end());
    bytes.insert(bytes.end(), lead, 0x00);
    std::vector<uint32_t> body;
    PutBytes(bytes, body);
    if (kStatus + body.size() > most) {
        return 0;
    }
    std::copy(body.begin(), body.end(), reply + kStatus);
    const uint32_t now = kStatus + static_cast<uint32_t>(body.size());
    reply[0] = (reply[0] & 0x00FFFFFFu) | ((now - 1) << 24);
    return now;
}

// The game's own program (Crazy Taxi's): what it answers differently from the BIOS's, as logged from the firmware. False:
// a request both programs answer alike (the version, the 93C46)
bool MieNative::OwnProgram(uint8_t sub, const std::vector<uint8_t> &b, uint8_t to, uint8_t from, JvsInputs &inputs, std::vector<uint32_t> &reply) {
    switch (sub) {
    case 0x13:   // one JVS message: a tag (byte 5), destination (byte 6), count (byte 7), the bytes
    case 0x21: { // the same with the periodic request after it, sent as one message
        const uint8_t before = m_status;
        if (b.size() >= 8) {
            const uint8_t dest = b[6], count = b[7];
            // (a message to every board (FF: a reset, or the address set after it) ends the periodic request, as the
            // firmware does: the game's test mode sets the I/O board up again, and reads each reply by the poll)
            if (dest == 0xFF) {
                m_periodicSize = 0;
            }
            std::vector<uint8_t> message{dest, 0};
            for (uint32_t i = 0; i < count && 8u + i < b.size(); i++) {
                message.push_back(b[8 + i]);
            }
            if (sub == 0x21 && m_periodicSize > 2 && m_periodic[0] == dest) {
                message.insert(message.end(), m_periodic + 2, m_periodic + m_periodicSize);
            }
            message[1] = static_cast<uint8_t>(message.size() - 1);
            // (once there is a periodic request, the poll gives its reply, not a lone message's: the lamps' each frame)
            Send(message.data(), static_cast<uint32_t>(message.size()), inputs, sub == 0x21 || !m_periodicSize);
        }
        reply.push_back(Header(0x87, from, to, 1));
        reply.push_back(0x18u | (static_cast<uint32_t>(b.size() > 5 ? b[5] : 0) << 8) | (static_cast<uint32_t>(before) << 16));
        return true;
    }
    case 0x17: { // the periodic request: destination (byte 1), length (byte 2), the request
        const uint8_t length = b.size() > 2 ? b[2] : 0;
        m_periodicSize = 0;
        if (b.size() >= 3u + length && length + 2u <= sizeof m_periodic) {
            m_periodic[0] = b[1];
            m_periodic[1] = static_cast<uint8_t>(length + 1);
            std::memcpy(m_periodic + 2, &b[3], length);
            m_periodicSize = length + 2u;
        }
        reply.push_back(Header(0x87, from, to, 1));
        reply.push_back(0x19u | (static_cast<uint32_t>(m_status) << 8) | (static_cast<uint32_t>(length + 1u) << 16));
        return true;
    }
    case 0x19: // the periodic request, sent now
        if (m_periodicSize) {
            Send(m_periodic, m_periodicSize, inputs);
        }
        reply.push_back(Header(0x87, from, to, 1));
        reply.push_back(0x18u | (static_cast<uint32_t>(m_status) << 16));
        return true;
    case 0x15: { // the poll: a status block, then the last JVS reply as on the wire, after its length
        const uint32_t pins = 0xFFu & ~(inputs.testSwitch ? 0x10u : 0u) & ~(inputs.serviceSwitch ? 0x20u : 0u);
        std::vector<uint32_t> body = {0xFFFFFF16u, 0xFF00FF00u | (pins << 16), 0, 0,
                                      (static_cast<uint32_t>(m_status) << 16) | (static_cast<uint32_t>(b.size() > 1 ? b[1] : 0) << 8)};
        if (!m_lastReply.empty()) {
            std::vector<uint8_t> bytes{static_cast<uint8_t>(m_lastReply.size())};
            bytes.insert(bytes.end(), m_lastReply.begin(), m_lastReply.end());
            PutBytes(bytes, body);
        }
        reply.push_back(Header(0x87, from, to, static_cast<uint32_t>(body.size())));
        reply.insert(reply.end(), body.begin(), body.end());
        return true;
    }
    case 0x31: // status
        reply = {Header(0x87, from, to, 5), 0xFFFFFF32u, 0xFFFFFF00u, 0, 0, 0};
        return true;
    default:
        return false;
    }
}

} // namespace naomicomp
