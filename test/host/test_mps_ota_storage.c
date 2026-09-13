#include "mps_ota_receiver.h"
#include "mps_ota_storage.h"
#include "mps_protocol.h"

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

#define TEST_IMAGE_SIZE 128U
#define TEST_CHUNK_SIZE 32U

typedef struct {
  uint8_t bytes[TEST_IMAGE_SIZE];
  uint8_t fail_write;
} FailingStorageContext_t;

static uint8_t s_image[TEST_IMAGE_SIZE];
static FailingStorageContext_t s_failing_storage;

static void FillImage(void)
{
  uint32_t i;

  for (i = 0U; i < TEST_IMAGE_SIZE; i++) {
    s_image[i] = (uint8_t)((i * 13U + 9U) & 0xFFU);
  }
}

static MPS_OtaStartPayload_t MakeStart(uint32_t image_crc32)
{
  MPS_OtaStartPayload_t start;

  memset(&start, 0, sizeof(start));
  start.cmd = MPS_OTA_CMD_BEGIN;
  start.chunk_size = TEST_CHUNK_SIZE;
  start.image_size = TEST_IMAGE_SIZE;
  start.image_crc32 = image_crc32;
  start.image_version = 1U;
  return start;
}

static MPS_OtaFinishPayload_t MakeFinish(uint32_t image_crc32)
{
  MPS_OtaFinishPayload_t finish;

  memset(&finish, 0, sizeof(finish));
  finish.cmd = MPS_OTA_CMD_END;
  finish.total_crc32 = image_crc32;
  return finish;
}

static uint16_t MakeChunk(uint32_t offset, uint8_t *payload, size_t capacity)
{
  MPS_OtaChunkHeader_t *header = (MPS_OtaChunkHeader_t *)payload;
  uint8_t *data = &payload[sizeof(MPS_OtaChunkHeader_t)];

  memset(payload, 0, capacity);
  header->offset = offset;
  header->chunk_len = TEST_CHUNK_SIZE;
  memcpy(data, &s_image[offset], TEST_CHUNK_SIZE);
  header->chunk_crc16 = MPS_Crc16Ccitt(data, TEST_CHUNK_SIZE);
  return (uint16_t)(sizeof(MPS_OtaChunkHeader_t) + TEST_CHUNK_SIZE);
}

static MPS_OtaStorageResult_t failing_prepare(void *context,
                                              uint32_t image_size)
{
  FailingStorageContext_t *storage = (FailingStorageContext_t *)context;

  if ((storage == NULL) || (image_size > sizeof(storage->bytes))) {
    return MPS_OTA_STORAGE_ERR_BOUNDS;
  }

  memset(storage->bytes, 0xFF, sizeof(storage->bytes));
  return MPS_OTA_STORAGE_OK;
}

static MPS_OtaStorageResult_t failing_write(void *context,
                                            uint32_t offset,
                                            const uint8_t *data,
                                            uint32_t len)
{
  FailingStorageContext_t *storage = (FailingStorageContext_t *)context;

  if ((storage == NULL) || ((data == NULL) && (len != 0U))) {
    return MPS_OTA_STORAGE_ERR_BAD_ARG;
  }
  if (storage->fail_write != 0U) {
    return MPS_OTA_STORAGE_ERR_WRITE;
  }
  if ((offset > sizeof(storage->bytes)) ||
      (len > (sizeof(storage->bytes) - offset))) {
    return MPS_OTA_STORAGE_ERR_BOUNDS;
  }

  memcpy(&storage->bytes[offset], data, len);
  return MPS_OTA_STORAGE_OK;
}

static MPS_OtaStorageResult_t failing_read(void *context,
                                           uint32_t offset,
                                           uint8_t *data,
                                           uint32_t len)
{
  FailingStorageContext_t *storage = (FailingStorageContext_t *)context;

  if ((storage == NULL) || ((data == NULL) && (len != 0U))) {
    return MPS_OTA_STORAGE_ERR_BAD_ARG;
  }
  if ((offset > sizeof(storage->bytes)) ||
      (len > (sizeof(storage->bytes) - offset))) {
    return MPS_OTA_STORAGE_ERR_BOUNDS;
  }

  memcpy(data, &storage->bytes[offset], len);
  return MPS_OTA_STORAGE_OK;
}

static const uint8_t *failing_direct_ptr(void *context)
{
  FailingStorageContext_t *storage = (FailingStorageContext_t *)context;

  return (storage != NULL) ? storage->bytes : NULL;
}

static int TestDefaultStorageReadWriteCrc(void)
{
  uint8_t readback[TEST_IMAGE_SIZE];
  uint32_t crc32 = 0U;
  uint32_t expected_crc32;

  FillImage();
  expected_crc32 = MPS_OtaReceiver_Crc32(s_image, TEST_IMAGE_SIZE);

  MPS_OtaStorage_ResetBackend();
  TEST_ASSERT(MPS_OtaStorage_GetCapacity() == MPS_OTA_STORAGE_DEFAULT_SIZE);
  TEST_ASSERT(MPS_OtaStorage_Prepare(TEST_IMAGE_SIZE) == MPS_OTA_STORAGE_OK);
  TEST_ASSERT(MPS_OtaStorage_Write(0U,
                                   s_image,
                                   TEST_IMAGE_SIZE) == MPS_OTA_STORAGE_OK);
  memset(readback, 0, sizeof(readback));
  TEST_ASSERT(MPS_OtaStorage_Read(0U,
                                  readback,
                                  TEST_IMAGE_SIZE) == MPS_OTA_STORAGE_OK);
  TEST_ASSERT(memcmp(readback, s_image, TEST_IMAGE_SIZE) == 0);
  TEST_ASSERT(MPS_OtaStorage_Crc32(0U,
                                   TEST_IMAGE_SIZE,
                                   &crc32) == MPS_OTA_STORAGE_OK);
  TEST_ASSERT(crc32 == expected_crc32);
  TEST_ASSERT(MPS_OtaStorage_Write(MPS_OTA_STORAGE_DEFAULT_SIZE - 1U,
                                   s_image,
                                   2U) == MPS_OTA_STORAGE_ERR_BOUNDS);
  return 0;
}

