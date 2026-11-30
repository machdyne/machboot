# Test bitstreams for the MX modules

`tests/mx` builds small test bitstreams for the Sechzig MX modules
(Artix-7 XC7A35T; the MX1 and MX2 use the same pins for everything here).
They exist to test, before machboot runs on these modules:

- that **compressed bitstreams** (`tools/xc7compress.py`) configure the
  FPGA exactly as the full ones do;
- that a running design can **restart the FPGA from another flash address**
  (WBSTAR + IPROG through ICAPE2), which is how machboot starts the
  system in its slot (docs/mx.md);
- which **configuration registers** say what (BOOTSTS after a restart, a
  fallback, a reset).

Each is machboot's CPU (zeitlos32) with firmware in block RAM, a UART on
the module's own UART (the carrier's RP2040 bridges it to the PC as its
USB serial port), the module LED, and the FPGA's configuration port.

| File | What |
|---|---|
| `mxtest1.bit` | ID 1. The LED blinks once, then pauses. |
| `mxtest2.bit` | ID 2. Two blinks. |
| `mxtest3.bit` | ID 3, with 64 KB of pseudo-random block RAM contents, which the firmware checks (CRC-32) and reports PASS or FAIL. Its frames are the hard case for compression. |
| `mxtestNc.bit` | The same, compressed: only the frames that are not empty. |
| `mxtestNr.bit` | The same runs as `c`, nothing skipped (every frame written). A diagnostic: if `r` configures and `c` does not, the device was not cleared before configuration; if neither does, the runs are written wrong. |
| `mxtestNc.bin` | The compressed configuration data alone, for writing to flash at an address. |

Sizes (the full ones are always 2,192,123 bytes):

| | compressed | of the full size |
|---|---|---|
| mxtest1c | 377,236 | 17.2 % |
| mxtest2c | 359,024 | 16.4 % |
| mxtest3c | 837,696 | 38.2 % |

## Building

```
cd tests/mx
make              # build/mxtest1.bit mxtest2.bit mxtest3.bit
make compress     # build/mxtestNc.bit and .bin, each checked with bitread
make sim          # mxtest1's firmware on its gateware, in iverilog
make sim-fill     # mxtest3's fill check too (about 4 minutes)
```

