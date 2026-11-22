/*
 * machboot supervisor
 * Copyright (c) 2026 Lone Dynamics Corporation. All rights reserved.
 *
 * Zeitlos's network on the PC's USB, end to end on a PC: the RP2040's
 * msc.c, znet.c and xlink.c; between them and Zeitlos, rtl/xlink.v's
 * state at the byte level (as tests/xlink_model.h); behind it Zeitlos's
 * side (tests/zeitlos_side.h, or Zeitlos's own xlink_eth.c with
 * -DZEITLOS_XLINK_ETH); in front, a model of TinyUSB's network class.
 */

#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "xlink.h"
#include "xlink_io.h"
#include "msc.h"
#include "znet.h"

static uint32_t now_ms;
static int fails, checks;
#define CHECK(c, m) do { checks++; if (!(c)) { fails++; printf("FAIL %s (line %d)\n", m, __LINE__); } else printf("ok   %s\n", m); } while (0)

uint32_t xio_ms(void) { return now_ms; }
uint32_t ms_now(void) { return now_ms; }

/* -- rtl/xlink.v's registers ------------------------------------------------ */

static int gateware = 1;		/* 0: an image without the link */
static int zeitlos_up = 1;		/* 0: the gateware, nothing behind it yet */
static uint8_t rxbuf[2048], txbuf[2048];
static int rx_full, rx_len, rx_seq, tx_armed, tx_len, flags;

uint32_t xl_rd(uint32_t off)
{
	if (off >= 0x1000 && off < 0x1800) {
		uint32_t o = off - 0x1000;
		return rxbuf[o] | rxbuf[o + 1] << 8 | rxbuf[o + 2] << 16 | (uint32_t)rxbuf[o + 3] << 24;
	}
	switch (off) {
	case 0x0: return 0x4B4E4C58u;
	case 0x4: return (uint32_t)(rx_len & 0x7ff) << 16 | (uint32_t)(rx_seq & 0xff) << 8 | (uint32_t)rx_full;
	case 0x8: return (uint32_t)tx_armed;
	case 0xC: return (uint32_t)flags;
	}
	return 0;
}

void xl_wr(uint32_t off, uint32_t v)
{
	if (off >= 0x1800 && off < 0x2000) {
		uint32_t o = off - 0x1800;
		for (int k = 0; k < 4; k++) txbuf[o + k] = (uint8_t)(v >> (8 * k));
		return;
	}
	if (off == 0x4 && (v & 1)) rx_full = 0;
	if (off == 0x8) { tx_armed = (v >> 31) & 1; tx_len = v & 0x7ff; }
	if (off == 0xC) flags = v & 0xff;
}

/* -- Zeitlos ------------------------------------------------------------------ */

#ifdef ZEITLOS_XLINK_ETH
#define XLINK_ETH_HOST
#define flags xe_flags			/* (its own names, beside the model's) */
#define reply xe_reply
#include ZEITLOS_XLINK_ETH
#undef flags
#undef reply
#undef R_MAGIC
#undef R_RX
#undef R_TX
#undef R_FLAGS
#undef R_FRAMES
#undef B_RX
#undef B_TX
#undef MAGIC
#undef XLINK_TXQ
#define XLCARD_HOST
#define reply xc_reply
#include ZEITLOS_XLCARD
#undef reply
#else
#include "zeitlos_side.h"
#endif

/* the card share serves, and whose turn the link is */
static uint8_t disk[2048][512];
static int card_mode, ejected;
int usbd_card_read(uint32_t lba, uint8_t *buf, uint32_t n) { memcpy(buf, disk[lba], n * 512); return 0; }
int usbd_card_write(uint32_t lba, const uint8_t *buf, uint32_t n) { memcpy(disk[lba], buf, n * 512); return 0; }

static uint8_t netx_in[64][1514];
static uint16_t netx_in_n[64];
static int netx_got, zeitlos_ops[256];

static void zeitlos(void)
{
	uint8_t f[1600];
	if (!gateware || !zeitlos_up)
		return;
	if (rx_full)
		zeitlos_ops[rxbuf[0]]++;
	if (card_mode) {
		if (xlc_serve() & 2)
			ejected = 1;
		return;
	}
	uint16_t n = xlink_eth_recv(f, sizeof(f));
	if (n) {
		int i = netx_got++ % 64;
		memcpy(netx_in[i], f, n);
		netx_in_n[i] = n;
	}
}

/* -- the wire (as tests/xlink_model.h) ---------------------------------------- */

static int attached, nbyte, cmd, take, give, sent, frames_total;

void xio_attach(int on) { attached = on; }
void xio_idle(void) { now_ms++; zeitlos(); }

