# machboot: the MX test bitstream's pins (tests/mx/mxtest.v). The same on
# the MX1 and the MX2 (sechzig pcb/mx1_v1, pcb/mx2_v0): banks 14 and 35
# are 3.3 V on both.
create_clock -period 20.833 [get_ports {CLK_48}]
# SYS_CLK48, from the carrier's RP2040
set_property LOC F5 [get_ports {CLK_48}]
set_property IOSTANDARD LVCMOS33 [get_ports {CLK_48}]
# UART_RX, UART_TX: the module's UART, the RP2040's USB serial port
set_property LOC L3 [get_ports {UART0_RX}]
set_property IOSTANDARD LVCMOS33 [get_ports {UART0_RX}]
set_property LOC L2 [get_ports {UART0_TX}]
set_property IOSTANDARD LVCMOS33 [get_ports {UART0_TX}]
# LED
set_property LOC R16 [get_ports {LED_B}]
set_property IOSTANDARD LVCMOS33 [get_ports {LED_B}]
# ICAPE2: the top one. Only the top ICAP is active unless the bitstream
# sets CTL0.ICAP_SEL (UG470), and nextpnr otherwise picks the bottom one,
# which reads zeros and ignores writes.
set_property LOC ICAP_X0Y1 [get_cells icap]
