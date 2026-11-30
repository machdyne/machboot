# machboot: test bitstreams for the Sechzig MX modules (Artix-7 XC7A35T,
# MX1 and MX2; docs/mx-tests.md).
#
#   make              build/mxtest1.bit mxtest2.bit mxtest3.bit (3: FILL)
#   make compress     ... and each compressed (tools/xc7compress.py)
#   make sim          the firmware on the gateware, in iverilog
#   make sim-fill     ... and mxtest3's fill check (about 4 minutes)
#
# openXC7 1.x at $(OPENXC7) (Zeitlos's docs/toolchain.md); yosys from
# OSS CAD Suite or YoWASP; the cross compiler as for machboot.

OPENXC7 ?= /opt/openxc7
PART ?= xc7a35tftg256-1
# the xc7a35t is the xc7a50t die; newer packages keep the chip
# databases under share/, older ones under chipdb/
CHIPDB ?= $(firstword $(wildcard $(OPENXC7)/share/nextpnr/himbaechel/xilinx/chipdb-xc7a50t.bin $(OPENXC7)/chipdb/chipdb-xc7a50t.bin))
XRAY_DB ?= $(OPENXC7)/share/nextpnr/external/prjxray-db
NEXTPNR ?= $(OPENXC7)/bin/nextpnr-xilinx
FASM2FRAMES ?= $(OPENXC7)/bin/fasm2frames
XC7FRAMES2BIT ?= $(OPENXC7)/bin/xc7frames2bit
YOSYS ?= yosys
CROSS ?= riscv-none-elf-
CC = $(CROSS)gcc
OBJCOPY = $(CROSS)objcopy

B = build
CPU = ../../rtl/cpu/zeitlos32/zeitlos32.v ../../rtl/cpu/zeitlos32/zeitlos32_decode.v \
	../../rtl/cpu/zeitlos32/zeitlos32_alu.v ../../rtl/cpu/zeitlos32/zeitlos32_lsu.v \
	../../rtl/cpu/zeitlos32/zeitlos32_muldiv.v
IDS = 1 2 3
FILL_3 = 1

all: $(foreach i,$(IDS),$(B)/mxtest$(i).bit)

$(B):
	mkdir -p $(B)

$(B)/fill.hex $(B)/fill.crc: mkfill.py | $(B)
	python3 mkfill.py $(B)/fill.hex > $(B)/fill.crc

# the firmware, per build (the fill's CRC goes in)
$(B)/fw%.hex: fw/mxtest.c fw/start.S fw/link.ld $(B)/fill.crc | $(B)
	$(CC) -march=rv32im -mabi=ilp32 -Os -nostdlib -ffreestanding -Wall \
		-DFILL_CRC=$$(cat $(B)/fill.crc) -T fw/link.ld \
		fw/start.S fw/mxtest.c -o $(B)/fw$*.elf
	$(OBJCOPY) -O binary $(B)/fw$*.elf $(B)/fw$*.bin
	python3 -c "import sys,struct; d=open('$(B)/fw$*.bin','rb').read(); d+=b'\0'*(-len(d)%4); \
		w=struct.unpack('<%dI'%(len(d)//4),d); assert len(w)<=4096, 'firmware over 16 KB'; \
		open('$@','w').write(''.join('%08x\n'%x for x in w)+'00000000\n'*(4096-len(w)))"

$(B)/mxtest%.json: mxtest.v $(CPU) $(B)/fw%.hex $(B)/fill.hex
	$(YOSYS) -q -l $(B)/mxtest$*-synth.log -p "read_verilog $(CPU); read_verilog -defer mxtest.v; \
		chparam -set ID $* -set FILL $(if $(FILL_$*),1,0) \
			-set FW_HEX \"$(B)/fw$*.hex\" -set FILL_HEX \"$(B)/fill.hex\" mxtest; hierarchy -top mxtest; \
		synth_xilinx -family xc7 -abc9 -nodsp -nolutram -flatten -top mxtest; \
		delete t:\$$print t:\$$scopeinfo; \
		write_json $@"

