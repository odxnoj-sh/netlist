SECTIONS
{
	. = 0x8000010000;
	image = .;
	.text : {
		call.o(.text) bytes.o(.text* .rodata*) window.o(.text* .rodata*)
		library_end = .;
		*std.o(.text* .rodata* .data* .bss*) *math.o(.text* .rodata* .data* .bss*)
		standard_end = .;
		*(.text*) *(.rodata*) *(.data*)
	}
	. = ALIGN(4096);
	.bss : { *(.bss*) }
	bss = SIZEOF(.bss);
	/DISCARD/ : { *(.note*) }
}
