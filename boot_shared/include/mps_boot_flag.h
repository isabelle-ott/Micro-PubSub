#ifndef MPS_BOOT_FLAG_H
#define MPS_BOOT_FLAG_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MPS_BOOT_FLAG_MAGIC   (0x4D505342UL) /* "BSPM" little-endian */
#define MPS_BOOT_FLAG_VERSION (1U)

typedef enum {
  MPS_BOOT_SLOT_NONE = 0U,
  MPS_BOOT_SLOT_A = 1U,
  MPS_BOOT_SLOT_B = 2U
} MPS_BootSlot_t;

typedef struct __attribute__((packed, aligned(4))) {
  uint32_t magic;
  uint16_t version;
  uint16_t size;
  uint32_t active_slot;
  uint32_t pending_slot;
  uint32_t confirmed;
  uint32_t boot_count;
  uint32_t crc32;
} MPS_BootFlag_t;

uint32_t MPS_BootFlag_Crc32(const MPS_BootFlag_t *flag);
uint8_t MPS_BootFlag_IsValid(const MPS_BootFlag_t *flag);

#ifdef __cplusplus
}
#endif

#endif /* MPS_BOOT_FLAG_H */
