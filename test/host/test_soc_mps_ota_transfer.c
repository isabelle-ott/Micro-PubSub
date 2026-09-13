#include "mem_pool.h"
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

static MemPool_t s_pool;

static int ResetOta(void)
{
  mps_init(&s_pool);
  TEST_ASSERT(soc_mps_pubsub_init(&s_pool) == SOC_MPS_PUBSUB_OK);
  TEST_ASSERT(soc_mps_ota_init() == SOC_MPS_OTA_OK);
  return 0;
}

static int DequeueOne(MPS_TxQueueItem_t *item)
{
  TEST_ASSERT(item != NULL);
  TEST_ASSERT(soc_tx_dequeue_next(item) == SOC_MPS_PUBSUB_OK);
  TEST_ASSERT(item->payload.ptr != NULL);
  return 0;
}

static int ReleaseOne(MPS_TxQueueItem_t *item)
{
  TEST_ASSERT(soc_tx_release_item(item) == SOC_MPS_PUBSUB_OK);
  return 0;
}

static void FillImage(uint8_t *image, uint32_t len)
{
  uint32_t i;

  for (i = 0U; i < len; i++) {
    image[i] = (uint8_t)(0x30U + (i & 0x3FU));
  }
}

static MPS_OtaStatusPayload_t MakeStatus(uint32_t offset, uint16_t status)
{
  MPS_OtaStatusPayload_t payload;

  memset(&payload, 0, sizeof(payload));
  payload.offset = offset;
  payload.status = status;
  return payload;
}

static int DispatchStatus(uint32_t offset, uint16_t status)
{
  MPS_OtaStatusPayload_t payload = MakeStatus(offset, status);

  TEST_ASSERT(soc_dispatch_rx(MPS_TOPIC_OTA_STATUS,
                              MPS_FRAME_TYPE_TOPIC_NORMAL,
                              &payload,
                              sizeof(payload)) == SOC_MPS_PUBSUB_OK);
  return 0;
}

static int AssertNoQueuedTx(void)
{
  MPS_TxQueueItem_t item = MPS_TX_QUEUE_ITEM_INITIALIZER;

  TEST_ASSERT(soc_tx_dequeue_next(&item) == SOC_MPS_PUBSUB_ERR_EMPTY);
  return 0;
}

static int AssertStart(MPS_TxQueueItem_t *item,
                       uint32_t image_size,
                       uint16_t chunk_size,
                       uint32_t image_crc32)
{
  const MPS_OtaStartPayload_t *start;

  TEST_ASSERT(item != NULL);
  TEST_ASSERT(item->tx_class == MPS_API_TX_CLASS_CONTROL);
  TEST_ASSERT(item->topic_id == MPS_TOPIC_OTA_CTRL);
  TEST_ASSERT(item->frame_type == MPS_FRAME_TYPE_OTA_CTRL);
  TEST_ASSERT(item->payload_len == sizeof(MPS_OtaStartPayload_t));

  start = (const MPS_OtaStartPayload_t *)item->payload.ptr;
  TEST_ASSERT(start->cmd == MPS_OTA_CMD_BEGIN);
  TEST_ASSERT(start->chunk_size == chunk_size);
  TEST_ASSERT(start->image_size == image_size);
  TEST_ASSERT(start->image_crc32 == image_crc32);
  return 0;
}

static int AssertChunk(MPS_TxQueueItem_t *item,
                       const uint8_t *image,
                       uint32_t offset,
                       uint16_t len)
{
  const MPS_OtaChunkHeader_t *chunk;
  const uint8_t *data;

  TEST_ASSERT(item != NULL);
  TEST_ASSERT(item->tx_class == MPS_API_TX_CLASS_OTA);
  TEST_ASSERT(item->topic_id == MPS_TOPIC_OTA_CHUNK);
  TEST_ASSERT(item->frame_type == MPS_FRAME_TYPE_OTA_CHUNK);
  TEST_ASSERT(item->payload_len == (sizeof(MPS_OtaChunkHeader_t) + len));

  chunk = (const MPS_OtaChunkHeader_t *)item->payload.ptr;
  data = &((const uint8_t *)item->payload.ptr)[sizeof(MPS_OtaChunkHeader_t)];
  TEST_ASSERT(chunk->offset == offset);
  TEST_ASSERT(chunk->chunk_len == len);
  TEST_ASSERT(chunk->chunk_crc16 == MPS_Crc16Ccitt(&image[offset], len));
  TEST_ASSERT(memcmp(data, &image[offset], len) == 0);
  return 0;
}

