// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
#include "chd.h"

#define DR_FLAC_NO_STDIO
#include "../third_party/dr_flac.h" // (compiled once, in runtime/dr_flac.cpp)
#include "../recomp-common/lzma/LzmaDec.h"

#include <zlib.h>

#include <cstdlib>
#include <cstring>

namespace mare {
namespace {

uint32_t Be(const uint8_t *p, int bytes) {
    uint32_t v = 0;
    for (int i = 0; i < bytes; i++) {
        v = v << 8 | p[i];
    }
    return v;
}
uint64_t Be48(const uint8_t *p) {
    return static_cast<uint64_t>(Be(p, 2)) << 32 | Be(p + 2, 4);
}
uint64_t Be64(const uint8_t *p) {
    return static_cast<uint64_t>(Be(p, 4)) << 32 | Be(p + 4, 4);
}
constexpr uint32_t Tag(const char *s) {
    return static_cast<uint32_t>(static_cast<uint8_t>(s[0])) << 24 | static_cast<uint32_t>(static_cast<uint8_t>(s[1])) << 16 |
           static_cast<uint32_t>(static_cast<uint8_t>(s[2])) << 8 | static_cast<uint8_t>(s[3]);
}

uint16_t Crc16(const uint8_t *p, size_t size) { // (CCITT, from FFFF)
    static const auto table = [] {
        std::vector<uint16_t> t(256);
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t v = i << 8;
            for (int bit = 0; bit < 8; bit++) {
                v = v & 0x8000 ? v << 1 ^ 0x1021 : v << 1;
            }
            t[i] = static_cast<uint16_t>(v);
        }
        return t;
    }();
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < size; i++) {
        crc = static_cast<uint16_t>(crc << 8 ^ table[crc >> 8 ^ p[i]]);
    }
    return crc;
}

// Bits, the highest first; zeros past the end
struct Bits {
    const uint8_t *data;
    size_t size;
    size_t at = 0;
    uint32_t Peek(int count) const {
        uint32_t v = 0;
        size_t byte = at >> 3;
        const int skip = static_cast<int>(at & 7);
        uint64_t window = 0;
        for (int i = 0; i < 5; i++, byte++) {
            window = window << 8 | (byte < size ? data[byte] : 0);
        }
        v = static_cast<uint32_t>(window >> (40 - skip - count));
        return count == 32 ? v : v & ((1u << count) - 1);
    }
    uint32_t Read(int count) {
        if (!count) {
            return 0;
        }
        const uint32_t v = Peek(count);
        at += static_cast<size_t>(count);
        return v;
    }
    bool Over() const {
        return at > size * 8;
    }
};

// A canonical Huffman code, its longest codes first
struct Huffman {
    int longest;
    std::vector<uint8_t> lengths;
    std::vector<uint32_t> lookup;
    Huffman(int codes, int bits)
        : longest(bits)
        , lengths(static_cast<size_t>(codes))
        , lookup(size_t{1} << bits) {
    }
    bool Build() {
        uint32_t histogram[33] = {};
        for (uint8_t l : lengths) {
            if (l > longest) {
                return false;
            }
            histogram[l]++;
        }
        uint32_t start = 0;
        for (int l = 32; l > 0; l--) {
            const uint32_t next = (start + histogram[l]) >> 1;
            if (l != 1 && next * 2 != start + histogram[l]) {
                return false;
            }
            histogram[l] = start;
            start = next;
        }
        for (size_t symbol = 0; symbol < lengths.size(); symbol++) {
            if (const int l = lengths[symbol]) {
                const int shift = longest - l;
                const size_t from = static_cast<size_t>(histogram[l]++) << shift;
                for (size_t i = 0; i < size_t{1} << shift; i++) {
                    if (from + i >= lookup.size()) {
                        return false;
                    }
                    lookup[from + i] = static_cast<uint32_t>(symbol << 5 | static_cast<size_t>(l));
                }
            }
        }
        return true;
    }
    uint32_t Next(Bits &bits) const {
        const uint32_t v = lookup[bits.Peek(longest)];
        bits.at += v & 31;
        return v >> 5;
    }
};

