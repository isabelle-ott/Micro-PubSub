#include "mps_ota_flash_storage.h"
#include "mps_ota_receiver.h"

#if !defined(TEST) && defined(MPS_OTA_ENABLE_STM32_FLASH_STORAGE) &&          \
    (MPS_OTA_ENABLE_STM32_FLASH_STORAGE != 0U)

#include "main.h"

#include <string.h>

#ifndef MPS_OTA_FLASH_BASE_ADDR
#define MPS_OTA_FLASH_BASE_ADDR (0x080E0000UL)
#endif

#ifndef MPS_OTA_FLASH_SIZE_BYTES
#define MPS_OTA_FLASH_SIZE_BYTES (128U * 1024U)
#endif

#ifndef MPS_OTA_FLASH_MIN_APP_FREE_ADDR
#define MPS_OTA_FLASH_MIN_APP_FREE_ADDR MPS_OTA_FLASH_BASE_ADDR
#endif

#define MPS_OTA_FLASH_END_ADDR                                               \
  (MPS_OTA_FLASH_BASE_ADDR + MPS_OTA_FLASH_SIZE_BYTES)
#define MPS_OTA_FLASH_SMOKE_SIZE (4096U)

extern uint8_t __data_source_end;

static uint8_t s_flash_smoke_pattern[MPS_OTA_FLASH_SMOKE_SIZE];
static uint8_t s_flash_smoke_readback[MPS_OTA_FLASH_SMOKE_SIZE];

static uint8_t flash_range_valid(uint32_t offset, uint32_t len)
{
  return ((offset <= MPS_OTA_FLASH_SIZE_BYTES) &&
          (len <= (MPS_OTA_FLASH_SIZE_BYTES - offset))) ? 1U : 0U;
}

static uint8_t flash_window_is_safe(void)
{
  uint32_t image_end = (uint32_t)(uintptr_t)&__data_source_end;

  if ((MPS_OTA_FLASH_BASE_ADDR < 0x08000000UL) ||
      (MPS_OTA_FLASH_END_ADDR > 0x08100000UL) ||
      (MPS_OTA_FLASH_BASE_ADDR >= MPS_OTA_FLASH_END_ADDR)) {
    return 0U;
  }

  if (image_end > MPS_OTA_FLASH_MIN_APP_FREE_ADDR) {
    return 0U;
  }

  return 1U;
}

static uint32_t flash_sector_for_addr(uint32_t addr)
{
  if (addr < 0x08004000UL) {
    return FLASH_SECTOR_0;
  }
  if (addr < 0x08008000UL) {
    return FLASH_SECTOR_1;
  }
  if (addr < 0x0800C000UL) {
    return FLASH_SECTOR_2;
  }
  if (addr < 0x08010000UL) {
    return FLASH_SECTOR_3;
  }
  if (addr < 0x08020000UL) {
    return FLASH_SECTOR_4;
  }
  if (addr < 0x08040000UL) {
    return FLASH_SECTOR_5;
  }
  if (addr < 0x08060000UL) {
    return FLASH_SECTOR_6;
  }
  if (addr < 0x08080000UL) {
    return FLASH_SECTOR_7;
  }
  if (addr < 0x080A0000UL) {
    return FLASH_SECTOR_8;
  }
  if (addr < 0x080C0000UL) {
    return FLASH_SECTOR_9;
  }
  if (addr < 0x080E0000UL) {
    return FLASH_SECTOR_10;
  }

  return FLASH_SECTOR_11;
}

static MPS_OtaStorageResult_t flash_prepare(void *context, uint32_t image_size)
{
  FLASH_EraseInitTypeDef erase;
  uint32_t sector_error = 0U;
  uint32_t first_sector;
  uint32_t last_sector;
  HAL_StatusTypeDef status;

  (void)context;

  if ((image_size == 0U) || (image_size > MPS_OTA_FLASH_SIZE_BYTES)) {
    return MPS_OTA_STORAGE_ERR_BOUNDS;
  }
  if (flash_window_is_safe() == 0U) {
    return MPS_OTA_STORAGE_ERR_BOUNDS;
  }

  first_sector = flash_sector_for_addr(MPS_OTA_FLASH_BASE_ADDR);
  last_sector = flash_sector_for_addr(MPS_OTA_FLASH_END_ADDR - 1U);

  memset(&erase, 0, sizeof(erase));
  erase.TypeErase = FLASH_TYPEERASE_SECTORS;
  erase.Sector = first_sector;
  erase.NbSectors = (last_sector - first_sector) + 1U;
  erase.VoltageRange = FLASH_VOLTAGE_RANGE_3;

  if (HAL_FLASH_Unlock() != HAL_OK) {
    return MPS_OTA_STORAGE_ERR_ERASE;
  }

  status = HAL_FLASHEx_Erase(&erase, &sector_error);
  (void)HAL_FLASH_Lock();

  return (status == HAL_OK) ? MPS_OTA_STORAGE_OK
                            : MPS_OTA_STORAGE_ERR_ERASE;
}

