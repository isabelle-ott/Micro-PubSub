#include "mps_api_platform.h"
#include "mps_ota_receiver.h"
#include "mps_ota_topic_adapter.h"
#include "mps_protocol.h"
#include "mps_topic.h"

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
static uint32_t s_publish_calls;
static MPS_ApiTopicRoute_t s_last_route;
static MPS_OtaStatusPayload_t s_last_status;
static size_t s_last_len;

int MPS_ApiPlatformPublish(const MPS_ApiTopicRoute_t *route,
                           const void *data,
                           size_t len)
{
  if ((route == NULL) || (data == NULL) ||
      (len != sizeof(MPS_OtaStatusPayload_t))) {
    return MPS_API_ERR_BAD_ARG;
  }

  s_publish_calls++;
  s_last_route = *route;
  memcpy(&s_last_status, data, sizeof(s_last_status));
  s_last_len = len;
  return MPS_API_OK;
}

int MPS_ApiPlatformSubscribe(const MPS_ApiTopicRoute_t *route,
                             MPS_SubscribeCallback_t callback,
                             void *user)
{
  (void)route;
  (void)callback;
  (void)user;
  return MPS_API_ERR_BACKEND;
}

static void ResetHarness(void)
{
  memset(&s_last_route, 0, sizeof(s_last_route));
  memset(&s_last_status, 0, sizeof(s_last_status));
  s_publish_calls = 0U;
  s_last_len = 0U;
  MPS_OtaTopicAdapter_Init();
}

static void FillImage(void)
{
  uint32_t i;

  for (i = 0U; i < TEST_IMAGE_SIZE; i++) {
    s_image[i] = (uint8_t)((i * 19U + 5U) & 0xFFU);
  }
}