void xio_select(int on)
{
	if (!attached) { printf("FAIL a frame on released pins\n"); fails++; }
	if (on) {
		frames_total++;
		nbyte = 0; cmd = 0; take = !rx_full; give = tx_armed; sent = 0;
		return;
	}
	if (!gateware)
		return;
	if (cmd == XL_C_SEND && take && nbyte > 1) {
		rx_full = 1; rx_len = (nbyte - 1) & 0x7ff; rx_seq++;
	}
	if (cmd == XL_C_RECV && give && sent >= (tx_len ? tx_len : 2048))
		tx_armed = 0;
}

static uint8_t byte_out(int i)
{
	if (i == 0) return XL_SYNC;
	if (cmd == XL_C_STATUS) {
		switch (i) {
		case 1: return (uint8_t)flags;
		case 2: return (uint8_t)(tx_armed << 1 | rx_full);
		case 3: return (uint8_t)tx_len;
		case 4: return (uint8_t)(tx_len >> 8 & 7);
		case 5: return (uint8_t)rx_seq;
		}
		return 0;
	}
	if (cmd == XL_C_RECV) return txbuf[(i - 1) & 2047];
	return 0;
}

void xio_xfer(const uint8_t *out, uint8_t *in, int n)
{
	for (int k = 0; k < n; k++) {
		uint8_t o = out ? out[k] : 0;
		if (nbyte == 0) cmd = o;
		uint8_t r = gateware ? byte_out(nbyte) : 0xFF;
		if (gateware && cmd == XL_C_SEND && nbyte >= 1 && take && nbyte <= 2048) rxbuf[nbyte - 1] = o;
		if (cmd == XL_C_RECV && nbyte >= 1) sent++;
		if (in) in[k] = r;
		nbyte++;
	}
}

/* -- TinyUSB's network class, the PC behind it ------------------------------- */

static int usb_link, usb_busy, renewed;
static uint8_t pc_in[64][1514];
static uint16_t pc_in_n[64];
static int pc_got;
int zn_usb_can_xmit(uint16_t n) { (void)n; return !usb_busy; }
void zn_usb_xmit(const uint8_t *f, uint16_t n) { int i = pc_got++ % 64; memcpy(pc_in[i], f, n); pc_in_n[i] = n; }
void zn_usb_renew(void) { renewed++; }
void zn_usb_link(int up) { usb_link = up; }

/* what msc.c needs of cache.c and the hooks: nothing here */

static void run(uint32_t ms)
{
	uint32_t end = now_ms + ms;
	while (now_ms < end) {
		now_ms++;
		zeitlos();
		msc_set_pc(1);
		msc_tick();
	}
}

static void frame(uint8_t *f, int n, int seed)
{
	for (int i = 0; i < n; i++) f[i] = (uint8_t)(seed * 31 + i * 7);
}

