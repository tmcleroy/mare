// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// The lookup of the sound drivers' translated code (SoundCode), with units made up here: what it answers where there is one, where
// there is none, frame after frame, and after a write. What is noted for a place with none is the frame, which was once read as a
// unit's number: the wrong unit in the first frames, and outside the table ever after.
#include "../sound_native.h"

#include <cstdio>
#include <cstring>

namespace mare::stv::sound {
namespace {
const uint16_t kWords[4] = {0x714E, 0x714E, 0x714E, 0x714E};
const SoundUnit kUnits[4] = {{0x1000, 4, kWords, "iiii", nullptr}, {0x1100, 4, kWords, "iiii", nullptr}, {0x1200, 4, kWords, "iiii", nullptr}, {0x1300, 4, kWords, "iiii", nullptr}};
} // namespace
const SoundUnit *const kSoundUnits = kUnits;
const size_t kSoundUnitCount = 4;
} // namespace mare::stv::sound

int main() {
    using namespace mare::stv::sound;
    std::vector<uint8_t> ram(0x80000);
    for (const SoundUnit &unit : kUnits) {
        memcpy(&ram[unit.start], unit.words, 8);
    }
    SoundCode code(ram.data());
    int wrong = 0;
    const auto expect = [&](unsigned frame, uint32_t pc, const SoundUnit *unit) {
        const SoundUnit *const found = code.Find(pc);
        if (found != unit && wrong++ < 5) {
            printf("sound code: frame %u, %05X: %s\n", frame, pc, found ? "a unit that is not there" : "no unit where there is one");
        }
    };
    for (unsigned frame = 1; frame <= 5000; frame++) {
        for (const SoundUnit &unit : kUnits) {
            expect(frame, unit.start, &unit);
            expect(frame, unit.start + 6, &unit);
        }
        for (uint32_t place = 0; place < 64; place++) { // (one of them for the first time in each frame, all of them every seventh)
            if (place == frame % 64 || frame % 7 == 0) {
                expect(frame, 0x2000 + place * 2, nullptr);
                expect(frame, 0x2000 + place * 2, nullptr);
            }
        }
        code.Renew();
    }
    ram[0x1102] = 0x4A; // (written over, and back)
    code.Note(0x1102);
    expect(0, 0x1100, nullptr);
    expect(0, 0x1000, &kUnits[0]);
    ram[0x1102] = static_cast<uint8_t>(kWords[1] & 0xFF);
    code.Note(0x1102);
    expect(0, 0x1100, &kUnits[1]);
    wrong ? printf("sound code: %d answers WRONG\n", wrong) : printf("sound code: every answer right\n");
    return wrong != 0;
}
