/* xc7a35tftg256-1: the configuration frames in the order a single FDRI write
 * from frame address 0 fills them (prjxray-db part.yaml). Written by
 * tools/xc7compress.py --c-table; do not edit. */
#define XC7_GROUPS 6
#define XC7_STREAM_FRAMES 5420
/* per group (block type, half, row): its FAR with column and minor 0,
   its column count, its first column in xc7_col_frames */
static const uint32_t xc7_grp_far[XC7_GROUPS] = {
	0x00000000,
	0x00020000,
	0x00400000,
	0x00800000,
	0x00820000,
	0x00c00000,
};
static const uint8_t xc7_grp_cols[XC7_GROUPS] = {
	44, 38, 44, 3, 2, 3,
};
/* frames in each column, group after group */
static const uint8_t xc7_col_frames[134] = {
	42, 30, 36, 36, 36, 36, 28, 36, 36, 28, 36, 36, 36, 36, 36, 36,
	36, 36, 30, 36, 36, 36, 36, 30, 36, 36, 36, 36, 36, 36, 28, 36,
	36, 36, 28, 36, 36, 28, 36, 36, 36, 36, 30, 42, 42, 30, 36, 36,
	36, 36, 28, 36, 36, 28, 36, 36, 36, 36, 36, 36, 36, 36, 30, 36,
	36, 36, 36, 30, 36, 36, 36, 36, 36, 36, 28, 36, 36, 36, 28, 36,
	36, 32, 42, 30, 36, 36, 36, 36, 28, 36, 36, 28, 36, 36, 36, 36,
	36, 36, 36, 36, 30, 36, 36, 36, 36, 30, 36, 36, 36, 36, 36, 36,
	28, 36, 36, 36, 28, 36, 36, 28, 36, 36, 36, 36, 30, 42, 128, 128,
	128, 128, 128, 128, 128, 128,
};
