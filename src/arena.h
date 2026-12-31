#ifndef ARENA_H
#define ARENA_H

#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>

typedef struct {
    char* base;
    size_t offset;
    size_t capacity;
} Arena;

static inline Arena arena_create(size_t capacity) {
    Arena a = { (char*)malloc(capacity), 0, capacity };
    if (!a.base) {
        fprintf(stderr, "Fatal: Failed to allocate arena\n");
        exit(1);
    }
    return a;
}

static inline void* arena_alloc(Arena* a, size_t size) {
    size = (size + 7) & ~7; // 8-byte alignment
    if (a->offset + size > a->capacity) {
        fprintf(stderr, "Fatal: Arena out of memory\n");
        exit(1);
    }
    void* ptr = a->base + a->offset;
    a->offset += size;
    return ptr;
}

#endif
