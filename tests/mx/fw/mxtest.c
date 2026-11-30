/*
 * machboot
 * Copyright (c) 2026 Lone Dynamics Corporation. All rights reserved.
 *
 * The MX test bitstream's firmware (tests/mx/mxtest.v, docs/mx-tests.md).
 *
 * On the console (the carrier's USB serial port, 1000000 8N1):
 *
 *   mxtest 2 (fill): IDCODE 0362d093  BOOTSTS 00000001  WBSTAR 000c0000
 *   fill: 65536 bytes, crc32 5a1f03c2, expected 5a1f03c2: PASS
 *
 * then "up N s" every 10 s. The LED blinks the ID, then pauses.
 *
 * Keys:
 *   s        status again (the configuration registers, the fill check)
 *   g        restart from flash address 0x000000 (machboot, the golden image)
 *   j        restart from the jump address (default 0x0c0000, the slot)
 *   aXXXXXX  set the jump address (6 hex digits)
 *   r        the raw words of the last configuration register read
 *   h        this list
 */

#include <stdint.h>

#define IO(n)		(*(volatile uint32_t *)(0x10000000u + 4u * (n)))
#define IO_UART		IO(0)
#define IO_MS		IO(1)
#define IO_LED		IO(2)
#define IO_ICAP_W	IO(3)
#define IO_ICAP_R	IO(4)
#define IO_CAP(i)	IO(5 + (i))
#define IO_INFO		IO(13)
#define IO_UART_ST	IO(15)	/* {tx_busy, rx_valid}: takes nothing */
#define FILL_MEM	((volatile uint32_t *)0x20000000u)
#define FILL_WORDS	16384

#ifndef FILL_CRC
#define FILL_CRC 0
#endif

/* configuration registers (UG470, table 5-23) */
#define REG_STAT	0x07
#define REG_IDCODE	0x0C
#define REG_WBSTAR	0x10
#define REG_BOOTSTS	0x16

static uint32_t jump_addr = 0x0C0000;
static uint32_t raw[8];
static int lat = -1;		/* which captured word is the register (found from IDCODE) */

static void putc_(char c)
{
	while (IO_UART_ST & 0x200)
		;
	IO_UART = (uint8_t)c;
}

static void puts_(const char *s)
{
	while (*s) {
		if (*s == '\n')
			putc_('\r');
		putc_(*s++);
	}
}

static void hex(uint32_t v, int digits)
{
	while (digits--)
		putc_("0123456789abcdef"[(v >> (4 * digits)) & 15]);
}

static void dec(uint32_t v)
{
	char b[12];
	int i = 0;
	do {
		b[i++] = (char)('0' + v % 10);
		v /= 10;
	} while (v);
	while (i)
		putc_(b[--i]);
}

static int getc_(void)
{
	uint32_t u;
	if (!(IO_UART_ST & 0x100))
		return -1;
	u = IO_UART;
	return (int)(u & 0xff);
}

static void icap(uint32_t w)
{
	IO_ICAP_W = w;
}

static void sync_(void)
{
	icap(0xFFFFFFFF);		/* dummy */
	icap(0xAA995566);		/* sync */
	icap(0x20000000);		/* NOOP */
	icap(0x20000000);
}

static void desync(void)
{
	icap(0x30008001);		/* write CMD */
	icap(0x0000000D);		/* DESYNC */
	icap(0x20000000);
	icap(0x20000000);
}

/* a type 1 read of one configuration register: the 8 words that came
   back are kept (r shows them); which one is the register is learnt from
   IDCODE, whose value is known */
static uint32_t cfg_read(int reg)
{
	int i;
	sync_();
	icap(0x28000000u | ((uint32_t)reg << 13) | 1u);	/* type 1, read, 1 word */
	icap(0x20000000);
	icap(0x20000000);
	IO_ICAP_R = 1;
	while (IO_ICAP_R & 1)
		;
	for (i = 0; i < 8; i++)
		raw[i] = IO_CAP(i);
	desync();
	if (reg == REG_IDCODE && lat < 0) {
		for (i = 0; i < 8; i++)
			if ((raw[i] & 0x0FFFFFFFu) == 0x0362D093u) {
				lat = i;
				break;
			}
	}
	return lat >= 0 ? raw[lat] : 0;
}

/* WBSTAR, then IPROG: the FPGA reconfigures from addr in its flash
   (UG470, "IPROG Using ICAPE2"). Does not return. */
static void jump(uint32_t addr)
{
	puts_("restarting from ");
	hex(addr, 6);
	puts_("\n");
	while (IO_UART_ST & 0x200)
		;
	sync_();
	icap(0x30020001);		/* write WBSTAR */
	icap(addr);
	icap(0x30008001);		/* write CMD */
	icap(0x0000000F);		/* IPROG */
	icap(0x20000000);
	for (;;)
		;
}

