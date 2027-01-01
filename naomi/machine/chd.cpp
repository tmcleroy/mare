// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
#include "chd.h"

#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_STDIO
#include "../third_party/dr_flac.h"

#include <lzma.h>
#include <zstd.h>
#include <zlib.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>

namespace naomicomp {

namespace {
    uint32_t Be32(const uint8_t *p) {
        return (static_cast<uint32_t>(p[0]) << 24) | (p[1] << 16) | (p[2] << 8) | p[3];
    }
    uint64_t Be48(const uint8_t *p) {
        return (static_cast<uint64_t>(Be32(p)) << 16) | (p[4] << 8) | p[5];
    }
    uint64_t Be64(const uint8_t *p) {
        return (static_cast<uint64_t>(Be32(p)) << 32) | Be32(p + 4);
    }
    constexpr uint32_t Tag(const char (&s)[5]) {
        return (static_cast<uint32_t>(s[0]) << 24) | (s[1] << 16) | (s[2] << 8) | s[3];
    }
    enum : uint8_t {
        kType0 = 0, kType1, kType2, kType3, kNone, kSelf, kParent, kRleSmall, kRleLarge, kSelf0, kSelf1, kParentSelf,
        kParent0, kParent1,
    };
    constexpr uint32_t kCdFrame = 2448, kCdSector = 2352, kCdSubcode = 96;

    // Bits, most significant first
    struct Bits {
        const uint8_t *data;
        size_t size, at = 0; // (in bits)
        uint32_t Read(int count) {
            uint32_t v = 0;
            for (int i = 0; i < count; i++) {
                const size_t byte = at >> 3;
                const uint32_t bit = byte < size ? (data[byte] >> (7 - (at & 7))) & 1 : 0;
                v = (v << 1) | bit;
                at++;
            }
            return v;
        }
        uint32_t Peek(int count) {
            const size_t saved = at;
            const uint32_t v = Read(count);
            at = saved;
            return v;
        }
    };

    // The map's Huffman code: 16 symbols of up to 8 bits, its lengths sent with a run-length code
    struct Huffman {
        uint8_t lengths[16] = {};
        uint16_t lookup[256] = {}; // symbol << 5 | length, by the next 8 bits
        bool Import(Bits &bits) {
            int node = 0;
            while (node < 16) {
                int length = static_cast<int>(bits.Read(4));
                if (length != 1) {
                    lengths[node++] = static_cast<uint8_t>(length);
                    continue;
                }
                length = static_cast<int>(bits.Read(4));
                if (length == 1) {
                    lengths[node++] = 1;
                    continue;
                }
                int repeat = static_cast<int>(bits.Read(4)) + 3;
                while (repeat-- && node < 16) {
                    lengths[node++] = static_cast<uint8_t>(length);
                }
            }
            // canonical codes, longest first
            uint32_t histogram[33] = {};
            for (uint8_t l : lengths) {
                histogram[l]++;
            }
            uint32_t start = 0;
            for (int length = 32; length > 0; length--) {
                const uint32_t next = (start + histogram[length]) >> 1;
                histogram[length] = start;
                start = next;
            }
            for (int symbol = 0; symbol < 16; symbol++) {
                const int l = lengths[symbol];
                if (l == 0) {
                    continue;
                }
                const uint32_t code = histogram[l]++;
                const int shift = 8 - l;
                for (uint32_t fill = 0; fill < (1u << shift); fill++) {
                    lookup[(code << shift) | fill] = static_cast<uint16_t>((symbol << 5) | l);
                }
            }
            return true;
        }
        uint8_t Decode(Bits &bits) {
            const uint16_t entry = lookup[bits.Peek(8)];
            bits.at += entry & 31;
            return static_cast<uint8_t>(entry >> 5);
        }
    };

    bool Inflate(const uint8_t *src, uint32_t length, uint8_t *out, uint32_t outLength) {
        z_stream z{};
        if (inflateInit2(&z, -MAX_WBITS) != Z_OK) {
            return false;
        }
        z.next_in = const_cast<uint8_t *>(src);
        z.avail_in = length;
        z.next_out = out;
        z.avail_out = outLength;
        const int r = inflate(&z, Z_FINISH);
        inflateEnd(&z);
        return r == Z_STREAM_END || z.avail_out == 0;
    }