It needs openXC7 1.x at `/opt/openxc7` (Zeitlos's docs/toolchain.md), yosys,
and the RISC-V cross compiler machboot uses. Each bitstream takes about
2.5 minutes. All three meet timing with room (92 to 119 MHz, against
the 48 MHz they run at).

`make compress` runs `tools/xc7compress.py --check`. That reads the
compressed bitstream back with prjxray's `bitread`, an independent
decoder, and compares every frame with the full bitstream's. A single
flipped bit is reported.

## The console

1000000 8N1 on the carrier's USB serial port (`/dev/ttyACM0` on Linux).
After configuration:

```
mxtest 3 (fill): IDCODE 0362d093  STAT 401079fc  BOOTSTS 00000001  WBSTAR 00000000
fill: 65536 bytes, crc32 93a421fe, expected 93a421fe: PASS
keys: s status, g restart from 000000, j restart from the jump address (0c0000),
      aXXXXXX set it, r raw configuration words, h this
```

then `mxtest 3: up 10 s` every 10 seconds. (The values above are from the
simulation; the hardware's STAT and BOOTSTS will differ.)

| Key | |
|---|---|
| `s` | the status line again |
| `g` | restart the FPGA from flash address 0x000000 |
| `j` | restart from the jump address (0x0C0000 to start with) |
| `aXXXXXX` | set the jump address, six hex digits |
| `r` | the raw words of the last configuration register read |
| `h` | the list |

**Configuration register reads.** The firmware learns which of the eight
captured words is the register from IDCODE, whose value it knows
(0x0362D093 for the XC7A35T). If the status line says "configuration
reads not understood", `r` shows the raw words: send them to me.

## On the bench

Use a Sergei or Mozart with an MX1 or MX2, and the RP2040 running either
dirtyJtag or machboot-sv: both are the same JTAG interface.

**1. Each bitstream loads and runs** (nothing is written to flash):

```
openFPGALoader -c dirtyJtag build/mxtest1.bit
openFPGALoader -c dirtyJtag build/mxtest1c.bit
openFPGALoader -c dirtyJtag build/mxtest1r.bit
openFPGALoader -c dirtyJtag build/mxtest3.bit
openFPGALoader -c dirtyJtag build/mxtest3c.bit
```

- Each should print its status line and blink its ID.
- **mxtest3 and mxtest3c must both say `fill: ... PASS`.** That is the
  compression test: the block RAM contents arrived intact through the
  compressed bitstream.
- Check that the IDCODE reads 0362d093, or x362d093 (the top digit is
  the silicon revision).

**2. Restarting from another flash address.**

This writes the module's flash and replaces the system at 0x000000 (for
Zeitlos: `make BOARD=sergei_mx1 flash` puts it back). The Zeitlos region
at 0x300000 is not touched.

```
openFPGALoader -c dirtyJtag --fpga-part xc7a35tftg256 -f -o 0x000000 build/mxtest1c.bin
openFPGALoader -c dirtyJtag --fpga-part xc7a35tftg256 -f -o 0x0C0000 build/mxtest2c.bin
```

Power-cycle the board.

1. mxtest1 should come up, from flash (one blink).
2. **`j`**: mxtest2 should come up (two blinks).
   - Its status line shows BOOTSTS and WBSTAR after a multiboot restart.
   - **If mxtest1 comes back instead**, the address was not taken as a
     byte address. Note the BOOTSTS that mxtest1 then shows, and send
     it to me.
3. **`g`** in mxtest2: back to mxtest1.
4. **The reset button** (PROGRAM_B on the MX) in either: mxtest1, from
   0x000000.
5. **`a3F0000` then `j`**, to an empty part of the flash (0x3F0000, inside
   the Zeitlos region, which is never written here):
   - **Expected:** the FPGA finds no bitstream there and **stays
     unconfigured until reset**. These bitstreams don't enable the
     configuration watchdog (openXC7 writes TIMER = 0), so there is
     no fallback.
   - **If mxtest1 comes back by itself instead**, that is a fallback:
     note BOOTSTS.

## Results (2026-11-30, MX1 on Sergei)

| Test | Result |
|---|---|
| Full bitstreams over JTAG | start, console output |
| Compressed, over JTAG | start; mxtest3 `fill: ... PASS` (30 % of the full size) |
| Status line | IDCODE 0362d093, STAT 461079fc, BOOTSTS 00000001, WBSTAR 00000000 |
| `a000000`, `j` | the system at 0 (Zeitlos) comes up |
| `j` to 0x0C0000, inside Zeitlos's bitstream | blank, as expected: no sync word, no watchdog, no fallback |
| mxtest2c.bin at 0x240000; `a240000`, `j` from mxtest1 | **mxtest 2 comes up**, BOOTSTS 00000105 (this configuration valid and by IPROG, the one before valid). WBSTAR reads 0: openXC7's header writes it |

So WBSTAR takes the plain byte address, IPROG works from the gateware,
and a compressed bitstream configures from flash after IPROG as after a
JTAG load. Four things had to be fixed on the way, all now in the build:

- **The console runs at 1,000,000 baud**, machboot's link rate.
- **Each run of a compressed bitstream begins with CMD WCFG** after its
  FAR, as the original's one write does. With FAR alone between runs the
  bitstream did not configure; `bitread` could not see that, since it
  decodes the file, not the chip.
- **ICAPE2 needs its site switched on** (`ICAP.IN_USE` added to the
  FASM; nextpnr-xilinx leaves it out) **and the top ICAP** (`ICAP_X0Y1`).
  Without either, it reads zeros and ignores IPROG.
- **The first configuration read after start-up returns zeros;** one a
  moment later is right. The firmware retries for up to 2 s.

machboot's JTAG build (`machboot-sergei_mx-sram.bit`) showed its menu on
the same board.

**As systems under installed machboot** (MX2 on Sergei): put on the card
with `tools/mksys.py --board sergei_mx`, installed into the slot
compressed by machboot (mxtest3: 668,384 bytes) and started from it:
BOOTSTS 00000105, `fill: ... PASS`. Their `j` default (0x0C0000) is
inside machboot's bitstream there; `g` returns to machboot.

## How it is built

| File | |
|---|---|
| `tests/mx/mxtest.v` | the gateware (plain Verilog): the CPU, 16 KB of RAM, the fill, the UART (with an 8-byte receive FIFO), the timer, the LED, ICAPE2 |
| `tests/mx/fw/` | the firmware: `mxtest.c`, `start.S`, `link.ld` |
| `tests/mx/mxtest.xdc` | the pins: CLK_48 F5, UART L2/L3, LED R16 |
| `tests/mx/mkfill.py` | the fill contents and their CRC-32 |
| `tests/mx/sim/` | the testbench and a model of ICAPE2 |
| `tools/xc7compress.py` | the compression |

The flow is Zeitlos's: yosys `synth_xilinx -nodsp -nolutram`, then
nextpnr-xilinx, fasm2frames and xc7frames2bit.

## Why only the empty frames

In mxtest1, 4,556 of the 5,408 frames are empty, and the 852 that are not
are nearly all different from each other. Xilinx's own compression,
which writes repeated frames once (multiple frame write, MFWR), would
save almost nothing more than leaving the empty frames out.

Leaving them out relies on the device starting from cleared
configuration memory. It does after power-on, PROGRAM_B, JPROGRAM and
IPROG (UG470, "Device Initialization"). It also keeps the bitstream
readable by `bitread`, which is what makes `--check` possible.
