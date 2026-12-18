#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <limine.h>
#include "arch/x86_64/gdt.h"
#include "arch/x86_64/interrupts.h"

/* AstraOS Kernel 0.1.0-dev: initial x86_64 boot bring-up prototype. */

#define COM1 0x3F8

__attribute__((used, section(".limine_requests")))
static volatile uint64_t limine_base_revision[] = LIMINE_BASE_REVISION(3);

__attribute__((used, section(".limine_requests")))
static volatile struct limine_framebuffer_request framebuffer_request = {
    .id = LIMINE_FRAMEBUFFER_REQUEST_ID,
    .revision = 0
};

__attribute__((used, section(".limine_requests_start")))
static volatile uint64_t limine_requests_start_marker[] =
    LIMINE_REQUESTS_START_MARKER;

__attribute__((used, section(".limine_requests_end")))
static volatile uint64_t limine_requests_end_marker[] =
    LIMINE_REQUESTS_END_MARKER;

static inline void outb(uint16_t port, uint8_t value) {
    __asm__ volatile ("outb %0, %1" : : "a"(value), "Nd"(port));
}

static inline uint8_t inb(uint16_t port) {
    uint8_t value;
    __asm__ volatile ("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static void serial_init(void) {
    outb(COM1 + 1, 0x00);
    outb(COM1 + 3, 0x80);
    outb(COM1 + 0, 0x01);
    outb(COM1 + 1, 0x00);
    outb(COM1 + 3, 0x03);
    outb(COM1 + 2, 0xC7);
    outb(COM1 + 4, 0x0B);
}

static void serial_putc(char c) {
    while ((inb(COM1 + 5) & 0x20) == 0) {
        __asm__ volatile ("pause");
    }
    outb(COM1, (uint8_t)c);
}

void serial_write(const char *text) {
    while (*text != '\0') {
        if (*text == '\n') serial_putc('\r');
        serial_putc(*text++);
    }
}

static __attribute__((noreturn)) void halt_forever(void) {
    for (;;) __asm__ volatile ("cli; hlt" ::: "memory");
}

static uint32_t scale_channel(uint8_t value, uint8_t mask_size,
                              uint8_t mask_shift) {
    if (mask_size == 0) return 0;
    const uint64_t max_value = ((uint64_t)1 << mask_size) - 1;
    return (uint32_t)(((uint64_t)value * max_value / 255) << mask_shift);
}

static uint32_t make_pixel(const struct limine_framebuffer *fb,
                           uint8_t red, uint8_t green, uint8_t blue) {
    return scale_channel(red, fb->red_mask_size, fb->red_mask_shift)
         | scale_channel(green, fb->green_mask_size, fb->green_mask_shift)
         | scale_channel(blue, fb->blue_mask_size, fb->blue_mask_shift);
}

static void draw_boot_pattern(struct limine_framebuffer *fb) {
    volatile uint32_t *pixels = (volatile uint32_t *)fb->address;
    const uint64_t stride = fb->pitch / sizeof(uint32_t);

    for (uint64_t y = 0; y < fb->height; ++y) {
        for (uint64_t x = 0; x < fb->width; ++x) {
            const uint8_t blue = (uint8_t)((x * 180) / fb->width);
            const uint8_t green = (uint8_t)((y * 90) / fb->height);
            pixels[y * stride + x] = make_pixel(fb, 8, green, blue);
        }
    }
}

void kmain(void) {
    serial_init();
    serial_write("\n========================================\n");
    serial_write("          AstraOS Kernel 0.1            \n");
    serial_write("========================================\n");

    if (!LIMINE_BASE_REVISION_SUPPORTED(limine_base_revision)) {
        serial_write("[ERROR] Unsupported Limine base revision\n");
        halt_forever();
    }

    serial_write("[BOOT] Limine protocol accepted\n");
    serial_write("[CPU] Target architecture: x86_64\n");

    gdt_init();
    serial_write("[GDT] Kernel GDT loaded\n");

    idt_init();
    serial_write("[IDT] 256 interrupt gates installed; legacy PIC masked\n");

    serial_write("[TEST] Triggering INT3 breakpoint exception\n");
    __asm__ volatile ("int3");
    serial_write("[TEST] INT3 handler returned to kernel\n");

    if (framebuffer_request.response == NULL ||
        framebuffer_request.response->framebuffer_count == 0) {
        serial_write("[WARN] No framebuffer response; serial mode only\n");
    } else {
        struct limine_framebuffer *fb =
            framebuffer_request.response->framebuffers[0];

        if (fb != NULL && fb->address != NULL &&
            fb->memory_model == LIMINE_FRAMEBUFFER_RGB && fb->bpp == 32) {
            draw_boot_pattern(fb);
            serial_write("[FB] Framebuffer initialized\n");
        } else {
            serial_write("[WARN] Unsupported framebuffer format\n");
        }
    }

    serial_write("[OK] AstraOS kernel reached main entry\n");
    serial_write("[TEST] Triggering a deliberate unmapped-page read\n");
    __asm__ volatile (
        "movabs $0x400000000000, %%rax\n"
        "movq (%%rax), %%rax\n"
        :
        :
        : "rax", "memory"
    );

    serial_write("[ERROR] Expected page fault did not occur\n");
    halt_forever();
}
