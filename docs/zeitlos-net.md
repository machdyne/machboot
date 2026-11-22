# Zeitlos's network on the PC's USB

On a Sergei or Mozart **ML2**, a Zeitlos system started from machboot can
use the link machboot uses (docs/xlink.md) as a network interface. The
RP2040 is then the PC's USB Ethernet adapter, CDC-ECM, and carries frames
between the PC and Zeitlos's netx. Zeitlos's side, its gateware and the
setup, is in Zeitlos's `docs/xlink.md`.

## When the RP2040 looks for Zeitlos

Only on an ML2, which it knows from the stored menu's board
(`carrier | module << 8`, module 2). Only after it has started a system:
machboot's Start (the reset after START), or a system from its list. It
probes as it does after loading machboot, then **once a second for 40 s**,
because netx answers only once the OS is up.

An ML1 never sees this. Zeitlos's ML1 builds have their console on XC/XD,
and the RP2040 cannot tell ML1 from ML2 by the FPGA (both are a 45F).
After Start on an ML1 it still does not touch XA-XD (tested).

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

The PC's adapter is in the USB configuration always: interfaces 4 and 5,
endpoints 0x86 (notification), 0x07 and 0x87. Its MAC is 02 followed by
the RP2040 flash ID's last 5 bytes. While machboot runs, the PC's frames
are dropped, because this TinyUSB's ECM cannot say "cable out". Windows
has no ECM driver: NCM is the follow-up.

## Tests

`rp2040/tests/test_znet.c` (in `make sv-test`) runs msc.c, znet.c and
xlink.c over a byte-level model of the wire. It covers:

* the watch;
* the 45 s cutoff;
* netx coming up late;
* that Zeitlos's FLAGS are not taken for machboot's;
* frames of every size both ways, with USB busy, and 200 each way at once;
* the link going away.

Behind the wire is `tests/zeitlos_side.h`, a model of Zeitlos's driver.
Built with `-DZEITLOS_XLINK_ETH='"…/zeitlos/sw/apps/net/xlink_eth.c"'`,
the same 19 checks run against Zeitlos's own file. `test_sv.c` checks the
watch's 40 s on an ML2, and that an ML1 sees no frame.
