#include "mem_pool.h"

#include <stdio.h>

#define TEST_ASSERT(expr)                                                     \
  do {                                                                        \
    if (!(expr)) {                                                            \
      printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);                 \
      return 1;                                                               \
    }                                                                         \
  } while (0)

static int TestReferenceCountKeepsBlockUntilLastReference(void)
{
  MemPool_t pool;
  MpsHandle_t owner = MPS_HANDLE_INITIALIZER;
  MpsHandle_t retained = MPS_HANDLE_INITIALIZER;

  mps_init(&pool);
  TEST_ASSERT(mps_alloc(&pool, &owner) == MPS_OK);
  retained = owner;
  TEST_ASSERT(mps_add_ref(&pool, &retained) == MPS_OK);
  TEST_ASSERT(mps_free_count(&pool) == (MPS_BLOCK_COUNT - 1U));

  TEST_ASSERT(mps_free(&pool, &owner) == MPS_OK);
  TEST_ASSERT(mps_free_count(&pool) == (MPS_BLOCK_COUNT - 1U));

  TEST_ASSERT(mps_free(&pool, &retained) == MPS_OK);
  TEST_ASSERT(mps_free_count(&pool) == MPS_BLOCK_COUNT);
  return 0;
}

static int TestRetainedReplacementOrderCanHoldOldAndNewBlocks(void)
{
  MemPool_t pool;
  MpsHandle_t old_owner = MPS_HANDLE_INITIALIZER;
  MpsHandle_t old_retained = MPS_HANDLE_INITIALIZER;
  MpsHandle_t new_owner = MPS_HANDLE_INITIALIZER;
  MpsHandle_t new_retained = MPS_HANDLE_INITIALIZER;

  mps_init(&pool);
  TEST_ASSERT(mps_alloc(&pool, &old_owner) == MPS_OK);
  old_retained = old_owner;
  TEST_ASSERT(mps_add_ref(&pool, &old_retained) == MPS_OK);
  TEST_ASSERT(mps_free(&pool, &old_owner) == MPS_OK);

  TEST_ASSERT(mps_alloc(&pool, &new_owner) == MPS_OK);
  new_retained = new_owner;
  TEST_ASSERT(mps_add_ref(&pool, &new_retained) == MPS_OK);
  TEST_ASSERT(mps_free_count(&pool) == (MPS_BLOCK_COUNT - 2U));

  TEST_ASSERT(mps_free(&pool, &old_retained) == MPS_OK);
  TEST_ASSERT(mps_free_count(&pool) == (MPS_BLOCK_COUNT - 1U));
  TEST_ASSERT(mps_free(&pool, &new_owner) == MPS_OK);
  TEST_ASSERT(mps_free(&pool, &new_retained) == MPS_OK);
  TEST_ASSERT(mps_free_count(&pool) == MPS_BLOCK_COUNT);
  return 0;
}

static int TestAllocExhaustionDoesNotCallClzOnZero(void)
{
  MemPool_t pool;
  MpsHandle_t handles[MPS_BLOCK_COUNT];
  MpsHandle_t exhausted = MPS_HANDLE_INITIALIZER;
  uint32_t i;

  mps_init(&pool);

  for (i = 0U; i < MPS_BLOCK_COUNT; i++) {
    handles[i] = (MpsHandle_t)MPS_HANDLE_INITIALIZER;
    TEST_ASSERT(mps_alloc(&pool, &handles[i]) == MPS_OK);
    TEST_ASSERT(handles[i].ptr != NULL);
  }

  TEST_ASSERT(mps_free_count(&pool) == 0U);
  TEST_ASSERT(mps_alloc(&pool, &exhausted) == MPS_ERR_FULL);
  TEST_ASSERT(exhausted.ptr == NULL);
  TEST_ASSERT(exhausted.idx == -1);

  for (i = 0U; i < MPS_BLOCK_COUNT; i++) {
    TEST_ASSERT(mps_free(&pool, &handles[i]) == MPS_OK);
  }

  TEST_ASSERT(mps_free_count(&pool) == MPS_BLOCK_COUNT);
  return 0;
}

int main(void)
{
  TEST_ASSERT(TestReferenceCountKeepsBlockUntilLastReference() == 0);
  TEST_ASSERT(TestRetainedReplacementOrderCanHoldOldAndNewBlocks() == 0);
  TEST_ASSERT(TestAllocExhaustionDoesNotCallClzOnZero() == 0);

  printf("PASS test_mps_mem_pool\n");
  return 0;
}
