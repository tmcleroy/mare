// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// Batman Forever's sound board, which no game here has: its connections, with nothing behind them.
module ACCLAIM_RAX (
    input CLK, RST_N, CE_F, CE_R, RES_N, input [3:1] ADDR, input [15:0] DI, output [15:0] DO, input RD, WR, output [24:0] ROM_A, input [15:0] ROM_DI,
    output ROM_RD, input ROM_RDY, output [15:0] RAM_A, input [15:0] RAM_DI, output [15:0] RAM_DO, output RAM_RD, RAM_WR, input RAM_RDY,
    output [15:0] SOUND_L, SOUND_R
);
    assign {DO, ROM_A, ROM_RD, RAM_A, RAM_DO, RAM_RD, RAM_WR, SOUND_L, SOUND_R} = '0;
endmodule
