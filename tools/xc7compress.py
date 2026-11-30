#!/usr/bin/env python3
"""
machboot: make a 7-series bitstream (as openXC7 writes it) smaller by not
writing its empty configuration frames.

    tools/xc7compress.py in.bit out.bit [--part-file part.yaml] [--bin out.bin]
                                        [--check] [--bitread path]

openXC7's xc7frames2bit writes every frame of the device: an XC7A35T
bitstream is always 2.09 MB, however small the design. Configuration
starts from a cleared device -- power-on, PROGRAM_B, JPROGRAM and IPROG
all clear the configuration memory before the bitstream is read (UG470,
"Device Initialization") -- so a frame that is all zeros need not be
written at all. This writes the others, in runs: for each run of
non-empty frames, its frame address (FAR), then its frames and one pad
frame through FDRI, as partial bitstreams do. Everything else in the
bitstream -- the commands before and after the frames, IDCODE, the
start-up sequence -- is copied as it is.

The frame data written are exactly the input's (the tool rebuilds every
frame's address from the input's single FDRI write and checks them), and
--check reads the output back with prjxray's bitread, an independent
decoder, and compares every frame with the input's.

Measured on machboot's MX test bitstream (tests/mx): 84 % of an
XC7A35T's frames are empty in a small design. docs/mx.md.
"""

import argparse
import os
import struct
import subprocess
import sys
import tempfile

WORDS_PER_FRAME = 101
SYNC = 0xAA995566
NOOP = 0x20000000

REG_FAR, REG_FDRI, REG_CMD = 1, 2, 4
CMD_WCFG = 1


def t1(op, reg, n):
	"""A type 1 packet header (UG470, table 5-20): op 1 read, 2 write."""
	return (1 << 29) | (op << 27) | (reg << 13) | n


def t2(op, n):
	return (2 << 29) | (op << 27) | n


def parse_bit(data):
	"""The .bit header's fields, and where the configuration data begins.
	Returns (header_bytes_before_e_length, config_bytes)."""
	# fields: 9-byte preamble, 'a' name, 'b' part, 'c' date, 'd' time, 'e' length
	p = 0
	n = struct.unpack('>H', data[p:p + 2])[0]
	p += 2 + n
	p += 2		# 0x0001
	while True:
		key = data[p:p + 1]
		p += 1
		if key == b'e':
			length = struct.unpack('>I', data[p:p + 4])[0]
			start = p + 4
			return data[:p - 1], data[start:start + length]
		n = struct.unpack('>H', data[p:p + 2])[0]
		p += 2 + n


def packets(words, start):
	"""Walk the configuration packets from words[start] on.
	Yields (index, kind, op, reg, payload_start, n)."""
	i = start
	last_reg = None
	while i < len(words):
		h = words[i]
		kind = h >> 29
		if kind == 1:
			op = (h >> 27) & 3
			reg = (h >> 13) & 0x3FFF
			n = h & 0x7FF
			if op != 0:
				last_reg = reg
			yield i, 1, op, reg, i + 1, n
			i += 1 + n
		elif kind == 2:
			op = (h >> 27) & 3
			n = h & 0x7FFFFFF
			yield i, 2, op, last_reg, i + 1, n
			i += 1 + n
		else:
			yield i, 0, 0, None, i + 1, 0
			i += 1


