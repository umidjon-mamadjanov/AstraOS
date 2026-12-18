#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "mm/heap.h"
#include "mm/vmm.h"

#define HEAP_ALIGNMENT       16ULL
#define HEAP_MIN_EXTENT_PAGES 4ULL
#define HEAP_BLOCK_MAGIC     0x415354524148424CULL
#define HEAP_EXTENT_MAGIC    0x4153545241484558ULL
#define HEAP_BLOCK_FREE      0ULL
#define HEAP_BLOCK_ALLOCATED 1ULL

struct heap_extent {
    uint64_t magic;
    uint64_t page_count;
    uint64_t total_size;
    struct heap_extent *next;
};

struct heap_block {
    uint64_t magic;
    uint64_t size;
    uint64_t previous_size;
    uint64_t flags;
    uint64_t requested_size;
    struct heap_block *next_free;
    struct heap_block *previous_free;
    uint64_t reserved;
};

static struct heap_extent *extent_list;
static struct heap_block *free_list;
static bool heap_initialized;

static size_t align_up_size(size_t value) {
    return (value + (size_t)(HEAP_ALIGNMENT - 1ULL)) &
           ~(size_t)(HEAP_ALIGNMENT - 1ULL);
}

static void free_list_remove(struct heap_block *block) {
    if (block->previous_free != NULL) {
        block->previous_free->next_free = block->next_free;
    } else {
        free_list = block->next_free;
    }

    if (block->next_free != NULL) {
        block->next_free->previous_free = block->previous_free;
    }

    block->next_free = NULL;
    block->previous_free = NULL;
}

static void free_list_insert(struct heap_block *block) {
    block->previous_free = NULL;
    block->next_free = free_list;

    if (free_list != NULL) {
        free_list->previous_free = block;
    }

    free_list = block;
}

static struct heap_block *next_block(struct heap_block *block) {
    return (struct heap_block *)((uintptr_t)block + block->size);
}

static struct heap_block *extent_first_block(struct heap_extent *extent) {
    const uintptr_t address = align_up_size(
        (size_t)((uintptr_t)extent + sizeof(*extent)));
    return (struct heap_block *)address;
}

static struct heap_block *extent_sentinel(struct heap_extent *extent) {
    return (struct heap_block *)((uintptr_t)extent +
                                 extent->total_size -
                                 sizeof(struct heap_block));
}

static bool heap_grow(size_t minimum_payload) {
    const size_t metadata_size =
        align_up_size(sizeof(struct heap_extent)) +
        sizeof(struct heap_block) * 2ULL;

    if (minimum_payload > SIZE_MAX - metadata_size) {
        return false;
    }

    size_t required = metadata_size + align_up_size(minimum_payload);
    if (required > SIZE_MAX - (size_t)(VMM_PAGE_SIZE - 1ULL)) {
        return false;
    }

    uint64_t pages = (uint64_t)((required + VMM_PAGE_SIZE - 1ULL) /
                                VMM_PAGE_SIZE);

    if (pages < HEAP_MIN_EXTENT_PAGES) {
        pages = HEAP_MIN_EXTENT_PAGES;
    }
    if (pages > VMM_REGION_PAGE_COUNT) {
        return false;
    }

    uint64_t base = 0;
    if (!vmm_alloc(pages, VMM_PAGE_WRITABLE, &base)) {
        return false;
    }

    struct heap_extent *extent = (struct heap_extent *)(uintptr_t)base;
    extent->magic = HEAP_EXTENT_MAGIC;
    extent->page_count = pages;
    extent->total_size = pages * VMM_PAGE_SIZE;
    extent->next = extent_list;

    struct heap_block *first = extent_first_block(extent);
    struct heap_block *sentinel = extent_sentinel(extent);
    const size_t first_size = (size_t)((uintptr_t)sentinel -
                                       (uintptr_t)first);

    if (first_size < sizeof(struct heap_block) ||
        (first_size & (HEAP_ALIGNMENT - 1ULL)) != 0) {
        (void)vmm_free(base, pages);
        return false;
    }

    first->magic = HEAP_BLOCK_MAGIC;
    first->size = first_size;
    first->previous_size = 0;
    first->flags = HEAP_BLOCK_FREE;
    first->requested_size = 0;
    first->next_free = NULL;
    first->previous_free = NULL;
    first->reserved = 0;

    sentinel->magic = HEAP_BLOCK_MAGIC;
    sentinel->size = 0;
    sentinel->previous_size = first_size;
    sentinel->flags = HEAP_BLOCK_ALLOCATED;
    sentinel->requested_size = 0;
    sentinel->next_free = NULL;
    sentinel->previous_free = NULL;
    sentinel->reserved = 0;

    extent_list = extent;
    free_list_insert(first);
    return true;
}

