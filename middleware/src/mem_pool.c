#include "mem_pool.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

/* FreeRTOS adaptation --------------------------------------------------- */
#ifdef TEST
    #define taskENTER_CRITICAL() do { } while (0)
    #define taskEXIT_CRITICAL()  do { } while (0)

    typedef unsigned long UBaseType_t;
    #define taskENTER_CRITICAL_FROM_ISR() (0ul)
    #define taskEXIT_CRITICAL_FROM_ISR(x) do { (void)(x); } while (0)
#else
    #include "FreeRTOS.h"
    #include "task.h"
#endif

static inline void _invalidate_handle(MpsHandle_t *handle)
{
    handle->ptr = NULL;
    handle->generation = 0u;
    handle->idx = -1;
}

static inline void *_block_ptr(MemPool_t *pool, uint32_t idx)
{
    return (void *)pool->storage[idx];
}

static bool _handle_idx(const MemPool_t *pool, const MpsHandle_t *handle, uint32_t *idx)
{
    uint32_t candidate;

    if ((pool == NULL) || (handle == NULL) || (idx == NULL) ||
        (handle->ptr == NULL) || (handle->idx < 0)) {
        return false;
    }

    candidate = (uint32_t)handle->idx;
    if (candidate >= MPS_BLOCK_COUNT) {
        return false;
    }

    if (handle->ptr != (const void *)pool->storage[candidate]) {
        return false;
    }

    *idx = candidate;
    return true;
}

static uint32_t _advance_generation(uint32_t generation)
{
    generation++;
    if (generation == 0u) {
        generation = 1u;
    }
    return generation;
}

static MpsStatus_t _mps_free_core(MemPool_t *pool, MpsHandle_t *handle, uint32_t idx)
{
    uint32_t mask = 1u << idx;

    if (pool->generation[idx] != handle->generation) {
        return MPS_ERR_STALE;
    }

    if ((pool->bitmap & mask) != 0u) {
        return MPS_ERR_INVALID;
    }

    if (pool->ref_count[idx] == 0u) {
        return MPS_ERR_INVALID;
    }

    pool->ref_count[idx]--;
    if (pool->ref_count[idx] == 0u) {
        pool->bitmap |= mask;
    }

    _invalidate_handle(handle);
    return MPS_OK;
}

static MpsStatus_t _mps_add_ref_core(MemPool_t *pool, const MpsHandle_t *handle,
                                     uint32_t idx)
{
    if (pool->generation[idx] != handle->generation) {
        return MPS_ERR_STALE;
    }

    if ((pool->bitmap & (1u << idx)) != 0u) {
        return MPS_ERR_INVALID;
    }

    if (pool->ref_count[idx] == UINT8_MAX) {
        return MPS_ERR_REF_OVERFLOW;
    }

    pool->ref_count[idx]++;
    return MPS_OK;
}

void mps_init(MemPool_t *pool)
{
    if (pool == NULL) {
        return;
    }

    (void)memset(pool, 0, sizeof(*pool));

    if (MPS_BLOCK_COUNT == 32u) {
        pool->bitmap = UINT32_MAX;
    } else {
        pool->bitmap = (1u << MPS_BLOCK_COUNT) - 1u;
    }
}

MpsStatus_t mps_alloc(MemPool_t *pool, MpsHandle_t *out)
{
    MpsStatus_t status = MPS_ERR_FULL;

    if (out == NULL) {
        return MPS_ERR_INVALID;
    }
    _invalidate_handle(out);

    if (pool == NULL) {
        return MPS_ERR_INVALID;
    }

    taskENTER_CRITICAL();
    if (pool->bitmap != 0u) {
        uint32_t idx = 31u - (uint32_t)__builtin_clz(pool->bitmap);

        pool->bitmap &= ~(1u << idx);
        pool->ref_count[idx] = 1u;
        pool->generation[idx] = _advance_generation(pool->generation[idx]);

        out->ptr = _block_ptr(pool, idx);
        out->generation = pool->generation[idx];
        out->idx = (int32_t)idx;
        status = MPS_OK;
    }
    taskEXIT_CRITICAL();

    return status;
}

MpsStatus_t mps_free(MemPool_t *pool, MpsHandle_t *handle)
{
    MpsStatus_t status;
    uint32_t idx;

    if (!_handle_idx(pool, handle, &idx)) {
        return MPS_ERR_INVALID;
    }

    taskENTER_CRITICAL();
    status = _mps_free_core(pool, handle, idx);
    taskEXIT_CRITICAL();
    return status;
}

MpsStatus_t mps_free_isr(MemPool_t *pool, MpsHandle_t *handle)
{
    MpsStatus_t status;
    UBaseType_t saved;
    uint32_t idx;

    if (!_handle_idx(pool, handle, &idx)) {
        return MPS_ERR_INVALID;
    }

    saved = taskENTER_CRITICAL_FROM_ISR();
    status = _mps_free_core(pool, handle, idx);
    taskEXIT_CRITICAL_FROM_ISR(saved);
    return status;
}

uint32_t mps_free_count(const MemPool_t *pool)
{
    uint32_t bitmap;

    if (pool == NULL) {
        return 0u;
    }

    taskENTER_CRITICAL();
    bitmap = pool->bitmap;
    taskEXIT_CRITICAL();

    return (uint32_t)__builtin_popcount(bitmap);
}

MpsStatus_t mps_add_ref(MemPool_t *pool, MpsHandle_t *handle)
{
    MpsStatus_t status;
    uint32_t idx;

    if (!_handle_idx(pool, handle, &idx)) {
        return MPS_ERR_INVALID;
    }

    taskENTER_CRITICAL();
    status = _mps_add_ref_core(pool, handle, idx);
    taskEXIT_CRITICAL();
    return status;
}

MpsStatus_t mps_add_ref_isr(MemPool_t *pool, MpsHandle_t *handle)
{
    MpsStatus_t status;
    UBaseType_t saved;
    uint32_t idx;

    if (!_handle_idx(pool, handle, &idx)) {
        return MPS_ERR_INVALID;
    }

    saved = taskENTER_CRITICAL_FROM_ISR();
    status = _mps_add_ref_core(pool, handle, idx);
    taskEXIT_CRITICAL_FROM_ISR(saved);
    return status;
}
