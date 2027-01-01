// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
// A save state's file (port/state_file.h): its header told from a board, another game's or a later version's refused;
// and both Archives (NAOMI's and the other boards') ending at a damaged part instead of reading on.
#include "../port/state_file.h"
#include "../../runtime/state.h"

#include <cstdio>

static int failed = 0;
static void Check(bool good, const char *what) {
    printf("  %s   %s\n", good ? "ok" : "FAILED", what);
    failed += !good;
}

template <typename Archive>
static void Damaged(const char *name) {
    printf("%s\n", name);
    std::vector<uint16_t> words = {1, 2, 3}, read;
    std::vector<uint8_t> data;
    Archive out(data, true);
    out.Vec(words);
    uint32_t last = 7;
    out.Pod(last);
    {
        Archive in(data, false);
        uint32_t value = 0;
        in.Vec(read);
        in.Pod(value);
        Check(in.Ok() && in.AtEnd() && read == words && value == 7, "a whole one comes back");
    }
    for (const uint64_t count : {uint64_t(1) << 63, ~uint64_t(0), uint64_t(1) << 40, uint64_t(6)}) {
        std::vector<uint8_t> bad = data;
        std::memcpy(bad.data(), &count, sizeof count); // (2^63 two-byte words are 0 bytes, if the product is let wrap)
        Archive in(bad, false);
        read = {9};
        in.Vec(read);
        uint32_t value = 5;
        in.Pod(value); // (there are bytes left for it, but not its own)
        Check(!in.Ok() && read.size() == 1 && value == 5, "a count larger than the file: refused, and nothing read after it");
    }
    std::vector<uint8_t> cut(data.begin(), data.end() - 1);
    Archive in(cut, false);
    in.Vec(read);
    uint32_t value = 5;
    in.Pod(value);
    Check(!in.Ok() && value == 5, "cut short: refused");
}

int main() {
    using namespace naomicomp;
    Damaged<naomicomp::Archive>("NAOMI");
    Damaged<mare::Archive>("the other boards");
    printf("header\n");
    const auto made = [](const std::string &head) {
        std::vector<uint8_t> data;
        naomicomp::Archive ar(data, true);
        uint64_t length = head.size();
        std::string words = head;
        uint32_t board = 0x1234;
        ar.Pod(length);
        ar.Bytes(words.data(), words.size());
        ar.Pod(board);
        return data;
    };
    const auto version = [&](const std::string &head, uint32_t &board) {
        std::vector<uint8_t> data = made(head);
        naomicomp::Archive ar(data, false);
        const uint32_t v = HasStateHead(data) ? ReadStateHead(ar, "vf4") : 0;
        ar.Pod(board);
        return v;
    };
    uint32_t board = 0;
    Check(version("naomicomp state 1 vf4", board) == 1 && board == 0x1234, "the first version's, the board after it");
    Check(version("naomicomp state " + std::to_string(kStateVersion) + " vf4", board) == kStateVersion && board == 0x1234, "today's");
    Check(!version("naomicomp state " + std::to_string(kStateVersion + 1) + " vf4", board), "a later version's: refused");
    Check(!version("naomicomp state 5 cvs2", board), "another game's: refused");
    std::vector<uint8_t> none(64, 0);
    Check(!HasStateHead(none) && !HasStateHead({}), "a board alone has none");
    printf("state_file_test: %s\n", failed ? "FAILED" : "ok");
    return failed != 0;
}
