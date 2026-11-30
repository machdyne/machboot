/*
 * machboot: a behavioural model of the Artix-7's ICAPE2, for simulating
 * tests/mx (not for synthesis). It takes words with each byte
 * bit-reversed, as the silicon does (UG470), and understands what the
 * test firmware sends: the sync word, type 1 writes to WBSTAR and CMD
 * (IPROG, DESYNC), and type 1 reads of IDCODE, STAT, WBSTAR, BOOTSTS,
 * whose word appears on O two clocks after CSIB goes low with RDWRB up.
 * IPROG ends the simulation's run with a line saying where to.
 */
module ICAPE2 #(
	parameter ICAP_WIDTH = "X32",
	parameter DEVICE_ID = 32'h0362D093,
	parameter SIM_CFG_FILE_NAME = "NONE"
) (
	input CLK,
	input CSIB,
	input RDWRB,
	input [31:0] I,
	output [31:0] O
);
	wire [31:0] w;
	assign w = {I[24], I[25], I[26], I[27], I[28], I[29], I[30], I[31],
		I[16], I[17], I[18], I[19], I[20], I[21], I[22], I[23],
		I[8], I[9], I[10], I[11], I[12], I[13], I[14], I[15],
		I[0], I[1], I[2], I[3], I[4], I[5], I[6], I[7]};

	reg synced;
	reg [13:0] wr_reg;
	reg [10:0] wr_left;
	reg [31:0] wbstar;
	reg [31:0] rd_word;
	reg rd_pending;
	reg [2:0] rd_delay;
	reg [31:0] o_q;
	integer iprog_count;

	assign O = {o_q[24], o_q[25], o_q[26], o_q[27], o_q[28], o_q[29], o_q[30], o_q[31],
		o_q[16], o_q[17], o_q[18], o_q[19], o_q[20], o_q[21], o_q[22], o_q[23],
		o_q[8], o_q[9], o_q[10], o_q[11], o_q[12], o_q[13], o_q[14], o_q[15],
		o_q[0], o_q[1], o_q[2], o_q[3], o_q[4], o_q[5], o_q[6], o_q[7]};

	initial begin
		synced = 1'b0;
		wr_left = 11'd0;
		wbstar = 32'd0;
		rd_pending = 1'b0;
		rd_delay = 3'd0;
		o_q = 32'd0;
		iprog_count = 0;
	end

	always @(posedge CLK) begin
		if (!CSIB && RDWRB) begin
			if (rd_pending) begin
				if (rd_delay == 3'd2) begin
					o_q <= rd_word;
					rd_pending <= 1'b0;
				end else begin
					rd_delay <= rd_delay + 3'd1;
				end
			end
		end else if (!CSIB && !RDWRB) begin
			o_q <= 32'd0;
			if (!synced) begin
				if (w == 32'hAA995566)
					synced <= 1'b1;
			end else if (wr_left != 11'd0) begin
				wr_left <= wr_left - 11'd1;
				if (wr_reg == 14'h10)
					wbstar <= w;
				if (wr_reg == 14'h04) begin
					if (w == 32'h0000000F) begin
						iprog_count = iprog_count + 1;
						$display("ICAPE2: IPROG, the FPGA restarts from WBSTAR %06x", wbstar[23:0]);
					end
					if (w == 32'h0000000D)
						synced <= 1'b0;
				end
			end else if (w[31:29] == 3'd1) begin
				if (w[28:27] == 2'd2) begin
					wr_reg <= w[26:13];
					wr_left <= w[10:0];
				end else if (w[28:27] == 2'd1) begin
					rd_pending <= 1'b1;
					rd_delay <= 3'd0;
					case (w[26:13])
					14'h0C: rd_word <= DEVICE_ID;
					14'h07: rd_word <= 32'h401079FC;
					14'h10: rd_word <= wbstar;
					14'h16: rd_word <= 32'h00000001;
					default: rd_word <= 32'hDEADBEEF;
					endcase
				end
			end
		end
	end
endmodule
