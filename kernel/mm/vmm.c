#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "mm/pmm.h"
#include "mm/vmm.h"

#define PAGE_ENTRY_ADDRESS_MASK 0x000FFFFFFFFFF000ULL
#define PAGE_ENTRY_PRESENT      (1ULL << 0)
#define PAGE_ENTRY_WRITABLE     (1ULL << 1)
#define PAGE_ENTRY_USER         (1ULL << 2)
#define PAGE_ENTRY_LARGE        (1ULL << 7)
#define PAGE_TABLE_ENTRIES      512ULL
#define VMM_ALLOWED_FLAGS       (VMM_PAGE_PRESENT | VMM_PAGE_WRITABLE | \
                                 VMM_PAGE_USER | VMM_PAGE_WRITE_THROUGH | \
                                 VMM_PAGE_CACHE_DISABLE | VMM_PAGE_GLOBAL)

struct created_table {
    uint64_t *parent;
    uint16_t index;
    uint64_t physical;
};

#define VMM_REGION_BITMAP_WORDS (VMM_REGION_PAGE_COUNT / 64ULL)

static uint64_t hhdm_offset;
static uint64_t root_table_physical;
static uint64_t region_bitmap[VMM_REGION_BITMAP_WORDS];
static uint64_t owned_bitmap[VMM_REGION_BITMAP_WORDS];
static uint64_t region_search_hint;
static bool initialized;

static bool region_page_is_used(uint64_t page_index) {
    const uint64_t word = page_index / 64ULL;
    const uint64_t bit = page_index % 64ULL;
    return (region_bitmap[word] & (1ULL << bit)) != 0;
}

static void region_page_set(uint64_t page_index) {
    const uint64_t word = page_index / 64ULL;
    const uint64_t bit = page_index % 64ULL;
    region_bitmap[word] |= 1ULL << bit;
}

static void region_page_clear(uint64_t page_index) {
    const uint64_t word = page_index / 64ULL;
    const uint64_t bit = page_index % 64ULL;
    region_bitmap[word] &= ~(1ULL << bit);
}


static bool owned_page_is_set(uint64_t page_index) {
    return (owned_bitmap[page_index / 64ULL] &
            (1ULL << (page_index % 64ULL))) != 0;
}

static void owned_page_set(uint64_t page_index) {
    owned_bitmap[page_index / 64ULL] |= 1ULL << (page_index % 64ULL);
}

static void owned_page_clear(uint64_t page_index) {
    owned_bitmap[page_index / 64ULL] &= ~(1ULL << (page_index % 64ULL));
}

static bool region_range_valid(uint64_t address, uint64_t count,
                               uint64_t *first_page) {
    if (count == 0 || count > VMM_REGION_PAGE_COUNT ||
        address < VMM_REGION_BASE ||
        (address & (VMM_PAGE_SIZE - 1ULL)) != 0) {
        return false;
    }

    const uint64_t offset = address - VMM_REGION_BASE;
    if (offset >= VMM_REGION_SIZE) {
        return false;
    }

    const uint64_t first = offset / VMM_PAGE_SIZE;
    if (first > VMM_REGION_PAGE_COUNT - count) {
        return false;
    }

    *first_page = first;
    return true;
}

static uint64_t *table_from_physical(uint64_t physical);

static bool lookup_mapping(uint64_t address, uint64_t *physical_address) {
    const uint16_t i4 = (uint16_t)((address >> 39U) & 0x1FFU);
    const uint16_t i3 = (uint16_t)((address >> 30U) & 0x1FFU);
    const uint16_t i2 = (uint16_t)((address >> 21U) & 0x1FFU);
    const uint16_t i1 = (uint16_t)((address >> 12U) & 0x1FFU);

    uint64_t *pml4 = table_from_physical(root_table_physical);
    if (pml4 == NULL || (pml4[i4] & PAGE_ENTRY_PRESENT) == 0) return false;

    uint64_t *pdpt = table_from_physical(pml4[i4]);
    if (pdpt == NULL || (pdpt[i3] & PAGE_ENTRY_PRESENT) == 0 ||
        (pdpt[i3] & PAGE_ENTRY_LARGE) != 0) return false;

    uint64_t *pd = table_from_physical(pdpt[i3]);
    if (pd == NULL || (pd[i2] & PAGE_ENTRY_PRESENT) == 0 ||
        (pd[i2] & PAGE_ENTRY_LARGE) != 0) return false;

    uint64_t *pt = table_from_physical(pd[i2]);
    if (pt == NULL || (pt[i1] & PAGE_ENTRY_PRESENT) == 0) return false;

    if (physical_address != NULL) {
        *physical_address = pt[i1] & PAGE_ENTRY_ADDRESS_MASK;
    }
    return true;
}

