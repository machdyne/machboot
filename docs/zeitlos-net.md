# Zeitlos's network and card on the PC's USB

On a Sergei or Mozart (any module: ML0, ML1, ML2), a Zeitlos system
started from machboot can use the link machboot uses (docs/xlink.md):

* as a network interface. The RP2040 is then the PC's USB Ethernet
  adapter, CDC-ECM, and carries frames between the PC and Zeitlos's netx.
* for its SD card. While Zeitlos's `share` runs, the RP2040's card reader
  is Zeitlos's card, with the same requests as machboot's.

Zeitlos's side, its gateware and the setup, is in Zeitlos's
`docs/xlink.md`.

## When the RP2040 looks for Zeitlos

On every module, and only after it has started a system: machboot's
Start (the reset after START), or a system from its list. It probes as
it does after loading machboot, then **once a second for 40 s**, because
netx answers only once the OS is up.

Zeitlos images from before the link was on ML0/ML1 had their console
input on XD there, and see those 40 probes as noise on it. Current ones
have the console on the module's UART instead (GP4/GP5, the USB serial
port).

## Telling Zeitlos from machboot

Both answer STATUS with the sync byte. The difference is HELLO's reply.
Machboot's data is `[shared][0][0][0][sectors]`, and Zeitlos's is
`[0][0x5A][caps][0][0 x 4]`. Until a HELLO says who answered, **no FLAGS bit
is acted on**: Zeitlos's bit 1 ("a frame waits") is machboot's "starting".
For the same reason, machboot's settings and any note now go to machboot
after its first HELLO, not before it.

Something that answers STATUS but never HELLO costs the main loop 250 ms
per HELLO. An example is Zeitlos's gateware with flash net, which has no
link driver. After 45 unanswered HELLOs the RP2040 lets go of the link
until the next event.

## The frames (src/znet.c, src/znet_tusb.c)

* **PC to Zeitlos**: TinyUSB's ECM receive callback hands the frame to
  `znet_from_pc()`, which keeps it; TinyUSB's buffer is not renewed until
  it has gone. The next loop sends it as `NET_PUT` (op 12). If Zeitlos is
  busy, the frame is dropped.
* **Zeitlos to PC**: when STATUS's FLAGS bit 1 says a frame waits and the PC's
  USB can take one, `NET_GET` (op 13) brings it, and it goes to the PC.
* With Zeitlos answering, the link is polled on every loop, not every
  20 ms. Up to 4 frames each way go per loop.
* The pc byte of every request: bit 0, a PC has configured the USB; bit 1,
  its driver selected the network's data interface (or sent a frame).

## The card (src/msc.c)

Zeitlos's HELLO reply is `[shared][0x5A][caps][0][sectors 4]`, the same
layout as machboot's apart from byte 1. Its FLAGS bit 0 (shared) and bits
7:4 (a count of changes) also mean what machboot's do. So the card reader
works as it does for machboot: READ, WRITE and EJECT go to Zeitlos's
`share` (its `xlcard.c`), and a change makes the PC hear "medium changed".
While the card is shared, netx has stepped aside: NET_PUT is answered
BUSY, and NET_GET NONE.

## The adapter

The PC's adapter is in the USB configuration always: interfaces 4 and 5,
endpoints 0x86 (notification), 0x07 and 0x87. Its MAC is 02 followed by
the RP2040 flash ID's last 5 bytes. While machboot runs, the PC's frames
are dropped, because this TinyUSB's ECM cannot say "cable out". Windows
has no ECM driver: NCM is the follow-up.

## Tests

`rp2040/tests/test_znet.c` (in `make sv-test`, 28 checks) runs msc.c,
znet.c and xlink.c over a byte-level model of the wire. It covers:

* the watch;
* the 45 s cutoff;
* netx coming up late;
* that Zeitlos's FLAGS are not taken for machboot's;
* frames of every size both ways, with USB busy, and 200 each way at once;
* share: the medium changing, reads and writes, the PC's frames dropped
  meanwhile, eject, and the network back afterwards;
* the link going away.

Behind the wire is `tests/zeitlos_side.h`, a model of Zeitlos's driver.
Built with `-DZEITLOS_XLINK_ETH='"…/zeitlos/sw/apps/net/xlink_eth.c"'`
and `-DZEITLOS_XLCARD='"…/zeitlos/sw/apps/share/xlcard.c"'`, the same 28
checks run against Zeitlos's own files. `test_sv.c` checks the watch's
40 s after Start, on an ML2 and on an ML1.
