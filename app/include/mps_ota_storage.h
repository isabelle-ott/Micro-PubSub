#ifndef MPS_OTA_STORAGE_H
#define MPS_OTA_STORAGE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef MPS_OTA_STORAGE_DEFAULT_SIZE
#define MPS_OTA_STORAGE_DEFAULT_SIZE 4096U
#endif

typedef enum {
  MPS_OTA_STORAGE_OK = 0,
  MPS_OTA_STORAGE_ERR_BAD_ARG = -1,
  MPS_OTA_STORAGE_ERR_BOUNDS = -2,
  MPS_OTA_STORAGE_ERR_ERASE = -3,
  MPS_OTA_STORAGE_ERR_WRITE = -4,
  MPS_OTA_STORAGE_ERR_READ = -5,
  MPS_OTA_STORAGE_ERR_VERIFY = -6
} MPS_OtaStorageResult_t;

typedef struct {
  void *context;
  uint32_t capacity;
  MPS_OtaStorageResult_t (*prepare)(void *context, uint32_t image_size);
  MPS_OtaStorageResult_t (*write)(void *context,
                                  uint32_t offset,
                                  const uint8_t *data,
                                  uint32_t len);
  MPS_OtaStorageResult_t (*read)(void *context,
                                 uint32_t offset,
                                 uint8_t *data,
                                 uint32_t len);
  const uint8_t *(*direct_ptr)(void *context);
} MPS_OtaStorageBackend_t;

void MPS_OtaStorage_ResetBackend(void);
MPS_OtaStorageResult_t MPS_OtaStorage_SetBackend(
    const MPS_OtaStorageBackend_t *backend);
uint32_t MPS_OtaStorage_GetCapacity(void);
MPS_OtaStorageResult_t MPS_OtaStorage_Prepare(uint32_t image_size);
MPS_OtaStorageResult_t MPS_OtaStorage_Write(uint32_t offset,
                                            const uint8_t *data,
                                            uint32_t len);
MPS_OtaStorageResult_t MPS_OtaStorage_Read(uint32_t offset,
                                           uint8_t *data,
                                           uint32_t len);
MPS_OtaStorageResult_t MPS_OtaStorage_Crc32(uint32_t offset,
                                            uint32_t len,
                                            uint32_t *crc32);
const uint8_t *MPS_OtaStorage_DirectPtr(void);

#ifdef __cplusplus
}
#endif

#endif /* MPS_OTA_STORAGE_H */