static bool find_region_run(uint64_t begin, uint64_t end,
                            uint64_t page_count, uint64_t *first_page) {
    if (begin >= end || page_count > end - begin) {
        return false;
    }

    uint64_t candidate = begin;
    while (candidate <= end - page_count) {
        uint64_t offset = 0;
        while (offset < page_count &&
               !region_page_is_used(candidate + offset)) {
            ++offset;
        }

        if (offset == page_count) {
            *first_page = candidate;
            return true;
        }

        candidate += offset + 1ULL;
    }

    return false;
}

static bool is_canonical(uint64_t address) {
    const uint64_t upper = address >> 48U;
    const bool sign = ((address >> 47U) & 1U) != 0;
    return sign ? upper == 0xFFFFU : upper == 0;
}

static bool physical_to_virtual(uint64_t physical, uint64_t **virtual_address) {
    if (physical > UINT64_MAX - hhdm_offset) {
        return false;
    }

    const uint64_t address = hhdm_offset + physical;
    if (!is_canonical(address)) {
        return false;
    }

    *virtual_address = (uint64_t *)(uintptr_t)address;
    return true;
}

static uint64_t *table_from_physical(uint64_t physical) {
    uint64_t *table = NULL;
    if (!physical_to_virtual(physical & PAGE_ENTRY_ADDRESS_MASK, &table)) {
        return NULL;
    }
    return table;
}

static uint64_t allocate_table(void) {
    const uint64_t physical = pmm_alloc();
    if (physical == 0) {
        return 0;
    }

    uint64_t *table = NULL;
    if (!physical_to_virtual(physical, &table)) {
        (void)pmm_free(physical);
        return 0;
    }

    for (uint64_t i = 0; i < PAGE_TABLE_ENTRIES; ++i) {
        table[i] = 0;
    }

    return physical;
}

static bool get_or_create_table(uint64_t *parent, uint16_t index,
                                bool user_access, bool writable_access,
                                uint64_t **child,
                                struct created_table *created,
                                size_t *created_count) {
    uint64_t entry = parent[index];

    if ((entry & PAGE_ENTRY_PRESENT) == 0) {
        const uint64_t physical = allocate_table();
        if (physical == 0) {
            return false;
        }

        entry = physical | PAGE_ENTRY_PRESENT;
        if (writable_access) {
            entry |= PAGE_ENTRY_WRITABLE;
        }
        if (user_access) {
            entry |= PAGE_ENTRY_USER;
        }

        parent[index] = entry;
        created[*created_count].parent = parent;
        created[*created_count].index = index;
        created[*created_count].physical = physical;
        ++(*created_count);
    } else {
        if ((entry & PAGE_ENTRY_LARGE) != 0) {
            return false;
        }

        /*
         * Parent permissions are never silently widened. A caller must not
         * weaken protections that may apply to existing sibling mappings.
         */
        if (writable_access && (entry & PAGE_ENTRY_WRITABLE) == 0) {
            return false;
        }
        if (user_access && (entry & PAGE_ENTRY_USER) == 0) {
            return false;
        }
    }

    *child = table_from_physical(entry);
    return *child != NULL;
}

static void rollback_created_tables(struct created_table *created,
                                    size_t created_count) {
    while (created_count > 0) {
        --created_count;
        created[created_count].parent[created[created_count].index] = 0;
        (void)pmm_free(created[created_count].physical);
    }
}

bool vmm_init(uint64_t offset) {
    if (initialized || (offset & (VMM_PAGE_SIZE - 1ULL)) != 0 ||
        !is_canonical(offset)) {
        return false;
    }

    uint64_t cr3;
    __asm__ volatile ("mov %%cr3, %0" : "=r"(cr3));
    root_table_physical = cr3 & PAGE_ENTRY_ADDRESS_MASK;
    if (root_table_physical == 0) {
        return false;
    }

    hhdm_offset = offset;

    for (uint64_t i = 0; i < VMM_REGION_BITMAP_WORDS; ++i) {
        region_bitmap[i] = 0;
        owned_bitmap[i] = 0;
    }
    region_search_hint = 0;

    uint64_t *root = table_from_physical(root_table_physical);
    if (root == NULL) {
        return false;
    }

    initialized = true;
    return true;
}

