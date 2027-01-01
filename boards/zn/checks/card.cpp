// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// A G-Net's card written to as its games do (sectors, one and several): it reads back, over what the card came with; a state has it; and its
// file is taken by the same card only. Needs no game: make check-common.
#include "../gnet.h"

#include <cstdio>

using namespace mare;
using namespace mare::zn;

namespace {
int wrong = 0;
void Is(bool good, const char *what) {
    if (!good) {
        printf("card: %s: WRONG\n", what);
        wrong++;
    }
}
GNetCard Card(uint32_t mark) {
    GNetCard card;
    card.data.resize(64 * 512);
    for (size_t i = 0; i < card.data.size(); i++) {
        card.data[i] = static_cast<uint8_t>(i / 512);
    }
    card.identity.resize(512);
    card.mark = mark;
    return card;
}
struct Board {
    std::vector<uint8_t> first = std::vector<uint8_t>(0x200000), program = std::vector<uint8_t>(0x80000), samples = std::vector<uint8_t>(0x600000);
    GNet g;
    uint64_t now = 100000;
    explicit Board(uint32_t mark)
        : g(first, program, samples, Card(mark), false) {}
    void Put(uint32_t reg, uint32_t v, int size = 1) {
        g.RunTo(now += 5000);
        g.GameWrite(0x1FB00000 + reg, v, size);
    }
    uint32_t Get(uint32_t reg, int size = 1) {
        uint32_t v = 0;
        g.RunTo(now += 5000);
        g.GameRead(0x1FB00000 + reg, v, size);
        return v;
    }
    void Command(uint8_t command, uint32_t sector, int count) {
        Put(2, static_cast<uint32_t>(count));
        Put(3, sector & 0xFF);
        Put(4, sector >> 8 & 0xFF);
        Put(5, sector >> 16 & 0xFF);
        Put(6, 0xE0 | (sector >> 24 & 15));
        Put(7, command);
    }
    void Write(uint8_t command, uint32_t sector, int count, uint8_t v) {
        Command(command, sector, count);
        for (int i = 0; i < count; i++) {
            Is((Get(7) & 0x89) == 0x08, "it asks for the sector");
            for (int n = 0; n < 256; n++) {
                Put(0, static_cast<uint32_t>((v + i) * 0x101), 2);
            }
        }
        Is((Get(7) & 0xC9) == 0x40, "it is done, with no error");
    }
    bool Holds(uint32_t sector, uint8_t v) {
        Command(0x20, sector, 1);
        bool same = true;
        for (int n = 0; n < 256; n++) {
            same = Get(0, 2) == v * 0x101u && same;
        }
        return same;
    }
};
} // namespace

int main() {
    const auto held = std::make_unique<Board>(0x1234), other = std::make_unique<Board>(0x1234), stranger = std::make_unique<Board>(0x9999);
    Board &b = *held;
    Is(b.g.Written().empty(), "nothing is written at first");
    std::vector<uint8_t> before;
    Archive early(before, true);
    b.g.SerializeWritten(early);
    b.Write(0x30, 9, 1, 0x40);
    b.Write(0xC5, 20, 3, 0x50);
    b.Write(0x30, 9, 1, 0x41);
    Is(b.Holds(9, 0x41) && b.Holds(20, 0x50) && b.Holds(21, 0x51) && b.Holds(22, 0x52), "what was written is read");
    Is(b.Holds(8, 8) && b.Holds(10, 10) && b.Holds(23, 23), "the sectors beside it are as they came");
    Is(b.g.WrittenSectors().size() == 4 * GNetCard::kWritten, "a sector is kept once");
    b.g.Reset();
    Is(b.g.WrittenSectors().size() == 4 * GNetCard::kWritten, "a restart keeps them");
    const std::vector<uint8_t> file = b.g.Written();
    Is(other->g.PutWritten(file) && other->Holds(21, 0x51), "its file is taken back");
    Is(!stranger->g.PutWritten(file) && stranger->Holds(21, 21), "another card's is not");
    std::vector<uint8_t> cut(file.begin(), file.end() - 1);
    Is(!stranger->g.PutWritten(cut), "nor half of one");
    Archive back(before, false);
    b.g.SerializeWritten(back);
    Is(back.Ok() && b.g.WrittenSectors().empty(), "a state from before has the card from before");
    if (!wrong) {
        printf("card: ok\n");
    }
    return wrong != 0;
}
