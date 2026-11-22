/*
 * machboot supervisor
 * Copyright (c) 2026 Lone Dynamics Corporation. All rights reserved.
 *
 * Zeitlos's side of its network on the link, for test_znet.c, to the
 * protocol of docs/zeitlos-net.md: what Zeitlos's netx does
 * (sw/apps/net/xlink_eth.c there). test_znet.c can be built against that
 * file itself instead: -DZEITLOS_XLINK_ETH='"path/to/xlink_eth.c"'.
 */

#define XLINK_TXQ 4
static struct { uint16_t len; uint8_t f[1536]; } zq[XLINK_TXQ];
static int zq_h, zq_n, z_hello;
static uint8_t z_pc, z_flags;

static void z_flags_set(void)
{
	z_flags = (uint8_t)((xl_rd(0xC) & 0xF0) | (z_hello ? (0x04 | (zq_n ? 0x02 : 0)) : 0));
	xl_wr(0xC, z_flags);
}

static void z_reply(uint8_t op, uint8_t tag, uint8_t st, const uint8_t *d, uint32_t n)
{
	uint8_t h[4] = { (uint8_t)(op | 0x80), tag, st, 0 };
	uint32_t i, w;
	for (i = 0; i < 4 + n; i += 4) {
		w = 0;
		for (uint32_t k = 0; k < 4; k++) {
			uint32_t j = i + k;
			uint8_t b = j < 4 ? h[j] : (j < 4 + n ? d[j - 4] : 0);
			w |= (uint32_t)b << (8 * k);
		}
		xl_wr(0x1800 + i, w);
	}
	xl_wr(0x8, 0x80000000u | (4 + n));
}

int xlink_eth_init(const uint8_t mac[6]) { (void)mac; zq_h = zq_n = 0; z_hello = 0; z_flags_set(); return 1; }

uint16_t xlink_eth_recv(uint8_t *buf, uint16_t maxlen)
{
	for (;;) {
		uint32_t rx = xl_rd(0x4), len, i;
		uint8_t h[4];
		if (!(rx & 1)) return 0;
		len = (rx >> 16) & 0x7FF;
		for (i = 0; i < 4; i++) h[i] = (uint8_t)(xl_rd(0x1000) >> (8 * i));
		z_pc = h[2];
		if (h[0] == 1) {
			static const uint8_t d[8] = { 0, 0x5A, 1, 0, 0, 0, 0, 0 };
			z_reply(1, h[1], 0, d, 8);
			z_hello = 1;
			z_flags_set();
		} else if (h[0] == 12 && len >= 18 && len - 4 <= maxlen) {
			for (i = 0; i < len - 4; i++) buf[i] = (uint8_t)(xl_rd(0x1000 + ((4 + i) & ~3u)) >> (8 * ((4 + i) & 3)));
			z_reply(12, h[1], 0, 0, 0);
			xl_wr(0x4, 1);
			return (uint16_t)(len - 4);
		} else if (h[0] == 13) {
			if (zq_n) {
				z_reply(13, h[1], 0, zq[zq_h].f, zq[zq_h].len);
				zq_h = (zq_h + 1) % XLINK_TXQ;
				zq_n--;
			} else {
				z_reply(13, h[1], 6, 0, 0);
			}
			z_flags_set();
		} else {
			z_reply(h[0], h[1], 3, 0, 0);
		}
		xl_wr(0x4, 1);
	}
}

static int z_paused;
void xlink_eth_pause(int on) { z_paused = on; if (on) zq_n = 0; else z_flags_set(); }

int xlink_eth_send(const uint8_t *buf, uint16_t len)
{
	if (z_paused || !(z_pc & 2)) return 1;
	if (zq_n == XLINK_TXQ) return 0;
	int i = (zq_h + zq_n) % XLINK_TXQ;
	memcpy(zq[i].f, buf, len);
	zq[i].len = len;
	zq_n++;
	z_flags_set();
	return 1;
}

/* Zeitlos's share serving its card (sw/apps/share/xlcard.c there): HELLO
   with shared + sectors, READ, WRITE, EJECT; the network BUSY/NONE */
int usbd_card_read(uint32_t lba, uint8_t *buf, uint32_t n);
int usbd_card_write(uint32_t lba, const uint8_t *buf, uint32_t n);
static uint32_t c_sectors;
static int c_shared, c_net, c_pc;
static uint32_t c_buf[3 * 128];
static void c_gen(void) { uint32_t g = ((xl_rd(0xC) >> 4) + 1) & 15; xl_wr(0xC, g << 4 | (c_shared ? 1u : 0u) | 4u); }
void xlc_begin(uint32_t sectors, int net) { c_sectors = sectors; c_net = net; c_shared = 1; c_gen(); }
void xlc_end(void) { c_shared = 0; c_gen(); }
int xlc_pc(void) { return c_pc; }
static void c_reply(uint32_t op, uint32_t tag, uint32_t st, uint32_t n, uint32_t len)
{
	xl_wr(0x1800, (op | 0x80u) | tag << 8 | st << 16 | n << 24);
	xl_wr(0x8, 0x80000000u | len);
}
int xlc_serve(void)
{
	int r = 0;
	for (;;) {
		uint32_t rx = xl_rd(0x4), len, h, op, tag, lba = 0, cnt = 0, i;
		if (!(rx & 1)) return r;
		len = (rx >> 16) & 0x7FF;
		h = xl_rd(0x1000); op = h & 0xFF; tag = (h >> 8) & 0xFF; c_pc = (h >> 16) & 1;
		if (len >= 12) { lba = xl_rd(0x1004); cnt = xl_rd(0x1008) & 0xFF; }
		r |= 1;
		if (op == 1) {
			xl_wr(0x1804, (c_shared ? 1u : 0u) | 0x5Au << 8 | (c_net ? 1u : 0u) << 16);
			xl_wr(0x1808, c_shared ? c_sectors : 0);
			c_reply(op, tag, 0, 0, 12);
		} else if ((op == 2 || op == 3) && (len < 12 || cnt < 1 || cnt > 3)) {
			c_reply(op, tag, 3, 0, 4);
		} else if ((op == 2 || op == 3) && (!c_shared || lba + cnt > c_sectors)) {
			c_reply(op, tag, c_shared ? 2 : 1, 0, 4);
		} else if (op == 2) {
			usbd_card_read(lba, (uint8_t *)c_buf, cnt);
			for (i = 0; i < cnt * 128; i++) xl_wr(0x1804 + i * 4, c_buf[i]);
			c_reply(op, tag, 0, cnt, 4 + cnt * 512);
		} else if (op == 3) {
			for (i = 0; i < cnt * 128; i++) c_buf[i] = xl_rd(0x100C + i * 4);
			usbd_card_write(lba, (const uint8_t *)c_buf, cnt);
			c_reply(op, tag, 0, cnt, 4);
		} else if (op == 4) {
			c_reply(op, tag, 0, 0, 4); r |= 2;
		} else if (op == 12) c_reply(op, tag, 5, 0, 4);
		else if (op == 13) c_reply(op, tag, 6, 0, 4);
		else c_reply(op, tag, 3, 0, 4);
		xl_wr(0x4, 1);
	}
}