static MPS_OtaStorageResult_t flash_write(void *context,
                                          uint32_t offset,
                                          const uint8_t *data,
                                          uint32_t len)
{
  uint32_t i;

  (void)context;

  if ((data == NULL) && (len != 0U)) {
    return MPS_OTA_STORAGE_ERR_BAD_ARG;
  }
  if ((flash_range_valid(offset, len) == 0U) ||
      (flash_window_is_safe() == 0U)) {
    return MPS_OTA_STORAGE_ERR_BOUNDS;
  }

  if (HAL_FLASH_Unlock() != HAL_OK) {
    return MPS_OTA_STORAGE_ERR_WRITE;
  }

  for (i = 0U; i < len; i++) {
    uint32_t addr = MPS_OTA_FLASH_BASE_ADDR + offset + i;

    if (HAL_FLASH_Program(FLASH_TYPEPROGRAM_BYTE,
                          addr,
                          data[i]) != HAL_OK) {
      (void)HAL_FLASH_Lock();
      return MPS_OTA_STORAGE_ERR_WRITE;
    }
  }

  (void)HAL_FLASH_Lock();
  return MPS_OTA_STORAGE_OK;
}

static MPS_OtaStorageResult_t flash_read(void *context,
                                         uint32_t offset,
                                         uint8_t *data,
                                         uint32_t len)
{
  const uint8_t *src;

  (void)context;

  if ((data == NULL) && (len != 0U)) {
    return MPS_OTA_STORAGE_ERR_BAD_ARG;
  }
  if (flash_range_valid(offset, len) == 0U) {
    return MPS_OTA_STORAGE_ERR_BOUNDS;
  }

  src = (const uint8_t *)(uintptr_t)(MPS_OTA_FLASH_BASE_ADDR + offset);
  if (len != 0U) {
    memcpy(data, src, len);
  }
  return MPS_OTA_STORAGE_OK;
}

static const uint8_t *flash_direct_ptr(void *context)
{
  (void)context;
  return (const uint8_t *)(uintptr_t)MPS_OTA_FLASH_BASE_ADDR;
}

MPS_OtaStorageResult_t MPS_OtaFlashStorage_SelectBackend(void)
{
  MPS_OtaStorageBackend_t backend;

  if (flash_window_is_safe() == 0U) {
    return MPS_OTA_STORAGE_ERR_BOUNDS;
  }

  memset(&backend, 0, sizeof(backend));
  backend.context = NULL;
  backend.capacity = MPS_OTA_FLASH_SIZE_BYTES;
  backend.prepare = flash_prepare;
  backend.write = flash_write;
  backend.read = flash_read;
  backend.direct_ptr = flash_direct_ptr;

  return MPS_OtaStorage_SetBackend(&backend);
}

MPS_OtaStorageResult_t MPS_OtaFlashStorage_SmokeTest(void)
{
  uint32_t i;
  uint32_t crc32 = 0U;
  uint32_t expected_crc32;
  MPS_OtaStorageResult_t result;

  for (i = 0U; i < sizeof(s_flash_smoke_pattern); i++) {
    s_flash_smoke_pattern[i] = (uint8_t)((i * 17U + 3U) & 0xFFU);
  }
  expected_crc32 = MPS_OtaReceiver_Crc32(s_flash_smoke_pattern,
                                         sizeof(s_flash_smoke_pattern));

  result = MPS_OtaFlashStorage_SelectBackend();
  if (result != MPS_OTA_STORAGE_OK) {
    return result;
  }

  result = MPS_OtaStorage_Prepare(sizeof(s_flash_smoke_pattern));
  if (result != MPS_OTA_STORAGE_OK) {
    return result;
  }

  result = MPS_OtaStorage_Write(0U,
                                s_flash_smoke_pattern,
                                sizeof(s_flash_smoke_pattern));
  if (result != MPS_OTA_STORAGE_OK) {
    return result;
  }

  result = MPS_OtaStorage_Read(0U,
                               s_flash_smoke_readback,
                               sizeof(s_flash_smoke_readback));
  if (result != MPS_OTA_STORAGE_OK) {
    return result;
  }
  if (memcmp(s_flash_smoke_pattern,
             s_flash_smoke_readback,
             sizeof(s_flash_smoke_pattern)) != 0) {
    return MPS_OTA_STORAGE_ERR_VERIFY;
  }

  result = MPS_OtaStorage_Crc32(0U, sizeof(s_flash_smoke_pattern), &crc32);
  if ((result != MPS_OTA_STORAGE_OK) || (crc32 != expected_crc32)) {
    return MPS_OTA_STORAGE_ERR_VERIFY;
  }

  return MPS_OTA_STORAGE_OK;
}

#else

MPS_OtaStorageResult_t MPS_OtaFlashStorage_SelectBackend(void)
{
  return MPS_OTA_STORAGE_ERR_BAD_ARG;
}

MPS_OtaStorageResult_t MPS_OtaFlashStorage_SmokeTest(void)
{
  return MPS_OTA_STORAGE_ERR_BAD_ARG;
}

#endif
