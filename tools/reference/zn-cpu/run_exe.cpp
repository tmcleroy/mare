// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
// Runs a PlayStation program (PS-X EXE) that needs no BIOS on our ZN-1 board, set up as the console's BIOS leaves it, and
// takes a picture. For the timing tests in RobertPeip's PSX repository, which show our clocks beside a real console's
// (his 7502, PAL): docs/ZN.md has the results. Not ours, not in this repository.
//   run_exe PROGRAM.exe PICTURE.png [FRAMES]
#include "../../../boards/zn/zn.h"
#include "../../../frontend/png_write.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

int main(int argc, char **argv) {
    using namespace mare;
    FILE *f = argc > 2 ? fopen(argv[1], "rb") : nullptr;
    if (!f) {
        fprintf(stderr, "run_exe PROGRAM.exe PICTURE.png [FRAMES]\n");
        return 2;
    }
    std::vector<uint8_t> exe(2 * 1024 * 1024);
    exe.resize(fread(exe.data(), 1, exe.size(), f));
    fclose(f);
    auto word = [&](size_t at) {
        uint32_t v = 0;
        memcpy(&v, exe.data() + at, 4);
        return v;
    };
    if (exe.size() < 2048 || memcmp(exe.data(), "PS-X EXE", 8) != 0) {
        fprintf(stderr, "not a PS-X EXE\n");
        return 2;
    }
    zn::Config config;
    config.videoRam = 1;
    // (PipelineInstructionBIOS calls three instructions of the console's BIOS: nop, jr ra, nop at 397C)
    zn::Roms roms;
    roms.bios.resize(0x80000);
    const uint32_t called[3] = {0, 0x03E00008, 0};
    memcpy(roms.bios.data() + 0x397C, called, sizeof called);
    zn::Board board(std::move(roms), config);
    const uint32_t memory[9] = {0x1F000000, 0x1F802000, 0x0013243F, 0x00003022, 0x0013243F, 0x200931E1, 0x00020843, 0x00070777, 0x0000132C};
    for (uint32_t i = 0; i < 9; i++) {
        board.Write(0x1F801000 + i * 4, memory[i], 4);
    }
    board.Write(0x1F801060, 0x00000B88, 4);
    board.cpu.cacheControl = 0x0001E988;
    board.cpu.status = 0;
    const uint32_t to = word(0x18) & 0x1FFFFF;
    memcpy(board.ram.data() + to, exe.data() + 2048, std::min(exe.size() - 2048, board.ram.size() - to));
    board.cpu.pc = word(0x10);
    board.cpu.next = board.cpu.pc + 4;
    board.cpu.r[28] = word(0x14);
    board.cpu.r[29] = board.cpu.r[30] = 0x801FFF00;
    const int frames = argc > 3 ? atoi(argv[3]) : 200;
    for (int i = 0; i < frames; i++) {
        board.RunFrame();
    }
    std::vector<uint32_t> pixels;
    int w = 0, h = 0;
    board.gpu.Show(pixels, w, h);
    return WritePng(argv[2], pixels.data(), static_cast<uint32_t>(w), static_cast<uint32_t>(h)) ? 0 : 1;
}
