#ifndef ASTRAOS_MM_VMM_H
#define ASTRAOS_MM_VMM_H

#include <stdbool.h>
#include <stdint.h>

#define VMM_PAGE_SIZE 4096ULL

#define VMM_PAGE_PRESENT        (1ULL << 0)
#define VMM_PAGE_WRITABLE       (1ULL << 1)
#define VMM_PAGE_USER           (1ULL << 2)
#define VMM_PAGE_WRITE_THROUGH  (1ULL << 3)
#define VMM_PAGE_CACHE_DISABLE  (1ULL << 4)
#define VMM_PAGE_GLOBAL         (1ULL << 8)

/*
 * Reserved virtual arena: 1 GiB, split into 4 KiB pages.
 * Region free releases only the virtual reservation; callers must unmap
 * pages before releasing a region.
 */
#define VMM_REGION_BASE         0x0000500000000000ULL
#define VMM_REGION_SIZE         0x40000000ULL
#define VMM_REGION_PAGE_COUNT   (VMM_REGION_SIZE / VMM_PAGE_SIZE)

bool vmm_init(uint64_t hhdm_offset);
bool vmm_map(uint64_t virtual_address, uint64_t physical_address,
             uint64_t flags);
bool vmm_unmap(uint64_t virtual_address, uint64_t *physical_address);

bool vmm_region_alloc(uint64_t page_count, uint64_t *virtual_address);
bool vmm_region_free(uint64_t virtual_address, uint64_t page_count);

/* Allocate and own both the virtual region and its physical pages. */
bool vmm_alloc(uint64_t page_count, uint64_t flags,
               uint64_t *virtual_address);
bool vmm_free(uint64_t virtual_address, uint64_t page_count);

#endif
