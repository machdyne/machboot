/*
 * machboot
 * Copyright (c) 2026 Lone Dynamics Corporation. All rights reserved.
 *
 * A test bitstream for Sechzig MX modules (Artix-7 XC7A35T, MX1 and MX2):
 * machboot's CPU (zeitlos32) running tests/mx/fw from block RAM, a UART
 * on the module's UART_TX/RX (the carrier's RP2040 bridges it to the
 * PC), a millisecond timer, the module LED, and the FPGA's own
 * configuration port (ICAPE2): the firmware reads configuration
 * registers (IDCODE, STAT, BOOTSTS, WBSTAR) and restarts the FPGA from
 * another flash address (WBSTAR + IPROG). docs/mx-tests.md.
 *
 * Each build has an ID (the LED blinks it, the UART says it), so a test
 * can tell which bitstream is running. FILL=1 adds 64 KB of
 * pseudo-random block RAM contents the firmware checks: a bitstream
 * whose frames are mostly not empty and not alike, the hard case for
 * compression.
 *
 * Plain Verilog-2001.
 */

module mxtest #(
	parameter ID = 1,
	parameter FILL = 0,
	parameter BAUD_DIV = 48,		// 48 MHz / 1000000 (machboot's link rate)
	parameter FW_HEX = "fw.hex",
	parameter FILL_HEX = "fill.hex"
) (
	input CLK_48,
	input UART0_RX,
	output UART0_TX,
	output LED_B
);

	wire clk;
	assign clk = CLK_48;

	// -- reset: held for 255 clocks after configuration -----------------------

	reg [7:0] por = 8'd0;
	reg rst = 1'b1;
	always @(posedge clk) begin
		if (por != 8'hff)
			por <= por + 8'd1;
		rst <= (por != 8'hff);
	end

	// -- the CPU ---------------------------------------------------------------

	wire [31:0] cpu_adr;
	wire [31:0] cpu_dat_o;
	wire [31:0] cpu_dat_i;
	wire cpu_we;
	wire [3:0] cpu_sel;
	wire cpu_stb;
	wire cpu_cyc;
	wire cpu_trap;
	reg cpu_ack;

	zeitlos32_wb #(
		.PROGADDR_RESET(32'h0000_0000),
		.PROGADDR_IRQ(32'h0000_0010),
		.STACKADDR(32'h0000_4000),
		.ENABLE_MUL(1),
		.ENABLE_DIV(1),
		.FAST_MUL(0),
		.ENABLE_COUNTERS(1),
		.MASKED_IRQ(32'hffff_ffff)
	) cpu (
		.wb_clk_i(clk),
		.wb_rst_i(rst),
		.wbm_adr_o(cpu_adr),
		.wbm_dat_o(cpu_dat_o),
		.wbm_dat_i(cpu_dat_i),
		.wbm_we_o(cpu_we),
		.wbm_sel_o(cpu_sel),
		.wbm_stb_o(cpu_stb),
		.wbm_ack_i(cpu_ack),
		.wbm_cyc_o(cpu_cyc),
		.mtu_base(32'h0000_0000),
		.mem_instr(),
		.irq(32'h0000_0000),
		.eoi(),
		.trap(cpu_trap)
	);

	wire [3:0] page;
	wire cs_ram;
	wire cs_io;
	wire cs_fill;
	wire req;
	assign page = cpu_adr[31:28];
	assign cs_ram = (page == 4'h0);
	assign cs_io = (page == 4'h1);
	assign cs_fill = (page == 4'h2);
	assign req = cpu_cyc && cpu_stb && !cpu_ack;

	// one wait state for everything
	always @(posedge clk) begin
		if (rst)
			cpu_ack <= 1'b0;
		else
			cpu_ack <= req;
	end

	// -- RAM: 16 KB, the firmware -------------------------------------------

	reg [31:0] ram [0:4095];
	reg [31:0] ram_q;
	wire [11:0] ram_a;
	wire ram_we;
	assign ram_a = cpu_adr[13:2];
	assign ram_we = req && cs_ram && cpu_we;

	initial $readmemh(FW_HEX, ram);

	always @(posedge clk) begin
		if (ram_we && cpu_sel[0]) ram[ram_a][7:0] <= cpu_dat_o[7:0];
		if (ram_we && cpu_sel[1]) ram[ram_a][15:8] <= cpu_dat_o[15:8];
		if (ram_we && cpu_sel[2]) ram[ram_a][23:16] <= cpu_dat_o[23:16];
		if (ram_we && cpu_sel[3]) ram[ram_a][31:24] <= cpu_dat_o[31:24];
		ram_q <= ram[ram_a];
	end

	// -- the fill: 64 KB of pseudo-random contents, read only ----------------

	// FILL=0 keeps one word, which nothing reads
	reg [31:0] fill [0:(FILL ? 16383 : 0)];
	reg [31:0] fill_q;
	wire [13:0] fill_a;
	assign fill_a = FILL ? cpu_adr[15:2] : 14'd0;

	initial if (FILL) $readmemh(FILL_HEX, fill);

	always @(posedge clk)
		fill_q <= FILL ? fill[fill_a] : 32'd0;

	// -- UART: 8N1 ----------------------------------------------------------

	reg [15:0] tx_cnt;
	reg [3:0] tx_bits;
	reg [9:0] tx_shift;
	wire tx_busy;
	assign tx_busy = (tx_bits != 4'd0);
	assign UART0_TX = tx_busy ? tx_shift[0] : 1'b1;

	reg rx_s1, rx_s2;
	reg [15:0] rx_cnt;
	reg [3:0] rx_bits;
	reg [7:0] rx_shift;
	// received bytes wait here, 8 at most (a pasted line is not lost)
	reg [7:0] rx_fifo [0:7];
	reg [2:0] rx_wp;
	reg [2:0] rx_rp;
	reg [3:0] rx_n;
	wire rx_valid;
	wire rx_push;
	wire rx_pop;
	assign rx_valid = (rx_n != 4'd0);

	// -- the timer, the LED, the configuration port -------------------------

	reg [15:0] ms_div;
	reg [31:0] ms;
	reg [31:0] cycles;
	reg led;
	assign LED_B = led;

	reg [31:0] icap_word;		// in bitstream order; swapped below
	reg icap_csib;
	reg icap_rdwrb;
	reg [3:0] rd_step;		// 0 idle; 1 RDWRB up; 2..9 capture; 10 down; 11 RDWRB down
	reg [31:0] cap0, cap1, cap2, cap3, cap4, cap5, cap6, cap7;
	wire [31:0] icap_i;
	wire [31:0] icap_o;
	wire [31:0] icap_o_sw;

	ICAPE2 #(
		.ICAP_WIDTH("X32")
	) icap (
		.CLK(clk),
		.CSIB(icap_csib),
		.RDWRB(icap_rdwrb),
		.I(icap_i),
		.O(icap_o)
	);

	// ICAPE2 takes each byte bit-reversed relative to the bitstream (UG470)
	assign icap_i = {icap_word[24], icap_word[25], icap_word[26], icap_word[27], icap_word[28], icap_word[29], icap_word[30], icap_word[31], icap_word[16], icap_word[17], icap_word[18], icap_word[19], icap_word[20], icap_word[21], icap_word[22], icap_word[23], icap_word[8], icap_word[9], icap_word[10], icap_word[11], icap_word[12], icap_word[13], icap_word[14], icap_word[15], icap_word[0], icap_word[1], icap_word[2], icap_word[3], icap_word[4], icap_word[5], icap_word[6], icap_word[7]};
	assign icap_o_sw = {icap_o[24], icap_o[25], icap_o[26], icap_o[27], icap_o[28], icap_o[29], icap_o[30], icap_o[31], icap_o[16], icap_o[17], icap_o[18], icap_o[19], icap_o[20], icap_o[21], icap_o[22], icap_o[23], icap_o[8], icap_o[9], icap_o[10], icap_o[11], icap_o[12], icap_o[13], icap_o[14], icap_o[15], icap_o[0], icap_o[1], icap_o[2], icap_o[3], icap_o[4], icap_o[5], icap_o[6], icap_o[7]};

	// -- I/O registers (page 1, word-addressed) -----------------------------
	//
	//   0x1000_0000  UART: write sends a byte; read {tx_busy, rx_valid, rx_data},
	//                and a read with rx_valid set takes the byte
	//   0x1000_003C  UART status {tx_busy, rx_valid}: takes nothing
	//   0x1000_0004  milliseconds since configuration
	//   0x1000_0008  LED (bit 0)
	//   0x1000_000C  ICAP write: one word, in bitstream order
	//   0x1000_0010  ICAP read: a write starts a capture of 8 words
	//                (RDWRB up, CSIB down for 8 clocks); read: busy
	//   0x1000_0014 .. 0x1000_0030  the 8 captured words, bitstream order
	//   0x1000_0034  {FILL, ID}
	//   0x1000_0038  clock cycles since configuration

	wire [3:0] io_reg;
	wire io_wr;
	wire io_rd;
	assign io_reg = cpu_adr[5:2];
	assign io_wr = req && cs_io && cpu_we;
	assign io_rd = req && cs_io && !cpu_we;

	reg [31:0] io_q;

	assign rx_push = (rx_bits == 4'd1) && (rx_cnt == BAUD_DIV - 1) && (rx_n != 4'd8);
	assign rx_pop = io_rd && (io_reg == 4'd0) && rx_valid;

	always @(posedge clk) begin
		if (rx_push)
			rx_fifo[rx_wp] <= rx_shift;
	end

	always @(posedge clk) begin
		if (rst) begin
			tx_cnt <= 16'd0;
			tx_bits <= 4'd0;
			tx_shift <= 10'h3ff;
			rx_s1 <= 1'b1;
			rx_s2 <= 1'b1;
			rx_cnt <= 16'd0;
			rx_bits <= 4'd0;
			rx_shift <= 8'd0;
			rx_wp <= 3'd0;
			rx_rp <= 3'd0;
			rx_n <= 4'd0;
			ms_div <= 16'd0;
			ms <= 32'd0;
			cycles <= 32'd0;
			led <= 1'b0;
			icap_word <= 32'hffff_ffff;
			icap_csib <= 1'b1;
			icap_rdwrb <= 1'b0;
			rd_step <= 4'd0;
			cap0 <= 32'd0; cap1 <= 32'd0; cap2 <= 32'd0; cap3 <= 32'd0;
			cap4 <= 32'd0; cap5 <= 32'd0; cap6 <= 32'd0; cap7 <= 32'd0;
			io_q <= 32'd0;
		end else begin
			// timer
			cycles <= cycles + 32'd1;
			if (ms_div == 16'd47999) begin
				ms_div <= 16'd0;
				ms <= ms + 32'd1;
			end else begin
				ms_div <= ms_div + 16'd1;
			end

			// UART transmit
			if (tx_busy) begin
				if (tx_cnt == BAUD_DIV - 1) begin
					tx_cnt <= 16'd0;
					tx_shift <= {1'b1, tx_shift[9:1]};
					tx_bits <= tx_bits - 4'd1;
				end else begin
					tx_cnt <= tx_cnt + 16'd1;
				end
			end else if (io_wr && io_reg == 4'd0) begin
				tx_shift <= {1'b1, cpu_dat_o[7:0], 1'b0};
				tx_bits <= 4'd10;
				tx_cnt <= 16'd0;
			end

			// UART receive: sample each bit in its middle
			rx_s1 <= UART0_RX;
			rx_s2 <= rx_s1;
			if (rx_bits == 4'd0) begin
				if (!rx_s2) begin
					rx_bits <= 4'd10;
					rx_cnt <= BAUD_DIV / 2;
				end
			end else if (rx_cnt == BAUD_DIV - 1) begin
				rx_cnt <= 16'd0;
				rx_bits <= rx_bits - 4'd1;
				if (rx_bits == 4'd10) begin
					if (rx_s2)
						rx_bits <= 4'd0;	// not a start bit: a glitch
				end else if (rx_bits == 4'd1) begin
					// the stop bit: the byte goes in (rx_push), or is lost if 8 wait
				end else begin
					rx_shift <= {rx_s2, rx_shift[7:1]};
				end
			end else begin
				rx_cnt <= rx_cnt + 16'd1;
			end

			// reads
			if (io_rd) begin
				case (io_reg)
				4'd0: io_q <= {22'd0, tx_busy, rx_valid, rx_valid ? rx_fifo[rx_rp] : 8'd0};
				4'd15: io_q <= {22'd0, tx_busy, rx_valid, 8'd0};
				4'd1: io_q <= ms;
				4'd2: io_q <= {31'd0, led};
				4'd4: io_q <= {31'd0, rd_step != 4'd0};
				4'd5: io_q <= cap0;
				4'd6: io_q <= cap1;
				4'd7: io_q <= cap2;
				4'd8: io_q <= cap3;
				4'd9: io_q <= cap4;
				4'd10: io_q <= cap5;
				4'd11: io_q <= cap6;
				4'd12: io_q <= cap7;
				4'd13: io_q <= {FILL[0] ? 1'b1 : 1'b0, 15'd0, ID[15:0]};
				4'd14: io_q <= cycles;
				default: io_q <= 32'd0;
				endcase
			end

			// the receive FIFO's pointers
			if (rx_push)
				rx_wp <= rx_wp + 3'd1;
			if (rx_pop)
				rx_rp <= rx_rp + 3'd1;
			if (rx_push && !rx_pop)
				rx_n <= rx_n + 4'd1;
			else if (rx_pop && !rx_push)
				rx_n <= rx_n - 4'd1;

			// writes
			if (io_wr && io_reg == 4'd2)
				led <= cpu_dat_o[0];

			// the configuration port: a written word goes in for one clock
			icap_csib <= 1'b1;
			if (io_wr && io_reg == 4'd3 && rd_step == 4'd0) begin
				icap_word <= cpu_dat_o;
				icap_csib <= 1'b0;
			end
			if (io_wr && io_reg == 4'd4 && rd_step == 4'd0)
				rd_step <= 4'd1;
			if (rd_step != 4'd0) begin
				rd_step <= rd_step + 4'd1;
				if (rd_step == 4'd1)
					icap_rdwrb <= 1'b1;	// RDWRB changes only with CSIB up
				if (rd_step >= 4'd2 && rd_step <= 4'd9)
					icap_csib <= 1'b0;
				if (rd_step == 4'd3) cap0 <= icap_o_sw;
				if (rd_step == 4'd4) cap1 <= icap_o_sw;
				if (rd_step == 4'd5) cap2 <= icap_o_sw;
				if (rd_step == 4'd6) cap3 <= icap_o_sw;
				if (rd_step == 4'd7) cap4 <= icap_o_sw;
				if (rd_step == 4'd8) cap5 <= icap_o_sw;
				if (rd_step == 4'd9) cap6 <= icap_o_sw;
				if (rd_step == 4'd10) cap7 <= icap_o_sw;
				if (rd_step == 4'd11) begin
					icap_rdwrb <= 1'b0;
					rd_step <= 4'd0;
				end
			end
		end
	end

	assign cpu_dat_i = cs_ram ? ram_q : cs_fill ? fill_q : cs_io ? io_q : 32'd0;

endmodule
