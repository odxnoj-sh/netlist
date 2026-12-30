	.globl wire, get, put, wait, grow, exit

	mov $bss, %edi
	call grow
	mov %rbx, %rdi
	call main
	call exit
	.byte console

	number = 0
	.irp name, wire, get, put, wait, grow, exit
\name:	mov $number, %eax
	int $48
	ret
	number = number + 1
	.endr
