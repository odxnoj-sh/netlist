CODE = 8
DATA = 16
WITH_ERROR = 0x60227D00

	.globl start, resume, entries, logo, font, help

start:
	mov $DATA, %eax
	mov %eax, %ds
	mov %eax, %es
	mov %eax, %ss
	lea stack(%rip), %rsp
	push $CODE
	lea 1f(%rip), %rax
	push %rax
	lretq
1:	call kernel

	.balign 16
entries:
	vector = 0
	.rept 49
	.if vector > 31 || (WITH_ERROR >> vector & 1) == 0
	push $0
	.endif
	push $vector
	jmp common
	vector = vector + 1
	.balign 16
	.endr

common:
	.irp register, rax, rdi, rsi, rdx, rcx, rbx, rbp, r8, r9, r10, r11, r12, r13, r14, r15
	push %\register
	.endr
	mov %rsp, %rdi
	lea stack(%rip), %rsp
	call interrupt

resume:
	mov %rdi, %rsp
	.irp register, r15, r14, r13, r12, r11, r10, r9, r8, rbp, rbx, rcx, rdx, rsi, rdi, rax
	pop %\register
	.endr
	add $16, %rsp
	iretq

	.section .rodata
logo:
	.incbin "logo"
	.byte 0
help:
	.incbin "help"
	.byte 0
font:
	.incbin "font"

	.bss
	.balign 16
	.skip 16384
stack:
