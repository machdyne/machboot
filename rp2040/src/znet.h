#ifndef ZNET_H
#define ZNET_H
/*
 * machboot supervisor
 * Copyright (c) 2026 Lone Dynamics Corporation. All rights reserved.
 *
 * Zeitlos's network on the PC's USB: when what answers on the XA-XD link
 * is Zeitlos (its HELLO says 0x5A), the RP2040 is the PC's USB Ethernet
 * adapter (CDC-ECM) and carries frames both ways (docs/zeitlos-net.md).
 * Portable; src/znet_tusb.c is the TinyUSB side.
 */

#include <stdint.h>
#include "xlink.h"

#define ZN_HELLO	1
#define ZN_NET_PUT	12
#define ZN_NET_GET	13
#define ZN_SYSTEM	0x5A		/* HELLO's reply, data byte 1: Zeitlos */
#define ZN_CAP_NET	0x01
#define ZN_ST_OK	0
#define ZN_ST_BUSY	5
#define ZN_ST_NONE	6
#define ZN_PC_USB	0x01		/* the pc byte */
#define ZN_PC_NET	0x02
#define ZN_F_FRAME	0x02		/* Zeitlos's FLAGS (only once it is known to be Zeitlos) */
#define ZN_F_UP		0x04
#define ZN_FRAME_MAX	1514

void znet_attach(int on);		/* what answers is Zeitlos with its network (or not, any more) */
int znet_active(void);
uint8_t znet_pc(int configured);	/* the pc byte for every request */
int znet_tick(const xl_status_t *s);	/* -1: the link is gone */
int znet_from_pc(const uint8_t *f, uint16_t n);	/* the PC's frame: 1 kept (zn_usb_renew follows), 0 dropped */
void znet_pc_ready(void);		/* the PC's driver has the interface up */
void znet_pc_gone(void);		/* the PC unconfigured us */
void znet_counts(uint32_t c[5]);	/* to Zeitlos, to the PC, Zeitlos busy, dropped, errors */

/* the USB side (src/znet_tusb.c, or a test) */
int zn_usb_can_xmit(uint16_t n);
void zn_usb_xmit(const uint8_t *f, uint16_t n);
void zn_usb_renew(void);		/* ready for the PC's next frame */
void zn_usb_link(int up);		/* tell the PC the cable is in (or out) */

#endif
