	.globl header, standard

	.section .rodata
header:	.incbin "header"
	.byte 0
standard:
	.incbin "std.h"
	.byte 0