bool Unhuffman(const uint8_t *src, size_t length, uint8_t *out, size_t size) {
    Bits bits{src, length};
    Huffman small(24, 6), whole(256, 16);
    small.lengths[0] = static_cast<uint8_t>(bits.Read(3));
    const uint32_t start = bits.Read(3) + 1;
    uint32_t count = 0;
    for (uint32_t i = 1; i < 24; i++) {
        if (i >= start && count != 7) {
            count = bits.Read(3);
            small.lengths[i] = static_cast<uint8_t>(count == 7 ? 0 : count);
        }
    }
    if (!small.Build()) {
        return false;
    }
    uint8_t last = 0;
    for (size_t code = 0; code < 256 && !bits.Over();) {
        if (const uint32_t v = small.Next(bits)) {
            whole.lengths[code++] = last = static_cast<uint8_t>(v - 1);
            continue;
        }
        uint32_t repeat = bits.Read(3) + 2;
        repeat += repeat == 9 ? bits.Read(8) : 0;
        for (; repeat && code < 256; repeat--) {
            whole.lengths[code++] = last;
        }
    }
    if (bits.Over() || !whole.Build()) {
        return false;
    }
    for (size_t i = 0; i < size; i++) {
        out[i] = static_cast<uint8_t>(whole.Next(bits));
    }
    return !bits.Over();
}

bool Inflate(const uint8_t *src, size_t length, uint8_t *out, size_t size) {
    z_stream z{};
    if (inflateInit2(&z, -MAX_WBITS) != Z_OK) {
        return false;
    }
    z.next_in = const_cast<uint8_t *>(src);
    z.avail_in = static_cast<uInt>(length);
    z.next_out = out;
    z.avail_out = static_cast<uInt>(size);
    inflate(&z, Z_FINISH);
    inflateEnd(&z);
    return z.avail_out == 0;
}

bool Unlzma(const uint8_t *src, size_t length, uint8_t *out, size_t size) {
    static const ISzAlloc alloc = {[](ISzAllocPtr, size_t n) { return malloc(n); }, [](ISzAllocPtr, void *p) { free(p); }};
    uint32_t dictionary = 4096;
    while (dictionary < size) {
        dictionary <<= 1;
    }
    Byte props[LZMA_PROPS_SIZE] = {0x5D}; // (lc 3, lp 0, pb 2)
    for (int i = 0; i < 4; i++) {
        props[1 + i] = static_cast<Byte>(dictionary >> (i * 8));
    }
    SizeT got = size, used = length;
    ELzmaStatus status;
    LzmaDecode(out, &got, src, &used, props, LZMA_PROPS_SIZE, LZMA_FINISH_ANY, &status, &alloc);
    return got == size;
}

// (FLAC frames with no header before them: 44100 Hz, stereo, 16 bits. The first byte is the samples' byte order)
bool Unflac(const uint8_t *src, size_t length, uint8_t *out, size_t size) {
    if (length < 2 || (src[0] != 'L' && src[0] != 'B')) {
        return false;
    }
    size_t block = size / 4;
    while (block > 2048) {
        block /= 2;
    }
    std::vector<uint8_t> stream = {0x66, 0x4C, 0x61, 0x43, 0x80, 0, 0, 0x22};
    stream.resize(0x2A);
    stream[8] = stream[10] = static_cast<uint8_t>(block >> 8);
    stream[9] = stream[11] = static_cast<uint8_t>(block);
    stream[18] = 0x0A;
    stream[19] = 0xC4;
    stream[20] = 0x42;
    stream[21] = 0xF0;
    stream.insert(stream.end(), src + 1, src + length);
    drflac *flac = drflac_open_memory(stream.data(), stream.size(), nullptr);
    if (!flac) {
        return false;
    }
    std::vector<drflac_int16> samples(size / 2);
    const drflac_uint64 got = drflac_read_pcm_frames_s16(flac, size / 4, samples.data());
    drflac_close(flac);
    const int low = src[0] == 'B';
    for (size_t i = 0; i < samples.size(); i++) {
        out[i * 2 + static_cast<size_t>(low)] = static_cast<uint8_t>(samples[i]);
        out[i * 2 + static_cast<size_t>(1 - low)] = static_cast<uint8_t>(samples[i] >> 8);
    }
    return got == size / 4;
}

bool Unpack(uint32_t codec, const uint8_t *src, size_t length, uint8_t *out, size_t size) {
    return codec == Tag("lzma")   ? Unlzma(src, length, out, size)
           : codec == Tag("zlib") ? Inflate(src, length, out, size)
           : codec == Tag("huff") ? Unhuffman(src, length, out, size)
           : codec == Tag("flac") ? Unflac(src, length, out, size)
                                  : false;
}

} // namespace