bool heap_init(void) {
    if (heap_initialized) {
        return false;
    }

    extent_list = NULL;
    free_list = NULL;
    heap_initialized = true;
    return true;
}

void *kmalloc(size_t size) {
    if (!heap_initialized || size == 0 ||
        size > SIZE_MAX - sizeof(struct heap_block) -
                   (size_t)(HEAP_ALIGNMENT - 1ULL)) {
        return NULL;
    }

    const size_t payload_size = align_up_size(size);
    const size_t required_size = sizeof(struct heap_block) + payload_size;

    for (;;) {
        struct heap_block *block = free_list;
        while (block != NULL && block->size < required_size) {
            block = block->next_free;
        }

        if (block == NULL) {
            if (!heap_grow(payload_size)) {
                return NULL;
            }
            continue;
        }

        free_list_remove(block);

        const size_t remainder_size = (size_t)block->size - required_size;
        if (remainder_size >= sizeof(struct heap_block) + HEAP_ALIGNMENT) {
            block->size = required_size;

            struct heap_block *remainder = next_block(block);
            remainder->magic = HEAP_BLOCK_MAGIC;
            remainder->size = remainder_size;
            remainder->previous_size = required_size;
            remainder->flags = HEAP_BLOCK_FREE;
            remainder->requested_size = 0;
            remainder->next_free = NULL;
            remainder->previous_free = NULL;
            remainder->reserved = 0;

            struct heap_block *after_remainder = next_block(remainder);
            after_remainder->previous_size = remainder_size;
            free_list_insert(remainder);
        } else {
            next_block(block)->previous_size = block->size;
        }

        block->flags = HEAP_BLOCK_ALLOCATED;
        block->requested_size = size;
        block->next_free = NULL;
        block->previous_free = NULL;
        block->reserved = 0;

        return (void *)((uintptr_t)block + sizeof(struct heap_block));
    }
}

void *kcalloc(size_t count, size_t size) {
    if (count == 0 || size == 0 || count > SIZE_MAX / size) {
        return NULL;
    }

    const size_t total = count * size;
    void *memory = kmalloc(total);
    if (memory == NULL) {
        return NULL;
    }

    uint8_t *bytes = (uint8_t *)memory;
    for (size_t i = 0; i < total; ++i) {
        bytes[i] = 0;
    }
    return memory;
}

static struct heap_extent *find_extent_for_pointer(uintptr_t pointer) {
    for (struct heap_extent *extent = extent_list;
         extent != NULL; extent = extent->next) {
        const uintptr_t start = (uintptr_t)extent;
        const uintptr_t end = start + extent->total_size;

        if (extent->magic == HEAP_EXTENT_MAGIC &&
            pointer >= start + sizeof(*extent) &&
            pointer < end) {
            return extent;
        }
    }
    return NULL;
}

static bool find_allocated_block(void *pointer,
                                  struct heap_extent **found_extent,
                                  struct heap_block **found_block) {
    const uintptr_t address = (uintptr_t)pointer;
    if (address < sizeof(struct heap_block) ||
        (address & (HEAP_ALIGNMENT - 1ULL)) != 0) {
        return false;
    }

    struct heap_extent *extent = find_extent_for_pointer(address);
    if (extent == NULL) {
        return false;
    }

    struct heap_block *block =
        (struct heap_block *)(address - sizeof(struct heap_block));
    struct heap_block *first = extent_first_block(extent);
    struct heap_block *sentinel = extent_sentinel(extent);

    if ((uintptr_t)block < (uintptr_t)first ||
        (uintptr_t)block >= (uintptr_t)sentinel ||
        ((uintptr_t)block & (HEAP_ALIGNMENT - 1ULL)) != 0 ||
        block->magic != HEAP_BLOCK_MAGIC ||
        block->flags != HEAP_BLOCK_ALLOCATED ||
        block->size < sizeof(struct heap_block) ||
        (block->size & (HEAP_ALIGNMENT - 1ULL)) != 0 ||
        block->size > (uintptr_t)sentinel - (uintptr_t)block ||
        block->requested_size > block->size - sizeof(struct heap_block)) {
        return false;
    }

    *found_extent = extent;
    *found_block = block;
    return true;
}