static int TestReceiverReportsFlashWriteFailure(void)
{
  MPS_OtaStorageBackend_t backend;
  MPS_OtaStartPayload_t start;
  uint8_t chunk_payload[sizeof(MPS_OtaChunkHeader_t) + TEST_CHUNK_SIZE];
  uint32_t image_crc32;
  MPS_OtaReceiverStatus_t status;

  FillImage();
  memset(&s_failing_storage, 0, sizeof(s_failing_storage));
  memset(&backend, 0, sizeof(backend));
  backend.context = &s_failing_storage;
  backend.capacity = sizeof(s_failing_storage.bytes);
  backend.prepare = failing_prepare;
  backend.write = failing_write;
  backend.read = failing_read;
  backend.direct_ptr = failing_direct_ptr;

  MPS_OtaReceiver_Init();
  TEST_ASSERT(MPS_OtaStorage_SetBackend(&backend) == MPS_OTA_STORAGE_OK);

  image_crc32 = MPS_OtaReceiver_Crc32(s_image, TEST_IMAGE_SIZE);
  start = MakeStart(image_crc32);
  TEST_ASSERT(MPS_OtaReceiver_OnCtrl(&start, sizeof(start)) ==
              MPS_OTA_RECEIVER_OK);

  s_failing_storage.fail_write = 1U;
  TEST_ASSERT(MakeChunk(0U,
                        chunk_payload,
                        sizeof(chunk_payload)) ==
              (sizeof(MPS_OtaChunkHeader_t) + TEST_CHUNK_SIZE));
  TEST_ASSERT(MPS_OtaReceiver_OnChunk(chunk_payload,
                                      sizeof(chunk_payload)) ==
              MPS_OTA_RECEIVER_ERR_BAD_STATE);

  status = MPS_OtaReceiver_GetStatus();
  TEST_ASSERT(status.next_offset == 0U);
  TEST_ASSERT(status.status == MPS_ACK_STATUS_FLASH_ERROR);
  TEST_ASSERT(status.error == MPS_ACK_ERROR_FLASH_WRITE);
  return 0;
}

static int TestReceiverUsesConfiguredStorage(void)
{
  MPS_OtaStorageBackend_t backend;
  MPS_OtaStartPayload_t start;
  MPS_OtaFinishPayload_t finish;
  uint8_t chunk_payload[sizeof(MPS_OtaChunkHeader_t) + TEST_CHUNK_SIZE];
  uint32_t image_crc32;
  uint32_t offset;
  MPS_OtaReceiverStatus_t status;

  FillImage();
  memset(&s_failing_storage, 0, sizeof(s_failing_storage));
  memset(&backend, 0, sizeof(backend));
  backend.context = &s_failing_storage;
  backend.capacity = sizeof(s_failing_storage.bytes);
  backend.prepare = failing_prepare;
  backend.write = failing_write;
  backend.read = failing_read;
  backend.direct_ptr = failing_direct_ptr;

  MPS_OtaReceiver_Init();
  TEST_ASSERT(MPS_OtaStorage_SetBackend(&backend) == MPS_OTA_STORAGE_OK);

  image_crc32 = MPS_OtaReceiver_Crc32(s_image, TEST_IMAGE_SIZE);
  start = MakeStart(image_crc32);
  TEST_ASSERT(MPS_OtaReceiver_OnCtrl(&start, sizeof(start)) ==
              MPS_OTA_RECEIVER_OK);

  for (offset = 0U; offset < TEST_IMAGE_SIZE; offset += TEST_CHUNK_SIZE) {
    uint16_t payload_len = MakeChunk(offset,
                                     chunk_payload,
                                     sizeof(chunk_payload));
    TEST_ASSERT(MPS_OtaReceiver_OnChunk(chunk_payload, payload_len) ==
                MPS_OTA_RECEIVER_OK);
  }

  finish = MakeFinish(image_crc32);
  TEST_ASSERT(MPS_OtaReceiver_OnCtrl(&finish, sizeof(finish)) ==
              MPS_OTA_RECEIVER_OK);

  status = MPS_OtaReceiver_GetStatus();
  TEST_ASSERT(status.state == MPS_OTA_RECEIVER_STATE_DONE);
  TEST_ASSERT(status.computed_crc32 == image_crc32);
  TEST_ASSERT(memcmp(s_failing_storage.bytes, s_image, TEST_IMAGE_SIZE) == 0);
  TEST_ASSERT(MPS_OtaReceiver_GetStorage() == s_failing_storage.bytes);
  return 0;
}

int main(void)
{
  TEST_ASSERT(TestDefaultStorageReadWriteCrc() == 0);
  TEST_ASSERT(TestReceiverReportsFlashWriteFailure() == 0);
  TEST_ASSERT(TestReceiverUsesConfiguredStorage() == 0);

  printf("PASS test_mps_ota_storage\n");
  return 0;
}
