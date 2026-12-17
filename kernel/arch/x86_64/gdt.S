.section .text
.global gdt_load
.type gdt_load, @function

/* Temporary serial checkpoints identify the exact failing instruction. */
.macro GDT_MARK value
    movw $0x3F8, %dx
    movb $\value, %al
    outb %al, %dx
.endm

gdt_load:
    GDT_MARK 65
    lgdt (%rdi)
    GDT_MARK 66

    /* Reload CS through a far return. */
    pushq $0x08
    leaq 1f(%rip), %rax
    pushq %rax
    lretq
1:
    GDT_MARK 67

    movw $0x10, %ax
    movw %ax, %ds
    GDT_MARK 69
    movw %ax, %es
    GDT_MARK 70
    movw %ax, %ss
    GDT_MARK 71
    xorw %ax, %ax
    movw %ax, %fs
    GDT_MARK 72
    movw %ax, %gs
    GDT_MARK 68
    ret
.size gdt_load, .-gdt_load

.section .note.GNU-stack,"",@progbits
