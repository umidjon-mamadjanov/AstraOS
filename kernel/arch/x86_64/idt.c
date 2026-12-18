#include <stddef.h>
#include <stdint.h>
#include "arch/x86_64/interrupts.h"

#define IDT_ENTRIES 256U
#define KERNEL_CODE_SELECTOR 0x08U
#define INTERRUPT_GATE_FLAGS 0x8EU

struct idt_entry {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t ist;
    uint8_t type_attributes;
    uint16_t offset_middle;
    uint32_t offset_high;
    uint32_t reserved;
} __attribute__((packed));

struct idt_pointer {
    uint16_t limit;
    uint64_t base;
} __attribute__((packed));

static struct idt_entry idt[IDT_ENTRIES];

extern void *isr_stub_table[IDT_ENTRIES];
extern void serial_write(const char *text);

static void idt_set_gate(uint16_t vector, uintptr_t handler) {
    idt[vector] = (struct idt_entry) {
        .offset_low = (uint16_t)(handler & 0xFFFFU),
        .selector = KERNEL_CODE_SELECTOR,
        .ist = 0,
        .type_attributes = INTERRUPT_GATE_FLAGS,
        .offset_middle = (uint16_t)((handler >> 16U) & 0xFFFFU),
        .offset_high = (uint32_t)((handler >> 32U) & 0xFFFFFFFFU),
        .reserved = 0
    };
}

static void pic_disable(void) {
    /* Keep legacy PIC IRQs masked until a real interrupt controller is added. */
    __asm__ volatile ("outb %0, %1" : : "a"((uint8_t)0xFF), "Nd"((uint16_t)0x21));
    __asm__ volatile ("outb %0, %1" : : "a"((uint8_t)0xFF), "Nd"((uint16_t)0xA1));
}

void idt_init(void) {
    __asm__ volatile ("cli" ::: "memory");

    for (uint16_t vector = 0; vector < IDT_ENTRIES; ++vector) {
        idt_set_gate(vector, (uintptr_t)isr_stub_table[vector]);
    }

    pic_disable();

    const struct idt_pointer pointer = {
        .limit = (uint16_t)(sizeof(idt) - 1U),
        .base = (uint64_t)(uintptr_t)idt
    };

    __asm__ volatile ("lidt %0" : : "m"(pointer) : "memory");
}

static const char *exception_name(uint64_t vector) {
    static const char *const names[32] = {
        "#DE Divide Error",
        "#DB Debug",
        "NMI",
        "#BP Breakpoint",
        "#OF Overflow",
        "#BR Bound Range",
        "#UD Invalid Opcode",
        "#NM Device Not Available",
        "#DF Double Fault",
        "Reserved",
        "#TS Invalid TSS",
        "#NP Segment Not Present",
        "#SS Stack-Segment Fault",
        "#GP General Protection Fault",
        "#PF Page Fault",
        "Reserved",
        "#MF x87 Floating-Point",
        "#AC Alignment Check",
        "#MC Machine Check",
        "#XM SIMD Floating-Point",
        "#VE Virtualization Exception",
        "#CP Control Protection",
        "Reserved",
        "Reserved",
        "Reserved",
        "Reserved",
        "Reserved",
        "Reserved",
        "Reserved",
        "#VC VMM Communication",
        "#SX Security Exception",
        "Reserved"
    };

    if (vector >= 32U) {
        return "Non-exception vector";
    }
    return names[vector];
}

void interrupt_dispatch(struct interrupt_frame *frame) {
    if (frame->vector == 3U) {
        serial_write("\n[EXCEPTION] Breakpoint (#BP), vector 3\n");
        return;
    }

    if (frame->vector < 32U) {
        serial_write("\n[EXCEPTION] Fatal CPU exception: ");
        serial_write(exception_name(frame->vector));
        serial_write(". Kernel halted\n");
    } else {
        serial_write("\n[INTERRUPT] Unexpected vector; kernel halted\n");
    }

    for (;;) {
        __asm__ volatile ("cli; hlt" ::: "memory");
    }
}
