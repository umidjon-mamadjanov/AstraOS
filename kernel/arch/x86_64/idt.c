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

static void write_hex(uint64_t value) {
    static const char digits[] = "0123456789ABCDEF";
    char buffer[19] = "0x0000000000000000";
    for (size_t index = 0; index < 16U; ++index) {
        const unsigned shift = (unsigned)((15U - index) * 4U);
        buffer[index + 2U] = digits[(value >> shift) & 0xFU];
    }
    buffer[18] = '\0';
    serial_write(buffer);
}

void interrupt_dispatch(struct interrupt_frame *frame) {
    if (frame->vector == 3U) {
        serial_write("\n[EXCEPTION] Breakpoint (#BP) received. Vector=");
        write_hex(frame->vector);
        serial_write(" Error=");
        write_hex(frame->error_code);
        serial_write(" RIP=");
        write_hex(frame->rip);
        serial_write("\n");
        return;
    }

    serial_write("\n[EXCEPTION] Unhandled CPU exception; system halted. Vector=");
    write_hex(frame->vector);
    serial_write(" Error=");
    write_hex(frame->error_code);
    serial_write(" RIP=");
    write_hex(frame->rip);
    serial_write("\n");
    for (;;) {
        __asm__ volatile ("cli; hlt" ::: "memory");
    }
}
