#!/bin/sh
# Print machboot's version ("0.6"), or with --hex its 24-bit form
# ("0x000600"), from fw/version.h. Run from the repository root.
F=${MB_VERSION_H:-fw/version.h}
MAJ=$(sed -n 's/^#define[[:space:]]*MB_VERSION_MAJOR[[:space:]]*\([0-9]*\).*/\1/p' "$F")
MIN=$(sed -n 's/^#define[[:space:]]*MB_VERSION_MINOR[[:space:]]*\([0-9]*\).*/\1/p' "$F")
[ -n "$MAJ" ] && [ -n "$MIN" ] || { echo "version.sh: no version in $F" >&2; exit 1; }
if [ "$1" = "--hex" ]; then
	printf '0x%02x%02x00\n' "$MAJ" "$MIN"
else
	echo "$MAJ.$MIN"
fi