$(B)/mxtest%.fasm: $(B)/mxtest%.json mxtest.xdc
	$(NEXTPNR) --device $(PART) --chipdb $(CHIPDB) --json $< \
		-o xdc=mxtest.xdc -o fasm=$@ -l $(B)/mxtest$*-pnr.log --ignore-loops
	# nextpnr-xilinx routes the ICAPE2 but does not turn its site on: without
	# ICAP.IN_USE (prjxray-db segbits_cfg_center_mid) it reads zeros and
	# ignores writes. X32 is the width with neither ICAP_WIDTH bit set.
	t=$$(grep -o '^CFG_CENTER_MID_X[0-9]*Y[0-9]*\.CFG_CENTER_ICAP' $@ | head -1 | cut -d. -f1); \
		test -n "$$t" && echo "$$t.ICAP.IN_USE" >> $@

$(B)/mxtest%.bit: $(B)/mxtest%.fasm
	$(FASM2FRAMES) --part $(PART) --db-root $(XRAY_DB)/artix7 $< > $(B)/mxtest$*.frames
	$(XC7FRAMES2BIT) --part_file $(XRAY_DB)/artix7/$(PART)/part.yaml --part_name $(PART) \
		--frm_file $(B)/mxtest$*.frames --output_file $@

clean:
	rm -rf $(B)

# the firmware on the gateware, in iverilog, with a model of ICAPE2
# (sim/ICAPE2.v): mxtest1's status, a typed jump address, IPROG to it.
# sim-fill: mxtest3's 64 KB check as well (about 4 minutes).
SIM_SRC = sim/tb_mxtest.v sim/ICAPE2.v mxtest.v $(CPU)

sim: $(B)/fw1.hex $(B)/fill.hex
	iverilog -g2005 -o $(B)/sim1 -DTB_ID=1 -DTB_FILL=0 '-DTB_FW="$(B)/fw1.hex"' $(SIM_SRC)
	vvp -n $(B)/sim1 | tee $(B)/sim1.log
	grep -q '^PASS' $(B)/sim1.log
	# machboot's own Start on the MX (rtl/mb_iprog_xc7.v), on the same model
	iverilog -g2005 -o $(B)/sim-iprog sim/tb_iprog.v sim/ICAPE2.v ../../rtl/mb_iprog_xc7.v
	vvp -n $(B)/sim-iprog | tee $(B)/sim-iprog.log
	grep -q '^PASS' $(B)/sim-iprog.log

sim-fill: $(B)/fw3.hex $(B)/fill.hex
	iverilog -g2005 -o $(B)/sim3 -DTB_ID=3 -DTB_FILL=1 -DTB_WAIT=15000000 '-DTB_FW="$(B)/fw3.hex"' $(SIM_SRC)
	vvp -n $(B)/sim3 | tee $(B)/sim3.log
	grep -q '^PASS' $(B)/sim3.log
	grep -q '^fill: .*: PASS' $(B)/sim3.log

# each test bitstream compressed (tools/xc7compress.py), checked with bitread
compress: $(foreach i,$(IDS),$(B)/mxtest$(i)c.bit $(B)/mxtest$(i)r.bit)

$(B)/mxtest%c.bit: $(B)/mxtest%.bit ../../tools/xc7compress.py
	python3 ../../tools/xc7compress.py $< $@ --bin $(B)/mxtest$*c.bin --check

# the same runs, nothing skipped: if r works and c does not, the device was
# not cleared; if neither does, the runs are written wrong
$(B)/mxtest%r.bit: $(B)/mxtest%.bit ../../tools/xc7compress.py
	python3 ../../tools/xc7compress.py $< $@ --keep-empty --check

.PHONY: all clean sim sim-fill compress
.PRECIOUS: $(B)/fw%.hex $(B)/mxtest%.json $(B)/mxtest%.fasm
