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
	z_flags = (uint8_t)(z_hello ? (0x04 | (zq_n ? 0x02 : 0)) : 0);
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

int xlink_eth_send(const uint8_t *buf, uint16_t len)
{
	if (!(z_pc & 2)) return 1;
	if (zq_n == XLINK_TXQ) return 0;
	int i = (zq_h + zq_n) % XLINK_TXQ;
	memcpy(zq[i].f, buf, len);
	zq[i].len = len;
	zq_n++;
	z_flags_set();
	return 1;
}
