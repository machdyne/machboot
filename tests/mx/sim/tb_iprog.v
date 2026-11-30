/*
 * machboot: rtl/mb_iprog_xc7.v against the model of ICAPE2 (sim/ICAPE2.v):
 * one go, and the model must see IPROG with WBSTAR = the slot.
 */
`timescale 1ns / 1ps
module tb_iprog;
	reg clk = 1'b0;
	reg go = 1'b0;
	always #10.4 clk = ~clk;

	mb_iprog_xc7 #(.ADDR(32'h0013_0000)) dut (.clk(clk), .go(go));

	initial begin
		repeat (20) @(posedge clk);
		go <= 1'b1;
		repeat (40) @(posedge clk);
		if (dut.icap.iprog_count == 1 && dut.icap.wbstar == 32'h0013_0000)
			$display("PASS: IPROG once, WBSTAR %h", dut.icap.wbstar);
		else
			$display("FAIL: IPROG %0d times, WBSTAR %h", dut.icap.iprog_count, dut.icap.wbstar);
		$finish;
	end
endmodule
