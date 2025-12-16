/*
 * mm-explicit.c - The best malloc package EVAR!
 *
 * TODO (bug): Uh..this is an implicit list???
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "memlib.h"
#include "mm.h"

/** The required alignment of heap payloads */
const size_t ALIGNMENT = 2 * sizeof(size_t);

/** The layout of each block allocated on the heap */
typedef struct {
    /** The size of the block and whether it is allocated (stored in the low bit) */
    size_t header;
    /**
     * We don't know what the size of the payload will be, so we will
     * declare it as a zero-length array.  This allow us to obtain a
     * pointer to the start of the payload.
     */
    uint8_t payload[];
} block_t;

/** The first and last blocks on the heap */
static block_t *mm_heap_first = NULL;
static block_t *mm_heap_last = NULL;

/** The first block of the free doubly linked list */
static block_t *mm_free_list_head = NULL;

/** Rounds up `size` to the nearest multiple of `n` */
static size_t round_up(size_t size, size_t n) {
    return (size + (n - 1)) / n * n;
}

/** Set's a block's header AND footer with the given size and allocation state */
static void set_header(block_t *block, size_t size, bool is_allocated) {
    block->header = size | is_allocated;
    size_t *footer = (size_t *) ((void *) block + size - sizeof(block->header));
    *footer = block->header;
}

/** Extracts a block's size from its header */
static size_t get_size(block_t *block) {
    return block->header & ~1;
}

/** Extracts a block's allocation state from its header */
static bool is_allocated(block_t *block) {
    return block->header & 1;
}
/**
 * helper functions to get prev and next blocks
 */
static block_t *get_prev_block(block_t *block) {
    block_t **prev = (block_t **) ((void *) block + sizeof(size_t));
    return *prev;
}
static block_t *get_next_block(block_t *block) {
    block_t **next = (block_t **) ((void *) block + 2 * sizeof(size_t));
    return *next;
}

/**
 * Finds the first free block in the heap with at least the given size.
 * If no block is large enough, returns NULL.
 */
static block_t *find_fit(size_t size) {
    // Traverse the blocks in the free list
    block_t *curr = mm_free_list_head;
    while (curr != NULL) {
        if (!is_allocated(curr) && get_size(curr) >= size) {
            return curr;
        }
        curr = get_next_block(curr);
    }
    return NULL;
}

/** Gets the header corresponding to a given payload pointer */
static block_t *block_from_payload(void *ptr) {
    return ptr - offsetof(block_t, payload);
}

/**
 * helper functions to set the prev and next blocks
 */
static void set_prev(block_t *block, block_t *prev) {
    block_t **prev_ptr = (block_t **) ((void *) block + sizeof(size_t));
    *prev_ptr = prev;
}
static void set_next(block_t *block, block_t *next) {
    block_t **next_ptr = (block_t **) ((void *) block + 2 * sizeof(size_t));
    *next_ptr = next;
}

/**
 * mm_init - Initializes the allocator state
 */
bool mm_init(void) {
    // We want the first payload to start at ALIGNMENT bytes from the start of the heap
    void *padding = mem_sbrk(ALIGNMENT - sizeof(block_t));
    if (padding == (void *) -1) {
        return false;
    }

    // Initialize the heap with no blocks
    mm_heap_first = NULL;
    mm_heap_last = NULL;

    mm_free_list_head = NULL;
    return true;
}

/**
 * mm_remove - removes the specified block from the free list
 */
void mm_remove(block_t *block) {
    // 2 cases: 1 check if it is head or not, 2 check if next is null or not
    block_t *prev_block = get_prev_block(block);
    block_t *next_block = get_next_block(block);
    if (prev_block == NULL) {
        mm_free_list_head = next_block;
    }
    else {
        set_next(prev_block, next_block);
    }
    if (next_block != NULL) {
        set_prev(next_block, prev_block);
    }
}

/**
 * mm_add - adds to the head of the free list
 */
void mm_add(block_t *block) {
    block_t *current_head = mm_free_list_head;
    mm_free_list_head = block;
    set_next(block, current_head);
    set_prev(block, NULL);
    if (current_head != NULL) {
        set_prev(current_head, block);
    }
}

/**
 * mm_malloc - Allocates a block with the given size
 */
