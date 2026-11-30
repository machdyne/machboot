/*
 * machboot
 * Copyright (c) 2026 Lone Dynamics Corporation. All rights reserved.
 *
 * rtl/mb_pll.v's clocks on a 7-series (the Sechzig MX modules' Artix-7):
 * an MMCME2_ADV, same frequencies.
 *
 *   clkin    48 MHz    SYS_CLK48, from the carrier's RP2040
 *   clkout0  126 MHz   sclk: the DVI shift clock (rtl/mb_dvi.v)
 *   clkout1  25.2 MHz  pclk: the pixel clock
 *
 * The VCO runs at 48 * 21 = 1008 MHz, inside every speed grade's range
 * (600-1200 MHz on -1), and both outputs divide it exactly: 1008 / 8 and
 * 1008 / 40.
 *
 * Feedback goes straight from CLKFBOUT to CLKFBIN: nothing here needs the
 * outputs in phase with the input, only with each other, which the MMCM
 * gives (as Zeitlos's rtl/clk/pll0_xc7.v). Each output has its BUFG
 * here: neither yosys nor nextpnr-xilinx puts a clock on the global
 * network by itself.
 *
 * rst holds the MMCM in reset: rtl/top_sechzig_mx.v releases it 1,024
 * input clocks after configuration, so it starts on a running clock
 * however late the RP2040 provides one.
 */
module mb_pll_xc7 (
	input clkin,
	input rst,
	output clkout0,
	output clkout1,
	output locked
);
	wire clkfb;
	wire clkout0_raw;
	wire clkout1_raw;

	MMCME2_ADV #(
		.BANDWIDTH("OPTIMIZED"),
		.COMPENSATION("ZHOLD"),
		.STARTUP_WAIT("FALSE"),
		.DIVCLK_DIVIDE(1),
		.CLKFBOUT_MULT_F(21.000),
		.CLKFBOUT_PHASE(0.000),
		.CLKIN1_PERIOD(20.833),
		.CLKIN2_PERIOD(0.000),
		.CLKOUT0_DIVIDE_F(8.000),
		.CLKOUT0_PHASE(0.000),
		.CLKOUT0_DUTY_CYCLE(0.500),
		.CLKOUT1_DIVIDE(40),
		.CLKOUT1_PHASE(0.000),
		.CLKOUT1_DUTY_CYCLE(0.500),
		.REF_JITTER1(0.010)
	) mmcm (
		.CLKIN1(clkin),
		.CLKIN2(1'b0),
		.CLKINSEL(1'b1),
		.CLKFBIN(clkfb),
		.CLKFBOUT(clkfb),
		.CLKOUT0(clkout0_raw),
		.CLKOUT1(clkout1_raw),
		.LOCKED(locked),
		.PWRDWN(1'b0),
		.RST(rst),
		.DADDR(7'b0),
		.DCLK(1'b0),
		.DEN(1'b0),
		.DI(16'b0),
		.DWE(1'b0),
		.PSCLK(1'b0),
		.PSEN(1'b0),
		.PSINCDEC(1'b0)
	);

	BUFG bufg0 (.I(clkout0_raw), .O(clkout0));
	BUFG bufg1 (.I(clkout1_raw), .O(clkout1));
endmodule
