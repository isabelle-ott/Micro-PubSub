/**
 * @file mem_pool.h
 * @brief Fixed-size, bitmap-backed message pool with reference-counted handles.
 */

#ifndef MEM_POOL_H
#define MEM_POOL_H

#include <stddef.h>
#include <stdint.h>

/* Configuration --------------------------------------------------------- */

/** Size in bytes of one message block. Must be a non-zero multiple of 4. */
#ifndef MPS_BLOCK_SIZE
#define MPS_BLOCK_SIZE 64u
#endif

/** Number of blocks. A single uint32_t bitmap supports at most 32 blocks. */
#ifndef MPS_BLOCK_COUNT
#define MPS_BLOCK_COUNT 16u
#endif

#if (MPS_BLOCK_COUNT == 0u) || (MPS_BLOCK_COUNT > 32u)
#error "MPS_BLOCK_COUNT must be in the range 1..32"
#endif

#if (MPS_BLOCK_SIZE == 0u) || ((MPS_BLOCK_SIZE % 4u) != 0u)
#error "MPS_BLOCK_SIZE must be a non-zero multiple of 4"
#endif

/* Types ----------------------------------------------------------------- */

typedef struct {
    uint32_t bitmap;
    _Alignas(4) uint8_t storage[MPS_BLOCK_COUNT][MPS_BLOCK_SIZE];
    uint8_t ref_count[MPS_BLOCK_COUNT];
    uint32_t generation[MPS_BLOCK_COUNT];
} MemPool_t;

typedef enum {
    MPS_OK = 0,
    MPS_ERR_FULL = -1,
    MPS_ERR_INVALID = -2,
    MPS_ERR_STALE = -3,
    MPS_ERR_REF_OVERFLOW = -4,
    MPS_ERR_NOT_FOUND = -5
} MpsStatus_t;

typedef struct {
    void *ptr;
    uint32_t generation;
    int32_t idx;
} MpsHandle_t;

#define MPS_HANDLE_INITIALIZER { NULL, 0u, -1 }

/* API ------------------------------------------------------------------- */

/** Initialize a caller-owned pool; all blocks become free. */
void mps_init(MemPool_t *pool);

/**
 * Allocate one block and return an owning handle through @p out.
 * On failure, @p out is invalidated.
 */
MpsStatus_t mps_alloc(MemPool_t *pool, MpsHandle_t *out);

/**
 * Release one reference owned by @p handle.
 * On success, @p handle is invalidated even when other references remain.
 */
MpsStatus_t mps_free(MemPool_t *pool, MpsHandle_t *handle);

/** Return a coherent task-context snapshot of the number of free blocks. */
uint32_t mps_free_count(const MemPool_t *pool);

/** Add one reference represented by a copied handle in task context. */
MpsStatus_t mps_add_ref(MemPool_t *pool, MpsHandle_t *handle);

/** Add one reference represented by a copied handle in ISR context. */
MpsStatus_t mps_add_ref_isr(MemPool_t *pool, MpsHandle_t *handle);

/** Release one reference represented by @p handle in ISR context. */
MpsStatus_t mps_free_isr(MemPool_t *pool, MpsHandle_t *handle);

#endif /* MEM_POOL_H */
