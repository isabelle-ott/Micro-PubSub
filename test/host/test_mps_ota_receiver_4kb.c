#include "mps_ota_receiver.h"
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

#define TEST_IMAGE_SIZE 4096U
#define TEST_CHUNK_SIZE 32U

static uint8_t s_image[TEST_IMAGE_SIZE];

static void FillImage(void)
{
  uint32_t i;

  for (i = 0U; i < TEST_IMAGE_SIZE; i++) {
    s_image[i] = (uint8_t)((i * 37U + 13U) & 0xFFU);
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

static void MakeChunk(uint32_t offset,
                      uint16_t len,
                      uint8_t *payload,
                      size_t payload_capacity)
{
  MPS_OtaChunkHeader_t *header = (MPS_OtaChunkHeader_t *)payload;
  uint8_t *data = &payload[sizeof(MPS_OtaChunkHeader_t)];

  memset(payload, 0, payload_capacity);
  header->offset = offset;
  header->chunk_len = len;
  memcpy(data, &s_image[offset], len);
  header->chunk_crc16 = MPS_Crc16Ccitt(data, len);
}

static int TestReceives4KbImageInRam(void)
{
  uint8_t chunk_payload[sizeof(MPS_OtaChunkHeader_t) + TEST_CHUNK_SIZE];
  MPS_OtaReceiverStatus_t status;
  MPS_OtaStartPayload_t start;
  MPS_OtaFinishPayload_t finish;
  uint32_t image_crc32;
  uint32_t offset;
  const uint8_t *storage;

  FillImage();
  MPS_OtaReceiver_Init();
  image_crc32 = MPS_OtaReceiver_Crc32(s_image, TEST_IMAGE_SIZE);
  start = MakeStart(image_crc32);

  TEST_ASSERT(MPS_OtaReceiver_OnCtrl(&start, sizeof(start)) ==
              MPS_OTA_RECEIVER_OK);
  status = MPS_OtaReceiver_GetStatus();
  TEST_ASSERT(status.state == MPS_OTA_RECEIVER_STATE_RECEIVING);
  TEST_ASSERT(status.next_offset == 0U);
  TEST_ASSERT(status.status == MPS_ACK_STATUS_OK);

  for (offset = 0U; offset < TEST_IMAGE_SIZE; offset += TEST_CHUNK_SIZE) {
    MakeChunk(offset, TEST_CHUNK_SIZE, chunk_payload, sizeof(chunk_payload));
    TEST_ASSERT(MPS_OtaReceiver_OnChunk(chunk_payload,
                                        sizeof(chunk_payload)) ==
                MPS_OTA_RECEIVER_OK);
    status = MPS_OtaReceiver_GetStatus();
    TEST_ASSERT(status.next_offset == (offset + TEST_CHUNK_SIZE));
    TEST_ASSERT(status.status == MPS_ACK_STATUS_OK);
  }

  finish = MakeFinish(image_crc32);
  TEST_ASSERT(MPS_OtaReceiver_OnCtrl(&finish, sizeof(finish)) ==
              MPS_OTA_RECEIVER_OK);

  status = MPS_OtaReceiver_GetStatus();
  TEST_ASSERT(status.state == MPS_OTA_RECEIVER_STATE_DONE);
  TEST_ASSERT(status.next_offset == TEST_IMAGE_SIZE);
  TEST_ASSERT(status.status == MPS_ACK_STATUS_OK);
  TEST_ASSERT(status.computed_crc32 == image_crc32);

  storage = MPS_OtaReceiver_GetStorage();
  TEST_ASSERT(storage != NULL);
  TEST_ASSERT(memcmp(storage, s_image, TEST_IMAGE_SIZE) == 0);
  return 0;
}

static int TestRejectsBadChunkCrcWithoutAdvancingOffset(void)
{
  uint8_t chunk_payload[sizeof(MPS_OtaChunkHeader_t) + TEST_CHUNK_SIZE];
  MPS_OtaChunkHeader_t *header;
  MPS_OtaReceiverStatus_t status;
  MPS_OtaStartPayload_t start;
  uint32_t image_crc32;

  FillImage();
  MPS_OtaReceiver_Init();
  image_crc32 = MPS_OtaReceiver_Crc32(s_image, TEST_IMAGE_SIZE);
  start = MakeStart(image_crc32);
  TEST_ASSERT(MPS_OtaReceiver_OnCtrl(&start, sizeof(start)) ==
              MPS_OTA_RECEIVER_OK);

  MakeChunk(0U, TEST_CHUNK_SIZE, chunk_payload, sizeof(chunk_payload));
  header = (MPS_OtaChunkHeader_t *)chunk_payload;
  header->chunk_crc16 ^= 0x0001U;

  TEST_ASSERT(MPS_OtaReceiver_OnChunk(chunk_payload,
                                      sizeof(chunk_payload)) ==
              MPS_OTA_RECEIVER_ERR_CRC);
  status = MPS_OtaReceiver_GetStatus();
  TEST_ASSERT(status.next_offset == 0U);
  TEST_ASSERT(status.status == MPS_ACK_STATUS_CRC_ERROR);
  TEST_ASSERT(status.error == MPS_ACK_ERROR_BAD_CRC);
  return 0;
}

static int TestRejectsOffsetMismatchWithoutWriting(void)
{
  uint8_t chunk_payload[sizeof(MPS_OtaChunkHeader_t) + TEST_CHUNK_SIZE];
  MPS_OtaReceiverStatus_t status;
  MPS_OtaStartPayload_t start;
  uint32_t image_crc32;

  FillImage();
  MPS_OtaReceiver_Init();
  image_crc32 = MPS_OtaReceiver_Crc32(s_image, TEST_IMAGE_SIZE);
  start = MakeStart(image_crc32);
  TEST_ASSERT(MPS_OtaReceiver_OnCtrl(&start, sizeof(start)) ==
              MPS_OTA_RECEIVER_OK);

  MakeChunk(TEST_CHUNK_SIZE, TEST_CHUNK_SIZE, chunk_payload, sizeof(chunk_payload));
  TEST_ASSERT(MPS_OtaReceiver_OnChunk(chunk_payload,
                                      sizeof(chunk_payload)) ==
              MPS_OTA_RECEIVER_ERR_OFFSET);
  status = MPS_OtaReceiver_GetStatus();
  TEST_ASSERT(status.next_offset == 0U);
  TEST_ASSERT(status.status == MPS_ACK_STATUS_BAD_LENGTH);
  TEST_ASSERT(status.error == MPS_ACK_ERROR_BAD_SEQUENCE);
  return 0;
}

int main(void)
{
  TEST_ASSERT(TestReceives4KbImageInRam() == 0);
  TEST_ASSERT(TestRejectsBadChunkCrcWithoutAdvancingOffset() == 0);
  TEST_ASSERT(TestRejectsOffsetMismatchWithoutWriting() == 0);

  printf("PASS test_mps_ota_receiver_4kb\n");
  return 0;
}
