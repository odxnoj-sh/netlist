	.globl images

	.section .rodata
	.balign 4
images:
	.irp name, sh, wm, nib, show, cc, grep, lc, calc, sort, swap, cal, clock, net, fetch, web, draw, plot, install
1:	.asciz "\name"
	.skip 1b + 24 - .
	.long 2f - images, 3f - 2f
	.subsection 1
2:	.incbin "\name\().bin"
3:
	.previous
	.endr
	.skip 32
