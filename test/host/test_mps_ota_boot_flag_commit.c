#include "mps_boot_flag.h"
#include "mps_boot_flag_storage.h"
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

#define TEST_IMAGE_SIZE 128U
#define TEST_CHUNK_SIZE 32U

static uint8_t s_image[TEST_IMAGE_SIZE];

static void FillImage(void)
{
  uint32_t i;

  for (i = 0U; i < TEST_IMAGE_SIZE; i++) {
    s_image[i] = (uint8_t)((i * 19U + 5U) & 0xFFU);
  }
  s_image[0] = 0x00U;
  s_image[1] = 0x00U;
  s_image[2] = 0x02U;
  s_image[3] = 0x20U;
  s_image[4] = 0x41U;
  s_image[5] = 0x00U;
  s_image[6] = 0x08U;
  s_image[7] = 0x08U;
}

static MPS_OtaStartPayload_t MakeStart(uint32_t image_crc32)
{
  MPS_OtaStartPayload_t start;

  memset(&start, 0, sizeof(start));
  start.cmd = MPS_OTA_CMD_BEGIN;
  start.chunk_size = TEST_CHUNK_SIZE;
  start.image_size = TEST_IMAGE_SIZE;
  start.image_crc32 = image_crc32;
  start.image_version = 2U;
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

static int ReceiveImage(uint32_t finish_crc32)
{
  MPS_OtaStartPayload_t start;
  MPS_OtaFinishPayload_t finish;
  uint8_t chunk_payload[sizeof(MPS_OtaChunkHeader_t) + TEST_CHUNK_SIZE];
  uint32_t image_crc32;
  uint32_t offset;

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

  finish = MakeFinish(finish_crc32);
  return (int)MPS_OtaReceiver_OnCtrl(&finish, sizeof(finish));
}

static int TestSuccessfulFinishMarksAppBActive(void)
{
  MPS_BootFlag_t flag;
  MPS_OtaReceiverStatus_t status;
  uint32_t image_crc32;

  FillImage();
  image_crc32 = MPS_OtaReceiver_Crc32(s_image, TEST_IMAGE_SIZE);
  MPS_BootFlagStorage_TestReset();
  MPS_OtaReceiver_Init();

  TEST_ASSERT(ReceiveImage(image_crc32) == MPS_OTA_RECEIVER_OK);
  status = MPS_OtaReceiver_GetStatus();
  TEST_ASSERT(status.state == MPS_OTA_RECEIVER_STATE_DONE);
  TEST_ASSERT(status.status == MPS_ACK_STATUS_OK);

  TEST_ASSERT(MPS_BootFlagStorage_Read(&flag) ==
              MPS_BOOT_FLAG_STORAGE_OK);
  TEST_ASSERT(MPS_BootFlag_IsValid(&flag) == 1U);
  TEST_ASSERT(flag.active_slot == MPS_BOOT_SLOT_B);
  TEST_ASSERT(flag.pending_slot == MPS_BOOT_SLOT_NONE);
  TEST_ASSERT(flag.confirmed == 1U);
  return 0;
}

static int TestBadFinishCrcDoesNotMarkBootFlag(void)
{
  MPS_BootFlag_t flag;
  uint32_t image_crc32;

  FillImage();
  image_crc32 = MPS_OtaReceiver_Crc32(s_image, TEST_IMAGE_SIZE);
  MPS_BootFlagStorage_TestReset();
  MPS_OtaReceiver_Init();

  TEST_ASSERT(ReceiveImage(image_crc32 ^ 0x00000001UL) ==
              MPS_OTA_RECEIVER_ERR_CRC);
  TEST_ASSERT(MPS_BootFlagStorage_Read(&flag) ==
              MPS_BOOT_FLAG_STORAGE_OK);
  TEST_ASSERT(MPS_BootFlag_IsValid(&flag) == 0U);
  return 0;
}

static int TestInvalidVectorDoesNotMarkBootFlag(void)
{
  MPS_BootFlag_t flag;
  uint32_t image_crc32;

  FillImage();
  s_image[0] = 0xFFU;
  s_image[1] = 0xFFU;
  s_image[2] = 0xFFU;
  s_image[3] = 0xFFU;
  image_crc32 = MPS_OtaReceiver_Crc32(s_image, TEST_IMAGE_SIZE);
  MPS_BootFlagStorage_TestReset();
  MPS_OtaReceiver_Init();

  TEST_ASSERT(ReceiveImage(image_crc32) == MPS_OTA_RECEIVER_ERR_BAD_STATE);
  TEST_ASSERT(MPS_BootFlagStorage_Read(&flag) ==
              MPS_BOOT_FLAG_STORAGE_OK);
  TEST_ASSERT(MPS_BootFlag_IsValid(&flag) == 0U);
  return 0;
}

int main(void)
{
  TEST_ASSERT(TestSuccessfulFinishMarksAppBActive() == 0);
  TEST_ASSERT(TestBadFinishCrcDoesNotMarkBootFlag() == 0);
  TEST_ASSERT(TestInvalidVectorDoesNotMarkBootFlag() == 0);

  printf("PASS test_mps_ota_boot_flag_commit\n");
  return 0;
}
