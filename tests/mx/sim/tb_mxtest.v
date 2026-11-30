// machboot: tests/mx's gateware and firmware, simulated (make sim).
`timescale 1ns/1ps
module tb_mxtest;
	reg clk = 0;
	always #10.4 clk = ~clk;

	localparam DIV = 16;		// a fast UART for the simulation
	reg rx = 1'b1;
	wire tx;
	wire led;

	mxtest #(
		.ID(`TB_ID), .FILL(`TB_FILL), .BAUD_DIV(DIV),
		.FW_HEX(`TB_FW), .FILL_HEX("build/fill.hex")
	) dut (
		.CLK_48(clk), .UART0_RX(rx), .UART0_TX(tx), .LED_B(led)
	);

	// the console: what the firmware sends, line by line
	reg [7:0] ch;
	integer k;		// the console's
	integer j;		// send's
	initial begin
		forever begin
			@(negedge tx);
			repeat (DIV / 2) @(posedge clk);
			for (k = 0; k < 8; k = k + 1) begin
				repeat (DIV) @(posedge clk);
				ch[k] = tx;
			end
			repeat (DIV) @(posedge clk);
			if (ch != 8'h0d)
				$write("%c", ch);
		end
	end

	task send;
		input [7:0] c;
		begin
			rx = 1'b0;
			repeat (DIV) @(posedge clk);
			for (j = 0; j < 8; j = j + 1) begin
				rx = c[j];
				repeat (DIV) @(posedge clk);
			end
			rx = 1'b1;
			repeat (DIV * 2) @(posedge clk);
		end
	endtask

	initial begin
`ifndef TB_WAIT
`define TB_WAIT 400000
`endif
		repeat (`TB_WAIT) @(posedge clk);
		send("r");
		repeat (40000) @(posedge clk);
		send("a"); send("1"); send("2"); send("3"); send("4"); send("5"); send("6");
		repeat (40000) @(posedge clk);
		send("j");
		repeat (40000) @(posedge clk);
		if (dut.icap.iprog_count != 1)
			$display("\nFAIL: expected one IPROG, saw %0d", dut.icap.iprog_count);
		else if (dut.icap.wbstar != 32'h00123456)
			$display("\nFAIL: WBSTAR %08x, expected 00123456", dut.icap.wbstar);
		else
			$display("\nPASS");
		$finish;
	end
endmodule
