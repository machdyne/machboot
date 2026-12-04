/*
 * machboot supervisor
 * Copyright (c) 2026 Lone Dynamics Corporation. All rights reserved.
 *
 * src/znet.c's USB side: TinyUSB's CDC-ECM network class. The PC sees a
 * USB Ethernet adapter, always there; frames reach Zeitlos only while
 * Zeitlos answers on the link (docs/zeitlos-net.md).
 *
 * This TinyUSB's ECM says "connected" once the PC sets its packet filter
 * and has no way to say "disconnected", so zn_usb_link() has nothing to
 * do: while machboot runs, the PC's frames are dropped.
 */

#include <string.h>
#include "tusb.h"
#include "znet.h"

/* RNDIS's; ECM gives the PC its address in a string (usb_descriptors.c).
   TinyUSB 0.16 and later (pico-sdk 2.x) declare it without const; 0.15
   (pico-sdk 1.5.x) with it: the definition has to match. */
#if TUSB_VERSION_MAJOR > 0 || TUSB_VERSION_MINOR >= 16
uint8_t tud_network_mac_address[6] = { 0x02, 0x5A, 0x00, 0x00, 0x00, 0x01 };
#else
const uint8_t tud_network_mac_address[6] = { 0x02, 0x5A, 0x00, 0x00, 0x00, 0x01 };
#endif

bool tud_network_recv_cb(const uint8_t *src, uint16_t size)
{
	return znet_from_pc(src, size) != 0;
}

uint16_t tud_network_xmit_cb(uint8_t *dst, void *ref, uint16_t arg)
{
	memcpy(dst, ref, arg);
	return arg;
}

void tud_network_init_cb(void)
{
	znet_pc_ready();		/* the PC selected the data interface */
}

int zn_usb_can_xmit(uint16_t n)
{
	return tud_mounted() && tud_network_can_xmit(n);
}

void zn_usb_xmit(const uint8_t *f, uint16_t n)
{
	tud_network_xmit((void *)f, n);
}

void zn_usb_renew(void)
{
	tud_network_recv_renew();
}

/* RNDIS's, called only in RNDIS mode (lib/networking/rndis_reports.c
   needs lwIP); this is ECM */
void rndis_class_set_handler(uint8_t *data, int size)
{
	(void)data;
	(void)size;
}

void zn_usb_link(int up)
{
	(void)up;
}
