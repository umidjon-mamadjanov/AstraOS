#include <stddef.h>
#include <stdint.h>
#include <limine.h>
#include "mm/pmm.h"

/*
 * Bootstrap PMM scope: manage physical pages below 4 GiB.
 * Two bitmaps distinguish usable RAM from currently free RAM.
 */
#define PMM_MAX_PAGES (PMM_MAX_PHYSICAL_ADDRESS / PMM_PAGE_SIZE)
#define PMM_BITMAP_BYTES (PMM_MAX_PAGES / 8ULL)

static uint8_t managed_bitmap[PMM_BITMAP_BYTES];
static uint8_t free_bitmap[PMM_BITMAP_BYTES];
static uint64_t managed_pages;
static uint64_t free_pages;
static bool initialized;

static bool bitmap_test(const uint8_t *bitmap, uint64_t index) {
    return (bitmap[index / 8ULL] & (uint8_t)(1U << (index % 8ULL))) != 0;
}

static void bitmap_set(uint8_t *bitmap, uint64_t index) {
    bitmap[index / 8ULL] |= (uint8_t)(1U << (index % 8ULL));
}

static void bitmap_clear(uint8_t *bitmap, uint64_t index) {
    bitmap[index / 8ULL] &= (uint8_t)~(1U << (index % 8ULL));
}

bool pmm_init(struct limine_memmap_entry **entries, uint64_t entry_count) {
    if (entries == NULL || entry_count == 0 || initialized) {
        return false;
    }

    for (uint64_t i = 0; i < PMM_BITMAP_BYTES; ++i) {
        managed_bitmap[i] = 0;
        free_bitmap[i] = 0;
    }

    managed_pages = 0;
    free_pages = 0;

    for (uint64_t i = 0; i < entry_count; ++i) {
        const struct limine_memmap_entry *entry = entries[i];

        if (entry == NULL || entry->type != LIMINE_MEMMAP_USABLE || entry->length == 0) {
            continue;
        }

        if (entry->base >= PMM_MAX_PHYSICAL_ADDRESS ||
            entry->length > UINT64_MAX - entry->base) {
            continue;
        }

        uint64_t region_end = entry->base + entry->length;
        if (region_end > PMM_MAX_PHYSICAL_ADDRESS) {
            region_end = PMM_MAX_PHYSICAL_ADDRESS;
        }

        uint64_t first_page = entry->base / PMM_PAGE_SIZE;
        if ((entry->base % PMM_PAGE_SIZE) != 0) {
            ++first_page;
        }
        const uint64_t end_page = region_end / PMM_PAGE_SIZE;

        for (uint64_t page = first_page; page < end_page; ++page) {
            /* Keep physical page zero unavailable; zero is the alloc failure value. */
            if (page == 0 || bitmap_test(managed_bitmap, page)) {
                continue;
            }

            bitmap_set(managed_bitmap, page);
            bitmap_set(free_bitmap, page);
            ++managed_pages;
            ++free_pages;
        }
    }

    if (free_pages == 0) {
        return false;
    }

    initialized = true;
    return true;
}

uint64_t pmm_alloc(void) {
    if (!initialized || free_pages == 0) {
        return 0;
    }

    for (uint64_t page = 1; page < PMM_MAX_PAGES; ++page) {
        if (bitmap_test(free_bitmap, page)) {
            bitmap_clear(free_bitmap, page);
            --free_pages;
            return page * PMM_PAGE_SIZE;
        }
    }

    return 0;
}

bool pmm_free(uint64_t physical_address) {
    if (!initialized || physical_address == 0 ||
        (physical_address % PMM_PAGE_SIZE) != 0) {
        return false;
    }

    const uint64_t page = physical_address / PMM_PAGE_SIZE;
    if (page >= PMM_MAX_PAGES ||
        !bitmap_test(managed_bitmap, page) ||
        bitmap_test(free_bitmap, page)) {
        return false;
    }

    bitmap_set(free_bitmap, page);
    ++free_pages;
    return true;
}

struct pmm_stats pmm_get_stats(void) {
    return (struct pmm_stats) {
        .managed_pages = managed_pages,
        .free_pages = free_pages
    };
}
