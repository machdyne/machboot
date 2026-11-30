# The MX modules (Artix-7)

A Sechzig **MX1** or **MX2** module has a Xilinx Artix-7 XC7A35T-FTG256
and 4 MB of flash. In a Sergei or Mozart carrier, machboot runs on it the
way it runs on Lakritz: **machboot lives in the module's own flash**, with
one system slot that it fills from the SD card. The RP2040 loads nothing
over JTAG on an MX module. It stays the JTAG cable, the serial console and
the card reader, and talks to machboot over the XA–XD link as on an ML
module.

One build serves the MX1 and the MX2: every ball machboot uses is the same
on both (Sechzig `pcb/mx1_v1`, `pcb/mx2_v0`). machboot runs from block
RAM, so the module's memory (the MX1's SDRAM, the MX2's DDR3L) does not
matter.

| File | What |
|---|---|
| `machboot-sergei_mx.bin`, `machboot-mozart_mx.bin` | the image for the module's flash, from 0 |
| `machboot-sergei_mx-sram.bit`, `machboot-mozart_mx-sram.bit` | try machboot over JTAG, writing nothing |
| `machboot-sv.uf2` | the RP2040 firmware (the same for every module); **r13 or later** for an MX |

## Installing

1. **Put the module's current system on the SD card first**, as
   `\SYS\GATEWARE\<NAME>\SERGEIX.BIT` (Mozart: `MOZARTX.BIT`), for example
   with `mksys.py`:
   ```
   python3 mksys.py /media/$USER/SDCARD zeitlos-sergei_mx1.bit --name Zeitlos --version 0.0.8 --board sergei_mx
   ```
   The image replaces what is at the start of the module's flash, which
   is where the module's system is today.
2. Copy `machboot-sv.uf2` to the RP2040 (hold BOOT while plugging in the
   USB-C cable), unless it already runs machboot's supervisor.
3. Write the image over the RP2040's JTAG:
   ```
   openFPGALoader -c dirtyJtag --fpga-part xc7a35tftg256 -f machboot-sergei_mx.bin
   ```
   It is 1.19 MB and ends at 0x131000: it also erases the settings
   and the slot's first sector, so nothing left from before is taken for
   either. **The Zeitlos region (0x300000 up) is not touched.**
4. Power cycle (or press reset). machboot starts with an empty list:
   **F2, Install**, then Enter on your system copies it into the slot and
   adds it to Start's list. From then on it starts by itself after the
   wait, as on Lakritz.

To go back to the module as shipped, write the system's own bitstream at
0 with openFPGALoader, as before machboot.

## The flash (4 MB)

```
0x000000  machboot's bitstream, compressed (about 0.95 MB; room to 0x120000)
0x120000  machboot's firmware: header, payload, pages (docs/overlays.md); a payload
          that does not fit above the header goes just below it (tools/mkslot.py)
0x12E000  settings, 8 KB (kvlog, docs/settings.md)
0x130000  the system slot, 1,856 KB: the installed system, compressed
0x300000  the Zeitlos region, 1 MB: machboot never touches it
```

