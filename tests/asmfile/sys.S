# system instructions, macros and .irp (as used by small kernels)
.macro stub n
stub\n:
    push $\n
    jmp common
.endm
.macro load_seg reg=%ax
    mov $0x10, \reg
    mov \reg, %ds
    mov \reg, %es
.endm
.text
common:
    cli
    cld
    lgdt (%rsp)
    lidt 2(%rsp)
    ltr %ax
    load_seg
    load_seg %bx
    mov %si, (%rsp)
    mov %cr0, %rax
    mov %rax, %cr3
    mov %cr4, %r8
    mov %r9, %cr8
    mov %ds, %eax
    mov %fs, (%rdi)
    xor %ax, %ax
    mov %ax, %fs
    mov %ax, %gs
    pushq $0x08
    lea 1f(%rip), %rax
    push %rax
    lretq
1:  rdmsr
    wrmsr
    swapgs
    invlpg (%rdi)
    in $0x60, %al
    inb (%dx), %al
    outb %al, (%dx)
    out %ax, %dx
    out %eax, %dx
    sysretq
    iretq
    hlt
    sti
    fxsave (%rax)
    xrstor 8(%rbx)
    rdfsbase %rax
    wrgsbase %r11
    pushfq
    popfq
.irp n,0,1,2
    stub \n
.endr
tab:
    .irp n,0,1,2
    .quad stub\n
    .endr