bool vmm_map(uint64_t virtual_address, uint64_t physical_address,
             uint64_t flags) {
    if (!initialized || !is_canonical(virtual_address) ||
        (virtual_address & (VMM_PAGE_SIZE - 1ULL)) != 0 ||
        (physical_address & (VMM_PAGE_SIZE - 1ULL)) != 0 ||
        (physical_address & ~PAGE_ENTRY_ADDRESS_MASK) != 0 ||
        (flags & ~VMM_ALLOWED_FLAGS) != 0) {
        return false;
    }

    const bool user_access = (flags & VMM_PAGE_USER) != 0;
    const bool writable_access = (flags & VMM_PAGE_WRITABLE) != 0;
    const uint16_t pml4_index = (uint16_t)((virtual_address >> 39U) & 0x1FFU);
    const uint16_t pdpt_index = (uint16_t)((virtual_address >> 30U) & 0x1FFU);
    const uint16_t pd_index = (uint16_t)((virtual_address >> 21U) & 0x1FFU);
    const uint16_t pt_index = (uint16_t)((virtual_address >> 12U) & 0x1FFU);

    struct created_table created[3];
    size_t created_count = 0;
    uint64_t *pml4 = table_from_physical(root_table_physical);
    uint64_t *pdpt = NULL;
    uint64_t *pd = NULL;
    uint64_t *pt = NULL;

    if (pml4 == NULL ||
        !get_or_create_table(pml4, pml4_index, user_access, writable_access,
                             &pdpt, created, &created_count) ||
        !get_or_create_table(pdpt, pdpt_index, user_access, writable_access,
                             &pd, created, &created_count) ||
        !get_or_create_table(pd, pd_index, user_access, writable_access,
                             &pt, created, &created_count)) {
        rollback_created_tables(created, created_count);
        return false;
    }

    if ((pt[pt_index] & PAGE_ENTRY_PRESENT) != 0) {
        rollback_created_tables(created, created_count);
        return false;
    }

    uint64_t entry_flags = PAGE_ENTRY_PRESENT;
    if (writable_access) {
        entry_flags |= PAGE_ENTRY_WRITABLE;
    }
    if (user_access) {
        entry_flags |= PAGE_ENTRY_USER;
    }
    if ((flags & VMM_PAGE_WRITE_THROUGH) != 0) {
        entry_flags |= (1ULL << 3);
    }
    if ((flags & VMM_PAGE_CACHE_DISABLE) != 0) {
        entry_flags |= (1ULL << 4);
    }
    if ((flags & VMM_PAGE_GLOBAL) != 0) {
        entry_flags |= (1ULL << 8);
    }

    pt[pt_index] = (physical_address & PAGE_ENTRY_ADDRESS_MASK) | entry_flags;
    __asm__ volatile ("invlpg (%0)" : : "r"(virtual_address) : "memory");
    return true;
}

bool vmm_unmap(uint64_t virtual_address, uint64_t *physical_address) {
    if (!initialized || !is_canonical(virtual_address) ||
        (virtual_address & (VMM_PAGE_SIZE - 1ULL)) != 0) {
        return false;
    }

    uint64_t mapped_physical = 0;
    if (!lookup_mapping(virtual_address, &mapped_physical)) {
        return false;
    }

    const uint16_t i4 = (uint16_t)((virtual_address >> 39U) & 0x1FFU);
    const uint16_t i3 = (uint16_t)((virtual_address >> 30U) & 0x1FFU);
    const uint16_t i2 = (uint16_t)((virtual_address >> 21U) & 0x1FFU);
    const uint16_t i1 = (uint16_t)((virtual_address >> 12U) & 0x1FFU);

    uint64_t *pml4 = table_from_physical(root_table_physical);
    uint64_t *pdpt = table_from_physical(pml4[i4]);
    uint64_t *pd = table_from_physical(pdpt[i3]);
    uint64_t *pt = table_from_physical(pd[i2]);

    pt[i1] = 0;
    __asm__ volatile ("invlpg (%0)" : : "r"(virtual_address) : "memory");

    if (physical_address != NULL) {
        *physical_address = mapped_physical;
    }
    return true;
}

