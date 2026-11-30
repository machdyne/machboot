/*
 * machboot
 * Copyright (c) 2026 Lone Dynamics Corporation. All rights reserved.
 *
 * Board top: a Sechzig MX module (Artix-7 XC7A35T-FTG256, MX1 or MX2) in
 * a Sergei or Mozart carrier. rtl/top_sechzig.v's design on a 7-series:
 *
 *   - the clocks from an MMCM (rtl/mb_pll_xc7.v), held in reset for 1,024
 *     clocks after configuration, so it starts on a running 48 MHz
 *     however late the RP2040 provides it;
 *   - DVI out through ODDRs (rtl/mb_dvi.v) and OBUFDS pairs (TMDS_33,
 *     boards/sechzig_mx.xdc), as Zeitlos drives its MX1 video;
 *   - the flash clock through STARTUPE2 (CCLK has no user pin);
 *   - no PROGRAMN: the MX's SYS_RST_N is the Artix-7's PROGRAM_B, which
 *     the gateware cannot drive. Where the ECP5 boards pull PROGRAMN
 *     (the RECONFIG register), this sends IPROG through ICAPE2 with
 *     WBSTAR = the slot: the FPGA clears itself and loads the system from
 *     that flash address (multiboot, UG470). The installed build's slot
 *     is 0x130000 (docs/mx.md); the JTAG test build's is 0, the module's
 *     own system, as on the ML modules.
 *
 * openXC7 routes ICAPE2 but does not switch its site on: the Makefile
 * adds ICAP.IN_USE to the FASM, and the XDC pins the top ICAP (the one
 * that is active unless the bitstream selects the other). Without both,
 * IPROG does nothing (found on the bench, tests/mx).
 *
 * MX1 and MX2 put every signal used here on the same balls (sechzig
 * pcb/mx1_v1, pcb/mx2_v0), so one build serves both: the board's module
 * number says "MX" (0x10), not which.
 *
 * Plain Verilog-2001.
 */

`ifndef MB_CARRIER
`define MB_CARRIER 2
`endif

module top_sechzig_mx (
	input CLK_48,
	output LED_B,
	output DDMI_CK_P,
	output DDMI_CK_N,
	output DDMI_D0_P,
	output DDMI_D0_N,
	output DDMI_D1_P,
	output DDMI_D1_N,
	output DDMI_D2_P,
	output DDMI_D2_N,
	output CSPI_SS_FLASH,
	output CSPI_MOSI,
	input CSPI_MISO,
	output UART0_TX,
	input UART0_RX,
	output SD_SS,
	output SD_SCK,
	output SD_MOSI,
	input SD_MISO,
	inout [1:0] usb_host_dp,
	inout [1:0] usb_host_dm,
	input XA,		// MOSI (RP2040 GP11, SPI1 TX)
	input XB,		// SCK  (RP2040 GP10)
	inout XC,		// MISO (RP2040 GP8, SPI1 RX): driven only while CS is low
	input XD		// CS   (RP2040 GP9, a GPIO)
);

	localparam [31:0] IDCODE = 32'h0362_D093;	// XC7A35T
	localparam [31:0] BOARD = (32'h10 << 8) | `MB_CARRIER;
`ifdef MB_SRAM_TEST
	localparam [31:0] SLOT = 32'h0000_0000;		// the module's own system
`else
	localparam [31:0] SLOT = 32'h0013_0000;		// the system slot
`endif

	wire clk;
	assign clk = CLK_48;

	// the MMCM's reset: 1,024 input clocks after configuration
	reg [10:0] mmcm_hold = 11'd0;
	wire mmcm_rst;
	assign mmcm_rst = !mmcm_hold[10];
	always @(posedge clk)
		if (!mmcm_hold[10])
			mmcm_hold <= mmcm_hold + 11'd1;

	wire sclk;
	wire pclk;
	wire pll_locked;

	mb_pll_xc7 pll (
		.clkin(CLK_48),
		.rst(mmcm_rst),
		.clkout0(sclk),
		.clkout1(pclk),
		.locked(pll_locked)
	);

	reg [16:0] por = 17'd0;
	wire rst;
	assign rst = !por[16];
	always @(posedge clk)
		if (!por[16])
			por <= por + 17'd1;

	wire flash_sck;
	wire led;
	wire programn_pull;
	wire usbd_tx_en;
	wire usbd_dp_tx;
	wire usbd_dn_tx;
	wire usbd_pu_on;
	wire xl_miso;
	wire xl_miso_oe;
	wire dvi_d0;
	wire dvi_d1;
	wire dvi_d2;
	wire dvi_ck;

	mb_soc #(
`ifdef MB_SRAM_TEST
		// the JTAG test build: the firmware preloaded in RAM
		.RAM_INIT("build/bootrom-sram.hex"),
		.RAM_PRELOAD("build/fw-sechzig-ram.hex"),	// fw/xlink.c in place of fw/usbd.c
