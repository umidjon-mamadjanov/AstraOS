#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <limine.h>
#include "arch/x86_64/gdt.h"
#include "arch/x86_64/interrupts.h"
#include "mm/pmm.h"
#include "mm/vmm.h"
#include "mm/heap.h"

/* AstraOS Kernel 0.1.0-dev: initial x86_64 boot bring-up prototype. */

#define COM1 0x3F8

__attribute__((used, section(".limine_requests")))
static volatile uint64_t limine_base_revision[] = LIMINE_BASE_REVISION(3);

__attribute__((used, section(".limine_requests")))
static volatile struct limine_memmap_request memmap_request = {
    .id = LIMINE_MEMMAP_REQUEST_ID,
    .revision = 0
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_framebuffer_request framebuffer_request = {
    .id = LIMINE_FRAMEBUFFER_REQUEST_ID,
    .revision = 0
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_hhdm_request hhdm_request = {
    .id = LIMINE_HHDM_REQUEST_ID,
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

    if (memmap_request.response == NULL) {
        serial_write("[ERROR] Limine memory map response is missing\n");
        halt_forever();
    }

    if (!pmm_init(memmap_request.response->entries,
                  memmap_request.response->entry_count)) {
        serial_write("[ERROR] Physical memory manager initialization failed\n");
        halt_forever();
    }

    const struct pmm_stats initial_stats = pmm_get_stats();
    serial_write("[PMM] Bitmap allocator initialized (4 GiB address limit)\n");

    const uint64_t page_a = pmm_alloc();
    const uint64_t page_b = pmm_alloc();
    const uint64_t page_c = pmm_alloc();

    if (page_a == 0 || page_b == 0 || page_c == 0 ||
        page_a == page_b || page_a == page_c || page_b == page_c ||
        (page_a % PMM_PAGE_SIZE) != 0 ||
        (page_b % PMM_PAGE_SIZE) != 0 ||
        (page_c % PMM_PAGE_SIZE) != 0) {
        serial_write("[ERROR] PMM allocation test failed\n");
        halt_forever();
    }

    if (!pmm_free(page_b)) {
        serial_write("[ERROR] PMM free test failed\n");
        halt_forever();
    }

    const uint64_t page_d = pmm_alloc();
    if (page_d != page_b) {
        serial_write("[ERROR] PMM first-fit reuse test failed\n");
        halt_forever();
    }

    if (!pmm_free(page_a) || !pmm_free(page_c) ||
        !pmm_free(page_d) || pmm_free(page_d)) {
        serial_write("[ERROR] PMM release/double-free test failed\n");
        halt_forever();
    }

    const struct pmm_stats final_stats = pmm_get_stats();
    if (final_stats.free_pages != initial_stats.free_pages ||
        final_stats.managed_pages != initial_stats.managed_pages) {
        serial_write("[ERROR] PMM accounting invariant failed\n");
        halt_forever();
    }

    serial_write("[PMM] Allocated 3 pages, reused 1, freed all 3\n");
    serial_write("[PMM] Double-free protection passed\n");
    serial_write("[PMM] Free-page accounting invariant passed\n");

    if (hhdm_request.response == NULL) {
        serial_write("[ERROR] Limine HHDM response is missing\n");
        halt_forever();
    }

    if (!vmm_init(hhdm_request.response->offset)) {
        serial_write("[ERROR] Virtual memory manager initialization failed\n");
        halt_forever();
    }
    serial_write("[VMM] Existing Limine page tables attached via HHDM\n");

    uint64_t region_a = 0;
    uint64_t region_b = 0;
    uint64_t region_c = 0;
    if (!vmm_region_alloc(3, &region_a) ||
        !vmm_region_alloc(2, &region_b) ||
        region_a != VMM_REGION_BASE ||
        region_b != VMM_REGION_BASE + 3ULL * VMM_PAGE_SIZE ||
        vmm_region_alloc(0, &region_c) ||
        vmm_region_alloc(1, NULL) ||
        vmm_region_alloc(VMM_REGION_PAGE_COUNT + 1ULL, &region_c)) {
        serial_write("[ERROR] VMM region allocation test failed\n");
        halt_forever();
    }

    if (!vmm_region_free(region_a, 3) ||
        vmm_region_free(region_a, 3) ||
        !vmm_region_alloc(3, &region_c) ||
        region_c != region_a ||
        !vmm_region_free(region_b, 2) ||
        !vmm_region_free(region_c, 3) ||
        vmm_region_free(VMM_REGION_BASE, VMM_REGION_PAGE_COUNT + 1ULL)) {
        serial_write("[ERROR] VMM region release/reuse test failed\n");
        halt_forever();
    }
    serial_write("[VMM] Virtual region allocation, reuse and bounds tests passed\n");

    uint64_t owned_region = 0;
    if (!vmm_alloc(3, VMM_PAGE_WRITABLE, &owned_region) ||
        owned_region != VMM_REGION_BASE ||
        vmm_region_free(owned_region, 3)) {
        serial_write("[ERROR] Integrated VMM allocation failed\n");
        halt_forever();
    }

    volatile uint64_t *owned_memory =
        (volatile uint64_t *)(uintptr_t)owned_region;
    if (owned_memory[0] != 0 ||
        owned_memory[PMM_PAGE_SIZE / sizeof(uint64_t)] != 0 ||
        owned_memory[2ULL * PMM_PAGE_SIZE / sizeof(uint64_t)] != 0) {
        serial_write("[ERROR] VMM allocated pages were not zeroed\n");
        halt_forever();
    }
    owned_memory[0] = 0x41535452414F534FULL;
    owned_memory[PMM_PAGE_SIZE / sizeof(uint64_t)] = 0x504D4D564D4D3031ULL;
    owned_memory[2ULL * PMM_PAGE_SIZE / sizeof(uint64_t)] = 0x5445535450415353ULL;

    if (owned_memory[0] != 0x41535452414F534FULL ||
        owned_memory[PMM_PAGE_SIZE / sizeof(uint64_t)] != 0x504D4D564D4D3031ULL ||
        owned_memory[2ULL * PMM_PAGE_SIZE / sizeof(uint64_t)] != 0x5445535450415353ULL ||
        !vmm_free(owned_region, 3) ||
        vmm_free(owned_region, 3)) {
        serial_write("[ERROR] Integrated VMM free/read-write test failed\n");
        halt_forever();
    }

    const struct pmm_stats after_owned_free = pmm_get_stats();
    uint64_t reused_owned_region = 0;
    if (!vmm_alloc(3, VMM_PAGE_WRITABLE, &reused_owned_region) ||
        reused_owned_region != owned_region ||
        !vmm_free(reused_owned_region, 3)) {
        serial_write("[ERROR] Integrated VMM reuse test failed\n");
        halt_forever();
    }

    const struct pmm_stats after_owned_reuse = pmm_get_stats();
    if (after_owned_reuse.free_pages != after_owned_free.free_pages) {
        serial_write("[ERROR] Integrated VMM physical-page accounting failed\n");
        halt_forever();
    }
    serial_write("[VMM] Integrated physical/virtual allocation and free passed\n");
    serial_write("[VMM] Owned-region protection and reuse passed\n");

    const struct pmm_stats heap_pmm_before = pmm_get_stats();
    if (!heap_init() || kmalloc(0) != NULL ||
        kcalloc(0, sizeof(uint64_t)) != NULL ||
        kcalloc(SIZE_MAX, 2) != NULL) {
        serial_write("[ERROR] Kernel heap initialization/input tests failed\n");
        halt_forever();
    }

    uint8_t *heap_a = (uint8_t *)kmalloc(13);
    uint8_t *heap_b = (uint8_t *)kmalloc(100);
    uint8_t *heap_c = (uint8_t *)kmalloc(5000);
    if (heap_a == NULL || heap_b == NULL || heap_c == NULL ||
        ((uintptr_t)heap_a & 15ULL) != 0 ||
        ((uintptr_t)heap_b & 15ULL) != 0 ||
        ((uintptr_t)heap_c & 15ULL) != 0) {
        serial_write("[ERROR] Kernel heap allocation/alignment failed\n");
        halt_forever();
    }

    heap_a[0] = 0xA1;
    heap_b[0] = 0xB2;
    heap_c[0] = 0xC3;
    if (!kfree(heap_b) || kfree(heap_b)) {
        serial_write("[ERROR] Kernel heap double-free protection failed\n");
        halt_forever();
    }

    uint8_t *heap_d = (uint8_t *)kmalloc(64);
    if (heap_d == NULL || ((uintptr_t)heap_d & 15ULL) != 0 ||
        !kfree(heap_a) || !kfree(heap_d) || !kfree(heap_c)) {
        serial_write("[ERROR] Kernel heap free/coalescing failed\n");
        halt_forever();
    }

    struct heap_stats heap_stats_after_coalesce = heap_get_stats();
    if (heap_stats_after_coalesce.extent_count != 0 ||
        heap_stats_after_coalesce.allocated_blocks != 0) {
        serial_write("[ERROR] Kernel heap did not release an empty extent\n");
        halt_forever();
    }

    uint32_t *heap_zero = (uint32_t *)kcalloc(32, sizeof(uint32_t));
    if (heap_zero == NULL) {
        serial_write("[ERROR] Kernel heap calloc failed\n");
        halt_forever();
    }
    for (uint64_t i = 0; i < 32; ++i) {
        if (heap_zero[i] != 0) {
            serial_write("[ERROR] Kernel heap calloc did not zero memory\n");
            halt_forever();
        }
    }
    if (!kfree(heap_zero)) {
        serial_write("[ERROR] Kernel heap calloc free failed\n");
        halt_forever();
    }

    uint8_t *heap_resize = (uint8_t *)kmalloc(32);
    if (heap_resize == NULL) {
        serial_write("[ERROR] Kernel heap realloc setup failed\n");
        halt_forever();
    }
    for (uint64_t i = 0; i < 32; ++i) {
        heap_resize[i] = (uint8_t)(i ^ 0x5A);
    }

    uint8_t *heap_resized = (uint8_t *)krealloc(heap_resize, 20000);
    if (heap_resized == NULL) {
        serial_write("[ERROR] Kernel heap realloc growth failed\n");
        halt_forever();
    }
    for (uint64_t i = 0; i < 32; ++i) {
        if (heap_resized[i] != (uint8_t)(i ^ 0x5A)) {
            serial_write("[ERROR] Kernel heap realloc copy failed\n");
            halt_forever();
        }
    }
    if (krealloc(heap_resized, 0) != NULL) {
        serial_write("[ERROR] Kernel heap realloc-to-zero failed\n");
        halt_forever();
    }

    const struct heap_stats heap_final_stats = heap_get_stats();
    const struct pmm_stats heap_pmm_after = pmm_get_stats();
    if (heap_final_stats.extent_count != 0 ||
        heap_final_stats.allocated_blocks != 0 ||
        heap_pmm_after.free_pages != heap_pmm_before.free_pages) {
        serial_write("[ERROR] Kernel heap cleanup/accounting invariant failed\n");
        halt_forever();
    }

    serial_write("[HEAP] kmalloc alignment and coalescing passed\n");
    serial_write("[HEAP] kcalloc zeroing and overflow checks passed\n");
    serial_write("[HEAP] krealloc growth and data preservation passed\n");
    serial_write("[HEAP] kfree release and PMM accounting passed\n");

    const uint64_t test_page = pmm_alloc();
    const uint64_t test_virtual_address = 0x0000400000000000ULL;
    const struct pmm_stats before_invalid_vmm_tests = pmm_get_stats();

    if (test_page == 0 ||
        vmm_map(test_virtual_address + 1ULL, test_page, VMM_PAGE_WRITABLE) ||
        vmm_map(0x0000800000000000ULL, test_page, VMM_PAGE_WRITABLE) ||
        vmm_map(test_virtual_address, test_page, 1ULL << 63U) ||
        vmm_unmap(test_virtual_address + VMM_PAGE_SIZE, NULL)) {
        serial_write("[ERROR] VMM invalid-input validation failed\n");
        halt_forever();
    }

    const struct pmm_stats after_invalid_vmm_tests = pmm_get_stats();
    if (after_invalid_vmm_tests.free_pages !=
        before_invalid_vmm_tests.free_pages) {
        serial_write("[ERROR] Invalid VMM calls leaked page-table pages\n");
        halt_forever();
    }
    serial_write("[VMM] Invalid address/flag validation passed\n");

    if (!vmm_map(test_virtual_address, test_page, VMM_PAGE_WRITABLE)) {
        serial_write("[ERROR] VMM map test failed\n");
        halt_forever();
    }

    volatile uint64_t *test_mapping =
        (volatile uint64_t *)(uintptr_t)test_virtual_address;
    *test_mapping = 0x41535452414F534FULL;
    if (*test_mapping != 0x41535452414F534FULL) {
        serial_write("[ERROR] VMM mapped-page read/write test failed\n");
        halt_forever();
    }

    if (vmm_map(test_virtual_address, test_page, VMM_PAGE_WRITABLE)) {
        serial_write("[ERROR] VMM duplicate mapping was not rejected\n");
        halt_forever();
    }

    uint64_t unmapped_page = 0;
    if (!vmm_unmap(test_virtual_address, &unmapped_page) ||
        unmapped_page != test_page ||
        !pmm_free(test_page)) {
        serial_write("[ERROR] VMM unmap/release test failed\n");
        halt_forever();
    }

    serial_write("[VMM] 4-level page mapping and unmapping passed\n");
    serial_write("[VMM] Duplicate mapping protection passed\n");
    serial_write("[OK] AstraOS kernel reached main entry\n");
    halt_forever();
}
