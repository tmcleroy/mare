// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE, from naomicomp.
// Sega's 315-5881, on the NAOMI's M2 ROM boards and five of the ST-V's cartridges: the chip a game hands an address and a 16-bit subkey, and then reads back a
// deciphered (and often decompressed) stream from, a 16-bit word at a time, at ROM_OFFSET 0x4001FFFE. The stream comes
// from the cartridge's ROMs or from the board's own 64 KB of RAM, which the game fills first (counter 0x01000000).
//
// The cipher is a stream cipher in counter mode around a 16-bit block cipher of two 4-round Feistel networks, keyed by
// a 30-bit game key and the subkey; a stream is made of substreams with an 18-bit header (compressed or not, and the
// length). All of it (the s-boxes and key schedules in sega_5881_tables.inc, the stream's header and the line decompressor
// with its code trees) is as MAME's 315-5881_crypt.cpp and naomim2.cpp describe it (BSD-3-Clause, Andreas Naive,
// Olivier Galibert, David Haywood; THIRD_PARTY_NOTICES.md). The game key is never stored here: it is worked out at
// load from the game's own data (Sega5881::SolveKey).
#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <memory>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <future>
#include <atomic>
#include <mutex>
#include <thread>
#include <vector>

namespace mare {

struct M2Sbox {
    uint8_t table[64];
    int inputs[6]; // (the input bits' positions; -1: none, the key's bit alone)
    int outputs[2];
};

#include "sega_5881_tables.inc"

// The block cipher, with its key schedule worked out once per game key and once per subkey
struct M2Cipher {
    uint32_t fn1[4] = {}, fn2[4] = {}; // (the game key's and the subkey's parts of the two networks' round keys)

    static uint32_t Bit(uint32_t v, int n) { return (v >> n) & 1; }

    void Set(uint32_t gameKey, uint16_t subkey) {
        std::memset(fn1, 0, sizeof fn1);
        std::memset(fn2, 0, sizeof fn2);
        for (const auto &s : kM2fn1_game_key_scheduling) {
            if (Bit(gameKey, s[0])) {
                fn1[s[1] / 24] ^= 1u << (s[1] % 24);
            }
        }
        for (const auto &s : kM2fn2_game_key_scheduling) {
            if (Bit(gameKey, s[0])) {
                fn2[s[1] / 24] ^= 1u << (s[1] % 24);
            }
        }
        for (const auto &s : kM2fn1_sequence_key_scheduling) {
            if (Bit(subkey, s[0])) {
                fn1[s[1] / 24] ^= 1u << (s[1] % 24);
            }
        }
        for (int j = 0; j < 16; j++) {
            if (Bit(subkey, j)) {
                fn2[kM2fn2_sequence_key_scheduling[j] / 24] ^= 1u << (kM2fn2_sequence_key_scheduling[j] % 24);
            }
        }
    }

    static int Feistel(int input, const M2Sbox *boxes, uint32_t keys) {
        int result = 0;
        for (int m = 0; m < 4; m++, keys >>= 6) {
            int in = 0;
            for (int k = 0; k < 6; k++) {
                if (boxes[m].inputs[k] != -1) {
                    in |= static_cast<int>(Bit(static_cast<uint32_t>(input), boxes[m].inputs[k])) << k;
                }
            }
            const int out = boxes[m].table[(in ^ keys) & 0x3F];
            result |= ((out & 1) << boxes[m].outputs[0]) | (((out >> 1) & 1) << boxes[m].outputs[1]);
        }
        return result;
    }

    template <int... B> static int Swap(int v) {
        constexpr int bits[] = {B...};
        int r = 0;
        for (int i = 0; i < 16; i++) {
            r |= ((v >> bits[i]) & 1) << (15 - i);
        }
        return r;
    }

    // The first network: the counter's middle result, the second network's extra round keys
    void Middle(uint16_t counter, uint32_t out[4]) const {
        int aux = Swap<5, 12, 14, 13, 9, 3, 6, 4, 8, 1, 15, 11, 0, 7, 10, 2>(counter);
        int b = aux >> 8;
        int a = (aux & 0xFF) ^ Feistel(b, kM2fn1_sboxes[0], fn1[0]);
        b ^= Feistel(a, kM2fn1_sboxes[1], fn1[1]);
        a ^= Feistel(b, kM2fn1_sboxes[2], fn1[2]);
        b ^= Feistel(a, kM2fn1_sboxes[3], fn1[3]);
        const int middle = (b << 8) | a;
        for (int i = 0; i < 4; i++) {
            out[i] = fn2[i];
        }
        for (int j = 0; j < 16; j++) {
            if (Bit(static_cast<uint32_t>(middle), j)) {
                out[kM2fn2_middle_result_scheduling[j] / 24] ^= 1u << (kM2fn2_middle_result_scheduling[j] % 24);
            }
        }
    }

