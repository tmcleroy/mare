// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// The I/O board's reply to a poll (machine/mie_native.cpp), for every way either player's buttons can be held: as many bytes
// whatever is held, each as it is (an E0 or a D0 among them is not escaped: buttons 3, 4 and 5, or 3, 4 and 6), and put to
// newer controls (Refresh, the Newest controls feature) the same as a poll made with those. And a 0x33 poll's own message
// (the lamps', Lupin the Third: The Shooting) goes to the board with the frame's question, answered by the one reply.
#include "../machine/mie_native.h"

#include <cstdio>
#include <vector>

using namespace naomicomp;

namespace {
constexpr uint32_t kHeader = 0x00002086u; // (to the MIE, 0x86; the length is not looked at)
MieNative mie;
JvsInputs inputs;
std::vector<uint32_t> reply;

void Ask(std::vector<uint8_t> bytes) {
    std::vector<uint32_t> words{kHeader};
    bytes.resize((bytes.size() + 3) / 4 * 4);
    for (size_t i = 0; i < bytes.size(); i += 4) {
        words.push_back(bytes[i] | bytes[i + 1] << 8 | bytes[i + 2] << 16 | static_cast<uint32_t>(bytes[i + 3]) << 24);
    }
    mie.Frame(words.data(), static_cast<uint32_t>(words.size()), inputs, reply);
}
// The switches read with `held`, then the poll that hands them over
std::vector<uint32_t> Poll(uint16_t held) {
    inputs.player[0] = held;
    Ask({0x21});
    Ask({0x15});
    return reply;
}
} // namespace

int main() {
    mie.Reset();
    Ask({0x17, 0, 0, 0, 0, 0, 0xFF, 2, 0xF0, 0xD9}); // (the JVS line reset, the board given address 1)
    Ask({0x17, 0, 0, 0, 0, 0, 0xFF, 2, 0xF1, 0x01});
    Ask({0x13, 0x01, 3, 0x20, 0x02, 0x02}); // (each frame's question: two players' switches, two bytes each)
    const std::vector<uint32_t> none = Poll(0);
    if (none.size() < 10) {
        fprintf(stderr, "mie reply: no answer from the board (%zu words)\n", none.size());
        return 1;
    }
    unsigned long long wrong = 0, compared = 0;
    const auto differs = [&](const char *what, unsigned held, unsigned now) {
        if (wrong++ < 8) {
            fprintf(stderr, "mie reply: %s: held %04X, now %04X\n", what, held, now);
        }
    };
    // After the six header and status words: 0, count, E0, address, length, status,
    // report, system, two bytes per player, checksum. The count includes E0 and the sum.
    const auto correct = [&](const std::vector<uint32_t> &poll, unsigned one, unsigned two) {
        if (poll.size() != none.size()) {
            return false;
        }
        const uint8_t *bytes = reinterpret_cast<const uint8_t *>(poll.data() + 6);
        return bytes[1] == 11 && bytes[8] == one >> 8 && bytes[9] == (one & 0xFF) &&
               bytes[10] == two >> 8 && bytes[11] == (two & 0xFF);
    };
    for (unsigned held = 0; held < 0x10000; held++) {
        // The Maple reply is padded to whole words. An extra escape in player 2's buttons
        // or the checksum can change the byte count without changing the word count.
        inputs.player[1] = static_cast<uint16_t>(held);
        const std::vector<uint32_t> second = Poll(0);
        inputs.player[1] = 0;
        const std::vector<uint32_t> old = Poll(static_cast<uint16_t>(held));
        if (!correct(old, held, 0)) {
            differs("wrong byte count or misplaced player 1 buttons", held, held);
        }
        if (!correct(second, 0, held)) {
            differs("wrong byte count or misplaced player 2 buttons", held, held);
        }
        for (const unsigned now : {0u, 0x00E0u, 0x00D0u, 0xE0D0u, held ^ 0x0200u}) {
            Poll(static_cast<uint16_t>(held));
            std::vector<uint32_t> ram = old;
            ram.resize(64);
            inputs.player[0] = static_cast<uint16_t>(now);
            const uint32_t words = mie.Refresh(ram.data(), 64, inputs);
            const std::vector<uint32_t> want = Poll(static_cast<uint16_t>(now));
            ram.resize(words);
            compared++;
            if (ram != want) {
                differs(words ? "put to newer controls, not as a poll made with them" : "not put to newer controls", held, now);
            }
        }
    }
    // (0x33: byte 6 the board, byte 7 the count, then the message: here 32 01 00, a byte of lamps. Its report comes before the
    // switches' in the next poll's reply; without a message of its own the reply is the question's alone)
    for (const unsigned held : {0u, 0x8000u, 0x0200u, 0xE0D0u}) {
        inputs.player[0] = static_cast<uint16_t>(held);
        for (const bool lamps : {false, true}) {
            Ask(lamps ? std::vector<uint8_t>{0x33, 0, 0, 0, 0, 0, 1, 3, 0x32, 1, 0} : std::vector<uint8_t>{0x33, 0, 0, 0, 0, 0, 0, 0});
            Ask({0x15});
            const uint8_t *bytes = reinterpret_cast<const uint8_t *>(reply.data() + 6);
            const unsigned more = lamps ? 1 : 0; // (the lamps' report)
            compared++;
            if (reply.size() < 10 || bytes[1] != 11 + more || bytes[6] != 1 || bytes[6 + more] != 1 || bytes[8 + more] != held >> 8 ||
                bytes[9 + more] != (held & 0xFF)) {
                differs(lamps ? "a 0x33 with the lamps' message" : "a 0x33 with no message", held, held);
            }
        }
    }
    printf("mie_reply_test: %llu replies put to newer controls, %llu wrong\n", compared, wrong);
    return wrong ? 1 : 0;
}
