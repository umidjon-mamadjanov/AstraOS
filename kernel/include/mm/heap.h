#ifndef ASTRAOS_MM_HEAP_H
#define ASTRAOS_MM_HEAP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct heap_stats {
    uint64_t extent_count;
    uint64_t allocated_blocks;
    uint64_t free_blocks;
    uint64_t allocated_bytes;
    uint64_t free_bytes;
};

bool heap_init(void);
void *kmalloc(size_t size);
void *kcalloc(size_t count, size_t size);
void *krealloc(void *pointer, size_t new_size);
bool kfree(void *pointer);
struct heap_stats heap_get_stats(void);

#endif