def read_part(path):
	"""Rows from prjxray's part.yaml: for each configuration bus (block
	type), each half, each row, the frame count of each column, in the
	order the frame address register counts them."""
	import re
	text = open(path).read()
	# part.yaml is regular enough to read without a YAML library:
	#   global_clock_regions: top|bottom: rows: <n>: configuration_buses:
	#   <BUS>: configuration_columns: <n>: frame_count: <k>
	rows = []		# (block_type, half, row, [frame counts by column])
	bus_type = {'CLB_IO_CLK': 0, 'BLOCK_RAM': 1, 'CFG_CLB': 2}
	half = None
	row = None
	bus = None
	cols = None
	indent_of = {}
	lines = text.splitlines()
	cur = {}
	for line in lines:
		if not line.strip() or line.strip().startswith('#'):
			continue
		ind = len(line) - len(line.lstrip())
		s = line.strip()
		m = re.match(r'^(top|bottom):\s*$', s)
		if m:
			half = 0 if m.group(1) == 'top' else 1
			continue
		m = re.match(r'^(\d+):\s*$', s)
		if m and 'configuration_buses' not in cur.get('ctx', ''):
			pass
		cur.setdefault('stack', [])
		# keep a simple indentation stack of keys
		stack = cur['stack']
		while stack and stack[-1][0] >= ind:
			stack.pop()
		key = s.split(':')[0].strip()
		stack.append((ind, key, s))
		keys = [k for _, k, _ in stack]
		if 'configuration_columns' in keys and s.startswith('frame_count:'):
			try:
				hi = keys.index('top') if 'top' in keys else keys.index('bottom')
			except ValueError:
				continue
			h = 0 if keys[hi] == 'top' else 1
			rows_i = keys.index('rows')
			r = int(keys[rows_i + 1])
			b = keys[keys.index('configuration_buses') + 1]
			c = int(keys[keys.index('configuration_columns') + 1])
			k = int(s.split(':')[1])
			rows.append((bus_type.get(b, -1), h, r, c, k))
	# group into (type, half, row) -> column frame counts in column order
	groups = {}
	for bt, h, r, c, k in rows:
		groups.setdefault((bt, h, r), {})[c] = k
	out = []
	for key in sorted(groups):
		cols = groups[key]
		out.append((key, [cols[c] for c in sorted(cols)]))
	return out


def read_c_table(path):
	"""The groups back from the C header --c-table wrote (fw/xc7_a35t.h)."""
	import re
	t = open(path).read()
	def arr(name):
		m = re.search(name + r'\[[^\]]*\] = \{([^}]*)\}', t)
		return [int(x, 0) for x in m.group(1).replace('\n', ' ').split(',') if x.strip()]
	fars, ncols, frames = arr('xc7_grp_far'), arr('xc7_grp_cols'), arr('xc7_col_frames')
	out, c0 = [], 0
	for f, n in zip(fars, ncols):
		out.append((((f >> 23) & 7, (f >> 22) & 1, (f >> 17) & 0x1f), frames[c0:c0 + n]))
		c0 += n
	return out


def far(bt, half, row, col, minor):
	return (bt << 23) | (half << 22) | (row << 17) | (col << 7) | minor


def stream_addresses(groups):
	"""The frame address of each frame of a single FDRI write from FAR 0
	over the whole device, with None for the two pad frames each row
	ends with (as xc7frames2bit writes them)."""
	addrs = []
	for (bt, half, row), cols in groups:
		for c, k in enumerate(cols):
			for m in range(k):
				addrs.append(far(bt, half, row, c, m))
		addrs.extend([None, None])
	return addrs


