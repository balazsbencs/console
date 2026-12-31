/*
 * Hybrid SRAM / SDRAM allocator for Daisy Seed (STM32H750).
 *
 * Linked with:
 *   -Wl,--wrap=malloc -Wl,--wrap=calloc -Wl,--wrap=realloc -Wl,--wrap=free
 *
 * Small allocations (<= 4096 bytes) stay in fast internal AXI SRAM via newlib.
 * Large DSP buffers (> 4096 bytes: master_echo delay line, space buffers,
 * capture loop) are placed in the 64 MB external SDRAM section (.sdram_bss)
 * using a simple free-list allocator so src/dsp/ needs zero embedded ifdefs.
 */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#if defined(__arm__) || defined(__thumb__)
#define SDRAM_SECTION __attribute__((section(".sdram_bss"), aligned(32)))
#else
#define SDRAM_SECTION __attribute__((aligned(32)))
#endif

enum {
    SDRAM_POOL_BYTES = 32u * 1024u * 1024u, /* 32 MB out of 64 MB SDRAM */
    SDRAM_THRESHOLD  = 4096u,
    SDRAM_ALIGN      = 16u
};

typedef struct sdram_block {
    size_t size;
    int free;
    struct sdram_block *next;
} sdram_block;

static uint8_t SDRAM_SECTION g_sdram_pool[SDRAM_POOL_BYTES];
static sdram_block *g_head = NULL;

static void sdram_init_once(void) {
    if (g_head) return;
    g_head = (sdram_block *)g_sdram_pool;
    g_head->size = SDRAM_POOL_BYTES - sizeof(sdram_block);
    g_head->free = 1;
    g_head->next = NULL;
}

static size_t align_up(size_t n) {
    return (n + (SDRAM_ALIGN - 1u)) & ~(size_t)(SDRAM_ALIGN - 1u);
}

static int is_sdram_ptr(const void *p) {
    const uintptr_t addr = (uintptr_t)p;
    const uintptr_t start = (uintptr_t)g_sdram_pool;
    return addr >= start && addr < start + SDRAM_POOL_BYTES;
}

static void *sdram_alloc(size_t size) {
    sdram_init_once();
    size = align_up(size);
    sdram_block *cur = g_head;
    while (cur) {
        if (cur->free && cur->size >= size) {
            if (cur->size >= size + sizeof(sdram_block) + SDRAM_ALIGN) {
                sdram_block *next = (sdram_block *)((uint8_t *)(cur + 1) + size);
                next->size = cur->size - size - sizeof(sdram_block);
                next->free = 1;
                next->next = cur->next;
                cur->size = size;
                cur->next = next;
            }
            cur->free = 0;
            return (void *)(cur + 1);
        }
        cur = cur->next;
    }
    return NULL;
}

static void sdram_free(void *p) {
    if (!p || !is_sdram_ptr(p)) return;
    sdram_block *blk = ((sdram_block *)p) - 1;
    blk->free = 1;
    /* Coalesce adjacent free blocks */
    sdram_block *cur = g_head;
    while (cur && cur->next) {
        if (cur->free && cur->next->free) {
            cur->size += sizeof(sdram_block) + cur->next->size;
            cur->next = cur->next->next;
        } else {
            cur = cur->next;
        }
    }
}

#if defined(__arm__) || defined(__thumb__)
void *__real_malloc(size_t size);
void *__real_calloc(size_t count, size_t size);
void *__real_realloc(void *ptr, size_t size);
void __real_free(void *ptr);

void *__wrap_malloc(size_t size) {
    if (size > SDRAM_THRESHOLD) {
        void *p = sdram_alloc(size);
        if (p) return p;
    }
    return __real_malloc(size);
}

void *__wrap_calloc(size_t count, size_t size) {
    if (count && size > SIZE_MAX / count) return NULL;
    size_t total = count * size;
    if (total > SDRAM_THRESHOLD) {
        void *p = sdram_alloc(total);
        if (p) {
            memset(p, 0, total);
            return p;
        }
    }
    return __real_calloc(count, size);
}

void *__wrap_realloc(void *ptr, size_t size) {
    if (!ptr) return __wrap_malloc(size);
    if (size == 0) {
        if (is_sdram_ptr(ptr)) sdram_free(ptr);
        else __real_free(ptr);
        return NULL;
    }
    if (is_sdram_ptr(ptr)) {
        sdram_block *blk = ((sdram_block *)ptr) - 1;
        if (blk->size >= size) return ptr;
        void *fresh = sdram_alloc(size);
        if (!fresh) return NULL;
        memcpy(fresh, ptr, blk->size);
        sdram_free(ptr);
        return fresh;
    }
    if (size > SDRAM_THRESHOLD) {
        void *fresh = sdram_alloc(size);
        if (fresh) {
            /* Fallback copy via real_realloc first isn't needed if caller starts NULL;
               for growing an existing SRAM block >4KB, allocate in SDRAM and copy. */
            memcpy(fresh, ptr, SDRAM_THRESHOLD);
            __real_free(ptr);
            return fresh;
        }
    }
    return __real_realloc(ptr, size);
}

void __wrap_free(void *ptr) {
    if (!ptr) return;
    if (is_sdram_ptr(ptr)) sdram_free(ptr);
    else __real_free(ptr);
}
#endif