void *mm_malloc(size_t size) {
    // The block must have enough space for a header and be 16-byte aligned
    size = round_up(sizeof(block_t) + size + sizeof(size_t), ALIGNMENT);

    // If there is a large enough free block, use it
    block_t *block = find_fit(size);
    if (block != NULL) {
        mm_remove(block);
        size_t leftover_space = get_size(block) - size;
        if (leftover_space >= 4 * sizeof(size_t)) {
            set_header(block, size, true);
            block_t *new_block = (block_t *) ((void *) block + size);
            set_header(new_block, leftover_space, false);
            mm_add(new_block);
            if (block == mm_heap_last) {
                mm_heap_last = new_block;
            }
        }
        else {
            set_header(block, get_size(block), true);
        }
        return block->payload;
    }
    // Otherwise, a new block needs to be allocated at the end of the heap
    block = mem_sbrk(size);
    if (block == (void *) -1) {
        return NULL;
    }

    // Update mm_heap_first and mm_heap_last since we extended the heap
    if (mm_heap_first == NULL) {
        mm_heap_first = block;
    }
    mm_heap_last = block;

    // Initialize the block with the allocated size
    set_header(block, size, true);
    return block->payload;
}

/**
 * mm_coalesce - immediate coalescing with neighboring blocks
 */
void coalesce(block_t *block) {
    bool prev_allocated = false;
    bool next_allocated = false;
    block_t *prev = NULL;
    block_t *next = NULL;

    if (block == mm_heap_first) {
        prev_allocated = true;
    }
    else {
        size_t *prev_block_footer = (size_t *) ((void *) block - sizeof(size_t));
        size_t prev_size = *prev_block_footer & ~1;
        prev = (block_t *) ((void *) block - prev_size);
        prev_allocated = is_allocated(prev);
    }
    if ((block_t *) ((void *) block + get_size(block)) >= mm_heap_last) {
        next_allocated = true;
    }
    else {
        next = (block_t *) ((void *) block + get_size(block));
        next_allocated = is_allocated(next);
    }

    if (prev_allocated && next_allocated) {
        mm_add(block);
    }
    else if (prev_allocated && !next_allocated) {
        mm_remove(next);
        set_header(block, get_size(block) + get_size(next), false);
        mm_add(block);
    }
    else if (!prev_allocated && next_allocated) {
        set_header(prev, get_size(prev) + get_size(block), false);
    }
    else if (!prev_allocated && !next_allocated) {
        mm_remove(next);
        set_header(prev, get_size(prev) + get_size(block) + get_size(next), false);
    }
}

/**
 * mm_free - Releases a block to be reused for future allocations
 */
void mm_free(void *ptr) {
    // mm_free(NULL) does nothing
    if (ptr == NULL) {
        return;
    }
    // Mark the block as unallocated
    block_t *block = block_from_payload(ptr);
    set_header(block, get_size(block), false);
    coalesce(block);
}

/**
 * mm_realloc - Change the size of the block by mm_mallocing a new block,
 *      copying its data, and mm_freeing the old block.
 */
void *mm_realloc(void *old_ptr, size_t size) {
    if (old_ptr == NULL) {
        return mm_malloc(size);
    }
    if (size == 0) {
        mm_free(old_ptr);
        return NULL;
    }
    block_t *block = block_from_payload(old_ptr);
    if (size <= get_size(block) - 2 * sizeof(size_t)) {
        return old_ptr;
    }
    void *new_ptr = mm_malloc(size);
    if (new_ptr == NULL) {
        return NULL;
    }
    new_ptr = memcpy(new_ptr, old_ptr, get_size(block) - 2 * sizeof(size_t));
    mm_free(old_ptr);
    return new_ptr;
}

/**
 * mm_calloc - Allocate the block and set it to zero.
 */
void *mm_calloc(size_t nmemb, size_t size) {
    void *new_ptr = mm_malloc(nmemb * size);
    if (new_ptr == NULL) {
        return NULL;
    }
    new_ptr = memset(new_ptr, 0, nmemb * size);
    return new_ptr;
}

/**
 * mm_checkheap - So simple, it doesn't need a checker!
 */
void mm_checkheap(void) {
}