    // The second network: a word deciphered with the keys Middle gave
    static uint16_t Second(const uint32_t keys[4], uint16_t data) {
        int aux = Swap<14, 3, 8, 12, 13, 7, 15, 4, 6, 2, 9, 5, 11, 0, 1, 10>(data);
        int b = aux >> 8;
        int a = (aux & 0xFF) ^ Feistel(b, kM2fn2_sboxes[0], keys[0]);
        b ^= Feistel(a, kM2fn2_sboxes[1], keys[1]);
        a ^= Feistel(b, kM2fn2_sboxes[2], keys[2]);
        b ^= Feistel(a, kM2fn2_sboxes[3], keys[3]);
        return static_cast<uint16_t>(Swap<15, 7, 6, 14, 13, 12, 5, 4, 3, 2, 11, 10, 9, 1, 0, 8>((b << 8) | a));
    }

    uint16_t Decrypt(uint16_t counter, uint16_t data) const {
        uint32_t keys[4];
        Middle(counter, keys);
        return Second(keys, data);
    }
};

// The board: its RAM, and the chip's stream (state as MAME keeps it, so a saved state carries it)
struct Sega5881 {
    static constexpr uint32_t kRamSize = 0x10000;
    static constexpr uint32_t kCompressed = 0x20000;

    uint32_t key = 0; // (the game key: worked out at load)
    std::shared_future<std::vector<uint32_t>> solving; // (the search started at load, if it has not been waited for yet)
    // How fast the search goes: on a few threads while the game runs beside it (a saved state started in the middle of
    // play may not read a stream for minutes), on all of them once the game waits; given up when the last board that
    // could ask is gone (after `solving`, so that this goes first)
    struct Search {
        enum : int { Beside, Hurried, Dropped };
        std::shared_ptr<std::atomic<int>> pace = std::make_shared<std::atomic<int>>(Beside);
        void Set(int to) {
            pace->store(to);
            pace->notify_all();
        }
        ~Search() { Set(Dropped); }
    };
    std::shared_ptr<Search> search;
    std::array<uint8_t, kRamSize> ram{};
    bool swapped = false; // (the ST-V's: a ROM's bytes come to the chip the other way round from a NAOMI's)

    struct Stream {
        uint32_t address = 0; // (the counter: words)
        uint16_t subkey = 0, hist = 0, buffer2a = 0;
        uint32_t header = 0;
        uint8_t ready = 0, doneCompression = 0;
        int32_t bufferPos = 0, linePos = 0, lineSize = 0, bit = 0, bit2 = 0, blockSize = 0, blockPos = 0, numLines = 0;
        uint8_t buffer[2] = {}, buffer2[2] = {};
        uint8_t line[512] = {}, linePrev[512] = {};
    } s;

    // Whether the key is known (the search started at load has finished), the search hurried onto every thread
    // meanwhile. Online play waits for this before the match's first frame: the first stream read would otherwise
    // wait for the search inside a frame, for seconds the other side hears nothing
    bool KeyReady() {
        if (!solving.valid()) {
            return true;
        }
        if (search) {
            search->Set(Search::Hurried);
        }
        return solving.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
    }

    void SetAddressLow(uint16_t v) { s.address = (s.address & 0xFFFF0000u) | v; s.ready = 0; }
    void SetAddressHigh(uint16_t v) { s.address = (s.address & 0x0000FFFFu) | (static_cast<uint32_t>(v) << 16); s.ready = 0; s.bit = 7; s.bit2 = 15; }
    void SetSubkey(uint16_t v) { s.subkey = v; s.ready = 0; }
    void WriteRam(uint32_t offset, uint16_t v) {
        offset &= kRamSize - 1;
        ram[offset] = static_cast<uint8_t>(v);
        ram[(offset + 1) & (kRamSize - 1)] = static_cast<uint8_t>(v >> 8);
    }

