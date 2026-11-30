/* machboot: the MX test firmware: 16 KB of block RAM at 0 (tests/mx/mxtest.v) */
MEMORY { ram (rwx) : ORIGIN = 0, LENGTH = 16K }
SECTIONS {
	.text : { *(.text.start) *(.text*) *(.rodata*) *(.srodata*) } > ram
	.data : { *(.data*) *(.sdata*) } > ram
	.bss : { __bss_start = .; *(.bss*) *(.sbss*) *(COMMON) . = ALIGN(4); __bss_end = .; } > ram
}