def compress(words, part_groups, verbose=True, keep_empty=False):
	# find the single FAR / WCFG / FDRI type 1 n=0 / type 2 sequence
	sync = words.index(SYNC)
	far_val = None
	fdri = None
	seq = list(packets(words, sync + 1))
	for idx, (i, kind, op, reg, ps, n) in enumerate(seq):
		if kind == 1 and op == 2 and reg == REG_FAR and n == 1:
			far_val = (i, words[ps])
		if kind == 2 and op == 2 and reg == REG_FDRI:
			if fdri is not None:
				raise SystemExit('more than one FDRI write: not a bitstream this tool knows (already compressed?)')
			fdri = (i, ps, n, far_val)
	if fdri is None:
		raise SystemExit('no FDRI write found')
	t2_at, data_at, n, (far_at, far0) = fdri
	if far0 != 0:
		raise SystemExit('the FDRI write does not start at frame address 0')
	if n % WORDS_PER_FRAME:
		raise SystemExit('the FDRI write is not a whole number of frames')
	addrs = stream_addresses(part_groups)
	nframes = n // WORDS_PER_FRAME
	if nframes != len(addrs):
		raise SystemExit('the FDRI write has %d frames; part.yaml says %d (with the row pads)' % (nframes, len(addrs)))
	frames = [tuple(words[data_at + j * WORDS_PER_FRAME:data_at + (j + 1) * WORDS_PER_FRAME]) for j in range(nframes)]
	for j, a in enumerate(addrs):
		if a is None and any(frames[j]):
			raise SystemExit('a row pad frame (stream frame %d) is not empty: the frame order is not what this tool expects' % j)

	# runs of non-empty frames, never across a row (each row is one group)
	runs = []			# (first address, [frames])
	j = 0
	while j < nframes:
		if addrs[j] is None or (not keep_empty and not any(frames[j])):
			j += 1
			continue
		start = j
		run = []
		while j < nframes and addrs[j] is not None:
			# a single empty frame between two non-empty ones is cheaper
			# written (101 words) than a new run (105)
			if not keep_empty and not any(frames[j]):
				if j + 1 < nframes and addrs[j + 1] is not None and any(frames[j + 1]):
					run.append(frames[j])
					j += 1
					continue
				break
			run.append(frames[j])
			j += 1
		runs.append((addrs[start], run))

	# the far packet (2 words: header + value) and the FDRI pair are replaced
	# by the runs; the type 1 FDRI n=0 header sits between them
	# locate the WCFG command and the type 1 FDRI header before t2_at
	new = words[:far_at]
	tail_before_t2 = words[far_at + 2:t2_at]	# CMD WCFG, NOOP, FDRI t1 n=0
	if t1(2, REG_FDRI, 0) not in tail_before_t2:
		raise SystemExit('no type 1 FDRI header before the frames')
	cmd_part = tail_before_t2[:tail_before_t2.index(t1(2, REG_FDRI, 0))]
	pad = [0] * WORDS_PER_FRAME
	for a, run in runs:
		# every run as the input's one write begins: FAR, CMD WCFG, NOOP,
		# FDRI. WCFG again before each run restarts the frame write, so the
		# previous run's pad frame, still in the frame buffer, is not
		# written at the new address (partial bitstreams do the same)
		new += [t1(2, REG_FAR, 1), a]
		new += cmd_part
		new += [t1(2, REG_FDRI, 0), t2(2, (len(run) + 1) * WORDS_PER_FRAME)]
		for f in run:
			new += list(f)
		new += pad
	new += words[data_at + n:]
	written = sum(len(r) for _, r in runs)
	if verbose:
		print('%d frames, %d empty; %d written in %d runs; %d -> %d bytes (%.1f %%)' % (
			len(addrs) - addrs.count(None), sum(1 for j in range(nframes) if addrs[j] is not None and not any(frames[j])),
			written, len(runs), 4 * len(words), 4 * len(new), 100.0 * len(new) / len(words)))
	return new, frames, addrs


