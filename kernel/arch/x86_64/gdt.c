#include <stdint.h>
#include "arch/x86_64/gdt.h"

struct gdt_pointer {
    uint16_t limit;
    uint64_t base;
} __attribute__((packed));

/*
 * Keep the GDT in writable .data memory. The access byte's accessed bit is
 * pre-set in each usable descriptor so the CPU does not need to modify it
 * while loading CS or a data segment register.
 */
static uint64_t gdt[] = {
    0x0000000000000000ULL,
    0x00AF9B000000FFFFULL, /* Kernel code: present, ring 0, accessed, 64-bit. */
    0x00CF93000000FFFFULL  /* Kernel data: present, ring 0, accessed, writable. */
};

extern void gdt_load(const struct gdt_pointer *pointer);

void gdt_init(void) {
    const struct gdt_pointer pointer = {
        .limit = (uint16_t)(sizeof(gdt) - 1),
        .base = (uint64_t)(uintptr_t)gdt
    };

    gdt_load(&pointer);
}
