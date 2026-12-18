#ifndef ASTRAOS_MM_PMM_H
#define ASTRAOS_MM_PMM_H

#include <stdbool.h>
#include <stdint.h>

#define PMM_PAGE_SIZE 4096ULL
#define PMM_MAX_PHYSICAL_ADDRESS 0x100000000ULL

struct limine_memmap_entry;

struct pmm_stats {
    uint64_t managed_pages;
    uint64_t free_pages;
};

bool pmm_init(struct limine_memmap_entry **entries, uint64_t entry_count);
uint64_t pmm_alloc(void);
bool pmm_free(uint64_t physical_address);
struct pmm_stats pmm_get_stats(void);

#endif
