#ifndef MPS_OTA_FLASH_STORAGE_H
#define MPS_OTA_FLASH_STORAGE_H

#include "mps_ota_storage.h"

#ifdef __cplusplus
extern "C" {
#endif

MPS_OtaStorageResult_t MPS_OtaFlashStorage_SelectBackend(void);
MPS_OtaStorageResult_t MPS_OtaFlashStorage_SmokeTest(void);

#ifdef __cplusplus
}
#endif

#endif /* MPS_OTA_FLASH_STORAGE_H */