int main(void)
{
	uint8_t f[1514];
	int i, ok, f0;
	uint8_t mac[6] = { 2, 0, 0, 0, 0, 1 };

	/* 1. Zeitlos's gateware, but netx not up yet: the watch finds the link,
	   nobody says HELLO, and after a while the RP2040 lets go */
	zeitlos_up = 0;
	msc_link_watch();
	run(3000);
	CHECK(msc_link_state() == 2 && !znet_active(), "the link answers STATUS; no HELLO yet: not Zeitlos's network yet");
	run(60000);
	CHECK(msc_link_state() == 0, "HELLO unanswered for 45 s: the RP2040 lets go of the link");
	f0 = frames_total;
	run(10000);
	CHECK(frames_total == f0, "  and leaves it alone");

	/* 2. a fresh start; netx comes up after 5 s */
	rx_full = 0; tx_armed = 0; flags = 0;
	msc_link_watch();
	run(5000);
	zeitlos_up = 1;
	xlink_eth_init(mac);
	run(3000);
	CHECK(znet_active() && usb_link, "netx answers HELLO with 0x5A: the PC's USB network is up");
	CHECK(zeitlos_ops[5] == 0 && zeitlos_ops[7] == 0, "  Zeitlos's FLAGS are not taken for machboot's (no START, no GET)");
	uint8_t key, asc, ascq;
	CHECK(msc_ready(&key, &asc, &ascq) == 0 && asc == 0x3A, "  the card reader shows no medium");

	/* 3. the PC's frames to netx */
	ok = 1;
	for (i = 0; i < 20; i++) {
		int n = 60 + i * 70;
		frame(f, n, i);
		int got0 = netx_got;
		if (!znet_from_pc(f, (uint16_t)n)) { ok = 0; break; }
		run(5);
		if (netx_got != got0 + 1 || netx_in_n[got0 % 64] != n || memcmp(netx_in[got0 % 64], f, (size_t)n)) ok = 0;
	}
	CHECK(ok, "20 frames from the PC (60-1390 bytes): netx gets each, whole");
	CHECK(renewed >= 20, "  TinyUSB asked for the next each time");
	frame(f, 1514, 99);
	znet_from_pc(f, 1514);
	CHECK(!znet_from_pc(f, 1514), "  a second frame while one waits: not now");
	run(5);
	CHECK(netx_in_n[(netx_got - 1) % 64] == 1514, "  a full-size frame");

	/* 4. netx's frames to the PC */
	ok = 1;
	for (i = 0; i < 20; i++) {
		int n = 60 + i * 70, got0 = pc_got;
		frame(f, n, 50 + i);
		xlink_eth_send(f, (uint16_t)n);
		run(5);
		if (pc_got != got0 + 1 || pc_in_n[got0 % 64] != n || memcmp(pc_in[got0 % 64], f, (size_t)n)) ok = 0;
	}
	CHECK(ok, "20 frames from netx: the PC gets each, whole");

	/* 5. the PC's USB busy: frames wait in Zeitlos (4), then come in order */
	usb_busy = 1;
	f0 = pc_got;
	for (i = 0; i < 4; i++) { frame(f, 100, 200 + i); CHECK(xlink_eth_send(f, 100), "queued in Zeitlos while USB is busy"); }
	run(50);
	CHECK(pc_got == f0 && (flags & 2), "  none taken; FLAGS say they wait");
	usb_busy = 0;
	run(20);
	ok = pc_got == f0 + 4;
	for (i = 0; i < 4 && ok; i++) { frame(f, 100, 200 + i); ok = !memcmp(pc_in[(f0 + i) % 64], f, 100); }
	CHECK(ok, "  USB free: all four, in order");

	/* 6. both ways at once */
	int a0 = netx_got, b0 = pc_got;
	for (i = 0; i < 200; i++) {
		frame(f, 600, i);
		while (!znet_from_pc(f, 600)) run(1);
		while (!xlink_eth_send(f, 600)) run(1);
		run(1);
	}
	run(50);
	CHECK(netx_got - a0 == 200 && pc_got - b0 == 200, "200 frames each way at once: none lost");

	/* 7. share: netx steps aside, the card is the PC's (xlcard.c) */
	for (i = 0; i < 2048; i++) memset(disk[i], (uint8_t)(i * 13 + 1), 512);
	xlink_eth_pause(1);
	card_mode = 1;
	xlc_begin(2048, 1);
	run(50);
	CHECK(msc_ready(&key, &asc, &ascq) == 0 && key == 0x06, "share: the PC is told the medium changed");
	CHECK(msc_ready(&key, &asc, &ascq) == 1 && msc_sectors() == 2048, "  then the card is there, 2048 sectors (1 MB)");
	static uint8_t cb[8 * 512];
	CHECK(msc_read(100, cb, 5) == 0 && !memcmp(cb, disk[100], 5 * 512), "  the PC reads 5 sectors (two requests), each right");
	for (i = 0; i < 4 * 512; i++) cb[i] = (uint8_t)(i ^ 0xA5);
	CHECK(msc_write(300, cb, 4) == 0 && !memcmp(disk[300], cb, 4 * 512), "  and writes 4: on the card");
	CHECK(msc_read(2047, cb, 1) == 0 && cb[0] == (uint8_t)(2047 * 13 + 1), "  the last sector");
	frame(f, 60, 7);
	f0 = netx_got;
	znet_from_pc(f, 60);
	run(20);
	CHECK(netx_got == f0, "  a frame from the PC meanwhile: dropped (netx has stepped aside)");
	msc_eject();
	run(5);
	CHECK(ejected, "  the PC ejects: share hears EJECT");
	xlc_end();
	card_mode = 0;
	xlink_eth_pause(0);
	run(50);
	CHECK(msc_ready(&key, &asc, &ascq) == 0 && asc == 0x3A, "  given back: no medium again");
	frame(f, 60, 8);
	f0 = netx_got;
	znet_from_pc(f, 60);
	run(10);
	CHECK(netx_got == f0 + 1, "  and netx's network is back");

	/* 8. the system goes (a reset): the PC's network goes down */
	gateware = 0;
	run(100);
	CHECK(!znet_active() && !usb_link && msc_link_state() == 0, "the link gone: the PC's cable is out");

	printf("%s znet: %d checks, %d failed\n", fails ? "FAIL" : "ok  ", checks, fails);
	return fails != 0;
}
