	.text
	.globl	main
	.type	main, @function
main:
	pushq	%rbp
	movq	%rsp, %rbp
	leaq	msg(%rip), %rdi
	call	puts@PLT
	movq	counter(%rip), %rax
	addq	$5, %rax
	movq	%rax, counter(%rip)
	leaq	tbl(%rip), %rcx
	movq	(%rcx), %rax
	xorl	%eax, %eax
	popq	%rbp
	ret
	.size	main, .-main
	.section .rodata
msg:	.asciz "hello from asm"
	.data
	.align 8
counter: .quad 37
tbl:	.quad main
	.section .note.GNU-stack,"",@progbits
