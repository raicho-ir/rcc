# rcc libc: process entry, raw system calls, setjmp/longjmp, signal restorer (x86_64 Linux)
	.text
	.globl	__syscall
	.type	__syscall,@function
__syscall:
	movq	%rdi, %rax
	movq	%rsi, %rdi
	movq	%rdx, %rsi
	movq	%rcx, %rdx
	movq	%r8, %r10
	movq	%r9, %r8
	movq	8(%rsp), %r9
	syscall
	ret
	.size	__syscall, .-__syscall

	.globl	_start
	.type	_start,@function
_start:
	xorl	%ebp, %ebp
	movq	(%rsp), %rdi
	leaq	8(%rsp), %rsi
	andq	$-16, %rsp
	call	__libc_start
	hlt
	.size	_start, .-_start

	.globl	setjmp
	.globl	_setjmp
	.globl	__sigsetjmp
	.type	setjmp,@function
setjmp:
_setjmp:
__sigsetjmp:
	movq	%rbx, (%rdi)
	movq	%rbp, 8(%rdi)
	movq	%r12, 16(%rdi)
	movq	%r13, 24(%rdi)
	movq	%r14, 32(%rdi)
	movq	%r15, 40(%rdi)
	leaq	8(%rsp), %rdx
	movq	%rdx, 48(%rdi)
	movq	(%rsp), %rdx
	movq	%rdx, 56(%rdi)
	xorl	%eax, %eax
	ret
	.size	setjmp, .-setjmp

	.globl	longjmp
	.globl	_longjmp
	.type	longjmp,@function
longjmp:
_longjmp:
	movl	%esi, %eax
	testl	%eax, %eax
	jnz	1f
	incl	%eax
1:
	movq	(%rdi), %rbx
	movq	8(%rdi), %rbp
	movq	16(%rdi), %r12
	movq	24(%rdi), %r13
	movq	32(%rdi), %r14
	movq	40(%rdi), %r15
	movq	48(%rdi), %rsp
	jmp	*56(%rdi)
	.size	longjmp, .-longjmp

	.globl	__restore_rt
	.type	__restore_rt,@function
__restore_rt:
	movq	$15, %rax
	syscall
	.size	__restore_rt, .-__restore_rt
	.section	.note.GNU-stack,"",@progbits