static uint32_t crc_table[256];

/* CRC-32 (zlib's), a byte at a time from a table */
static uint32_t crc32(const volatile uint32_t *p, int words)
{
	uint32_t c = 0xFFFFFFFFu;
	int i, k;
	if (!crc_table[1]) {
		for (i = 0; i < 256; i++) {
			uint32_t t = (uint32_t)i;
			for (k = 0; k < 8; k++)
				t = (t >> 1) ^ ((t & 1u) ? 0xEDB88320u : 0u);
			crc_table[i] = t;
		}
	}
	for (i = 0; i < words; i++) {
		uint32_t w = p[i];
		for (k = 0; k < 4; k++) {
			c = (c >> 8) ^ crc_table[(c ^ w) & 0xFF];
			w >>= 8;
		}
	}
	return ~c;
}

static void status(void)
{
	uint32_t info = IO_INFO;
	uint32_t id = cfg_read(REG_IDCODE);
	puts_("mxtest ");
	dec(info & 0xFFFF);
	puts_((info >> 31) ? " (fill): " : ": ");
	puts_("IDCODE ");
	hex(id, 8);
	puts_("  STAT ");
	hex(cfg_read(REG_STAT), 8);
	puts_("  BOOTSTS ");
	hex(cfg_read(REG_BOOTSTS), 8);
	puts_("  WBSTAR ");
	hex(cfg_read(REG_WBSTAR), 8);
	if (lat < 0)
		puts_("  (configuration reads not understood: r shows the raw words)");
	puts_("\n");
	if (info >> 31) {
		uint32_t c = crc32(FILL_MEM, FILL_WORDS);
		puts_("fill: 65536 bytes, crc32 ");
		hex(c, 8);
		puts_(", expected ");
		hex(FILL_CRC, 8);
		puts_(c == FILL_CRC ? ": PASS\n" : ": FAIL\n");
	}
}

static void help(void)
{
	puts_("keys: s status, g restart from 000000, j restart from the jump address (");
	hex(jump_addr, 6);
	puts_("),\n      aXXXXXX set it, r raw configuration words, h this\n");
}

int main(void)
{
	uint32_t id, next_up = 10000, blink_t = 0;
	int blink_n = 0, entering = -1;
	uint32_t entry = 0;

	/* the configuration port answers only some time after start-up (on
	   the bench the first read after a JTAG load was all zeros, a later
	   one right): try for up to 2 s before the first status line */
	while (lat < 0 && IO_MS < 2000) {
		uint32_t t = IO_MS;
		cfg_read(REG_IDCODE);
		while (lat < 0 && IO_MS - t < 10)
			;
	}

	puts_("\n");
	status();
	help();
	id = IO_INFO & 0xFFFF;

	for (;;) {
		uint32_t now = IO_MS;
		int c;

		/* the LED: the ID in blinks, then a pause */
		if (now - blink_t >= 250) {
			blink_t = now;
			if (blink_n < (int)(2 * id)) {
				IO_LED = (blink_n & 1) ? 0 : 1;
				blink_n++;
			} else {
				IO_LED = 0;
				if (++blink_n >= (int)(2 * id) + 6)
					blink_n = 0;
			}
		}

		if (now >= next_up) {
			next_up += 10000;
			puts_("mxtest ");
			dec(id);
			puts_(": up ");
			dec(now / 1000);
			puts_(" s\n");
		}

		c = getc_();
		if (c < 0)
			continue;
		if (entering >= 0) {
			int v = (c >= '0' && c <= '9') ? c - '0' : (c >= 'a' && c <= 'f') ? c - 'a' + 10 :
				(c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1;
			if (v < 0) {
				puts_("\nnot a hex digit: the jump address is unchanged\n");
				entering = -1;
				continue;
			}
			putc_((char)c);
			entry = (entry << 4) | (uint32_t)v;
			if (++entering == 6) {
				jump_addr = entry;
				puts_("\njump address ");
				hex(jump_addr, 6);
				puts_("\n");
				entering = -1;
			}
			continue;
		}
		switch (c) {
		case 's': status(); break;
		case 'g': jump(0); break;
		case 'j': jump(jump_addr); break;
		case 'a': puts_("jump address: "); entering = 0; entry = 0; break;
		case 'r': {
			int i;
			puts_("last read, raw:");
			for (i = 0; i < 8; i++) {
				putc_(' ');
				hex(raw[i], 8);
			}
			puts_(lat >= 0 ? "  (IDCODE was word " : "\n");
			if (lat >= 0) {
				dec((uint32_t)lat);
				puts_(")\n");
			}
			break;
		}
		case 'h': case '?': help(); break;
		case '\r': case '\n': break;
		default: puts_("? (h for help)\n"); break;
		}
	}
}