bool kfree(void *pointer) {
    if (pointer == NULL) {
        return true;
    }
    if (!heap_initialized) {
        return false;
    }

    struct heap_extent *extent = NULL;
    struct heap_block *block = NULL;
    if (!find_allocated_block(pointer, &extent, &block)) {
        return false;
    }

    struct heap_block *first = extent_first_block(extent);
    struct heap_block *sentinel = extent_sentinel(extent);

    block->flags = HEAP_BLOCK_FREE;
    block->requested_size = 0;
    block->next_free = NULL;
    block->previous_free = NULL;

    if (block->previous_size != 0 &&
        block->previous_size <= (uintptr_t)block - (uintptr_t)first &&
        (block->previous_size & (HEAP_ALIGNMENT - 1ULL)) == 0) {
        struct heap_block *previous =
            (struct heap_block *)((uintptr_t)block - block->previous_size);

        if ((uintptr_t)previous >= (uintptr_t)first &&
            previous->magic == HEAP_BLOCK_MAGIC &&
            previous->flags == HEAP_BLOCK_FREE &&
            previous->size == block->previous_size) {
            free_list_remove(previous);
            previous->size += block->size;
            block = previous;
        }
    }

    struct heap_block *next = next_block(block);
    if (next != sentinel && next->magic == HEAP_BLOCK_MAGIC &&
        next->flags == HEAP_BLOCK_FREE) {
        free_list_remove(next);
        block->size += next->size;
    }

    struct heap_block *after = next_block(block);
    after->previous_size = block->size;
    free_list_insert(block);

    if (block == first && after == sentinel) {
        free_list_remove(block);

        struct heap_extent **link = &extent_list;
        while (*link != NULL && *link != extent) {
            link = &(*link)->next;
        }

        if (*link != extent) {
            free_list_insert(block);
            return false;
        }

        *link = extent->next;
        const uint64_t base = (uint64_t)(uintptr_t)extent;
        const uint64_t pages = extent->page_count;

        if (!vmm_free(base, pages)) {
            extent->next = extent_list;
            extent_list = extent;
            free_list_insert(block);
            return false;
        }
    }

    return true;
}

void *krealloc(void *pointer, size_t new_size) {
    if (pointer == NULL) {
        return kmalloc(new_size);
    }
    if (new_size == 0) {
        (void)kfree(pointer);
        return NULL;
    }

    if (!heap_initialized || new_size > SIZE_MAX - sizeof(struct heap_block) -
                                             (size_t)(HEAP_ALIGNMENT - 1ULL)) {
        return NULL;
    }

    struct heap_extent *extent = NULL;
    struct heap_block *block = NULL;
    if (!find_allocated_block(pointer, &extent, &block)) {
        return NULL;
    }
    (void)extent;

    const size_t old_size = (size_t)block->requested_size;
    if (new_size <= block->size - sizeof(struct heap_block)) {
        block->requested_size = new_size;
        return pointer;
    }

    void *replacement = kmalloc(new_size);
    if (replacement == NULL) {
        return NULL;
    }

    uint8_t *source = (uint8_t *)pointer;
    uint8_t *destination = (uint8_t *)replacement;
    const size_t copy_size = old_size < new_size ? old_size : new_size;

    for (size_t i = 0; i < copy_size; ++i) {
        destination[i] = source[i];
    }

    if (!kfree(pointer)) {
        (void)kfree(replacement);
        return NULL;
    }

    return replacement;
}

struct heap_stats heap_get_stats(void) {
    struct heap_stats stats = {0};

    if (!heap_initialized) {
        return stats;
    }

    for (struct heap_extent *extent = extent_list;
         extent != NULL; extent = extent->next) {
        ++stats.extent_count;

        struct heap_block *block = extent_first_block(extent);
        struct heap_block *sentinel = extent_sentinel(extent);

        while ((uintptr_t)block < (uintptr_t)sentinel &&
               block->magic == HEAP_BLOCK_MAGIC &&
               block->size >= sizeof(struct heap_block)) {
            if (block->flags == HEAP_BLOCK_FREE) {
                ++stats.free_blocks;
                stats.free_bytes += block->size - sizeof(*block);
            } else if (block->flags == HEAP_BLOCK_ALLOCATED) {
                ++stats.allocated_blocks;
                stats.allocated_bytes += block->requested_size;
            } else {
                break;
            }
            block = next_block(block);
        }
    }

    return stats;
}
