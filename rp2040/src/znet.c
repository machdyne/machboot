/*
 * machboot supervisor
 * Copyright (c) 2026 Lone Dynamics Corporation. All rights reserved.
 *
 * Zeitlos's network on the PC's USB (src/znet.h, docs/zeitlos-net.md).
 *
 * The link's master is us, so each frame is a call: the PC's frame goes
 * as NET_PUT (Zeitlos takes it, or says BUSY and it is dropped, as a
 * full NIC drops), and when Zeitlos's FLAGS say a frame waits -- and the
 * PC can take one -- NET_GET brings it. One of the PC's frames is held
 * here at a time; TinyUSB is not asked for the next until it has gone.
 */

#include <string.h>
#include "znet.h"

#define T_FRAME_MS	50
#define N_PER_TICK	4

static int active, pc_net;
static uint8_t tag;
static uint8_t in_f[ZN_FRAME_MAX];	/* the PC's frame, waiting for the link */
static uint16_t in_n;
static uint8_t msg[4 + ZN_FRAME_MAX], rep[XL_MAX];
static uint32_t n_put, n_get, n_busy, n_drop, n_err;

void znet_attach(int on)
{
	if (on == active)
		return;
	active = on;
	if (in_n) {
		in_n = 0;
		zn_usb_renew();
	}
	zn_usb_link(on);
}

int znet_active(void)
{
	return active;
}

uint8_t znet_pc(int configured)
{
	if (!configured)
		pc_net = 0;
	return (uint8_t)((configured ? ZN_PC_USB : 0) | (configured && pc_net ? ZN_PC_NET : 0));
}

void znet_pc_ready(void)
{
	pc_net = 1;
}

void znet_pc_gone(void)
{
	pc_net = 0;
	in_n = 0;
}

int znet_from_pc(const uint8_t *f, uint16_t n)
{
	if (!active || n > ZN_FRAME_MAX || n < 14) {
		n_drop++;
		return 0;		/* no Zeitlos (or no frame): dropped */
	}
	if (in_n)
		return 0;		/* (TinyUSB holds its buffer until zn_usb_renew: not seen) */
	pc_net = 1;			/* the PC's interface is up: it is sending */
	memcpy(in_f, f, n);
	in_n = n;
	return 1;
}

static int call(uint8_t op, const uint8_t *d, uint16_t n)
{
	msg[0] = op;
	msg[1] = ++tag;
	msg[2] = znet_pc(1);
	msg[3] = 0;
	if (n)
		memcpy(msg + 4, d, n);
	return xl_call(msg, 4 + n, rep, sizeof(rep), T_FRAME_MS);
}

int znet_tick(const xl_status_t *s)
{
	int i, r, want_get = s->flags & ZN_F_FRAME;
	if (!active)
		return 0;
	for (i = 0; i < N_PER_TICK; i++) {
		int did = 0;
		if (in_n) {
			r = call(ZN_NET_PUT, in_f, in_n);
			if (r == -1)
				return -1;
			if (r >= 4 && rep[2] == ZN_ST_OK)
				n_put++;
			else if (r >= 4 && rep[2] == ZN_ST_BUSY)
				n_busy++;
			else
				n_err++;
			in_n = 0;		/* sent or dropped: the PC's next */
			zn_usb_renew();
			did = 1;
		}
		if (want_get && zn_usb_can_xmit(ZN_FRAME_MAX)) {
			r = call(ZN_NET_GET, 0, 0);
			if (r == -1)
				return -1;
			if (r > 4 && rep[2] == ZN_ST_OK) {
				zn_usb_xmit(rep + 4, (uint16_t)(r - 4));
				n_get++;
				did = 1;
			} else {
				want_get = 0;
				if (!(r >= 4 && rep[2] == ZN_ST_NONE))
					n_err++;
			}
		}
		if (!did)
			break;
	}
	return 0;
}

void znet_counts(uint32_t c[5])
{
	c[0] = n_put; c[1] = n_get; c[2] = n_busy; c[3] = n_drop; c[4] = n_err;
}
