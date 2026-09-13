#include "mps_boot_flag.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define TEST_ASSERT(expr)                                                     \
  do {                                                                        \
    if (!(expr)) {                                                            \
      printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);                 \
      return 1;                                                               \
    }                                                                         \
  } while (0)

static MPS_BootFlag_t MakeFlag(MPS_BootSlot_t active_slot)
{
  MPS_BootFlag_t flag;

  memset(&flag, 0, sizeof(flag));
  flag.magic = MPS_BOOT_FLAG_MAGIC;
  flag.version = MPS_BOOT_FLAG_VERSION;
  flag.size = (uint16_t)sizeof(flag);
  flag.active_slot = active_slot;
  flag.pending_slot = MPS_BOOT_SLOT_NONE;
  flag.confirmed = 1U;
  flag.boot_count = 0U;
  flag.crc32 = MPS_BootFlag_Crc32(&flag);
  return flag;
}

static int TestAcceptsActiveSlotsAAndB(void)
{
  MPS_BootFlag_t flag_a = MakeFlag(MPS_BOOT_SLOT_A);
  MPS_BootFlag_t flag_b = MakeFlag(MPS_BOOT_SLOT_B);

  TEST_ASSERT(sizeof(MPS_BootFlag_t) == 28U);
  TEST_ASSERT(MPS_BootFlag_IsValid(&flag_a) == 1U);
  TEST_ASSERT(MPS_BootFlag_IsValid(&flag_b) == 1U);
  TEST_ASSERT(flag_a.active_slot == MPS_BOOT_SLOT_A);
  TEST_ASSERT(flag_b.active_slot == MPS_BOOT_SLOT_B);
  TEST_ASSERT(flag_a.crc32 != flag_b.crc32);
  return 0;
}

static int TestRejectsCorruptedFlag(void)
{
  MPS_BootFlag_t flag = MakeFlag(MPS_BOOT_SLOT_A);

  flag.crc32 ^= 1UL;
  TEST_ASSERT(MPS_BootFlag_IsValid(&flag) == 0U);

  flag = MakeFlag(MPS_BOOT_SLOT_A);
  flag.magic = 0xFFFFFFFFUL;
  TEST_ASSERT(MPS_BootFlag_IsValid(&flag) == 0U);

  flag = MakeFlag(MPS_BOOT_SLOT_A);
  flag.active_slot = MPS_BOOT_SLOT_NONE;
  flag.crc32 = MPS_BootFlag_Crc32(&flag);
  TEST_ASSERT(MPS_BootFlag_IsValid(&flag) == 0U);
  return 0;
}

int main(void)
{
  if (TestAcceptsActiveSlotsAAndB() != 0) {
    return 1;
  }
  if (TestRejectsCorruptedFlag() != 0) {
    return 1;
  }

  printf("PASS test_mps_boot_flag\n");
  return 0;
}