bool vmm_region_alloc(uint64_t page_count, uint64_t *virtual_address) {
    if (!initialized || virtual_address == NULL || page_count == 0 ||
        page_count > VMM_REGION_PAGE_COUNT) {
        return false;
    }

    uint64_t first_page = 0;
    bool found = find_region_run(region_search_hint, VMM_REGION_PAGE_COUNT,
                                 page_count, &first_page);

    if (!found && region_search_hint != 0) {
        found = find_region_run(0, VMM_REGION_PAGE_COUNT, page_count,
                                &first_page);
    }

    if (!found) {
        return false;
    }

    for (uint64_t i = 0; i < page_count; ++i) {
        region_page_set(first_page + i);
    }

    region_search_hint = first_page + page_count;
    if (region_search_hint == VMM_REGION_PAGE_COUNT) {
        region_search_hint = 0;
    }

    *virtual_address = VMM_REGION_BASE + first_page * VMM_PAGE_SIZE;
    return true;
}

bool vmm_region_free(uint64_t virtual_address, uint64_t page_count) {
    uint64_t first_page = 0;
    if (!initialized ||
        !region_range_valid(virtual_address, page_count, &first_page)) {
        return false;
    }

    for (uint64_t i = 0; i < page_count; ++i) {
        if (!region_page_is_used(first_page + i) ||
            owned_page_is_set(first_page + i) ||
            lookup_mapping(virtual_address + i * VMM_PAGE_SIZE, NULL)) {
            return false;
        }
    }

    for (uint64_t i = 0; i < page_count; ++i) {
        region_page_clear(first_page + i);
    }

    if (first_page < region_search_hint) {
        region_search_hint = first_page;
    }
    return true;
}

bool vmm_alloc(uint64_t page_count, uint64_t flags,
               uint64_t *virtual_address) {
    if (!initialized || virtual_address == NULL || page_count == 0 ||
        page_count > VMM_REGION_PAGE_COUNT ||
        (flags & ~VMM_ALLOWED_FLAGS) != 0) {
        return false;
    }

    uint64_t base = 0;
    if (!vmm_region_alloc(page_count, &base)) {
        return false;
    }

    uint64_t mapped_count = 0;
    for (uint64_t i = 0; i < page_count; ++i) {
        const uint64_t physical = pmm_alloc();
        if (physical == 0) {
            goto rollback;
        }

        uint64_t *physical_memory = NULL;
        if (!physical_to_virtual(physical, &physical_memory)) {
            (void)pmm_free(physical);
            goto rollback;
        }
        for (uint64_t word = 0; word < VMM_PAGE_SIZE / sizeof(uint64_t); ++word) {
            physical_memory[word] = 0;
        }

        const uint64_t virtual_page = base + i * VMM_PAGE_SIZE;
        if (!vmm_map(virtual_page, physical, flags)) {
            (void)pmm_free(physical);
            goto rollback;
        }
        ++mapped_count;
    }

    const uint64_t first_page = (base - VMM_REGION_BASE) / VMM_PAGE_SIZE;
    for (uint64_t i = 0; i < page_count; ++i) {
        owned_page_set(first_page + i);
    }

    *virtual_address = base;
    return true;

rollback:
    while (mapped_count > 0) {
        --mapped_count;
        uint64_t physical = 0;
        const uint64_t virtual_page = base + mapped_count * VMM_PAGE_SIZE;
        if (vmm_unmap(virtual_page, &physical)) {
            (void)pmm_free(physical);
        }
    }
    (void)vmm_region_free(base, page_count);
    return false;
}

bool vmm_free(uint64_t virtual_address, uint64_t page_count) {
    uint64_t first_page = 0;
    if (!initialized ||
        !region_range_valid(virtual_address, page_count, &first_page)) {
        return false;
    }

    /* Preflight every page before mutating the allocation. */
    for (uint64_t i = 0; i < page_count; ++i) {
        const uint64_t page_index = first_page + i;
        const uint64_t virtual_page = virtual_address + i * VMM_PAGE_SIZE;
        if (!region_page_is_used(page_index) ||
            !owned_page_is_set(page_index) ||
            !lookup_mapping(virtual_page, NULL)) {
            return false;
        }
    }

    for (uint64_t i = 0; i < page_count; ++i) {
        uint64_t physical = 0;
        const uint64_t virtual_page = virtual_address + i * VMM_PAGE_SIZE;
        if (!vmm_unmap(virtual_page, &physical) || !pmm_free(physical)) {
            return false;
        }
    }

    for (uint64_t i = 0; i < page_count; ++i) {
        owned_page_clear(first_page + i);
    }
    return vmm_region_free(virtual_address, page_count);
}
