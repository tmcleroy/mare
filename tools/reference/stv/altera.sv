// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// Plain stand-ins for the memory parts the core takes from Altera's library, as far as the core uses them.
/* verilator lint_off DECLFILENAME */
module altdpram #(
    parameter width = 1, widthad = 1, width_byteena = 1, numwords = 0, byte_size = 8,
    parameter indata_aclr = "", indata_reg = "", intended_device_family = "", lpm_type = "", outdata_aclr = "", outdata_reg = "",
    parameter ram_block_type = "", rdaddress_aclr = "", rdaddress_reg = "", rdcontrol_aclr = "", rdcontrol_reg = "",
    parameter read_during_write_mode_mixed_ports = "", wraddress_aclr = "", wraddress_reg = "", wrcontrol_aclr = "", wrcontrol_reg = "",
    parameter power_up_uninitialized = "", lpm_hint = "", lpm_file = ""
) (
    input [width-1:0] data, input inclock, input outclock = 1'b0, input [widthad-1:0] rdaddress, input [widthad-1:0] wraddress,
    input wren, output [width-1:0] q, input aclr = 1'b0, input [width_byteena-1:0] byteena = '1, input inclocken = 1'b1,
    input outclocken = 1'b1, input rdaddressstall = 1'b0, input rden = 1'b1, input sclr = 1'b0, input wraddressstall = 1'b0
);
    // (written on the clock, read at once: every one of the core's is set so)
    localparam BYTE = width / width_byteena;
    reg [width-1:0] mem[2**widthad];
    initial for (int i = 0; i < 2 ** widthad; i++) mem[i] = '0;
    always @(posedge inclock)
        if (wren)
            for (int i = 0; i < width_byteena; i++)
                if (byteena[i]) mem[wraddress][i*BYTE+:BYTE] <= data[i*BYTE+:BYTE];
    assign q = mem[rdaddress];
endmodule

module altsyncram #(
    parameter width_a = 1, widthad_a = 1, numwords_a = 0, width_byteena_a = 1, width_b = 1, widthad_b = 1, numwords_b = 0, width_byteena_b = 1,
    parameter address_aclr_a = "", address_aclr_b = "", address_reg_b = "", byteena_reg_b = "", byte_size = 8, clock_enable_input_a = "",
    parameter clock_enable_input_b = "", clock_enable_output_a = "", clock_enable_output_b = "", indata_reg_b = "", intended_device_family = "",
    parameter lpm_type = "", lpm_hint = "", operation_mode = "", outdata_aclr_a = "", outdata_aclr_b = "", outdata_reg_a = "", outdata_reg_b = "",
    parameter power_up_uninitialized = "", ram_block_type = "", read_during_write_mode_mixed_ports = "", read_during_write_mode_port_a = "",
    parameter read_during_write_mode_port_b = "", wrcontrol_wraddress_reg_b = "", rdcontrol_reg_b = "", init_file = "", maximum_depth = 0
) (
    input clock0, input clock1 = 1'b1, input wren_a = 1'b0, input wren_b = 1'b0, input [widthad_a-1:0] address_a,
    input [widthad_b-1:0] address_b = '0, input [width_a-1:0] data_a = '0, input [width_b-1:0] data_b = '0, output reg [width_a-1:0] q_a,
    output reg [width_b-1:0] q_b, input aclr0 = 1'b0, input aclr1 = 1'b0, input addressstall_a = 1'b0, input addressstall_b = 1'b0,
    input [width_byteena_a-1:0] byteena_a = '1, input [width_byteena_b-1:0] byteena_b = '1, input clocken0 = 1'b1, input clocken1 = 1'b1,
    input clocken2 = 1'b1, input clocken3 = 1'b1, output [2:0] eccstatus, input rden_a = 1'b1, input rden_b = 1'b1
);
    localparam BA = width_a / width_byteena_a, BB = width_b / width_byteena_b;
    reg [width_a-1:0] mem[2**widthad_a]; // (both ports as wide as each other in all the core uses)
    initial for (int i = 0; i < 2 ** widthad_a; i++) mem[i] = '0;
    assign eccstatus = '0;
    always @(posedge clock0) begin
        if (wren_a)
            for (int i = 0; i < width_byteena_a; i++)
                if (byteena_a[i]) mem[address_a][i*BA+:BA] = data_a[i*BA+:BA];
        q_a <= mem[address_a];
    end
    generate
        if (address_reg_b == "CLOCK1") begin : other
            always @(posedge clock1) q_b <= mem[address_b];
        end else begin : same
            always @(posedge clock0) begin
                if (wren_b)
                    for (int i = 0; i < width_byteena_b; i++)
                        if (byteena_b[i]) mem[address_b][i*BB+:BB] = data_b[i*BB+:BB];
                q_b <= mem[address_b];
            end
        end
    endgenerate
endmodule

module dpram #(parameter addr_width = 8, data_width = 8, mem_init_file = " ") (
    input clock, input [addr_width-1:0] address_a, input [data_width-1:0] data_a = '0, input enable_a = 1'b1, input wren_a = 1'b0,
    output reg [data_width-1:0] q_a, input cs_a = 1'b1, input [addr_width-1:0] address_b = '0, input [data_width-1:0] data_b = '0,
    input enable_b = 1'b1, input wren_b = 1'b0, output reg [data_width-1:0] q_b, input cs_b = 1'b1
);
    reg [data_width-1:0] mem[2**addr_width];
    always @(posedge clock) begin
        if (wren_a) mem[address_a] = data_a;
        if (wren_b) mem[address_b] = data_b;
        q_a <= mem[address_a];
        q_b <= mem[address_b];
    end
endmodule

// (5838.sv's: 256 bytes written, read as 128 words)
module dpram_dif #(parameter addr_width_a = 8, data_width_a = 8, addr_width_b = 8, data_width_b = 8, mem_init_file = " ") (
    input clock, input [addr_width_a-1:0] address_a, input [data_width_a-1:0] data_a = '0, input enable_a = 1'b1, input wren_a = 1'b0,
    output reg [data_width_a-1:0] q_a, input cs_a = 1'b1, input [addr_width_b-1:0] address_b = '0, input [data_width_b-1:0] data_b = '0,
    input enable_b = 1'b1, input wren_b = 1'b0, output reg [data_width_b-1:0] q_b, input cs_b = 1'b1
);
    reg [data_width_a-1:0] mem[2**addr_width_a];
    localparam N = data_width_b / data_width_a;
    always @(posedge clock) begin
        if (wren_a) mem[address_a] = data_a;
        q_a <= mem[address_a];
        for (int i = 0; i < N; i++) q_b[i*data_width_a+:data_width_a] <= mem[(32'(address_b) * N + i) % (2 ** addr_width_a)];
    end
endmodule
