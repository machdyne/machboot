/*
 * machboot
 * Copyright (c) 2026 Lone Dynamics Corporation. All rights reserved.
 *
 * Compressing an Artix-7 bitstream while it is copied into the system
 * slot (the MX modules, docs/mx.md): tools/xc7compress.py's algorithm,
 * fed the file a piece at a time.
 *
 * openXC7 writes every configuration frame of the device in one FDRI
 * write from frame address 0: an XC7A35T bitstream is always 2.09 MB.
 * Configuration starts from cleared configuration memory (power-on,
 * PROGRAM_B, JPROGRAM, IPROG), so an empty frame need not be written.
 * The output writes the others in runs. Each run begins as the input's
 * one write does -- FAR, the commands that followed it there (CMD WCFG,
 * NOOP), FDRI -- then its frames and one pad frame. A single empty frame
 * between two that are not costs less written (101 words) than a new
 * run (about 106), so it joins the run. Everything before and after the
 * frames is copied as it is.
 *
 * Two passes over the same bytes:
 *
 *   XC7C_SCAN  finds the frames with content and plans the runs. It
 *              also decides whether the file can be compressed: one
 *              FDRI write from FAR 0 of exactly this device's frames,
 *              and no CRC check after it (dropping frames would change
 *              the CRC the FPGA computes). Anything else -- a bitstream
 *              that is already compressed (by the tool, or Vivado's
 *              MFWR) -- is copied unchanged.
 *   XC7C_EMIT  produces the output, to the sink, as often as needed
 *              (compare with the slot, then write it).
 *
 * The output is the configuration data alone (no .bit header), as
 * tools/xc7compress.py --bin writes it. tests: fw/host/test_xc7c.c
 * against the tool's output.
 */

#include "xc7c.h"
#include "xc7_a35t.h"

#define WPF		101u		/* words per frame */
#define SYNC		0xAA995566u
#define T1_FAR_W1	0x30002001u	/* type 1, write FAR, 1 word */
#define T1_FDRI_W0	0x30004000u	/* type 1, write FDRI, 0 words */
#define T1_CRC_W1	0x30000001u	/* type 1, write CRC, 1 word */

enum { W_PRE, W_CMD, W_FARVAL, W_HOLD, W_T2, W_FRAMES, W_POST };

