#include "mps_ota_storage.h"

#include <string.h>

#define MPS_OTA_STORAGE_CRC32_INIT (0xFFFFFFFFUL)
#define MPS_OTA_STORAGE_CRC32_POLY (0xEDB88320UL)

static uint8_t s_default_storage[MPS_OTA_STORAGE_DEFAULT_SIZE];
static MPS_OtaStorageBackend_t s_backend;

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
        crc = (crc >> 1) ^ MPS_OTA_STORAGE_CRC32_POLY;
      } else {
        crc >>= 1;
      }
    }
  }

  return crc;
}

static MPS_OtaStorageResult_t ram_prepare(void *context, uint32_t image_size)
{
  uint8_t *storage = (uint8_t *)context;

  if ((storage == NULL) || (image_size > sizeof(s_default_storage))) {
    return MPS_OTA_STORAGE_ERR_BOUNDS;
  }

  (void)memset(storage, 0xFF, sizeof(s_default_storage));
  return MPS_OTA_STORAGE_OK;
}

static MPS_OtaStorageResult_t ram_write(void *context,
                                        uint32_t offset,
                                        const uint8_t *data,
                                        uint32_t len)
{
  uint8_t *storage = (uint8_t *)context;

  if ((storage == NULL) || ((data == NULL) && (len != 0U))) {
    return MPS_OTA_STORAGE_ERR_BAD_ARG;
  }
  if ((offset > sizeof(s_default_storage)) ||
      (len > (sizeof(s_default_storage) - offset))) {
    return MPS_OTA_STORAGE_ERR_BOUNDS;
  }

  if (len != 0U) {
    (void)memcpy(&storage[offset], data, len);
  }
  return MPS_OTA_STORAGE_OK;
}

static MPS_OtaStorageResult_t ram_read(void *context,
                                       uint32_t offset,
                                       uint8_t *data,
                                       uint32_t len)
{
  const uint8_t *storage = (const uint8_t *)context;

  if ((storage == NULL) || ((data == NULL) && (len != 0U))) {
    return MPS_OTA_STORAGE_ERR_BAD_ARG;
  }
  if ((offset > sizeof(s_default_storage)) ||
      (len > (sizeof(s_default_storage) - offset))) {
    return MPS_OTA_STORAGE_ERR_BOUNDS;
  }

  if (len != 0U) {
    (void)memcpy(data, &storage[offset], len);
  }
  return MPS_OTA_STORAGE_OK;
}

static const uint8_t *ram_direct_ptr(void *context)
{
  return (const uint8_t *)context;
}

void MPS_OtaStorage_ResetBackend(void)
{
  (void)memset(s_default_storage, 0xFF, sizeof(s_default_storage));
  s_backend.context = s_default_storage;
  s_backend.capacity = (uint32_t)sizeof(s_default_storage);
  s_backend.prepare = ram_prepare;
  s_backend.write = ram_write;
  s_backend.read = ram_read;
  s_backend.direct_ptr = ram_direct_ptr;
}

MPS_OtaStorageResult_t MPS_OtaStorage_SetBackend(
    const MPS_OtaStorageBackend_t *backend)
{
  if ((backend == NULL) || (backend->capacity == 0U) ||
      (backend->prepare == NULL) || (backend->write == NULL) ||
      (backend->read == NULL)) {
    return MPS_OTA_STORAGE_ERR_BAD_ARG;
  }

  s_backend = *backend;
  return MPS_OTA_STORAGE_OK;
}

uint32_t MPS_OtaStorage_GetCapacity(void)
{
  if (s_backend.capacity == 0U) {
    MPS_OtaStorage_ResetBackend();
  }

  return s_backend.capacity;
}

MPS_OtaStorageResult_t MPS_OtaStorage_Prepare(uint32_t image_size)
{
  if (s_backend.capacity == 0U) {
    MPS_OtaStorage_ResetBackend();
  }
  if (image_size > s_backend.capacity) {
    return MPS_OTA_STORAGE_ERR_BOUNDS;
  }

  return s_backend.prepare(s_backend.context, image_size);
}

MPS_OtaStorageResult_t MPS_OtaStorage_Write(uint32_t offset,
                                            const uint8_t *data,
                                            uint32_t len)
{
  if (s_backend.capacity == 0U) {
    MPS_OtaStorage_ResetBackend();
  }
  if ((data == NULL) && (len != 0U)) {
    return MPS_OTA_STORAGE_ERR_BAD_ARG;
  }
  if ((offset > s_backend.capacity) || (len > (s_backend.capacity - offset))) {
    return MPS_OTA_STORAGE_ERR_BOUNDS;
  }

  return s_backend.write(s_backend.context, offset, data, len);
}

MPS_OtaStorageResult_t MPS_OtaStorage_Read(uint32_t offset,
                                           uint8_t *data,
                                           uint32_t len)
{
  if (s_backend.capacity == 0U) {
    MPS_OtaStorage_ResetBackend();
  }
  if ((data == NULL) && (len != 0U)) {
    return MPS_OTA_STORAGE_ERR_BAD_ARG;
  }
  if ((offset > s_backend.capacity) || (len > (s_backend.capacity - offset))) {
    return MPS_OTA_STORAGE_ERR_BOUNDS;
  }

  return s_backend.read(s_backend.context, offset, data, len);
}

MPS_OtaStorageResult_t MPS_OtaStorage_Crc32(uint32_t offset,
                                            uint32_t len,
                                            uint32_t *crc32)
{
  uint8_t buffer[32U];
  uint32_t remaining = len;
  uint32_t current_offset = offset;
  uint32_t crc = MPS_OTA_STORAGE_CRC32_INIT;

  if (crc32 == NULL) {
    return MPS_OTA_STORAGE_ERR_BAD_ARG;
  }
  if (s_backend.capacity == 0U) {
    MPS_OtaStorage_ResetBackend();
  }
  if ((offset > s_backend.capacity) || (len > (s_backend.capacity - offset))) {
    return MPS_OTA_STORAGE_ERR_BOUNDS;
  }

  while (remaining != 0U) {
    uint32_t step = (remaining > sizeof(buffer)) ? sizeof(buffer) : remaining;

    if (MPS_OtaStorage_Read(current_offset, buffer, step) !=
        MPS_OTA_STORAGE_OK) {
      return MPS_OTA_STORAGE_ERR_READ;
    }

    crc = crc32_update(crc, buffer, step);
    current_offset += step;
    remaining -= step;
  }

  *crc32 = ~crc;
  return MPS_OTA_STORAGE_OK;
}

const uint8_t *MPS_OtaStorage_DirectPtr(void)
{
  if (s_backend.capacity == 0U) {
    MPS_OtaStorage_ResetBackend();
  }
  if (s_backend.direct_ptr == NULL) {
    return NULL;
  }

  return s_backend.direct_ptr(s_backend.context);
}
