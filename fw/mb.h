/*
 * machboot
 * Copyright (c) 2026 Lone Dynamics Corporation. All rights reserved.
 *
 * What the firmware knows about the machine it runs on.
 */

#ifndef MB_MB_H
#define MB_MB_H

#include <stdint.h>
#include "flash.h"
#include "version.h"

/* boot-slot layout (docs/flash-layout.md) */
#ifdef XC7
/* the MX modules (Artix-7, 4 MB): machboot's bitstream is compressed but
   still about 1 MB, and the slot holds a compressed system (docs/mx.md) */
#define BOOT_SLOT	0x000000u
#define BOOT_SLOT_SIZE	0x130000u
#define FW_OFFSET	0x120000u	/* firmware blob, inside the boot slot */
#define SYSTEM_SLOT	0x130000u
#define ZEITLOS_REGION	0x300000u
#define TINYDFU_USER	0x800000u	/* no tinydfu: never matches */
#define SETTINGS_AT	0x12E000u	/* the settings sectors, inside the boot slot */
#else
#define BOOT_SLOT	0x000000u
#define BOOT_SLOT_SIZE	0x060000u
#define FW_OFFSET	0x050000u	/* firmware blob, inside the boot slot */
#define SYSTEM_SLOT	0x060000u
#define ZEITLOS_REGION	0x100000u
#define TINYDFU_USER	0x040000u	/* where tinydfu's user alt writes */
#define SETTINGS_AT	0x05E000u	/* the settings sectors, inside the boot slot */
#endif

/* Firmware that may run on an MX module's Artix-7: the MX build (XC7),
   and Sergei/Mozart's JTAG build (MB_SYSTEMS without MB_SLOT), which
   serves ML and MX modules alike. Lakritz's and Konfekt's leave the
   Artix-7 code out (their JTAG build is a few bytes from full). */
#if defined(XC7) || (defined(MB_SYSTEMS) && !defined(MB_SLOT))
#define MB_MAYBE_XC7 1
/* an Xilinx IDCODE (manufacturer 0x049): an MX module's Artix-7, which
   starts the slot by multiboot (IPROG) where an ECP5 pulls PROGRAMN */
#define MB_IDCODE_XILINX(id)	(((id) & 0xFFFu) == 0x093u)
#else
#define MB_IDCODE_XILINX(id)	0
#endif

typedef struct {
	uint32_t board;
	uint32_t hwver;
	uint32_t idcode;
	uint32_t features;
	uint32_t slot;		/* system slot this bitstream boots */
	uint32_t fw_base;	/* where the boot ROM found the firmware */
	int install_mode;	/* running from tinydfu's user area */

	flash_info_t flash;
	slot_info_t sys;
	int sys_ok;		/* a bitstream for this FPGA is in the slot */
	int zeitlos_region;	/* a Zeitlos kernel is at 0x100000 */
	char sysname[24];

	int usb;		/* the USB host is in the gateware */
} mb_t;

extern mb_t mb;

void mb_probe(uint32_t fw_base);
void mb_probe_system(void);	/* the system slot again, e.g. after an install */
const char *board_name(uint32_t board);

/* ui.c */
enum { UI_BOOT, UI_MENU, UI_UPDATE };
int ui_startup(void);		/* UI_BOOT, or where to open the menu */
void ui_menu(int where);
void ui_boot(void);		/* does not return if it works */

/* diag.c */
int diag_memory_run(void (*progress)(int permille));
int diag_flash_run(uint32_t *kbps);
int diag_sd_run(uint32_t *kbps);

#endif