    // MAME's Zstandard: a whole frame for the hunk (its size not always in its header)
    bool Unzstd(const uint8_t *src, uint32_t length, uint8_t *out, uint32_t outLength) {
        const size_t n = ZSTD_decompress(out, outLength, src, length);
        return !ZSTD_isError(n) && n == outLength;
    }

    // MAME's LZMA: raw LZMA1, lc 3 lp 0 pb 2, a dictionary at least the hunk's size, no end marker
    bool Unlzma(const uint8_t *src, uint32_t length, uint8_t *out, uint32_t outLength, uint32_t hunkBytes) {
        lzma_options_lzma options{};
        lzma_lzma_preset(&options, 9);
        uint32_t dict = 4096;
        while (dict < hunkBytes) {
            dict <<= 1;
        }
        options.dict_size = dict;
        options.lc = 3;
        options.lp = 0;
        options.pb = 2;
        lzma_filter filters[2] = {{LZMA_FILTER_LZMA1, &options}, {LZMA_VLI_UNKNOWN, nullptr}};
        lzma_stream s = LZMA_STREAM_INIT;
        if (lzma_raw_decoder(&s, filters) != LZMA_OK) {
            return false;
        }
        s.next_in = src;
        s.avail_in = length;
        s.next_out = out;
        s.avail_out = outLength;
        lzma_ret r = LZMA_OK;
        while (s.avail_out && (r == LZMA_OK)) {
            r = lzma_code(&s, s.avail_in ? LZMA_RUN : LZMA_FINISH);
            if (r == LZMA_OK && s.avail_in == 0 && s.avail_out) {
                r = lzma_code(&s, LZMA_FINISH);
                break;
            }
        }
        const bool ok = s.avail_out == 0;
        lzma_end(&s);
        return ok;
    }
    // CHD's FLAC: frames with no stream header of their own (MAME writes 44.1 kHz stereo 16-bit, blocks of a quarter of the
    // hunk's bytes halved to 2048 or less); a STREAMINFO block is made for them, as libchdr does. Samples come out as
    // big-endian bytes (the CD's order)
    bool Unflac(const uint8_t *src, uint32_t length, uint8_t *out, uint32_t outBytes) {
        uint32_t block = outBytes / 4;
        while (block > 2048) {
            block /= 2;
        }
        uint8_t header[0x2A] = {0x66, 0x4C, 0x61, 0x43, 0x80, 0x00, 0x00, 0x22, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                0x0A, 0xC4, 0x42, 0xF0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        header[0x08] = header[0x0A] = static_cast<uint8_t>(block >> 8);
        header[0x09] = header[0x0B] = static_cast<uint8_t>(block);
        std::vector<uint8_t> stream(header, header + sizeof(header));
        stream.insert(stream.end(), src, src + length);
        drflac *flac = drflac_open_memory(stream.data(), stream.size(), nullptr);
        if (!flac) {
            return false;
        }
        const drflac_uint64 frames = outBytes / 4;
        std::vector<drflac_int16> pcm(frames * 2);
        const drflac_uint64 got = drflac_read_pcm_frames_s16(flac, frames, pcm.data());
        drflac_close(flac);
        if (got != frames) {
            return false;
        }
        for (size_t i = 0; i < pcm.size(); i++) {
            const uint16_t v = static_cast<uint16_t>(pcm[i]);
            out[i * 2] = static_cast<uint8_t>(v >> 8);
            out[i * 2 + 1] = static_cast<uint8_t>(v);
        }
        return true;
    }
} // namespace

Chd::~Chd() {
    if (m_file) {
        fclose(m_file);
    }
}

bool Chd::ReadAt(uint64_t offset, void *data, size_t size) {
    return fseeko(m_file, static_cast<off_t>(offset), SEEK_SET) == 0 && fread(data, 1, size, m_file) == size;
}

bool Chd::Open(const std::string &path, std::string &error) {
    m_file = fopen(path.c_str(), "rb");
    uint8_t header[124];
    if (!m_file || !ReadAt(0, header, sizeof(header)) || std::memcmp(header, "MComprHD", 8) != 0) {
        error = std::filesystem::exists(std::filesystem::u8path(path)) ? "cannot read the CHD image " + path : "there is no " + path;
        return false;
    }
    if (Be32(&header[12]) != 5) {
        error = path + " is an old CHD (version " + std::to_string(Be32(&header[12])) + "); version 5 is needed";
        return false;
    }
    for (int i = 0; i < 4; i++) {
        m_codecs[i] = Be32(&header[16 + i * 4]);
    }
    m_logicalBytes = Be64(&header[32]);
    m_mapOffset = Be64(&header[40]);
    m_metaOffset = Be64(&header[48]);
    m_hunkBytes = Be32(&header[56]);
    m_unitBytes = Be32(&header[60]);
    std::memcpy(m_sha1, &header[84], 20);
    m_hunkCount = static_cast<uint32_t>((m_logicalBytes + m_hunkBytes - 1) / m_hunkBytes);
    return DecodeMap(error);
}

bool Chd::DecodeMap(std::string &error) {
    m_map.assign(m_hunkCount, Entry{});
    if (m_codecs[0] == 0) {
        // (an uncompressed image: a table of 4-byte offsets in units of the hunk size)
        std::vector<uint8_t> raw(static_cast<size_t>(m_hunkCount) * 4);
        if (!ReadAt(m_mapOffset, raw.data(), raw.size())) {
            error = "the CHD's map could not be read";
            return false;
        }
        for (uint32_t h = 0; h < m_hunkCount; h++) {
            m_map[h] = {kNone, m_hunkBytes, static_cast<uint64_t>(Be32(&raw[h * 4])) * m_hunkBytes};
        }
        return true;
    }
    uint8_t mapHeader[16];
    if (!ReadAt(m_mapOffset, mapHeader, 16)) {
        error = "the CHD's map could not be read";
        return false;
    }
    const uint32_t mapBytes = Be32(&mapHeader[0]);
    const uint64_t firstOffset = Be48(&mapHeader[4]);
    const int lengthBits = mapHeader[12], selfBits = mapHeader[13], parentBits = mapHeader[14];
    std::vector<uint8_t> compressed(mapBytes);
    if (!ReadAt(m_mapOffset + 16, compressed.data(), compressed.size())) {
        error = "the CHD's map could not be read";
        return false;
    }
    Bits bits{compressed.data(), compressed.size()};
    Huffman huffman;
    huffman.Import(bits);
    // The hunks' compression types (with runs of the last)
    uint8_t last = 0;
    int repeat = 0;
    for (uint32_t h = 0; h < m_hunkCount; h++) {
        if (repeat > 0) {
            m_map[h].type = last;
            repeat--;
            continue;
        }
        const uint8_t v = huffman.Decode(bits);
        if (v == kRleSmall) {
            m_map[h].type = last;
            repeat = 2 + huffman.Decode(bits);
        } else if (v == kRleLarge) {
            m_map[h].type = last;
            repeat = 2 + 16 + (huffman.Decode(bits) << 4);
            repeat += huffman.Decode(bits);
        } else {
            m_map[h].type = last = v;
        }
    }
    // Their places and lengths
    uint64_t offset = firstOffset;
    uint64_t lastSelf = 0, lastParent = 0;
    for (uint32_t h = 0; h < m_hunkCount; h++) {
        Entry &e = m_map[h];
        switch (e.type) {
        case kType0: case kType1: case kType2: case kType3:
            e.offset = offset;
            e.length = bits.Read(lengthBits);
            offset += e.length;
            bits.Read(16); // (crc)
            break;
        case kNone:
            e.offset = offset;
            e.length = m_hunkBytes;
            offset += e.length;
            bits.Read(16);
            break;
        case kSelf:
            lastSelf = e.offset = bits.Read(selfBits);
            break;
        case kParent:
            lastParent = e.offset = bits.Read(parentBits);
            break;
        case kSelf1:
            lastSelf++;
            [[fallthrough]];
        case kSelf0:
            e.type = kSelf;
            e.offset = lastSelf;
            break;
        case kParentSelf:
            e.type = kParent;
            lastParent = e.offset = (static_cast<uint64_t>(h) * m_hunkBytes) / m_unitBytes;
            break;
        case kParent1:
            lastParent += m_hunkBytes / m_unitBytes;
            [[fallthrough]];
        case kParent0:
            e.type = kParent;
            e.offset = lastParent;
            break;
        default: break;
        }
    }
    return true;
}

bool Chd::Decompress(uint32_t codec, const uint8_t *src, uint32_t length, std::vector<uint8_t> &out) {
    if (codec == Tag("cdfl")) {
        const uint32_t frames = m_hunkBytes / kCdFrame;
        std::vector<uint8_t> sectors(static_cast<size_t>(frames) * kCdSector);
        if (!Unflac(src, length, sectors.data(), static_cast<uint32_t>(sectors.size()))) {
            return false;
        }
        out.assign(m_hunkBytes, 0);
        for (uint32_t f = 0; f < frames; f++) {
            std::memcpy(&out[f * kCdFrame], &sectors[f * kCdSector], kCdSector);
        }
        return true;
    }
    if (codec == Tag("cdlz") || codec == Tag("cdzl") || codec == Tag("cdzs")) {
        // A CD hunk: the sectors' data compressed together, then the subcode (not needed here)
        const uint32_t frames = m_hunkBytes / kCdFrame;
        const uint32_t eccBytes = (frames + 7) / 8, lengthBytes = m_hunkBytes < 65536 ? 2 : 3;
        const uint32_t headerBytes = eccBytes + lengthBytes;
        uint32_t baseLength = (src[eccBytes] << 8) | src[eccBytes + 1];
        if (lengthBytes > 2) {
            baseLength = (baseLength << 8) | src[eccBytes + 2];
        }
        std::vector<uint8_t> sectors(static_cast<size_t>(frames) * kCdSector);
        const uint32_t sectorBytes = static_cast<uint32_t>(sectors.size());
        const bool ok = codec == Tag("cdlz")   ? Unlzma(src + headerBytes, baseLength, sectors.data(), sectorBytes, m_hunkBytes)
                        : codec == Tag("cdzs") ? Unzstd(src + headerBytes, baseLength, sectors.data(), sectorBytes)
                                               : Inflate(src + headerBytes, baseLength, sectors.data(), sectorBytes);
        if (!ok) {
            return false;
        }
        out.assign(m_hunkBytes, 0);
        for (uint32_t f = 0; f < frames; f++) {
            std::memcpy(&out[f * kCdFrame], &sectors[f * kCdSector], kCdSector);
        }
        (void)length;
        return true;
    }
    if (codec == Tag("zlib")) {
        out.assign(m_hunkBytes, 0);
        return Inflate(src, length, out.data(), m_hunkBytes);
    }
    if (codec == Tag("zstd")) {
        out.assign(m_hunkBytes, 0);
        return Unzstd(src, length, out.data(), m_hunkBytes);
    }
    if (codec == Tag("lzma")) {
        out.assign(m_hunkBytes, 0);
        return Unlzma(src, length, out.data(), m_hunkBytes, m_hunkBytes);
    }
    return false; // (cdfl and others: not read)
}

bool Chd::ReadHunk(uint32_t hunk, std::vector<uint8_t> &out) {
    if (hunk >= m_hunkCount) {
        return false;
    }
    const Entry &e = m_map[hunk];
    if (getenv("NAOMICOMP_TRACE_CHD")) {
        fprintf(stderr, "chd: hunk %u type %u length %u offset %llu codec %.4s\n", hunk, e.type, e.length, static_cast<unsigned long long>(e.offset),
                e.type < 4 ? reinterpret_cast<const char *>(&m_codecs[e.type]) : "-");
    }
    switch (e.type) {
    case kType0: case kType1: case kType2: case kType3: {
        std::vector<uint8_t> src(e.length);
        return ReadAt(e.offset, src.data(), src.size()) && Decompress(m_codecs[e.type], src.data(), e.length, out);
    }
    case kNone:
        out.resize(m_hunkBytes);
        return ReadAt(e.offset, out.data(), m_hunkBytes);
    case kSelf:
        return e.offset != hunk && ReadHunk(static_cast<uint32_t>(e.offset), out);
    default:
        return false; // (a parent image: none here)
    }
}

std::vector<std::string> Chd::Metadata(uint32_t tag) {
    std::vector<std::string> found;
    uint64_t at = m_metaOffset;
    for (int guard = 0; at && guard < 10000; guard++) {
        uint8_t header[16];
        if (!ReadAt(at, header, 16)) {
            break;
        }
        const uint32_t length = Be32(&header[4]) & 0x00FFFFFFu;
        if (Be32(header) == tag) {
            std::string data(length, '\0');
            if (ReadAt(at + 16, data.data(), length)) {
                found.push_back(data.c_str());
            }
        }
        at = Be64(&header[8]);
    }
    return found;
}

} // namespace naomicomp
