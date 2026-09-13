#include "mps_boot_flag.h"

#include <stddef.h>

#define MPS_BOOT_FLAG_CRC32_INIT (0xFFFFFFFFUL)
#define MPS_BOOT_FLAG_CRC32_POLY (0xEDB88320UL)

static uint32_t crc32_update(uint32_t crc, const uint8_t *data, uint32_t len)
{
  uint32_t i;
  uint8_t bit;

  if ((data == NULL) && (len != 0U)) {
    return 0U;
  }

  for (i = 0U; i < len; i++) {
    crc ^= data[i];
    for (bit = 0U; bit < 8U; bit++) {
      if ((crc & 1UL) != 0UL) {
        crc = (crc >> 1) ^ MPS_BOOT_FLAG_CRC32_POLY;
      } else {
        crc >>= 1;
      }
    }
  }

  return crc;
}

uint32_t MPS_BootFlag_Crc32(const MPS_BootFlag_t *flag)
{
  const uint8_t *data = (const uint8_t *)flag;
  size_t len = offsetof(MPS_BootFlag_t, crc32);

  if (flag == NULL) {
    return 0U;
  }

  return ~crc32_update(MPS_BOOT_FLAG_CRC32_INIT, data, (uint32_t)len);
}

uint8_t MPS_BootFlag_IsValid(const MPS_BootFlag_t *flag)
{
  if (flag == NULL) {
    return 0U;
  }
  if ((flag->magic != MPS_BOOT_FLAG_MAGIC) ||
      (flag->version != MPS_BOOT_FLAG_VERSION) ||
      (flag->size != sizeof(MPS_BootFlag_t))) {
    return 0U;
  }
  if ((flag->active_slot != MPS_BOOT_SLOT_A) &&
      (flag->active_slot != MPS_BOOT_SLOT_B)) {
    return 0U;
  }
  if ((flag->pending_slot != MPS_BOOT_SLOT_NONE) &&
      (flag->pending_slot != MPS_BOOT_SLOT_A) &&
      (flag->pending_slot != MPS_BOOT_SLOT_B)) {
    return 0U;
  }

  return (flag->crc32 == MPS_BootFlag_Crc32(flag)) ? 1U : 0U;
}
