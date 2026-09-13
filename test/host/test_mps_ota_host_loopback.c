#include "mem_pool.h"
#include "mps_api_platform.h"
#include "mps_ota_receiver.h"
#include "mps_ota_topic_adapter.h"
#include "mps_protocol.h"
#include "mps_topic.h"
#include "mps_tx_queue.h"
#include "soc_mps_ota.h"
#include "soc_mps_pubsub.h"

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
#define TEST_MAX_LOOPBACK_STEPS 300U

static MemPool_t s_soc_tx_pool;
static uint8_t s_image[TEST_IMAGE_SIZE];
static uint32_t s_status_publishes;
static uint32_t s_status_dispatch_failures;
static uint32_t s_soc_frames_to_mcu;
static uint32_t s_adapter_receiver_errors;
static uint32_t s_corrupt_next_chunk_crc;
static uint32_t s_corrupted_chunks;
static uint32_t s_wire_frames_encoded;
static uint32_t s_wire_frames_decoded;
static uint32_t s_wire_crc_decode_failures;
static uint32_t s_corrupt_next_wire_crc;
static uint32_t s_wire_crc_corruptions;

int MPS_ApiPlatformPublish(const MPS_ApiTopicRoute_t *route,
                           const void *data,
                           size_t len)
{
  SocMpsPubSubStatus_t status;

  if ((route == NULL) || (data == NULL) ||
      (route->topic_id != MPS_TOPIC_OTA_STATUS) ||
      (route->frame_type != MPS_FRAME_TYPE_TOPIC_NORMAL) ||
      (route->tx_class != MPS_API_TX_CLASS_STATE) ||
      (len != sizeof(MPS_OtaStatusPayload_t))) {
    s_status_dispatch_failures++;
    return MPS_API_ERR_BAD_ARG;
  }

  s_status_publishes++;
  status = soc_dispatch_rx(route->topic_id, route->frame_type, data, len);
  if (status != SOC_MPS_PUBSUB_OK) {
    s_status_dispatch_failures++;
    return MPS_API_ERR_BACKEND;
  }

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

static void ResetCounters(void)
{
  s_status_publishes = 0U;
  s_status_dispatch_failures = 0U;
  s_soc_frames_to_mcu = 0U;
  s_adapter_receiver_errors = 0U;
  s_corrupt_next_chunk_crc = 0U;
  s_corrupted_chunks = 0U;
  s_wire_frames_encoded = 0U;
  s_wire_frames_decoded = 0U;
  s_wire_crc_decode_failures = 0U;
  s_corrupt_next_wire_crc = 0U;
  s_wire_crc_corruptions = 0U;
}

static int ResetLoopback(void)
{
  ResetCounters();
  mps_init(&s_soc_tx_pool);
  TEST_ASSERT(soc_mps_pubsub_init(&s_soc_tx_pool) == SOC_MPS_PUBSUB_OK);
  TEST_ASSERT(soc_mps_ota_init() == SOC_MPS_OTA_OK);
  MPS_OtaTopicAdapter_Init();
  return 0;
}

static void FillImage(void)
{
  uint32_t i;

  for (i = 0U; i < TEST_IMAGE_SIZE; i++) {
    s_image[i] = (uint8_t)((i * 29U + 17U) & 0xFFU);
  }
}

static int BuildFrameFromSocItem(const MPS_TxQueueItem_t *item,
                                 MPS_Frame_t *frame)
{
  TEST_ASSERT(item != NULL);
  TEST_ASSERT(frame != NULL);
  TEST_ASSERT(item->payload.ptr != NULL);
  TEST_ASSERT(item->payload_len <= MPS_FRAME_PAYLOAD_SIZE);

  memset(frame, 0, sizeof(*frame));
  frame->magic_word = MPS_MAGIC_WORD;
  frame->version = MPS_PROTOCOL_VERSION;
  frame->topic_id = item->topic_id;
  frame->frame_type = item->frame_type;
  frame->payload_len = item->payload_len;
  if (item->payload_len != 0U) {
    memcpy(frame->payload, item->payload.ptr, item->payload_len);
  }
  return 0;
}

static void MaybeCorruptChunkCrc(MPS_Frame_t *frame)
{
  MPS_OtaChunkHeader_t *chunk;

  if ((s_corrupt_next_chunk_crc == 0U) || (frame == NULL) ||
      (frame->topic_id != MPS_TOPIC_OTA_CHUNK) ||
      (frame->frame_type != MPS_FRAME_TYPE_OTA_CHUNK) ||
      (frame->payload_len < sizeof(MPS_OtaChunkHeader_t))) {
    return;
  }

  chunk = (MPS_OtaChunkHeader_t *)frame->payload;
  chunk->chunk_crc16 ^= 0x0001U;
  s_corrupt_next_chunk_crc = 0U;
  s_corrupted_chunks++;
}

static void MaybeCorruptWireCrc(uint8_t *wire, uint16_t wire_len)
{
  uint16_t payload_len;
  uint16_t crc_offset;

  if ((s_corrupt_next_wire_crc == 0U) || (wire == NULL) ||
      (wire_len < MPS_Frame_GetWireLen(0U))) {
    return;
  }

  payload_len = (uint16_t)((uint16_t)wire[6] | ((uint16_t)wire[7] << 8));
  crc_offset = (uint16_t)(MPS_FRAME_FIXED_HEADER_SIZE + payload_len);
  if ((crc_offset + MPS_FRAME_CRC_SIZE) > wire_len) {
    return;
  }

  wire[crc_offset] ^= 0x01U;
  s_corrupt_next_wire_crc = 0U;
  s_wire_crc_corruptions++;
}

static int EncodeDecodeFrameForLoopback(const MPS_Frame_t *tx_frame,
                                        MPS_Frame_t *rx_frame)
{
  uint8_t wire[MPS_FRAME_MAX_WIRE_SIZE];
  uint16_t wire_len = 0U;

  TEST_ASSERT(tx_frame != NULL);
  TEST_ASSERT(rx_frame != NULL);
  TEST_ASSERT(MPS_Frame_Encode(tx_frame,
                               wire,
                               sizeof(wire),
                               &wire_len) == 1U);
  s_wire_frames_encoded++;

  MaybeCorruptWireCrc(wire, wire_len);

  if (MPS_Frame_Decode(wire, wire_len, rx_frame) == 0U) {
    s_wire_crc_decode_failures++;
    return 1;
  }

  s_wire_frames_decoded++;
  return 0;
}

static int BridgeOneSocTxToMcu(void)
{
  MPS_TxQueueItem_t item = MPS_TX_QUEUE_ITEM_INITIALIZER;
  MPS_Frame_t tx_frame;
  MPS_Frame_t rx_frame;
  MPS_OtaTopicAdapterResult_t result;
  int decode_result;

  TEST_ASSERT(soc_tx_dequeue_next(&item) == SOC_MPS_PUBSUB_OK);
  TEST_ASSERT(BuildFrameFromSocItem(&item, &tx_frame) == 0);
  MaybeCorruptChunkCrc(&tx_frame);
  decode_result = EncodeDecodeFrameForLoopback(&tx_frame, &rx_frame);
  TEST_ASSERT(soc_tx_release_item(&item) == SOC_MPS_PUBSUB_OK);
  if (decode_result != 0) {
    return 0;
  }

  result = MPS_OtaTopicAdapter_HandleFrame(&rx_frame);
  if (result == MPS_OTA_TOPIC_ADAPTER_ERR_RECEIVER) {
    s_adapter_receiver_errors++;
  } else {
    TEST_ASSERT(result == MPS_OTA_TOPIC_ADAPTER_OK);
  }

  s_soc_frames_to_mcu++;
  return 0;
}

static int RunLoopbackUntilDone(void)
{
  uint32_t steps;

  for (steps = 0U; steps < TEST_MAX_LOOPBACK_STEPS; steps++) {
    if (soc_mps_ota_state() == SOC_MPS_OTA_STATE_DONE) {
      return 0;
    }
    TEST_ASSERT(soc_mps_ota_state() != SOC_MPS_OTA_STATE_FAILED);
    TEST_ASSERT(BridgeOneSocTxToMcu() == 0);
  }

  printf("FAIL loopback did not finish within %u steps\n",
         (unsigned int)TEST_MAX_LOOPBACK_STEPS);
  return 1;
}

static int AssertNoQueuedSocTx(void)
{
  MPS_TxQueueItem_t item = MPS_TX_QUEUE_ITEM_INITIALIZER;

  TEST_ASSERT(soc_tx_dequeue_next(&item) == SOC_MPS_PUBSUB_ERR_EMPTY);
  return 0;
}

static int AssertReceiverImageMatches(void)
{
  MPS_OtaReceiverStatus_t receiver_status = MPS_OtaReceiver_GetStatus();

  TEST_ASSERT(receiver_status.state == MPS_OTA_RECEIVER_STATE_DONE);
  TEST_ASSERT(receiver_status.next_offset == TEST_IMAGE_SIZE);
  TEST_ASSERT(receiver_status.status == MPS_ACK_STATUS_OK);
  TEST_ASSERT(receiver_status.error == MPS_ACK_ERROR_NONE);
  TEST_ASSERT(memcmp(MPS_OtaReceiver_GetStorage(),
                     s_image,
                     TEST_IMAGE_SIZE) == 0);
  return 0;
}

static int TestLoopbackTransfers4KbImage(void)
{
  const SocMpsOtaStats_t *stats;

  TEST_ASSERT(ResetLoopback() == 0);
  FillImage();

  TEST_ASSERT(soc_mps_ota_start(s_image,
                                TEST_IMAGE_SIZE,
                                TEST_CHUNK_SIZE,
                                10U) == SOC_MPS_OTA_OK);
  TEST_ASSERT(RunLoopbackUntilDone() == 0);
  TEST_ASSERT(AssertNoQueuedSocTx() == 0);
  TEST_ASSERT(AssertReceiverImageMatches() == 0);

  stats = soc_mps_ota_stats();
  TEST_ASSERT(stats != NULL);
  TEST_ASSERT(stats->ota_bytes_sent == TEST_IMAGE_SIZE);
  TEST_ASSERT(stats->ota_chunks_sent == (TEST_IMAGE_SIZE / TEST_CHUNK_SIZE));
  TEST_ASSERT(stats->ota_chunks_acked == (TEST_IMAGE_SIZE / TEST_CHUNK_SIZE));
  TEST_ASSERT(stats->ota_chunk_retries == 0U);
  TEST_ASSERT(stats->ota_crc_failures == 0U);
  TEST_ASSERT(stats->ota_offset_mismatch == 0U);
  TEST_ASSERT(s_status_publishes == 130U);
  TEST_ASSERT(s_status_dispatch_failures == 0U);
  TEST_ASSERT(s_soc_frames_to_mcu == 130U);
  TEST_ASSERT(s_adapter_receiver_errors == 0U);
  TEST_ASSERT(s_corrupted_chunks == 0U);
  TEST_ASSERT(s_wire_frames_encoded == 130U);
  TEST_ASSERT(s_wire_frames_decoded == 130U);
  TEST_ASSERT(s_wire_crc_decode_failures == 0U);
  TEST_ASSERT(s_wire_crc_corruptions == 0U);
  return 0;
}

static int TestLoopbackRetriesCorruptedChunk(void)
{
  const SocMpsOtaStats_t *stats;

  TEST_ASSERT(ResetLoopback() == 0);
  FillImage();
  s_corrupt_next_chunk_crc = 1U;

  TEST_ASSERT(soc_mps_ota_start(s_image,
                                TEST_IMAGE_SIZE,
                                TEST_CHUNK_SIZE,
                                11U) == SOC_MPS_OTA_OK);
  TEST_ASSERT(RunLoopbackUntilDone() == 0);
  TEST_ASSERT(AssertNoQueuedSocTx() == 0);
  TEST_ASSERT(AssertReceiverImageMatches() == 0);

  stats = soc_mps_ota_stats();
  TEST_ASSERT(stats != NULL);
  TEST_ASSERT(stats->ota_bytes_sent == (TEST_IMAGE_SIZE + TEST_CHUNK_SIZE));
  TEST_ASSERT(stats->ota_chunks_sent ==
              ((TEST_IMAGE_SIZE / TEST_CHUNK_SIZE) + 1U));
  TEST_ASSERT(stats->ota_chunks_acked == (TEST_IMAGE_SIZE / TEST_CHUNK_SIZE));
  TEST_ASSERT(stats->ota_chunk_retries == 1U);
  TEST_ASSERT(stats->ota_crc_failures == 1U);
  TEST_ASSERT(stats->ota_offset_mismatch == 0U);
  TEST_ASSERT(s_status_publishes == 131U);
  TEST_ASSERT(s_status_dispatch_failures == 0U);
  TEST_ASSERT(s_soc_frames_to_mcu == 131U);
  TEST_ASSERT(s_adapter_receiver_errors == 1U);
  TEST_ASSERT(s_corrupted_chunks == 1U);
  TEST_ASSERT(s_wire_frames_encoded == 131U);
  TEST_ASSERT(s_wire_frames_decoded == 131U);
  TEST_ASSERT(s_wire_crc_decode_failures == 0U);
  TEST_ASSERT(s_wire_crc_corruptions == 0U);
  return 0;
}

static int TestLoopbackDropsFrameWithBadWireCrc(void)
{
  const SocMpsOtaStats_t *stats;

  TEST_ASSERT(ResetLoopback() == 0);
  FillImage();
  s_corrupt_next_wire_crc = 1U;

  TEST_ASSERT(soc_mps_ota_start(s_image,
                                TEST_IMAGE_SIZE,
                                TEST_CHUNK_SIZE,
                                12U) == SOC_MPS_OTA_OK);
  TEST_ASSERT(BridgeOneSocTxToMcu() == 0);
  TEST_ASSERT(soc_mps_ota_state() == SOC_MPS_OTA_STATE_WAIT_START_STATUS);
  TEST_ASSERT(AssertNoQueuedSocTx() == 0);

  stats = soc_mps_ota_stats();
  TEST_ASSERT(stats != NULL);
  TEST_ASSERT(stats->ota_bytes_sent == 0U);
  TEST_ASSERT(stats->ota_chunks_sent == 0U);
  TEST_ASSERT(stats->ota_chunks_acked == 0U);
  TEST_ASSERT(stats->ota_chunk_retries == 0U);
  TEST_ASSERT(stats->ota_crc_failures == 0U);
  TEST_ASSERT(stats->ota_offset_mismatch == 0U);
  TEST_ASSERT(s_status_publishes == 0U);
  TEST_ASSERT(s_status_dispatch_failures == 0U);
  TEST_ASSERT(s_soc_frames_to_mcu == 0U);
  TEST_ASSERT(s_adapter_receiver_errors == 0U);
  TEST_ASSERT(s_wire_frames_encoded == 1U);
  TEST_ASSERT(s_wire_frames_decoded == 0U);
  TEST_ASSERT(s_wire_crc_decode_failures == 1U);
  TEST_ASSERT(s_wire_crc_corruptions == 1U);
  return 0;
}

int main(void)
{
  TEST_ASSERT(TestLoopbackTransfers4KbImage() == 0);
  TEST_ASSERT(TestLoopbackRetriesCorruptedChunk() == 0);
  TEST_ASSERT(TestLoopbackDropsFrameWithBadWireCrc() == 0);

  printf("PASS test_mps_ota_host_loopback\n");
  return 0;
}
