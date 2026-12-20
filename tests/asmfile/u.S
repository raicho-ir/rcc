#define RET ret
#include "inc.h"
	.text
	.globl	addtwo
	.type	addtwo,@function
addtwo:
	leal	(%rdi,%rsi), %eax
	addl	$K, %eax
	RET
	.size addtwo,.-addtwo
	.section .tdata,"awT",@progbits
	.globl tv
tv:	.long 7
	.section .note.GNU-stack,"",@progbits
