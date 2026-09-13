#ifndef MPS_BOOT_FLAG_STORAGE_H
#define MPS_BOOT_FLAG_STORAGE_H

#include "mps_boot_flag.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  MPS_BOOT_FLAG_STORAGE_OK = 0,
  MPS_BOOT_FLAG_STORAGE_ERR_BAD_ARG = -1,
  MPS_BOOT_FLAG_STORAGE_ERR_ERASE = -2,
  MPS_BOOT_FLAG_STORAGE_ERR_WRITE = -3,
  MPS_BOOT_FLAG_STORAGE_ERR_READ = -4,
  MPS_BOOT_FLAG_STORAGE_ERR_VERIFY = -5
} MPS_BootFlagStorageResult_t;

MPS_BootFlagStorageResult_t MPS_BootFlagStorage_Read(MPS_BootFlag_t *out);
MPS_BootFlagStorageResult_t MPS_BootFlagStorage_WriteActiveSlot(
    MPS_BootSlot_t active_slot);

#ifdef TEST
void MPS_BootFlagStorage_TestReset(void);
#endif

#ifdef __cplusplus
}
#endif

#endif /* MPS_BOOT_FLAG_STORAGE_H */
