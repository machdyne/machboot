/*
 * machboot
 * Copyright (c) 2026 Lone Dynamics Corporation. All rights reserved.
 *
 * machboot's version: the one place to change it. The firmware, the
 * supervisor (rp2040/), the Makefile, tools/version.sh and the release
 * tools all take it from here. No other includes: rp2040/ uses it too.
 */

#ifndef MB_VERSION_H
#define MB_VERSION_H

#define MB_VERSION_MAJOR	0
#define MB_VERSION_MINOR	6

#define MB_VERSION_S_(x)	#x
#define MB_VERSION_S(x)		MB_VERSION_S_(x)
#define MB_VERSION_STR		MB_VERSION_S(MB_VERSION_MAJOR) "." MB_VERSION_S(MB_VERSION_MINOR)
#define MB_VERSION		((MB_VERSION_MAJOR << 16) | (MB_VERSION_MINOR << 8))

#endif