static int AssertFinish(MPS_TxQueueItem_t *item, uint32_t image_crc32)
{
  const MPS_OtaFinishPayload_t *finish;

  TEST_ASSERT(item != NULL);
  TEST_ASSERT(item->tx_class == MPS_API_TX_CLASS_CONTROL);
  TEST_ASSERT(item->topic_id == MPS_TOPIC_OTA_CTRL);
  TEST_ASSERT(item->frame_type == MPS_FRAME_TYPE_OTA_CTRL);
  TEST_ASSERT(item->payload_len == sizeof(MPS_OtaFinishPayload_t));

  finish = (const MPS_OtaFinishPayload_t *)item->payload.ptr;
  TEST_ASSERT(finish->cmd == MPS_OTA_CMD_END);
  TEST_ASSERT(finish->total_crc32 == image_crc32);
  return 0;
}

static int TestOtaSendsOneChunkOnlyAfterEachStatus(void)
{
  uint8_t image[80U];
  const uint16_t chunk_size = 32U;
  uint32_t image_crc32;
  MPS_TxQueueItem_t item = MPS_TX_QUEUE_ITEM_INITIALIZER;
  const SocMpsOtaStats_t *stats;

  TEST_ASSERT(ResetOta() == 0);
  FillImage(image, sizeof(image));
  image_crc32 = soc_mps_ota_crc32(image, sizeof(image));

  TEST_ASSERT(soc_mps_ota_start(image,
                                sizeof(image),
                                chunk_size,
                                7U) == SOC_MPS_OTA_OK);
  TEST_ASSERT(soc_mps_ota_state() == SOC_MPS_OTA_STATE_WAIT_START_STATUS);

  TEST_ASSERT(DequeueOne(&item) == 0);
  TEST_ASSERT(AssertStart(&item, sizeof(image), chunk_size, image_crc32) == 0);
  TEST_ASSERT(ReleaseOne(&item) == 0);
  TEST_ASSERT(AssertNoQueuedTx() == 0);

  TEST_ASSERT(DispatchStatus(0U, MPS_ACK_STATUS_OK) == 0);
  TEST_ASSERT(soc_mps_ota_state() == SOC_MPS_OTA_STATE_WAIT_CHUNK_STATUS);
  TEST_ASSERT(DequeueOne(&item) == 0);
  TEST_ASSERT(AssertChunk(&item, image, 0U, 32U) == 0);
  TEST_ASSERT(ReleaseOne(&item) == 0);
  TEST_ASSERT(AssertNoQueuedTx() == 0);

  TEST_ASSERT(DispatchStatus(32U, MPS_ACK_STATUS_OK) == 0);
  TEST_ASSERT(DequeueOne(&item) == 0);
  TEST_ASSERT(AssertChunk(&item, image, 32U, 32U) == 0);
  TEST_ASSERT(ReleaseOne(&item) == 0);

  TEST_ASSERT(DispatchStatus(64U, MPS_ACK_STATUS_OK) == 0);
  TEST_ASSERT(DequeueOne(&item) == 0);
  TEST_ASSERT(AssertChunk(&item, image, 64U, 16U) == 0);
  TEST_ASSERT(ReleaseOne(&item) == 0);

  TEST_ASSERT(DispatchStatus(80U, MPS_ACK_STATUS_OK) == 0);
  TEST_ASSERT(soc_mps_ota_state() == SOC_MPS_OTA_STATE_WAIT_FINAL_STATUS);
  TEST_ASSERT(DequeueOne(&item) == 0);
  TEST_ASSERT(AssertFinish(&item, image_crc32) == 0);
  TEST_ASSERT(ReleaseOne(&item) == 0);
  TEST_ASSERT(AssertNoQueuedTx() == 0);

  TEST_ASSERT(DispatchStatus(80U, MPS_ACK_STATUS_OK) == 0);
  TEST_ASSERT(soc_mps_ota_state() == SOC_MPS_OTA_STATE_DONE);

  stats = soc_mps_ota_stats();
  TEST_ASSERT(stats != NULL);
  TEST_ASSERT(stats->ota_bytes_sent == 80U);
  TEST_ASSERT(stats->ota_chunks_sent == 3U);
  TEST_ASSERT(stats->ota_chunks_acked == 3U);
  TEST_ASSERT(stats->ota_chunk_retries == 0U);
  TEST_ASSERT(stats->ota_crc_failures == 0U);
  TEST_ASSERT(stats->ota_offset_mismatch == 0U);
  return 0;
}

