// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// MAME's compressed images of cards and disks (.chd, version 5), read whole. The format is as MAME's chd.cpp, chdcodec.cpp and
// huffman.cpp have it (BSD-3-Clause; Aaron Giles): see THIRD_PARTY_NOTICES.md.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace mare {

// The first four bytes of the image's SHA-1, which is in the file's first 124: what a game.cfg knows it by. 0: not a CHD
constexpr size_t kChdHeader = 124;
uint32_t ChdMark(const uint8_t *header, size_t size);
// Its contents, each part checked against its checksum
bool ReadChd(const std::vector<uint8_t> &file, std::vector<uint8_t> &out, std::string &error);
// What it says of the disk besides ("KEY ", "IDNT", ...); empty: nothing
std::vector<uint8_t> ChdNote(const std::vector<uint8_t> &file, const char *tag);

} // namespace mare