uint32_t ChdMark(const uint8_t *header, size_t size) {
    return size >= kChdHeader && !memcmp(header, "MComprHD", 8) && Be(header + 12, 4) == 5 ? Be(header + 84, 4) : 0;
}

std::vector<uint8_t> ChdNote(const std::vector<uint8_t> &file, const char *tag) {
    if (!ChdMark(file.data(), file.size())) {
        return {};
    }
    uint64_t at = Be64(&file[48]);
    for (int guard = 0; at && at + 16 <= file.size() && guard < 1000; guard++) {
        const uint64_t length = Be(&file[at + 5], 3);
        if (Be(&file[at], 4) == Tag(tag) && at + 16 + length <= file.size()) {
            const auto from = file.begin() + static_cast<ptrdiff_t>(at + 16);
            return {from, from + static_cast<ptrdiff_t>(length)};
        }
        at = Be64(&file[at + 8]);
    }
    return {};
}

bool ReadChd(const std::vector<uint8_t> &file, std::vector<uint8_t> &out, std::string &error) {
    error = "the card's image is damaged";
    if (!ChdMark(file.data(), file.size())) {
        return false;
    }
    const uint64_t bytes = Be64(&file[32]), map = Be64(&file[40]);
    const uint32_t hunk = Be(&file[56], 4);
    if (!Be(&file[16], 4) || !hunk || hunk > 1 << 20 || hunk % 4 || bytes > 1 << 28 || map + 16 > file.size()) {
        return false;
    }
    const size_t count = static_cast<size_t>((bytes + hunk - 1) / hunk);
    const uint32_t mapBytes = Be(&file[map], 4);
    const int lengthBits = file[map + 12], selfBits = file[map + 13];
    if (map + 16 + mapBytes > file.size() || lengthBits > 32 || selfBits > 32) {
        return false;
    }
    // How each part is kept: 0-3 one of the four codecs, 4 as it is, 5 the same as an earlier one; 7 and 8 the last again, so many
    // times; 9 the same earlier one as last, 10 the one after that
    Bits bits{&file[map + 16], mapBytes};
    Huffman code(16, 8);
    for (size_t i = 0; i < 16 && !bits.Over();) {
        const uint8_t v = static_cast<uint8_t>(bits.Read(4));
        if (v != 1) {
            code.lengths[i++] = v;
        } else if (const uint8_t w = static_cast<uint8_t>(bits.Read(4)); w == 1) {
            code.lengths[i++] = 1;
        } else {
            for (uint32_t repeat = bits.Read(4) + 3; repeat && i < 16; repeat--) {
                code.lengths[i++] = w;
            }
        }
    }
    if (!code.Build()) {
        return false;
    }
    std::vector<uint8_t> kinds(count);
    uint8_t last = 0;
    uint32_t repeat = 0;
    for (uint8_t &kind : kinds) {
        if (!repeat) {
            const uint32_t v = code.Next(bits);
            if (v == 7) {
                repeat = 3 + code.Next(bits);
            } else if (v == 8) {
                repeat = 19 + (code.Next(bits) << 4);
                repeat += code.Next(bits);
            } else {
                last = static_cast<uint8_t>(v);
                repeat = 1;
            }
        }
        kind = last;
        repeat--;
    }
    out.assign(count * hunk, 0);
    uint64_t at = Be48(&file[map + 4]), same = 0;
    for (size_t i = 0; i < count; i++) {
        uint8_t *to = &out[i * hunk];
        if (kinds[i] <= 4) {
            const uint32_t length = kinds[i] == 4 ? hunk : bits.Read(lengthBits);
            const uint32_t crc = bits.Read(16);
            if (at + length > file.size() || length < 1) {
                return false;
            }
            if (kinds[i] == 4) {
                memcpy(to, &file[at], hunk);
            } else if (!Unpack(Be(&file[16 + kinds[i] * 4u], 4), &file[at], length, to, hunk)) {
                return false;
            }
            if (Crc16(to, hunk) != crc) {
                return false;
            }
            at += length;
            continue;
        }
        if (kinds[i] == 5) {
            same = bits.Read(selfBits);
        } else if (kinds[i] == 10) {
            same++;
        } else if (kinds[i] != 9) {
            return false; // (a part of another image)
        }
        if (same >= i) {
            return false;
        }
        memcpy(to, &out[same * hunk], hunk);
    }
    out.resize(bytes);
    error.clear();
    return !bits.Over();
}

} // namespace mare
