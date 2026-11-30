/*
 * machboot
 * Copyright (c) 2026 Lone Dynamics Corporation. All rights reserved.
 *
 * fw/xc7c.c on the PC: compress a bitstream as the firmware does while
 * installing it, fed in pieces of an awkward size, and write the result.
 * tests/run_host.py compares it with tools/xc7compress.py --bin.
 *
 *   test_xc7c IN.bit OUT.bin [PIECE]
 *
 * Exits 1 if the scan's predicted size differs from what the emit pass
 * produced, or a second emit pass produces different bytes.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "xc7c.h"

static uint8_t *out;
static uint32_t out_n, out_cap;

static void sink(void *ctx, const uint8_t *p, uint32_t n)
{
	(void)ctx;
	if (out_n + n > out_cap) {
		out_cap = (out_n + n) * 2;
		out = realloc(out, out_cap);
	}
	memcpy(out + out_n, p, n);
	out_n += n;
}

static int run(xc7c_t *c, int pass, const uint8_t *b, long n, long piece)
{
	xc7c_begin(c, pass, sink, 0);
	for (long i = 0; i < n; i += piece)
		if (xc7c_feed(c, b + i, (uint32_t)(n - i < piece ? n - i : piece)))
			return -1;
	return xc7c_end(c);
}

int main(int argc, char **argv)
{
	if (argc < 3) {
		fprintf(stderr, "usage: test_xc7c IN.bit OUT.bin [PIECE]\n");
		return 2;
	}
	long piece = argc > 3 ? atol(argv[3]) : 1000;
	FILE *f = fopen(argv[1], "rb");
	if (!f) { perror(argv[1]); return 2; }
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	rewind(f);
	uint8_t *b = malloc((size_t)n);
	if (fread(b, 1, (size_t)n, f) != (size_t)n) { perror(argv[1]); return 2; }
	fclose(f);

	static xc7c_t c;
	if (run(&c, XC7C_SCAN, b, n, piece)) {
		printf("test_xc7c: not a bitstream\n");
		return 1;
	}
	out_n = 0;
	if (run(&c, XC7C_EMIT, b, n, piece)) {
		printf("test_xc7c: emit failed\n");
		return 1;
	}
	uint8_t *first = malloc(out_n);
	uint32_t first_n = out_n;
	memcpy(first, out, out_n);
	out_n = 0;
	run(&c, XC7C_EMIT, b, n, piece * 3 + 1);
	int ok = out_n == first_n && !memcmp(out, first, out_n) && c.out_len == out_n;
	printf("test_xc7c: %s, %u runs, %u frames, %ld -> %u bytes (predicted %u)%s\n",
	       c.compress ? "compressed" : "copied", c.nruns, c.frames_written, n, out_n, c.out_len,
	       ok ? "" : ": MISMATCH");
	f = fopen(argv[2], "wb");
	fwrite(out, 1, out_n, f);
	fclose(f);
	return ok ? 0 : 1;
}
