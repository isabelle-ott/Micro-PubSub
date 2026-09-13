#include "mem_pool.h"
#include "mps_api_platform.h"
#include "mps_tx_queue.h"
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

static int ResetSocPubSub(void)
{
  mps_init(&s_pool);
  TEST_ASSERT(soc_mps_pubsub_init(&s_pool) == SOC_MPS_PUBSUB_OK);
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

static int TestSocDequeuePriorityIsControlOtaStateLog(void)
{
  MPS_TxQueueItem_t item = MPS_TX_QUEUE_ITEM_INITIALIZER;
  uint8_t control_payload = 0x11U;
  uint8_t ota_payload = 0x22U;
  uint8_t state_payload = 0x33U;
  uint8_t log_payload = 0x44U;

  TEST_ASSERT(ResetSocPubSub() == 0);
  TEST_ASSERT(soc_publish("/log/debug", &log_payload, sizeof(log_payload)) ==
              SOC_MPS_PUBSUB_OK);
  TEST_ASSERT(soc_publish("/sensor/battery",
                          &state_payload,
                          sizeof(state_payload)) == SOC_MPS_PUBSUB_OK);
  TEST_ASSERT(soc_publish("/sys/ota/chunk",
                          &ota_payload,
                          sizeof(ota_payload)) == SOC_MPS_PUBSUB_OK);
  TEST_ASSERT(soc_publish("/cmd/control",
                          &control_payload,
                          sizeof(control_payload)) == SOC_MPS_PUBSUB_OK);

  TEST_ASSERT(DequeueOne(&item) == 0);
  TEST_ASSERT(item.tx_class == MPS_API_TX_CLASS_CONTROL);
  TEST_ASSERT(ReleaseOne(&item) == 0);

  TEST_ASSERT(DequeueOne(&item) == 0);
  TEST_ASSERT(item.tx_class == MPS_API_TX_CLASS_OTA);
  TEST_ASSERT(ReleaseOne(&item) == 0);

  TEST_ASSERT(DequeueOne(&item) == 0);
  TEST_ASSERT(item.tx_class == MPS_API_TX_CLASS_STATE);
  TEST_ASSERT(ReleaseOne(&item) == 0);

  TEST_ASSERT(DequeueOne(&item) == 0);
  TEST_ASSERT(item.tx_class == MPS_API_TX_CLASS_LOG);
  TEST_ASSERT(ReleaseOne(&item) == 0);

  TEST_ASSERT(soc_tx_dequeue_next(&item) == SOC_MPS_PUBSUB_ERR_EMPTY);
  TEST_ASSERT(mps_free_count(&s_pool) == MPS_BLOCK_COUNT);
  return 0;
}

static int TestSocControlFullReturnsFailure(void)
{
  MPS_TxQueueItem_t item = MPS_TX_QUEUE_ITEM_INITIALIZER;
  const MPS_TxQueueStats_t *stats;
  uint8_t first = 1U;
  uint8_t second = 2U;

  TEST_ASSERT(ResetSocPubSub() == 0);
  TEST_ASSERT(soc_publish("/cmd/control", &first, sizeof(first)) ==
              SOC_MPS_PUBSUB_OK);
  TEST_ASSERT(soc_publish("/cmd/control", &second, sizeof(second)) ==
              SOC_MPS_PUBSUB_ERR_BACKPRESSURE);

  stats = soc_tx_stats();
  TEST_ASSERT(stats != NULL);
  TEST_ASSERT(stats->control_failures == 1U);
  TEST_ASSERT(soc_tx_count(MPS_API_TX_CLASS_CONTROL) == 1U);
  TEST_ASSERT(mps_free_count(&s_pool) == (MPS_BLOCK_COUNT - 1U));

  TEST_ASSERT(DequeueOne(&item) == 0);
  TEST_ASSERT(((const uint8_t *)item.payload.ptr)[0] == first);
  TEST_ASSERT(ReleaseOne(&item) == 0);
  TEST_ASSERT(mps_free_count(&s_pool) == MPS_BLOCK_COUNT);
  return 0;
}

static int TestSocOtaFullBackpressuresWithoutDroppingQueuedChunk(void)
{
  MPS_TxQueueItem_t item = MPS_TX_QUEUE_ITEM_INITIALIZER;
  const MPS_TxQueueStats_t *stats;
  uint8_t first = 0xA0U;
  uint8_t second = 0xB0U;

  TEST_ASSERT(ResetSocPubSub() == 0);
  TEST_ASSERT(soc_publish("/sys/ota/chunk", &first, sizeof(first)) ==
              SOC_MPS_PUBSUB_OK);
  TEST_ASSERT(soc_publish("/sys/ota/chunk", &second, sizeof(second)) ==
              SOC_MPS_PUBSUB_ERR_BACKPRESSURE);

  stats = soc_tx_stats();
  TEST_ASSERT(stats != NULL);
  TEST_ASSERT(stats->ota_backpressure == 1U);
  TEST_ASSERT(soc_tx_count(MPS_API_TX_CLASS_OTA) == 1U);
  TEST_ASSERT(mps_free_count(&s_pool) == (MPS_BLOCK_COUNT - 1U));

  TEST_ASSERT(DequeueOne(&item) == 0);
  TEST_ASSERT(item.tx_class == MPS_API_TX_CLASS_OTA);
  TEST_ASSERT(((const uint8_t *)item.payload.ptr)[0] == first);
  TEST_ASSERT(ReleaseOne(&item) == 0);
  TEST_ASSERT(mps_free_count(&s_pool) == MPS_BLOCK_COUNT);
  return 0;
}

static int TestSocStateKeepsLatestAndLogDropsOldLog(void)
{
  MPS_TxQueueItem_t item = MPS_TX_QUEUE_ITEM_INITIALIZER;
  const MPS_TxQueueStats_t *stats;
  uint8_t state_old = 80U;
  uint8_t state_new = 81U;
  const char log_old[] = "debug";
  const char log_new[] = "error";

  TEST_ASSERT(ResetSocPubSub() == 0);
  TEST_ASSERT(soc_publish("/sensor/battery",
                          &state_old,
                          sizeof(state_old)) == SOC_MPS_PUBSUB_OK);
  TEST_ASSERT(soc_publish("/sensor/battery",
                          &state_new,
                          sizeof(state_new)) == SOC_MPS_PUBSUB_OK);
  TEST_ASSERT(soc_publish("/log/debug",
                          log_old,
                          sizeof(log_old) - 1U) == SOC_MPS_PUBSUB_OK);
  TEST_ASSERT(soc_publish("/log/error",
                          log_new,
                          sizeof(log_new) - 1U) == SOC_MPS_PUBSUB_OK);

  stats = soc_tx_stats();
  TEST_ASSERT(stats != NULL);
  TEST_ASSERT(stats->state_overwrites == 1U);
  TEST_ASSERT(stats->log_drops == 1U);
  TEST_ASSERT(soc_tx_count(MPS_API_TX_CLASS_STATE) == 1U);
  TEST_ASSERT(soc_tx_count(MPS_API_TX_CLASS_LOG) == 1U);

  TEST_ASSERT(DequeueOne(&item) == 0);
  TEST_ASSERT(item.tx_class == MPS_API_TX_CLASS_STATE);
  TEST_ASSERT(((const uint8_t *)item.payload.ptr)[0] == state_new);
  TEST_ASSERT(ReleaseOne(&item) == 0);

  TEST_ASSERT(DequeueOne(&item) == 0);
  TEST_ASSERT(item.tx_class == MPS_API_TX_CLASS_LOG);
  TEST_ASSERT(item.payload_len == (sizeof(log_new) - 1U));
  TEST_ASSERT(memcmp(item.payload.ptr, log_new, sizeof(log_new) - 1U) == 0);
  TEST_ASSERT(ReleaseOne(&item) == 0);
  TEST_ASSERT(mps_free_count(&s_pool) == MPS_BLOCK_COUNT);
  return 0;
}

static int TestSocPublishRejectsBadInputs(void)
{
  uint8_t payload = 0U;

  TEST_ASSERT(ResetSocPubSub() == 0);
  TEST_ASSERT(soc_publish(NULL, &payload, sizeof(payload)) ==
              SOC_MPS_PUBSUB_ERR_BAD_ARG);
  TEST_ASSERT(soc_publish("/unknown/topic", &payload, sizeof(payload)) ==
              SOC_MPS_PUBSUB_ERR_UNKNOWN_TOPIC);
  TEST_ASSERT(soc_publish("/cmd/control", NULL, sizeof(payload)) ==
              SOC_MPS_PUBSUB_ERR_BAD_ARG);
  return 0;
}

int main(void)
{
  TEST_ASSERT(TestSocDequeuePriorityIsControlOtaStateLog() == 0);
  TEST_ASSERT(TestSocControlFullReturnsFailure() == 0);
  TEST_ASSERT(TestSocOtaFullBackpressuresWithoutDroppingQueuedChunk() == 0);
  TEST_ASSERT(TestSocStateKeepsLatestAndLogDropsOldLog() == 0);
  TEST_ASSERT(TestSocPublishRejectsBadInputs() == 0);

  printf("PASS test_soc_mps_pubsub_qos\n");
  return 0;
}