    // The next word of the stream, as the board's ROM_DATA gives it
    uint16_t Next(const std::vector<uint8_t> &rom) {
        if (solving.valid()) {
            if (search) {
                search->Set(Search::Hurried);
            }
            const std::vector<uint32_t> keys = solving.get(); // (the first read waits for the search)
            solving = {};
            if (keys.size() == 1) {
                key = keys[0];
            } else {
                fprintf(stderr, "mare: the 315-5881's key was not found (%zu candidates): is the set complete and unchanged?\n", keys.size());
            }
        }
        if (!s.ready) {
            m_cipher.Set(key, s.subkey);
            m_cipherKey = key;
            m_cipherSubkey = s.subkey;
            Start(rom);
        } else if (m_cipherKey != key || m_cipherSubkey != s.subkey) {
            m_cipher.Set(key, s.subkey); // (after a saved state was loaded)
            m_cipherKey = key;
            m_cipherSubkey = s.subkey;
        }
        const uint8_t *base;
        if (s.header & kCompressed) {
            if (s.linePos == s.lineSize) {
                if (s.doneCompression) {
                    Start(rom);
                }
                LineFill(rom);
            }
            base = s.line + s.linePos;
            s.linePos += 2;
        } else {
            if (s.bufferPos == 2) {
                Fill(rom);
            }
            base = s.buffer + s.bufferPos;
            s.bufferPos += 2;
        }
        return static_cast<uint16_t>(base[0] | (base[1] << 8));
    }

    // --- the key, found from what the game deciphers ---

    // A stream's word as the chip reads it (at `counter`: 0, its first), its subkey, and what it must decipher to in the
    // bits of `mask`: the stream's header (FFFD: not compressed, the longest length), as the game's own streams start,
    // or, where the game's plain text is known, its word (the chip hands back a deciphered word's top 14 bits one word
    // later: the word after the header at counter 1 has the plain text's first word's)
    struct Sample {
        uint16_t subkey = 0;
        uint16_t word = 0;
        uint16_t plain = 0xFFFD;
        uint16_t counter = 0;
        uint16_t mask = 0xFFFF;
    };
    // The game keys (30 bits) that decipher every sample as it must: tried in turn on `threads` threads, but only on
    // `beside` of them until `pace` says the game waits (Search; none: all from the start). `quiet`: what each does first;
    // `loud`: what each does once the game waits (its priority back up)
    static std::vector<uint32_t> SolveKey(const std::vector<Sample> &samples, unsigned threads, unsigned beside = ~0u,
                                          std::atomic<int> *pace = nullptr, void (*quiet)() = nullptr,
                                          void (*loud)() = nullptr);

private:
    M2Cipher m_cipher;
    uint32_t m_cipherKey = ~0u;
    uint32_t m_cipherSubkey = ~0u;

    uint16_t Source(const std::vector<uint8_t> &rom, uint32_t address) const {
        if ((address & 0xFFFF0000u) == 0x01000000u) {
            const uint32_t at = 2 * (address & 0x7FFF);
            return static_cast<uint16_t>(ram[at + 1] | (ram[at] << 8));
        }
        const size_t at = 2 * static_cast<size_t>(address);
        return at + 1 < rom.size() ? static_cast<uint16_t>(rom[at + !swapped] | (rom[at + swapped] << 8)) : 0xFFFF;
    }

    uint16_t Decrypted16(const std::vector<uint8_t> &rom) {
        const uint16_t dec = m_cipher.Decrypt(static_cast<uint16_t>(s.address), Source(rom, s.address));
        const uint16_t res = static_cast<uint16_t>((dec & 3) | (s.hist & 0xFFFC));
        s.hist = dec;
        s.address++;
        return res;
    }

    void Start(const std::vector<uint8_t> &rom) {
        s.blockPos = 0;
        s.doneCompression = 0;
        s.bufferPos = 2;
        if (s.bit2 < 14) {
            s.header = static_cast<uint32_t>(s.buffer2a & 3) << 16;
        } else {
            s.hist = 0;
            s.header = static_cast<uint32_t>(Decrypted16(rom)) << 16;
        }
        s.header |= Decrypted16(rom);
        s.numLines = static_cast<int32_t>(s.header & 0xFF) + 1;
        const int32_t blocky = static_cast<int32_t>((s.header >> 8) & 0x1FF) + 1;
        s.blockSize = s.numLines * blocky;
        if (s.header & kCompressed) {
            s.lineSize = blocky;
            s.linePos = s.lineSize;
            s.bit = 7;
            s.bit2 = 15;
        }
        s.ready = 1;
    }

