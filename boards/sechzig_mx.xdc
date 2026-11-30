# machboot: a Sechzig MX module (Artix-7 XC7A35T-FTG256, MX1 or MX2) in a
# Sergei or Mozart carrier (rtl/top_sechzig_mx.v). Every ball here is the
# same on the MX1 and the MX2, and is a module edge signal, so the same
# in both carriers: read from sechzig pcb/mx1_v1 and pcb/mx2_v0, and
# matching Zeitlos's boards/sergei_mx1.xdc. Banks 14 and 35 are 3.3 V on
# both modules.
#
# The flash clock (CCLK, E8) has no port: STARTUPE2 drives it.

create_clock -period 20.833 [get_ports {CLK_48}]

# SYS_CLK48, from the carrier's RP2040 (an MRCC pin)
set_property LOC F5 [get_ports {CLK_48}]
set_property IOSTANDARD LVCMOS33 [get_ports {CLK_48}]
# LED
set_property LOC R16 [get_ports {LED_B}]
set_property IOSTANDARD LVCMOS33 [get_ports {LED_B}]

# DDMI: true differential, TMDS_33 (bank 35)
set_property LOC C1 [get_ports {DDMI_CK_P}]
set_property IOSTANDARD TMDS_33 [get_ports {DDMI_CK_P}]
set_property LOC B1 [get_ports {DDMI_CK_N}]
set_property IOSTANDARD TMDS_33 [get_ports {DDMI_CK_N}]
set_property LOC E2 [get_ports {DDMI_D0_P}]
set_property IOSTANDARD TMDS_33 [get_ports {DDMI_D0_P}]
set_property LOC D1 [get_ports {DDMI_D0_N}]
set_property IOSTANDARD TMDS_33 [get_ports {DDMI_D0_N}]
set_property LOC F2 [get_ports {DDMI_D1_P}]
set_property IOSTANDARD TMDS_33 [get_ports {DDMI_D1_P}]
set_property LOC E1 [get_ports {DDMI_D1_N}]
set_property IOSTANDARD TMDS_33 [get_ports {DDMI_D1_N}]
set_property LOC G2 [get_ports {DDMI_D2_P}]
set_property IOSTANDARD TMDS_33 [get_ports {DDMI_D2_P}]
set_property LOC G1 [get_ports {DDMI_D2_N}]
set_property IOSTANDARD TMDS_33 [get_ports {DDMI_D2_N}]

# the flash: CSPI_SS, CSPI_DQ0 (MOSI), CSPI_DQ1 (MISO)
set_property LOC L12 [get_ports {CSPI_SS_FLASH}]
set_property IOSTANDARD LVCMOS33 [get_ports {CSPI_SS_FLASH}]
set_property LOC J13 [get_ports {CSPI_MOSI}]
set_property IOSTANDARD LVCMOS33 [get_ports {CSPI_MOSI}]
set_property LOC J14 [get_ports {CSPI_MISO}]
set_property IOSTANDARD LVCMOS33 [get_ports {CSPI_MISO}]

# the console: the module's UART, the RP2040's USB serial port
set_property LOC L3 [get_ports {UART0_RX}]
set_property IOSTANDARD LVCMOS33 [get_ports {UART0_RX}]
set_property LOC L2 [get_ports {UART0_TX}]
set_property IOSTANDARD LVCMOS33 [get_ports {UART0_TX}]

# the SD card (SPI mode)
set_property LOC T5 [get_ports {SD_SS}]
set_property IOSTANDARD LVCMOS33 [get_ports {SD_SS}]
set_property LOC R6 [get_ports {SD_SCK}]
set_property IOSTANDARD LVCMOS33 [get_ports {SD_SCK}]
set_property LOC T8 [get_ports {SD_MOSI}]
set_property IOSTANDARD LVCMOS33 [get_ports {SD_MOSI}]
set_property LOC T7 [get_ports {SD_MISO}]
set_property IOSTANDARD LVCMOS33 [get_ports {SD_MISO}]

# the USB host ports
set_property LOC H2 [get_ports {usb_host_dp[0]}]
set_property IOSTANDARD LVCMOS33 [get_ports {usb_host_dp[0]}]
set_property LOC H1 [get_ports {usb_host_dm[0]}]
set_property IOSTANDARD LVCMOS33 [get_ports {usb_host_dm[0]}]
set_property LOC K1 [get_ports {usb_host_dp[1]}]
set_property IOSTANDARD LVCMOS33 [get_ports {usb_host_dp[1]}]
set_property LOC J1 [get_ports {usb_host_dm[1]}]
set_property IOSTANDARD LVCMOS33 [get_ports {usb_host_dm[1]}]

# the XA-XD link to the RP2040 (bank 14, 3.3 V on both modules)
set_property LOC P6 [get_ports {XA}]
set_property IOSTANDARD LVCMOS33 [get_ports {XA}]
set_property LOC R5 [get_ports {XB}]
set_property IOSTANDARD LVCMOS33 [get_ports {XB}]
set_property LOC R7 [get_ports {XC}]
set_property IOSTANDARD LVCMOS33 [get_ports {XC}]
set_property LOC R8 [get_ports {XD}]
set_property IOSTANDARD LVCMOS33 [get_ports {XD}]

# ICAPE2 (IPROG, rtl/mb_iprog_xc7.v, instance iprog in the top): the top one, the one that is
# active unless the bitstream sets CTL0.ICAP_SEL (UG470). The Makefile
# also adds ICAP.IN_USE to the FASM, which nextpnr-xilinx leaves out.
set_property LOC ICAP_X0Y1 [get_cells iprog.icap]