def bitread_frames(bitread, part_file, path):
	with tempfile.NamedTemporaryFile(suffix='.txt', delete=False) as t:
		out = t.name
	subprocess.run([bitread, '-part_file', part_file, '-o', out, path],
		check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
	frames = {}
	cur = None
	words = []
	for line in open(out):
		if line.startswith('.frame'):
			if cur is not None:
				frames[cur] = tuple(words)
			cur = int(line.split()[1], 16)
			words = []
		else:
			words += [int(x, 16) for x in line.split()]
	if cur is not None:
		frames[cur] = tuple(words)
	os.unlink(out)
	return frames


def c_table(groups, part, path):
	"""The frame address order as a C header, for machboot's firmware
	(fw/xc7c.c), which compresses a bitstream while it installs it."""
	cols = []
	lines = ['/* %s: the configuration frames in the order a single FDRI write' % part,
		' * from frame address 0 fills them (prjxray-db part.yaml). Written by',
		' * tools/xc7compress.py --c-table; do not edit. */',
		'#define XC7_GROUPS %d' % len(groups),
		'#define XC7_STREAM_FRAMES %d' % len(stream_addresses(groups)),
		'/* per group (block type, half, row): its FAR with column and minor 0,',
		'   its column count, its first column in xc7_col_frames */',
		'static const uint32_t xc7_grp_far[XC7_GROUPS] = {']
	for (bt, half, row), c in groups:
		lines.append('\t0x%08x,' % far(bt, half, row, 0, 0))
	lines.append('};')
	lines.append('static const uint8_t xc7_grp_cols[XC7_GROUPS] = {')
	lines.append('\t' + ', '.join(str(len(c)) for _, c in groups) + ',')
	lines.append('};')
	for _, c in groups:
		cols += c
	lines.append('/* frames in each column, group after group */')
	lines.append('static const uint8_t xc7_col_frames[%d] = {' % len(cols))
	for i in range(0, len(cols), 16):
		lines.append('\t' + ', '.join(str(k) for k in cols[i:i + 16]) + ',')
	lines.append('};')
	open(path, 'w').write('\n'.join(lines) + '\n')


def main():
	if len(sys.argv) == 4 and sys.argv[1] == '--c-table':
		# tools/xc7compress.py --c-table part.yaml out.h
		c_table(read_part(sys.argv[2]), os.path.basename(os.path.dirname(sys.argv[2])), sys.argv[3])
		return
	ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
	ap.add_argument('inp')
	ap.add_argument('out')
	ap.add_argument('--part-file', default=None,
		help='prjxray part.yaml (default: openXC7\'s, for the part named in the .bit)')
	ap.add_argument('--keep-empty', action='store_true',
		help='write every frame, one run per row (a test of the runs alone, nothing skipped)')
	ap.add_argument('--bin', help='also write the configuration data alone (for flash)')
	ap.add_argument('--check', action='store_true', help='read both back with bitread and compare every frame')
	ap.add_argument('--bitread', default=os.environ.get('BITREAD', '/opt/openxc7/bin/bitread'))
	a = ap.parse_args()

	data = open(a.inp, 'rb').read()
	head, cfg = parse_bit(data)
	if len(cfg) % 4:
		raise SystemExit('the configuration data is not whole words')
	words = list(struct.unpack('>%dI' % (len(cfg) // 4), cfg))

	part_file = a.part_file
	if part_file is None:
		# the part from the .bit header's 'b' field, e.g. 7a35tftg256
		import re
		m = re.search(rb'b\x00.(xc7[a-z0-9-]+)\x00', data[:300])
		part = m.group(1).decode() if m else None
		root = os.environ.get('XRAY_DB', '/opt/openxc7/share/nextpnr/external/prjxray-db') + '/artix7'
		cands = [d for d in os.listdir(root) if part and (d == part or d.startswith(part))] if os.path.isdir(root) else []
		if cands:
			part_file = os.path.join(root, sorted(cands)[0], 'part.yaml')
		elif part and part.startswith('xc7a35t'):
			# no prjxray-db (the CI): the firmware's table of the same part
			part_file = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'fw', 'xc7_a35t.h')
		else:
			raise SystemExit('give --part-file (could not find part.yaml for %s)' % part)

	groups = read_c_table(part_file) if part_file.endswith('.h') else read_part(part_file)
	new, frames, addrs = compress(words, groups, keep_empty=a.keep_empty)
	out_cfg = struct.pack('>%dI' % len(new), *new)
	open(a.out, 'wb').write(head + b'e' + struct.pack('>I', len(out_cfg)) + out_cfg)
	if a.bin:
		open(a.bin, 'wb').write(out_cfg)

	if a.check:
		orig = bitread_frames(a.bitread, part_file, a.inp)
		comp = bitread_frames(a.bitread, part_file, a.out)
		bad = 0
		for addr, f in orig.items():
			g = comp.get(addr)
			if g is None:
				if any(f):
					bad += 1
			elif g != f:
				bad += 1
		extra = [x for x in comp if x not in orig and any(comp[x])]
		if bad or extra:
			raise SystemExit('check: %d frames differ, %d extra: the output is wrong' % (bad, len(extra)))
		print('check: bitread reads every frame of the output as the input has it (%d frames)' % len(orig))


if __name__ == '__main__':
	main()
