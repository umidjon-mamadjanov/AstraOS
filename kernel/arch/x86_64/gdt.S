.section .text
.global gdt_load
.type gdt_load, @function

/* Temporary serial checkpoints: A=entry, B=after LGDT,
   C=after far return, D=after segment reload. */
.macro GDT_MARK value
    movw $0x3F8, %dx
    movb $\value, %al
    outb %al, %dx
.endm

gdt_load:
    GDT_MARK 65
    lgdt (%rdi)
    GDT_MARK 66

    /* Reload CS through a far return, then reload kernel data segments. */
    pushq $0x08
    leaq 1f(%rip), %rax
    pushq %rax
    lretq
1:
    GDT_MARK 67
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    xorw %ax, %ax
    movw %ax, %fs
    movw %ax, %gs
    GDT_MARK 68
    ret
.size gdt_load, .-gdt_load

.section .note.GNU-stack,"",@progbits
