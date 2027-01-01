// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// The ST-V core's chips with memories that answer at once around them: the core's own bus controllers put in the board's waits.
module bench (
    input clk, input rst_n, input [13:0] joy1, input [13:0] joy2, input [3:0] cipher,
    input eep_we, input [5:0] eep_a, input [15:0] eep_d,
    output [7:0] r, output [7:0] g, output [7:0] b, output dclk, output hbl_n, output vbl_n, output [1:0] hres, output interlace, output field
);
    reg [15:0] bios[262144] /*verilator public_flat_rw*/;
    reg [15:0] cart[33554432] /*verilator public_flat_rw*/;
    reg [31:0] ramh[262144] /*verilator public_flat_rw*/;
    reg [15:0] raml[524288] /*verilator public_flat_rw*/;
    reg [15:0] sram[32768];
    reg [15:0] vram1[262144] /*verilator public_flat_rw*/;
    reg [15:0] fb0[131072], fb1[131072];
    reg [15:0] vram2a[131072] /*verilator public_flat_rw*/, vram2b[131072] /*verilator public_flat_rw*/;
    reg [15:0] sndram[262144] /*verilator public_flat_rw*/;

    reg half;
    always @(posedge clk) half <= ~half;

    // The clocks beside the video's: the sound chip's 22.5792 MHz and the system controller's 4 MHz
    wire dotsel;
    reg [31:0] scspSum = 0, smpcSum = 0;
    reg scsp2 = 0, scspDiv = 0, smpcCe = 0;
    wire [31:0] master = dotsel ? 32'd57272800 : 32'd53748200;
    always @(posedge clk) begin
        scsp2 <= 0;
        smpcCe <= 0;
        if (scspSum + 32'd45158400 >= master) begin
            scspSum <= scspSum + 32'd45158400 - master;
            scsp2 <= 1;
        end else scspSum <= scspSum + 32'd45158400;
        if (scsp2) begin
            scspDiv <= ~scspDiv;
            if (smpcSum + 32'd4000000 >= 32'd45158400) begin
                smpcSum <= smpcSum + 32'd4000000 - 32'd45158400;
                smpcCe <= 1;
            end else smpcSum <= smpcSum + 32'd4000000;
        end
    end

    // The CPUs' bus
    wire [24:0] ma;
    wire [31:0] mdo;
    wire [3:0] dqm;
    wire romCs, sramCs, ramlCs, ramhCs, ioCs, mrd;
    wire [7:0] ioDo;
    wire [31:0] mdi = !ramhCs ? ramh[ma[19:2]] : !ioCs ? {24'hFFFFFF, ioDo} : !ramlCs ? {16'd0, raml[ma[19:1]]} : !sramCs ? {16'd0, sram[ma[15:1]]} : {16'd0, bios[ma[18:1]]};
    always @(posedge clk) begin
        if (!ramhCs) for (int i = 0; i < 4; i++) if (!dqm[i]) ramh[ma[19:2]][i*8+:8] <= mdo[i*8+:8];
        if (!ramlCs) for (int i = 0; i < 2; i++) if (!dqm[i]) raml[ma[19:1]][i*8+:8] <= mdo[i*8+:8];
        if (!sramCs) for (int i = 0; i < 2; i++) if (!dqm[i]) sram[ma[15:1]][i*8+:8] <= mdo[i*8+:8];
    end

    // VDP1: its video RAM and the two framebuffers
    wire [18:1] va;
    wire [15:0] vd;
    wire [1:0] vwe, f0we, f1we;
    wire [17:1] f0a, f1a;
    wire [15:0] f0d, f1d;
    reg [15:0] f0q, f1q;
    always @(posedge clk) begin
        for (int i = 0; i < 2; i++) begin
            if (vwe[i]) vram1[va][i*8+:8] <= vd[i*8+:8];
            if (f0we[i]) fb0[f0a][i*8+:8] = f0d[i*8+:8];
            if (f1we[i]) fb1[f1a][i*8+:8] = f1d[i*8+:8];
        end
        f0q <= fb0[f0a];
        f1q <= fb1[f1a];
    end

    // VDP2: two banks of two halves; asked for in the middle of a dot, answered by its end (the first half a dot later)
    wire dce;
    reg [2:0] at;
    wire [18:1] a0, b0;
    wire [16:1] a1, b1;
    wire [63:0] ad, bd;
    wire [7:0] awe, bwe;
    reg [31:0] a0q, a1q, b0q, b1q, a0n, a1n, b0n, b1n, a1p, b1p;
    always @(posedge clk) begin
        at <= dce ? 3'd0 : at + 3'd1;
        if (at == 3'd4) begin
            for (int i = 0; i < 8; i++) begin
                if (awe[i]) vram2a[{a0[17:3], 2'(3 - i / 2)}][(i%2)*8+:8] = ad[i*8+:8];
                if (bwe[i]) vram2b[{b0[17:3], 2'(3 - i / 2)}][(i%2)*8+:8] = ad[i*8+:8];
            end
            a0n <= {vram2a[{1'b0, a0[16:1]}], vram2a[{1'b0, a0[16:1] ^ 16'd1}]};
            a1n <= {vram2a[{1'b1, a1}], vram2a[{1'b1, a1 ^ 16'd1}]};
            b0n <= {vram2b[{1'b0, b0[16:1]}], vram2b[{1'b0, b0[16:1] ^ 16'd1}]};
            b1n <= {vram2b[{1'b1, b1}], vram2b[{1'b1, b1 ^ 16'd1}]};
        end
        if (at == 3'd3) begin // (the second half: later still, in the middle of the next dot)
            a1p <= a1n;
            b1p <= b1n;
        end
        if (at == 3'd5) begin
            a1q <= a1p;
            b1q <= b1p;
        end
        if (at == 3'd1) begin
            a0q <= a0n;
            b0q <= b0n;
        end
    end

    // Sound RAM
    wire [18:1] sa;
    wire [15:0] sd;
    wire [1:0] swe;
    wire scs, srd;
    // The chip takes what it asked for a slot later, when it may already be asking for something else: what is handed
    // over is the word of the last read that ended
    reg srdOld;
    reg [15:0] sq;
    always @(posedge clk) begin
        srdOld <= srd & scs;
        if (srdOld && !(srd & scs)) sq <= sndram[sa];
    end
    always @(posedge clk) for (int i = 0; i < 2; i++) if (scs && swe[i]) sndram[sa][i*8+:8] <= sd[i*8+:8];

    wire [25:1] ca;
    wire [6:0] pdr1, ddr1, pdr2, ddr2;
    wire eepDo;

    Saturn #(.RAMH_SLOW(0)) saturn (
        .CLK(clk), .RST_N(rst_n), .EN(1'b1), .SYS_CE_F(~half), .SYS_CE_R(half), .SRES_N(1'b1), .PAL(1'b0),
        .MEM_A(ma), .MEM_DI(mdi), .MEM_DO(mdo), .ROM_CS_N(romCs), .SRAM_CS_N(sramCs), .RAML_CS_N(ramlCs), .RAMH_CS_N(ramhCs),
        .RAMH_BURST(), .RAMH_RFS(), .STVIO_CS_N(ioCs), .MEM_DQM_N(dqm), .MEM_RD_N(mrd), .MEM_WAIT_N(1'b1),
        .VDP1_VRAM_A(va), .VDP1_VRAM_D(vd), .VDP1_VRAM_Q(vram1[va]), .VDP1_VRAM_WE(vwe), .VDP1_VRAM_RD(), .VDP1_VRAM_BLEN(), .VDP1_VRAM_RDY(1'b1),
        .VDP1_FB0_A(f0a), .VDP1_FB0_D(f0d), .VDP1_FB0_Q(f0q), .VDP1_FB0_WE(f0we), .VDP1_FB0_RD(),
        .VDP1_FB1_A(f1a), .VDP1_FB1_D(f1d), .VDP1_FB1_Q(f1q), .VDP1_FB1_WE(f1we), .VDP1_FB1_RD(), .VDP1_FB_RDY(1'b1), .VDP1_FB_MODE3(),
        .VDP2_RA0_A(a0), .VDP2_RA1_A(a1), .VDP2_RA_D(ad), .VDP2_RA_WE(awe), .VDP2_RA_RD(), .VDP2_RA0_Q(a0q), .VDP2_RA1_Q(a1q),
        .VDP2_RB0_A(b0), .VDP2_RB1_A(b1), .VDP2_RB_D(bd), .VDP2_RB_WE(bwe), .VDP2_RB_RD(), .VDP2_RB0_Q(b0q), .VDP2_RB1_Q(b1q),
        .SCSP_CE(scsp2 & scspDiv), .SCSP_RAM_A(sa), .SCSP_RAM_D(sd), .SCSP_RAM_WE(swe), .SCSP_RAM_RD(srd), .SCSP_RAM_CS(scs), .SCSP_RAM_Q(sq),
        .SCSP_RAM_RFS(), .SCSP_RAM_RDY(1'b1),
        .SMPC_CE(smpcCe), .TIME_SET(1'b1), .RTC(65'd0), .SMPC_AREA(4'h1), .SMPC_DOTSEL(dotsel),
        .SMPC_PDR1I(7'h5C), .SMPC_PDR1O(pdr1), .SMPC_DDR1(ddr1), .SMPC_PDR2I({6'b111111, eepDo}), .SMPC_PDR2O(pdr2), .SMPC_DDR2(ddr2),
        .STV_5838_MODE(1'b0), .STV_5881_MODE(cipher), .STV_BATMAN_MODE(1'b0),
        .CART_MEM_A(ca), .CART_MEM_D(), .CART_MEM_WE(), .CART_MEM_RD(), .CART_MEM_Q(cart[ca]), .CART_MEM_RDY(1'b1),
        .RAX_MEM_A(), .RAX_MEM_DI(16'd0), .RAX_MEM_DO(), .RAX_MEM_RD(), .RAX_MEM_WR(), .RAX_MEM_RDY(1'b1), .RAX_SOUND_L(), .RAX_SOUND_R(),
        .STV_SW(8'hFF), .R(r), .G(g), .B(b), .DCLK(dclk), .HS_N(), .VS_N(), .HBL_N(hbl_n), .VBL_N(vbl_n), .FIELD(field), .INTERLACE(interlace),
        .HRES(hres), .VRES(), .DCE_R(dce), .DCE_F(), .SOUND_L(), .SOUND_R(), .FAST(1'b0), .BLUR_MESH(1'b0), .SCRN_EN(8'hFF), .SND_EN(3'b111),
        .DBG_PAUSE(1'b0), .DBG_BREAK(1'b0), .DBG_RUN(1'b0), .DBG_EXT(8'd0));

    // For main.cpp's trace, once a CPU clock: what each CPU has on the bus and the instruction it finishes
    wire t_ce /*verilator public_flat_rd*/ = half;
    wire [31:0] t_mpc /*verilator public_flat_rd*/ = saturn.MSH.core.PIPE.WB.PC;
    wire [31:0] t_spc /*verilator public_flat_rd*/ = saturn.SSH.core.PIPE.WB.PC;
    wire [31:0] t_bus /*verilator public_flat_rd*/ = {saturn.MSHCS3_N, saturn.MSHCS2_N, saturn.MSHCS1_N, saturn.MSHCS0_N, saturn.MSHBS_N, saturn.MSHA};
    wire [15:0] t_flags /*verilator public_flat_rd*/ = {saturn.IRQS_N, saturn.IRQH_N, saturn.IRQV_N, saturn.IRQ1_N, saturn.CBACK_N, saturn.CBREQ_N, saturn.SSHBACK_N,
        saturn.SSHBREQ_N, saturn.MSHRD_N, saturn.CWAIT_N, saturn.MSHIVECF_N, saturn.MSHRD_WR_N, saturn.MSHDQM_N};

    STVIO io (.CLK(clk), .RST_N(rst_n), .CE_R(half), .CE_F(~half), .RES_N(1'b1), .A(ma[6:1]), .DI(mdo[7:0]), .DO(ioDo), .CS_N(ioCs), .RW_N(dqm[0]),
              .JOY1(joy1), .JOY2(joy2), .MODE(8'd0));
    E93C45 eeprom (.CLK(clk), .RST_N(rst_n), .DI(pdr1[4] & ddr1[4]), .DO(eepDo), .CS(pdr1[2] & ddr1[2]), .SK(pdr1[3] & ddr1[3]),
                   .MEM_A(eep_a), .MEM_DI(eep_d), .MEM_WREN(eep_we), .MEM_DO());
endmodule
