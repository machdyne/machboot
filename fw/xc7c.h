/*
 * machboot
 * Copyright (c) 2026 Lone Dynamics Corporation. All rights reserved.
 *
 * Compressing an Artix-7 bitstream while it is copied (the MX modules):
 * tools/xc7compress.py's algorithm, streaming, in two passes over the
 * same bytes. fw/xc7c.c has the details.
 */

#ifndef MB_XC7C_H
#define MB_XC7C_H

#include <stdint.h>

enum {
	XC7C_SCAN = 0,		/* the first pass: which frames are empty */
	XC7C_EMIT,		/* any later pass: the output, to the sink */
};

enum {
	XC7C_OK = 0,
	XC7C_NOT_BIT = -1,	/* no .bit header and no configuration data */
	XC7C_TRUNCATED = -2,	/* the file ended inside the frames */
};

typedef void (*xc7c_sink_t)(void *ctx, const uint8_t *p, uint32_t n);

typedef struct {
	/* set by the scan, kept for the passes after it */
	int compress;		/* 1: frames in runs; 0: copied as they are */
	uint32_t out_len;	/* bytes the emit passes produce */
	uint32_t frames_written;	/* non-empty frames (and the single gaps merged into runs) */
	uint32_t nruns;
	uint8_t used[(5420 + 7) / 8];	/* stream frame has content */

	/* per pass */
	int pass;
	xc7c_sink_t sink;
	void *ctx;
	uint32_t in_off;	/* bytes of the file seen */
	uint32_t data_at;	/* where the configuration data starts in the file */
	uint32_t data_len;	/* its length ('e' field), or ~0 */
	int state;
	uint32_t word;
	int wbytes;
	uint32_t rem;		/* payload words of the current packet still to copy */
	uint32_t hold[16];	/* FAR, its value, ..., FDRI type 1: held until known */
	int nhold;
	uint32_t j, k;		/* frame, word within it */
	uint32_t run_start;	/* the run being written or next (from the bitmap) */
	uint32_t run_len;	/* 0: no more runs */
	uint8_t obuf[64];
	int on;
} xc7c_t;

/* data_at: the offset of the configuration data, from the start of the
   file (xc7c_header); data_len its length. */
int xc7c_header(const uint8_t *p, uint32_t n, uint32_t *data_at, uint32_t *data_len);

void xc7c_begin(xc7c_t *c, int pass, xc7c_sink_t sink, void *ctx);
int xc7c_feed(xc7c_t *c, const uint8_t *p, uint32_t n);
int xc7c_end(xc7c_t *c);

#endif