    void Fill(const std::vector<uint8_t> &rom) {
        const uint16_t v = Decrypted16(rom);
        s.buffer[0] = static_cast<uint8_t>(v);
        s.buffer[1] = static_cast<uint8_t>(v >> 8);
        s.blockPos += 2;
        s.bufferPos = 0;
        if (!(s.header & kCompressed) && s.blockPos == s.blockSize) {
            Start(rom);
            s.bufferPos = 0; // (the word just read is still handed over)
        }
    }

    int CompressedBit(const std::vector<uint8_t> &rom) {
        if (s.bit2 == 15) {
            s.bit2 = 0;
            s.buffer2a = Decrypted16(rom);
            s.buffer2[0] = static_cast<uint8_t>(s.buffer2a);
            s.buffer2[1] = static_cast<uint8_t>(s.buffer2a >> 8);
            s.bufferPos = 0;
        } else {
            s.bit2++;
        }
        const int res = (s.buffer2[(s.bufferPos & 1) ^ 1] >> s.bit) & 1;
        if (--s.bit == -1) {
            s.bit = 7;
            s.bufferPos++;
        }
        return res;
    }

    void LineFill(const std::vector<uint8_t> &rom);
};

// One line of a compressed substream: every byte a repeat of a byte from the stream or a copy from the previous line
inline void Sega5881::LineFill(const std::vector<uint8_t> &rom) {
    std::memcpy(s.linePrev, s.line, sizeof s.line);
    uint8_t *lp = s.linePrev, *lc = s.line;
    const int size = s.lineSize;
    s.linePos = 0;
    for (int i = 0; i != size;) {
        // (code 0: a line's start; 1: its inside; 2-9: 7-1 bytes from its end)
        const int slot = i ? i < size - 7 ? 1 : (i & 7) + 1 : 0;
        uint32_t node = 0;
        while (!(node & 0x80)) {
            node = kM2trees[slot][CompressedBit(rom)][node];
        }
        if (node == 0xFF) {
            break; // (an empty node: not a stream this chip made; MAME loops here)
        }
        const int count = static_cast<int>(node & 7) + 1;
        if (node & 0x40) {
            static constexpr int kOffsets[4] = {0, 1, 0, -1};
            const int offset = kOffsets[(node & 0x18) >> 3];
            for (int j = 0; j != count && i < size; j++, i++) {
                lc[i ^ 1] = lp[(((i + offset) % size + size) % size) ^ 1];
            }
        } else {
            int byte = 0;
            for (int b = 0; b < 8; b++) {
                byte = (byte << 1) | CompressedBit(rom);
            }
            for (int j = 0; j != count && i < size; j++) {
                lc[(i++) ^ 1] = static_cast<uint8_t>(byte);
            }
        }
    }
    if (++s.blockPos == s.numLines) {
        s.doneCompression = 1;
    }
}

// The search, quick: each Feistel round's s-boxes as tables of the 8-bit half they read, every key bit's and subkey's
// part of the round keys XORed in as the keys are walked in Gray-code order (one key bit changes at each step)
inline std::vector<uint32_t> Sega5881::SolveKey(const std::vector<Sample> &samples, unsigned threads, unsigned beside,
                                              std::atomic<int> *pace, void (*quiet)(), void (*loud)()) {
    struct Net {
        uint8_t gather[4][4][256]; // (round, s-box, half: the s-box's 6 input bits)
        uint16_t out[4][4][64];    // (round, s-box, input: its 2 output bits in place)
        void Make(const M2Sbox (*boxes)[4]) {
            for (int r = 0; r < 4; r++) {
                for (int m = 0; m < 4; m++) {
                    const M2Sbox &b = boxes[r][m];
                    for (int x = 0; x < 256; x++) {
                        int in = 0;
                        for (int k = 0; k < 6; k++) {
                            if (b.inputs[k] != -1) {
                                in |= ((x >> b.inputs[k]) & 1) << k;
                            }
                        }
                        gather[r][m][x] = static_cast<uint8_t>(in);
                    }
                    for (int i = 0; i < 64; i++) {
                        const int o = b.table[i];
                        out[r][m][i] = static_cast<uint16_t>(((o & 1) << b.outputs[0]) | (((o >> 1) & 1) << b.outputs[1]));
                    }
                }
            }
        }
        int F(int r, int x, uint32_t k) const {
            return out[r][0][(gather[r][0][x] ^ k) & 63] | out[r][1][(gather[r][1][x] ^ (k >> 6)) & 63]
                 | out[r][2][(gather[r][2][x] ^ (k >> 12)) & 63] | out[r][3][(gather[r][3][x] ^ (k >> 18)) & 63];
        }
    };
    auto net1 = std::make_unique<Net>(), net2 = std::make_unique<Net>();
    net1->Make(kM2fn1_sboxes);
    net2->Make(kM2fn2_sboxes);
    // Every key bit's part of the round keys (bit n: index n), the middle result's (two bytes' tables)
    struct Part { uint32_t fn1[4] = {}, fn2[4] = {}; };
    std::array<Part, 30> keyPart;
    for (const auto &s : kM2fn1_game_key_scheduling) {
        keyPart[s[0]].fn1[s[1] / 24] ^= 1u << (s[1] % 24);
    }
    for (const auto &s : kM2fn2_game_key_scheduling) {
        keyPart[s[0]].fn2[s[1] / 24] ^= 1u << (s[1] % 24);
    }
    static uint32_t middlePart[2][256][4];
    for (int half = 0; half < 2; half++) {
        for (int x = 0; x < 256; x++) {
            for (int i = 0; i < 4; i++) {
                middlePart[half][x][i] = 0;
            }
            for (int j = 0; j < 8; j++) {
                if ((x >> j) & 1) {
                    const int at = kM2fn2_middle_result_scheduling[half * 8 + j];
                    middlePart[half][x][at / 24] ^= 1u << (at % 24);
                }
            }
        }
    }
    // Each sample: its subkey's part, the counter's and the word's first halves
    // (want, mask: what the second network's halves must be, in the bits the sample says: its plain word and mask with the
    // last Swap undone)
    struct Prep { uint32_t fn1[4], fn2[4]; int counterA, counterB, dataA, dataB, wantX, wantY, maskX, maskY; };
    std::vector<Prep> prep;
    for (const Sample &s : samples) {
        M2Cipher c;
        c.Set(0, s.subkey);
        Prep p{};
        for (int i = 0; i < 4; i++) {
            p.fn1[i] = c.fn1[i];
            p.fn2[i] = c.fn2[i];
        }
        const int counter = M2Cipher::Swap<5, 12, 14, 13, 9, 3, 6, 4, 8, 1, 15, 11, 0, 7, 10, 2>(s.counter);
        p.counterB = counter >> 8;
        p.counterA = counter & 0xFF;
        const int data = M2Cipher::Swap<14, 3, 8, 12, 13, 7, 15, 4, 6, 2, 9, 5, 11, 0, 1, 10>(s.word);
        p.dataB = data >> 8;
        p.dataA = data & 0xFF;
        // (the last Swap's output bit 15 - i is its input's kOut[i])
        static constexpr int kOut[16] = {15, 7, 6, 14, 13, 12, 5, 4, 3, 2, 11, 10, 9, 1, 0, 8};
        const auto unswap = [](int v) {
            int r = 0;
            for (int i = 0; i < 16; i++) {
                r |= ((v >> (15 - i)) & 1) << kOut[i];
            }
            return r;
        };
        const int want = unswap(s.plain & s.mask), mask = unswap(s.mask);
        p.wantX = want & 0xFF;
        p.wantY = want >> 8;
        p.maskX = mask & 0xFF;
        p.maskY = mask >> 8;
        prep.push_back(p);
    }
    if (prep.empty()) {
        return {};
    }
    // The keys split among the threads by six of their bits; each walks the other 24 in Gray-code order, those that come
    // into the first network latest changing most often: the first sample's rounds before the one a changed bit comes into
    // are the key before's (and that sample turns down nearly every key). The second network's low half is whole after its
    // third round, and is looked at there. Every key is tried: three samples may leave two keys (one bit apart, in a test)
    int enters[30]; // (the first network's round each key bit first comes into; 4: none)
    for (int &e : enters) {
        e = 4;
    }
    for (const auto &s : kM2fn1_game_key_scheduling) {
        enters[s[0]] = std::min(enters[s[0]], s[1] / 24);
    }
    int order[30]; // (the bits by how often they change: the Gray code's first most)
    for (int b = 0; b < 30; b++) {
        order[b] = b;
    }
    std::stable_sort(order, order + 30, [&](int x, int y) { return enters[x] > enters[y]; });
    constexpr int kLowBits = 24;
    std::atomic<uint32_t> nextTop{0};
    std::mutex lock;
    std::vector<uint32_t> found;
    const Net &n1 = *net1, &n2 = *net2;
    const auto second = [&](const Prep &p, int a, int b, const uint32_t *g2) {
        const uint32_t *ma = middlePart[0][a], *mb = middlePart[1][b];
        int y = p.dataB;
        int x = p.dataA ^ n2.F(0, y, g2[0] ^ p.fn2[0] ^ ma[0] ^ mb[0]);
        y ^= n2.F(1, x, g2[1] ^ p.fn2[1] ^ ma[1] ^ mb[1]);
        x ^= n2.F(2, y, g2[2] ^ p.fn2[2] ^ ma[2] ^ mb[2]);
        if ((x ^ p.wantX) & p.maskX) {
            return false;
        }
        y ^= n2.F(3, x, g2[3] ^ p.fn2[3] ^ ma[3] ^ mb[3]);
        return !((y ^ p.wantY) & p.maskY);
    };
    const auto deciphers = [&](const Prep &p, const uint32_t *g1, const uint32_t *g2) {
        int b = p.counterB;
        int a = p.counterA ^ n1.F(0, b, g1[0] ^ p.fn1[0]);
        b ^= n1.F(1, a, g1[1] ^ p.fn1[1]);
        a ^= n1.F(2, b, g1[2] ^ p.fn1[2]);
        b ^= n1.F(3, a, g1[3] ^ p.fn1[3]);
        return second(p, a, b, g2);
    };
    auto work = [&] {
        bool raised = false; // (loud: called once on each thread, when the game has begun waiting)
        const auto hurry = [&] {
            if (loud && !raised && pace && *pace == Search::Hurried) {
                loud();
                raised = true;
            }
        };
        const Prep &first = prep[0];
        for (uint32_t top; (top = nextTop++) < (1u << (30 - kLowBits)) && !(pace && *pace == Search::Dropped);) {
            uint32_t g1[4] = {}, g2[4] = {}, key = 0;
            for (int at = kLowBits; at < 30; at++) {
                if ((top >> (at - kLowBits)) & 1) {
                    const int bit = order[at];
                    key |= 1u << bit;
                    for (int i = 0; i < 4; i++) {
                        g1[i] ^= keyPart[bit].fn1[i];
                        g2[i] ^= keyPart[bit].fn2[i];
                    }
                }
            }
            int ha[5] = {first.counterA}, hb[5] = {first.counterB}; // (the first sample's halves before each round)
            int from = 0;
            for (uint32_t i = 0;; i++) {
                if (!(i & 0xFFFFF)) {
                    hurry(); // (a thread kept below the game's priority while it ran beside it: as high as any, now it waits)
                }
                int a = ha[from], b = hb[from];
                for (int r = from; r < 4; r++) {
                    if (r & 1) {
                        b ^= n1.F(r, a, g1[r] ^ first.fn1[r]);
                    } else {
                        a ^= n1.F(r, b, g1[r] ^ first.fn1[r]);
                    }
                    ha[r + 1] = a;
                    hb[r + 1] = b;
                }
                if (second(first, a, b, g2)) {
                    bool all = true;
                    for (size_t n = 1; n < prep.size() && all; n++) {
                        all = deciphers(prep[n], g1, g2);
                    }
                    if (all) {
                        std::lock_guard<std::mutex> hold(lock);
                        found.push_back(key);
                    }
                }
                if (i + 1 == (1u << kLowBits)) {
                    break;
                }
                const int bit = order[__builtin_ctz(i + 1)]; // (the bit the Gray code changes next)
                key ^= 1u << bit;
                for (int k = 0; k < 4; k++) {
                    g1[k] ^= keyPart[bit].fn1[k];
                    g2[k] ^= keyPart[bit].fn2[k];
                }
                from = enters[bit];
            }
        }
    };
    std::vector<std::thread> pool;
    for (unsigned t = 1; t < std::max(1u, threads); t++) {
        pool.emplace_back([&, later = pace && t >= beside] {
            if (quiet) {
                quiet();
            }
            if (later) {
                pace->wait(Search::Beside);
            }
            work();
        });
    }
    if (quiet) {
        quiet();
    }
    work();
    if (pace) { // (all taken: those still waiting to begin have nothing to do)
        int still = Search::Beside;
        pace->compare_exchange_strong(still, Search::Hurried);
        pace->notify_all();
    }
    for (std::thread &t : pool) {
        t.join();
    }
    return found;
}

} // namespace mare