`else
		// installed: the boot ROM copies the firmware from flash at 0x120000
		.RAM_INIT("build/bootrom-mx.hex"),
		.RAM_PRELOAD(""),
`endif
		.FONT_FILE("build/font.hex"),
		.BOARD(BOARD),
		.IDCODE(IDCODE),
		.SLOT(SLOT),
`ifdef MB_SRAM_TEST
		.FLASH_LOCK_END(24'h00_0000),
		.FLASH_WIN_START(24'h00_0000),
		.FLASH_WIN_END(24'h00_0000),
		.FLASH_LOCK_FROM(25'h000_0000),	// the whole flash locked
`else
		// installed (docs/mx.md): machboot and its firmware below the
		// slot are fenced but for the settings (0x12E000-0x12FFFF), and
		// so is the Zeitlos region from 0x300000
		.FLASH_LOCK_END(24'h13_0000),
		.FLASH_WIN_START(24'h12_E000),
		.FLASH_WIN_END(24'h13_0000),
		.FLASH_LOCK_FROM(25'h030_0000),
`endif
		.PROGRAMN_AVAIL(1),		// IPROG, below
		.USB_PORTS(2)
	) soc (
		.clk(clk),
		.rst(rst),
		.pclk(pclk),
		.sclk(sclk),
		.dvi_d0(dvi_d0),
		.dvi_d1(dvi_d1),
		.dvi_d2(dvi_d2),
		.dvi_ck(dvi_ck),
		.flash_ss(CSPI_SS_FLASH),
		.flash_sck(flash_sck),
		.flash_mosi(CSPI_MOSI),
		.flash_miso(CSPI_MISO),
		.uart_tx(UART0_TX),
		.uart_rx(UART0_RX),
		.sd_ss(SD_SS),
		.sd_sck(SD_SCK),
		.sd_mosi(SD_MOSI),
		.sd_miso(SD_MISO),
		.usb_dp(usb_host_dp),
		.usb_dm(usb_host_dm),
		.usbd_tx_en(usbd_tx_en),
		.usbd_dp_tx(usbd_dp_tx),
		.usbd_dn_tx(usbd_dn_tx),
		.usbd_pu_on(usbd_pu_on),
		.usbd_dp_rx(1'b0),
		.usbd_dn_rx(1'b0),
		.led(led),
		.programn_pull(programn_pull),
		.xl_sck(XB),
		.xl_mosi(XA),
		.xl_cs_n(XD),
		.xl_miso(xl_miso),
		.xl_miso_oe(xl_miso_oe)
	);

	// TMDS_33 pairs (the IOSTANDARD is in the XDC)
	OBUFDS obufds_d0 (.I(dvi_d0), .O(DDMI_D0_P), .OB(DDMI_D0_N));
	OBUFDS obufds_d1 (.I(dvi_d1), .O(DDMI_D1_P), .OB(DDMI_D1_N));
	OBUFDS obufds_d2 (.I(dvi_d2), .O(DDMI_D2_P), .OB(DDMI_D2_N));
	OBUFDS obufds_ck (.I(dvi_ck), .O(DDMI_CK_P), .OB(DDMI_CK_N));

	assign XC = xl_miso_oe ? xl_miso : 1'bz;

	// the flash clock: CCLK, through STARTUPE2 (as Zeitlos's rtl/sysctl.v)
	STARTUPE2 #(
		.PROG_USR("FALSE"),
		.SIM_CCLK_FREQ(0.0)
	) startup (
		.CLK(1'b0),
		.GSR(1'b0),
		.GTS(1'b0),
		.KEYCLEARB(1'b0),
		.PACK(1'b0),
		.USRCCLKO(flash_sck),
		.USRCCLKTS(1'b0),
		.USRDONEO(1'b1),
		.USRDONETS(1'b1),
		.CFGCLK(),
		.CFGMCLK(),
		.EOS(),
		.PREQ()
	);

	// IPROG with WBSTAR = the slot, where an ECP5 board pulls PROGRAMN
	mb_iprog_xc7 #(
		.ADDR(SLOT)
	) iprog (
		.clk(clk),
		.go(programn_pull)
	);

	assign LED_B = led;
endmodule