static void BuildFrame(MPS_Frame_t *frame,
                       uint16_t topic_id,
                       uint8_t frame_type,
                       const void *payload,
                       uint16_t payload_len)
{
  memset(frame, 0, sizeof(*frame));
  frame->magic_word = MPS_MAGIC_WORD;
  frame->version = MPS_PROTOCOL_VERSION;
  frame->topic_id = topic_id;
  frame->frame_type = frame_type;
  frame->payload_len = payload_len;
  if (payload_len != 0U) {
    memcpy(frame->payload, payload, payload_len);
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

static int AssertStatus(uint32_t expected_offset,
                        uint16_t expected_status,
                        uint16_t expected_error)
{
  TEST_ASSERT(s_publish_calls != 0U);
  TEST_ASSERT(s_last_route.topic_id == MPS_TOPIC_OTA_STATUS);
  TEST_ASSERT(s_last_route.frame_type == MPS_FRAME_TYPE_TOPIC_NORMAL);
  TEST_ASSERT(s_last_route.tx_class == MPS_API_TX_CLASS_STATE);
  TEST_ASSERT(s_last_len == sizeof(MPS_OtaStatusPayload_t));
  TEST_ASSERT(s_last_status.offset == expected_offset);
  TEST_ASSERT(s_last_status.status == expected_status);
  TEST_ASSERT(s_last_status.error == expected_error);
  return 0;
}

static int TestAdapterPublishesStatusFor4KbTransfer(void)
{
  uint8_t chunk_payload[sizeof(MPS_OtaChunkHeader_t) + TEST_CHUNK_SIZE];
  MPS_Frame_t frame;
  MPS_OtaStartPayload_t start;
  MPS_OtaFinishPayload_t finish;
  uint32_t image_crc32;
  uint32_t offset;

  ResetHarness();
  FillImage();
  image_crc32 = MPS_OtaReceiver_Crc32(s_image, TEST_IMAGE_SIZE);
  start = MakeStart(image_crc32);
  BuildFrame(&frame,
             MPS_TOPIC_OTA_CTRL,
             MPS_FRAME_TYPE_OTA_CTRL,
             &start,
             sizeof(start));

  TEST_ASSERT(MPS_OtaTopicAdapter_HandleFrame(&frame) ==
              MPS_OTA_TOPIC_ADAPTER_OK);
  TEST_ASSERT(AssertStatus(0U, MPS_ACK_STATUS_OK, MPS_ACK_ERROR_NONE) == 0);

  for (offset = 0U; offset < TEST_IMAGE_SIZE; offset += TEST_CHUNK_SIZE) {
    uint16_t payload_len = MakeChunk(offset,
                                     chunk_payload,
                                     sizeof(chunk_payload));
    BuildFrame(&frame,
               MPS_TOPIC_OTA_CHUNK,
               MPS_FRAME_TYPE_OTA_CHUNK,
               chunk_payload,
               payload_len);
    TEST_ASSERT(MPS_OtaTopicAdapter_HandleFrame(&frame) ==
                MPS_OTA_TOPIC_ADAPTER_OK);
    TEST_ASSERT(AssertStatus(offset + TEST_CHUNK_SIZE,
                             MPS_ACK_STATUS_OK,
                             MPS_ACK_ERROR_NONE) == 0);
  }

  finish = MakeFinish(image_crc32);
  BuildFrame(&frame,
             MPS_TOPIC_OTA_CTRL,
             MPS_FRAME_TYPE_OTA_CTRL,
             &finish,
             sizeof(finish));
  TEST_ASSERT(MPS_OtaTopicAdapter_HandleFrame(&frame) ==
              MPS_OTA_TOPIC_ADAPTER_OK);
  TEST_ASSERT(AssertStatus(TEST_IMAGE_SIZE,
                           MPS_ACK_STATUS_OK,
                           MPS_ACK_ERROR_NONE) == 0);
  TEST_ASSERT(memcmp(MPS_OtaReceiver_GetStorage(),
                     s_image,
                     TEST_IMAGE_SIZE) == 0);
  return 0;
}

static int TestAdapterPublishesCrcErrorStatus(void)
{
  uint8_t chunk_payload[sizeof(MPS_OtaChunkHeader_t) + TEST_CHUNK_SIZE];
  MPS_OtaChunkHeader_t *header;
  MPS_Frame_t frame;
  MPS_OtaStartPayload_t start;
  uint32_t image_crc32;
  uint16_t payload_len;

  ResetHarness();
  FillImage();
  image_crc32 = MPS_OtaReceiver_Crc32(s_image, TEST_IMAGE_SIZE);
  start = MakeStart(image_crc32);
  BuildFrame(&frame,
             MPS_TOPIC_OTA_CTRL,
             MPS_FRAME_TYPE_OTA_CTRL,
             &start,
             sizeof(start));
  TEST_ASSERT(MPS_OtaTopicAdapter_HandleFrame(&frame) ==
              MPS_OTA_TOPIC_ADAPTER_OK);

  payload_len = MakeChunk(0U, chunk_payload, sizeof(chunk_payload));
  header = (MPS_OtaChunkHeader_t *)chunk_payload;
  header->chunk_crc16 ^= 0x0001U;
  BuildFrame(&frame,
             MPS_TOPIC_OTA_CHUNK,
             MPS_FRAME_TYPE_OTA_CHUNK,
             chunk_payload,
             payload_len);
  TEST_ASSERT(MPS_OtaTopicAdapter_HandleFrame(&frame) ==
              MPS_OTA_TOPIC_ADAPTER_ERR_RECEIVER);
  TEST_ASSERT(AssertStatus(0U,
                           MPS_ACK_STATUS_CRC_ERROR,
                           MPS_ACK_ERROR_BAD_CRC) == 0);
  return 0;
}

int main(void)
{
  TEST_ASSERT(TestAdapterPublishesStatusFor4KbTransfer() == 0);
  TEST_ASSERT(TestAdapterPublishesCrcErrorStatus() == 0);

  printf("PASS test_mps_ota_topic_adapter\n");
  return 0;
}
