/*
 * machboot
 * Copyright (c) 2026 Lone Dynamics Corporation. All rights reserved.
 *
 * IPROG through ICAPE2: the Artix-7 clears itself and loads the
 * configuration at flash address ADDR (multiboot; UG470, "IPROG Using
 * ICAPE2"). The MX modules' Start (rtl/top_sechzig_mx.v), where the ECP5
 * boards pull PROGRAMN.
 *
 * When go is first seen high, eight words go in, one per clock: dummy,
 * sync, NOOP, write WBSTAR, ADDR, write CMD, IPROG, NOOP. ICAPE2 takes
 * each byte bit-reversed against the bitstream's order. Nothing else
 * happens after them: if the FPGA did not restart, the firmware says so.
 *
 * openXC7 routes ICAPE2 without switching its site on: the Makefile adds
 * ICAP.IN_USE to the FASM, and the board's XDC pins ICAP_X0Y1 (the top
 * one, active unless the bitstream selects the other), by this ICAPE2's
 * flattened name, iprog.icap: keep the names. The Makefile stops if the
 * place and route put it at the bottom one anyway. Found on the bench
 * with tests/mx.
 *
 * tests/mx/sim/tb_iprog.v runs it against a model of ICAPE2.
 *
 * Plain Verilog-2001.
 */

module mb_iprog_xc7 #(
	parameter [31:0] ADDR = 32'h0000_0000
) (
	input clk,
	input go
);

	reg [3:0] step = 4'd0;		// 0 idle; 1..8 the words; 9 done
	reg [31:0] word = 32'hFFFF_FFFF;	// in bitstream order
	reg csib = 1'b1;
	wire [31:0] icap_i;
	wire [31:0] icap_o;

	always @(posedge clk) begin
		csib <= 1'b1;
		if (step == 4'd0) begin
			if (go)
				step <= 4'd1;
		end else if (step != 4'd9) begin
			csib <= 1'b0;
			step <= step + 4'd1;
			case (step)
				4'd1: word <= 32'hFFFF_FFFF;
				4'd2: word <= 32'hAA99_5566;
				4'd3: word <= 32'h2000_0000;
				4'd4: word <= 32'h3002_0001;
				4'd5: word <= ADDR;
				4'd6: word <= 32'h3000_8001;
				4'd7: word <= 32'h0000_000F;
				default: word <= 32'h2000_0000;
			endcase
		end
	end

	assign icap_i = {word[24], word[25], word[26], word[27], word[28], word[29], word[30], word[31],
	                 word[16], word[17], word[18], word[19], word[20], word[21], word[22], word[23],
	                 word[8], word[9], word[10], word[11], word[12], word[13], word[14], word[15],
	                 word[0], word[1], word[2], word[3], word[4], word[5], word[6], word[7]};

	ICAPE2 #(
		.ICAP_WIDTH("X32")
	) icap (
		.CLK(clk),
		.CSIB(csib),
		.RDWRB(1'b0),
		.I(icap_i),
		.O(icap_o)
	);

endmodule