static uint32_t be32(const uint8_t *p)
{
	return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static uint32_t be16(const uint8_t *p)
{
	return (uint32_t)p[0] << 8 | p[1];
}

int xc7c_header(const uint8_t *p, uint32_t n, uint32_t *data_at, uint32_t *data_len)
{
	if (n >= 4 && p[0] == 0xFF) {		/* configuration data alone */
		*data_at = 0;
		*data_len = ~0u;
		return 0;
	}
	if (n < 16 || p[0] != 0x00 || p[1] != 0x09)
		return -1;
	uint32_t off = 2 + be16(p);		/* the 9-byte field */
	off += 2;				/* 0x0001 */
	while (off + 3 < n) {
		uint8_t key = p[off++];
		if (key == 'e') {
			if (off + 4 > n)
				return -1;
			*data_len = be32(p + off);
			*data_at = off + 4;
			return 0;
		}
		if (key < 'a' || key > 'd')
			return -1;
		off += 2 + be16(p + off);
	}
	return -1;
}

/* the frames of each group in the stream, and where it starts */
static uint32_t grp_n(int g)
{
	uint32_t n = 0, c0 = 0;
	for (int i = 0; i < g; i++)
		c0 += xc7_grp_cols[i];
	for (int c = 0; c < xc7_grp_cols[g]; c++)
		n += xc7_col_frames[c0 + c];
	return n;
}

/* stream frame j: its frame address, or ~0 for a row's pad frames */
static uint32_t frame_addr(uint32_t j)
{
	uint32_t first = 0, c0 = 0;
	for (int g = 0; g < XC7_GROUPS; g++) {
		uint32_t n = grp_n(g);
		if (j < first + n) {
			uint32_t o = j - first;
			for (uint32_t c = 0; c < xc7_grp_cols[g]; c++) {
				uint32_t k = xc7_col_frames[c0 + c];
				if (o < k)
					return xc7_grp_far[g] | (c << 7) | o;
				o -= k;
			}
		}
		if (j < first + n + 2)
			return ~0u;
		first += n + 2;
		c0 += xc7_grp_cols[g];
	}
	return ~0u;
}

static int used(const xc7c_t *c, uint32_t j)
{
	return (c->used[j >> 3] >> (j & 7)) & 1;
}

static void flush(xc7c_t *c)
{
	if (c->on && c->sink)
		c->sink(c->ctx, c->obuf, (uint32_t)c->on);
	c->on = 0;
}

static void out(xc7c_t *c, uint32_t w)
{
	if (c->pass == XC7C_SCAN)
		return;
	c->obuf[c->on++] = (uint8_t)(w >> 24);
	c->obuf[c->on++] = (uint8_t)(w >> 16);
	c->obuf[c->on++] = (uint8_t)(w >> 8);
	c->obuf[c->on++] = (uint8_t)w;
	if (c->on == (int)sizeof(c->obuf))
		flush(c);
}

static void give_up(xc7c_t *c)
{
	/* the scan found something it does not know: copy the file as it is */
	c->compress = 0;
	c->state = W_POST;
}

/* the runs, from which frames have content (as tools/xc7compress.py):
   found again from the bitmap as the frames go by, so no table is kept */
static uint32_t pads[2 * XC7_GROUPS];

static void find_pads(void)
{
	uint32_t first = 0;
	for (int g = 0; g < XC7_GROUPS; g++) {
		first += grp_n(g);
		pads[2 * g] = first++;
		pads[2 * g + 1] = first++;
	}
}

static int is_pad(uint32_t j)
{
	for (int i = 0; i < 2 * XC7_GROUPS; i++)
		if (pads[i] == j)
			return 1;
	return 0;
}

/* the first run at or after frame j: its start and length (0: none) */
static void next_run(const xc7c_t *c, uint32_t j, uint32_t *start, uint32_t *len)
{
	while (j < XC7_STREAM_FRAMES && (is_pad(j) || !used(c, j)))
		j++;
	*start = j;
	while (j < XC7_STREAM_FRAMES && !is_pad(j)) {
		if (!used(c, j)) {
			/* one empty frame between two with content: in the run */
			if (j + 1 < XC7_STREAM_FRAMES && !is_pad(j + 1) && used(c, j + 1)) {
				j++;
				continue;
			}
			break;
		}
		j++;
	}
	*len = j - *start;
}

static void plan(xc7c_t *c)
{
	uint32_t j = 0, start, len;
	c->nruns = 0;
	c->frames_written = 0;
	for (;;) {
		next_run(c, j, &start, &len);
		if (!len)
			break;
		c->nruns++;
		c->frames_written += len;
		j = start + len;
	}
}

void xc7c_begin(xc7c_t *c, int pass, xc7c_sink_t sink, void *ctx)
{
	if (pass == XC7C_SCAN) {
		for (uint32_t i = 0; i < sizeof(c->used); i++)
			c->used[i] = 0;
		c->compress = 1;
		c->nruns = 0;
		c->out_len = 0;
	}
	c->pass = pass;
	c->sink = sink;
	c->ctx = ctx;
	c->in_off = 0;
	c->data_at = 0;
	c->data_len = ~0u;
	c->state = W_PRE;
	c->word = 0;
	c->wbytes = 0;
	c->rem = 0;
	c->nhold = 0;
	c->j = c->k = 0;
	c->run_start = c->run_len = 0;
	c->on = 0;
	find_pads();
}

/* the run's packets before its frames */
static void run_head(xc7c_t *c)
{
	uint32_t len = c->run_len;
	out(c, T1_FAR_W1);
	out(c, frame_addr(c->run_start));
	for (int i = 2; i < c->nhold - 1; i++)	/* CMD WCFG, NOOP: what followed FAR */
		out(c, c->hold[i]);
	out(c, T1_FDRI_W0);
	out(c, 0x50000000u | ((len + 1) * WPF));	/* type 2, write, the run and its pad */
}

static void word(xc7c_t *c, uint32_t w)
{
	switch (c->state) {
	case W_PRE:
		out(c, w);
		if (w == SYNC)
			c->state = W_CMD;
		return;

	case W_CMD:
		if (c->rem) {
			out(c, w);
			c->rem--;
			return;
		}
		if (w == T1_FAR_W1 && c->compress) {
			c->hold[0] = w;
			c->nhold = 1;
			c->state = W_FARVAL;
			return;
		}
		out(c, w);
		if ((w >> 29) == 1)
			c->rem = w & 0x7FFu;
		else if ((w >> 29) == 2)
			c->rem = w & 0x07FFFFFFu;
		return;

	case W_FARVAL:
		c->hold[c->nhold++] = w;
		if (w != 0 && c->pass == XC7C_SCAN)
			give_up(c);
		c->state = W_HOLD;
		return;

	case W_HOLD:
		c->hold[c->nhold++] = w;
		if (w == T1_FDRI_W0) {
			c->state = W_T2;
			return;
		}
		if (c->nhold == (int)(sizeof(c->hold) / sizeof(c->hold[0])) && c->pass == XC7C_SCAN)
			give_up(c);
		return;

	case W_T2:
		if ((w >> 29) != 2 || (w & 0x07FFFFFFu) != XC7_STREAM_FRAMES * WPF) {
			if (c->pass == XC7C_SCAN)
				give_up(c);
			return;
		}
		c->state = W_FRAMES;
		c->j = c->k = 0;
		if (c->pass == XC7C_EMIT)
			next_run(c, 0, &c->run_start, &c->run_len);
		return;

	case W_FRAMES:
		if (c->pass == XC7C_SCAN) {
			if (w)
				c->used[c->j >> 3] |= (uint8_t)(1u << (c->j & 7));
		} else if (c->run_len && c->j >= c->run_start) {
			if (c->j == c->run_start && c->k == 0)
				run_head(c);
			out(c, w);
			if (c->k == WPF - 1 && c->j == c->run_start + c->run_len - 1) {
				for (uint32_t i = 0; i < WPF; i++)	/* the pad frame */
					out(c, 0);
				next_run(c, c->j + 1, &c->run_start, &c->run_len);
			}
		}
		if (++c->k == WPF) {
			c->k = 0;
			if (++c->j == XC7_STREAM_FRAMES)
				c->state = W_POST;
		}
		return;

	case W_POST:
		if (w == T1_CRC_W1 && c->pass == XC7C_SCAN)
			c->compress = 0;	/* a CRC check: the frames must stay */
		out(c, w);
		return;
	}
}

int xc7c_feed(xc7c_t *c, const uint8_t *p, uint32_t n)
{
	if (c->in_off == 0) {
		if (xc7c_header(p, n, &c->data_at, &c->data_len))
			return XC7C_NOT_BIT;
	}
	for (uint32_t i = 0; i < n; i++, c->in_off++) {
		if (c->in_off < c->data_at || c->in_off - c->data_at >= c->data_len)
			continue;
		if (c->pass == XC7C_SCAN)
			c->out_len++;		/* the size if copied; replaced below if not */
		if (c->pass == XC7C_EMIT && !c->compress) {
			c->obuf[c->on++] = p[i];
			if (c->on == (int)sizeof(c->obuf))
				flush(c);
			continue;
		}
		c->word = (c->word << 8) | p[i];
		if (++c->wbytes == 4) {
			c->wbytes = 0;
			word(c, c->word);
		}
	}
	return XC7C_OK;
}

int xc7c_end(xc7c_t *c)
{
	if (c->pass == XC7C_SCAN) {
		if (c->compress && c->state != W_POST)
			c->compress = 0;	/* never reached the frames' end */
		if (c->compress) {
			plan(c);
			uint32_t copied = c->out_len / 4 - 1 - (uint32_t)c->nhold - XC7_STREAM_FRAMES * WPF;
			uint32_t per_run = 2 + (uint32_t)(c->nhold - 3) + 2;
			c->out_len = 4 * (copied + c->nruns * per_run + (c->frames_written + c->nruns) * WPF);
		}
		return XC7C_OK;
	}
	if (c->compress && c->state != W_POST)
		return XC7C_TRUNCATED;
	flush(c);
	return XC7C_OK;
}
