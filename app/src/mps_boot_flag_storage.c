#include "mps_boot_flag_storage.h"

#include <string.h>

#ifdef TEST

static uint8_t s_test_flag_sector[sizeof(MPS_BootFlag_t)];
static uint8_t s_test_initialized;

static void test_init_once(void)
{
  if (s_test_initialized == 0U) {
    (void)memset(s_test_flag_sector, 0xFF, sizeof(s_test_flag_sector));
    s_test_initialized = 1U;
  }
}

void MPS_BootFlagStorage_TestReset(void)
{
  (void)memset(s_test_flag_sector, 0xFF, sizeof(s_test_flag_sector));
  s_test_initialized = 1U;
}

MPS_BootFlagStorageResult_t MPS_BootFlagStorage_Read(MPS_BootFlag_t *out)
{
  if (out == NULL) {
    return MPS_BOOT_FLAG_STORAGE_ERR_BAD_ARG;
  }

  test_init_once();
  (void)memcpy(out, s_test_flag_sector, sizeof(*out));
  return MPS_BOOT_FLAG_STORAGE_OK;
}

MPS_BootFlagStorageResult_t MPS_BootFlagStorage_WriteActiveSlot(
    MPS_BootSlot_t active_slot)
{
  MPS_BootFlag_t flag;

  if ((active_slot != MPS_BOOT_SLOT_A) && (active_slot != MPS_BOOT_SLOT_B)) {
    return MPS_BOOT_FLAG_STORAGE_ERR_BAD_ARG;
  }

  test_init_once();
  (void)memset(&flag, 0, sizeof(flag));
  flag.magic = MPS_BOOT_FLAG_MAGIC;
  flag.version = MPS_BOOT_FLAG_VERSION;
  flag.size = (uint16_t)sizeof(flag);
  flag.active_slot = active_slot;
  flag.pending_slot = MPS_BOOT_SLOT_NONE;
  flag.confirmed = 1U;
  flag.boot_count = 0U;
  flag.crc32 = MPS_BootFlag_Crc32(&flag);

  (void)memset(s_test_flag_sector, 0xFF, sizeof(s_test_flag_sector));
  (void)memcpy(s_test_flag_sector, &flag, sizeof(flag));
  return MPS_BOOT_FLAG_STORAGE_OK;
}

#else

#include "stm32f4xx_hal.h"

#ifndef MPS_BOOT_FLAG_BASE_ADDR
#define MPS_BOOT_FLAG_BASE_ADDR (0x08010000UL)
#endif

#ifndef MPS_BOOT_FLAG_SIZE_BYTES
#define MPS_BOOT_FLAG_SIZE_BYTES (0x00010000UL)
#endif

#define MPS_BOOT_FLAG_SECTOR FLASH_SECTOR_4

static uint8_t boot_flag_window_is_safe(void)
{
  if (MPS_BOOT_FLAG_BASE_ADDR != 0x08010000UL) {
    return 0U;
  }
  if (MPS_BOOT_FLAG_SIZE_BYTES < sizeof(MPS_BootFlag_t)) {
    return 0U;
  }
  if ((MPS_BOOT_FLAG_BASE_ADDR + MPS_BOOT_FLAG_SIZE_BYTES) > 0x08020000UL) {
    return 0U;
  }

  return 1U;
}

MPS_BootFlagStorageResult_t MPS_BootFlagStorage_Read(MPS_BootFlag_t *out)
{
  const MPS_BootFlag_t *src;

  if (out == NULL) {
    return MPS_BOOT_FLAG_STORAGE_ERR_BAD_ARG;
  }
  if (boot_flag_window_is_safe() == 0U) {
    return MPS_BOOT_FLAG_STORAGE_ERR_READ;
  }

  src = (const MPS_BootFlag_t *)(uintptr_t)MPS_BOOT_FLAG_BASE_ADDR;
  (void)memcpy(out, src, sizeof(*out));
  return MPS_BOOT_FLAG_STORAGE_OK;
}

MPS_BootFlagStorageResult_t MPS_BootFlagStorage_WriteActiveSlot(
    MPS_BootSlot_t active_slot)
{
  MPS_BootFlag_t flag;
  MPS_BootFlag_t verify;
  FLASH_EraseInitTypeDef erase;
  uint32_t sector_error = 0U;
  HAL_StatusTypeDef status;
  const uint8_t *raw;

  if ((active_slot != MPS_BOOT_SLOT_A) && (active_slot != MPS_BOOT_SLOT_B)) {
    return MPS_BOOT_FLAG_STORAGE_ERR_BAD_ARG;
  }
  if (boot_flag_window_is_safe() == 0U) {
    return MPS_BOOT_FLAG_STORAGE_ERR_BAD_ARG;
  }

  (void)memset(&flag, 0, sizeof(flag));
  flag.magic = MPS_BOOT_FLAG_MAGIC;
  flag.version = MPS_BOOT_FLAG_VERSION;
  flag.size = (uint16_t)sizeof(flag);
  flag.active_slot = active_slot;
  flag.pending_slot = MPS_BOOT_SLOT_NONE;
  flag.confirmed = 1U;
  flag.boot_count = 0U;
  flag.crc32 = MPS_BootFlag_Crc32(&flag);

  (void)memset(&erase, 0, sizeof(erase));
  erase.TypeErase = FLASH_TYPEERASE_SECTORS;
  erase.Sector = MPS_BOOT_FLAG_SECTOR;
  erase.NbSectors = 1U;
  erase.VoltageRange = FLASH_VOLTAGE_RANGE_3;

  if (HAL_FLASH_Unlock() != HAL_OK) {
    return MPS_BOOT_FLAG_STORAGE_ERR_ERASE;
  }

  status = HAL_FLASHEx_Erase(&erase, &sector_error);
  if (status != HAL_OK) {
    (void)HAL_FLASH_Lock();
    return MPS_BOOT_FLAG_STORAGE_ERR_ERASE;
  }

  raw = (const uint8_t *)&flag;
  for (uint32_t i = 0U; i < sizeof(flag); i++) {
    if (HAL_FLASH_Program(FLASH_TYPEPROGRAM_BYTE,
                          MPS_BOOT_FLAG_BASE_ADDR + i,
                          raw[i]) != HAL_OK) {
      (void)HAL_FLASH_Lock();
      return MPS_BOOT_FLAG_STORAGE_ERR_WRITE;
    }
  }

  (void)HAL_FLASH_Lock();

  if (MPS_BootFlagStorage_Read(&verify) != MPS_BOOT_FLAG_STORAGE_OK) {
    return MPS_BOOT_FLAG_STORAGE_ERR_READ;
  }
  if ((MPS_BootFlag_IsValid(&verify) == 0U) ||
      (verify.active_slot != active_slot)) {
    return MPS_BOOT_FLAG_STORAGE_ERR_VERIFY;
  }

  return MPS_BOOT_FLAG_STORAGE_OK;
}

#endif