The Artix-7 always configures from 0 at power-on and after a reset
(PROGRAM_B is the carrier's SYS_RST_N), so a reset always brings machboot.

**The write fence** (rtl/zeitlos/spiflash.v): nothing below 0x130000 can
be erased or written but the settings (0x12E000–0x12FFFF), and nothing
from 0x300000 up.

**Settings stay with the module**, in its flash as on Lakritz, not in the
RP2040's store as on an ML module: the carrier's settings are not this
module's, and the list of systems describes this module's slot. machboot
on an MX ignores the settings the RP2040 offers over the link.

## Compressed bitstreams

openXC7 writes every configuration frame of the device, so an XC7A35T
bitstream is always 2.09 MB, which does not fit the slot. But
configuration starts from cleared configuration memory (power-on,
PROGRAM_B, JPROGRAM, IPROG), so an empty frame need not be written.
About half the frames of a full design are empty, and most of a small
one's:

| Bitstream | LUTs | Compressed | Of 2,192,012 bytes |
|---|---|---|---|
| tests/mx mxtest1 | 16 % | 380,552 | 17 % |
| tests/mx mxtest3 (64 KB of random block RAM) | 16 % | 668,384 | 30 % |
| machboot installed (sergei_mx) | 42 % | 978,956 | 45 % |
| Zeitlos MX1 | 94 % | 1,116,280 | 51 % |

The compressed form writes the frames with content in runs. Each run
begins as the original's one write does (FAR, CMD WCFG, NOOP, FDRI), then
its frames and a pad frame. A single empty frame between two with content
joins the run. Everything else in the bitstream is copied unchanged.

- **`tools/xc7compress.py`** compresses on the PC. `--check` reads the
  output back with prjxray's `bitread` and compares every frame.
  machboot's own bitstream is built this way.
- **machboot compresses while it installs** (fw/xc7c.c, the same
  algorithm in C): the SD card holds ordinary bitstreams. It reads the
  file once to find the empty frames, once to compare what it becomes
  with the slot, and once more to write the sectors that differ (the
  slot's first sector last, so a power cut never leaves something that
  looks whole). The host tests check that it produces exactly the
  tool's bytes.
- **A bitstream that is already compressed** (by the tool, or by Vivado
  with `BITSTREAM.GENERAL.COMPRESS`) is copied as it is. So is one with a
  CRC check after its frames (Vivado's default): leaving frames out would
  change the CRC the FPGA computes. An uncompressed Vivado bitstream is
  2.09 MB and does not fit: build it compressed.
- **What fits:** a design in which at most about 85 % of the frames have
  content. Install says so before writing anything if one does not.

On the bench (MX1 on Sergei), compressed bitstreams configure over JTAG
and from flash by IPROG, and mxtest3's 64 KB of block RAM checks PASS
through them (tests/mx, docs/mx-tests.md).

## Starting the slot: multiboot

Where an ECP5 board pulls PROGRAMN, machboot on an MX sends IPROG through
ICAPE2 with WBSTAR = 0x130000 (rtl/mb_iprog_xc7.v). The FPGA clears itself
and configures from the slot. The firmware is the same as Lakritz's: it
writes the RECONFIG register, and the gateware does the rest.

openXC7 needs two things for ICAPE2 to work, both found on the bench with
the test bitstreams:

- **The site must be switched on.** nextpnr-xilinx routes the ICAPE2 but
  writes no feature that enables it; the Makefile appends
  `CFG_CENTER_MID_X46Y32.ICAP.IN_USE` to the FASM. Without it, ICAPE2
  reads zeros and ignores IPROG.
- **The top ICAP.** The XDC pins `ICAP_X0Y1`: only the top one is active
  unless the bitstream selects the other.

**No fallback.** openXC7's bitstreams turn off the configuration watchdog
(TIMER = 0), so an IPROG to a slot without a bitstream leaves the FPGA
blank until a reset. machboot therefore starts the slot only when it holds
an Artix-7 bitstream for this FPGA (its sync word and IDCODE packet in the
first 4 KB), and the install validates the slot last. A reset always
brings machboot back.

**Back to machboot.** The reset button (PROGRAM_B), a power cycle, or,
from a running system, IPROG with WBSTAR = 0: the Artix-7 then loads
machboot from 0 as at power-on.

**Speed.** The FPGA reads its flash at openXC7's default configuration
clock, about 3 MHz, one bit wide: machboot and a compressed Zeitlos each
take about 3 s to configure. (A faster CCLK or quad SPI in the bitstream
would shorten that; not done yet.)

## The RP2040 with an MX module

The supervisor (`machboot-sv.uf2`, r13 and later) reads the module's
IDCODE right after power-on, from Test-Logic-Reset with no instruction
shifted, which works on an ECP5 and an Artix-7 alike. On an Xilinx IDCODE
(manufacturer 0x049) it:

- loads nothing over JTAG, even if an ML module's menu UF2 is stored
  ("module: MX (IDCODE 0362d093): machboot is in the module's flash");
- watches the XA–XD link for 40 s: at power-on, after a reset, after
  machboot's Start (IPROG gives no reset edge), and whenever a link that
  was up is lost (a system that restarts machboot by IPROG). machboot
  answers within about a second of starting; Zeitlos's network and card
  answer once it is up (docs/zeitlos-net.md).

Older supervisors try the ML menu over JTAG, which is harmless: the
ECP5's IDCODE instruction means nothing to the Artix-7's 6-bit IR, the
IDCODE does not match, and the supervisor stops. But they never watch the
link, so the card reader does not appear.

openFPGALoader keeps working as before, and a PC using JTAG always comes
first.

## Building

openXC7 1.x (the release package, installed at `/opt/openxc7`; Zeitlos
`docs/toolchain.md` describes it) and yosys with `synth_xilinx` (YoWASP's
works):

```
make BOARD=sergei_mx            # build/machboot-sergei_mx.bin, the flash image
make BOARD=sergei_mx sram       # build/machboot-sergei_mx-sram.bit
make mx                         # both carriers, both builds
```

The flow is Zeitlos's for its MX boards: `synth_xilinx -nodsp -nolutram`,
nextpnr-xilinx, fasm2frames, xc7frames2bit; then the ICAP feature added to
the FASM, and the bitstream compressed with `tools/xc7compress.py
--check`.

The gateware (rtl/top_sechzig_mx.v):

| ECP5 | Artix-7 |
|---|---|
| EHXPLLL | MMCME2_ADV (rtl/mb_pll_xc7.v): 126 and 25.2 MHz |
| ODDRX1F (DVI) | ODDR, OBUFDS pairs (TMDS_33) |
| USRMCLK | STARTUPE2 (USRCCLKO) |
| PROGRAMN | IPROG through ICAPE2 (rtl/mb_iprog_xc7.v) |

The firmware is Lakritz's installed firmware (the list with one slot,
pages as overlays) with fw/xlink.c for the card reader and the link, no
self-update, and fw/xc7c.c for the slot (`make BOARD=sergei_mx
build/fw-mx.img`).

## Tested

- `make host` (tests/run_host.py, mx_cases): fw/xc7c.c and
  tools/xc7compress.py byte for byte on synthetic openXC7-shaped
  bitstreams (tests/mkxc7bit.py), and an already compressed one copied as
  it is; the MX menu and its Board page; Install into an empty slot,
  compressed, with machboot, its firmware and the Zeitlos region
  untouched; Start (IPROG to 0x130000); the same system again (nothing
  written); a new version (the sectors that differ); an ECP5 bitstream
  under the MX's name (refused, nothing written).
- `make sv-test` (rp2040/tests/test_sv.c, section 12): the supervisor
  with an MX's IDCODE: nothing loaded though a menu is stored, the link
  watched at power-on, after Start, after a lost link and after a reset.
- `make mx-test` (tests/mx): the test firmware on its gateware, and
  rtl/mb_iprog_xc7.v, on a model of ICAPE2.
- On the bench, an MX1 on Sergei: tests/mx (compression, configuration
  reads, IPROG to a flash address loading a compressed bitstream) and
  machboot's JTAG build (the menu on DVI and the console).
- On the bench, **an MX2 on Sergei, installed** (2026-11-30): machboot
  from the module's flash; the supervisor (r13) tells the MX and finds
  machboot on the link; the card reader; the test bitstreams installed
  from the card (`MXTEST3`: 2,192,123 bytes compressed to 668,384,
  164 of 164 sectors written) and started from the slot by IPROG
  (BOOTSTS 00000105, `fill: ... PASS`), the link watched again after the
  start; `g` and the reset button back to machboot; an already
  compressed bitstream installed as it is.
- Not yet on hardware: Mozart with an MX module, and Zeitlos in the slot
  (there is no Zeitlos MX2 build yet).