static int TestOtaCrcErrorRetriesCurrentChunk(void)
{
  uint8_t image[40U];
  const uint16_t chunk_size = 32U;
  MPS_TxQueueItem_t item = MPS_TX_QUEUE_ITEM_INITIALIZER;
  const SocMpsOtaStats_t *stats;

  TEST_ASSERT(ResetOta() == 0);
  FillImage(image, sizeof(image));

  TEST_ASSERT(soc_mps_ota_start(image,
                                sizeof(image),
                                chunk_size,
                                1U) == SOC_MPS_OTA_OK);
  TEST_ASSERT(DequeueOne(&item) == 0);
  TEST_ASSERT(ReleaseOne(&item) == 0);

  TEST_ASSERT(DispatchStatus(0U, MPS_ACK_STATUS_OK) == 0);
  TEST_ASSERT(DequeueOne(&item) == 0);
  TEST_ASSERT(AssertChunk(&item, image, 0U, 32U) == 0);
  TEST_ASSERT(ReleaseOne(&item) == 0);

  TEST_ASSERT(DispatchStatus(0U, MPS_ACK_STATUS_CRC_ERROR) == 0);
  TEST_ASSERT(DequeueOne(&item) == 0);
  TEST_ASSERT(AssertChunk(&item, image, 0U, 32U) == 0);
  TEST_ASSERT(ReleaseOne(&item) == 0);

  stats = soc_mps_ota_stats();
  TEST_ASSERT(stats != NULL);
  TEST_ASSERT(stats->ota_chunks_sent == 2U);
  TEST_ASSERT(stats->ota_chunks_acked == 0U);
  TEST_ASSERT(stats->ota_chunk_retries == 1U);
  TEST_ASSERT(stats->ota_crc_failures == 1U);
  return 0;
}

static int TestOtaLoadFileComputesCrcAndSize(void)
{
  static const char kPath[] = "/tmp/soc_mps_ota_transfer_test.bin";
  const uint8_t file_data[] = {0x01U, 0x02U, 0x03U, 0x04U, 0x05U};
  uint8_t buffer[16U];
  uint32_t image_size = 0U;
  uint32_t crc32 = 0U;
  FILE *file;

  file = fopen(kPath, "wb");
  TEST_ASSERT(file != NULL);
  TEST_ASSERT(fwrite(file_data, 1U, sizeof(file_data), file) ==
              sizeof(file_data));
  TEST_ASSERT(fclose(file) == 0);

  memset(buffer, 0, sizeof(buffer));
  TEST_ASSERT(soc_mps_ota_load_file(kPath,
                                    buffer,
                                    sizeof(buffer),
                                    &image_size,
                                    &crc32) == SOC_MPS_OTA_OK);
  TEST_ASSERT(image_size == sizeof(file_data));
  TEST_ASSERT(memcmp(buffer, file_data, sizeof(file_data)) == 0);
  TEST_ASSERT(crc32 == soc_mps_ota_crc32(file_data, sizeof(file_data)));

  (void)remove(kPath);
  return 0;
}

int main(void)
{
  TEST_ASSERT(TestOtaSendsOneChunkOnlyAfterEachStatus() == 0);
  TEST_ASSERT(TestOtaCrcErrorRetriesCurrentChunk() == 0);
  TEST_ASSERT(TestOtaLoadFileComputesCrcAndSize() == 0);

  printf("PASS test_soc_mps_ota_transfer\n");
  return 0;
}
