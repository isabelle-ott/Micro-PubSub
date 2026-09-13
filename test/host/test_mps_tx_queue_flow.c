#include "mem_pool.h"
#include "mps_api.h"
#include "mps_api_platform.h"
#include "mps_mock_data.h"
#include "mps_protocol.h"
#include "mps_topic.h"
#include "mps_tx_queue.h"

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

int MPS_ApiPlatformPublish(const MPS_ApiTopicRoute_t *route,
                           const void *data,
                           size_t len)
{
  MPS_TxQueueStatus_t status = MPS_TxQueue_Publish(route, data, len);

  return (status == MPS_TX_QUEUE_OK) ? MPS_API_OK : MPS_API_ERR_BACKEND;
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

static void ResetTxQueue(void)
{
  mps_init(&s_pool);
  MPS_TxQueue_Init(&s_pool);
}

static int PublishMock(MPS_MockFrameId_t id)
{
  const MPS_MockFrameSpec_t *spec = MPS_MockData_GetSpec(id);
  MPS_Frame_t frame;

  TEST_ASSERT(spec != NULL);
  TEST_ASSERT(MPS_MockData_BuildFrame(id, &frame) != 0U);
  return MPS_Publish(spec->topic_path, frame.payload, frame.payload_len);
}

static int DequeueOne(MPS_TxQueueItem_t *item)
{
  TEST_ASSERT(item != NULL);
  TEST_ASSERT(MPS_TxQueue_DequeueNext(item) == MPS_TX_QUEUE_OK);
  TEST_ASSERT(item->payload.ptr != NULL);
  return 0;
}

static int ReleaseOne(MPS_TxQueueItem_t *item)
{
  TEST_ASSERT(MPS_TxQueue_ReleaseItem(item) == MPS_TX_QUEUE_OK);
  return 0;
}

static int TestControlFullReturnsFailureAndDoesNotLeak(void)
{
  MPS_TxQueueItem_t item = MPS_TX_QUEUE_ITEM_INITIALIZER;
  const MPS_TxQueueStats_t *stats;

  ResetTxQueue();
  TEST_ASSERT(PublishMock(MPS_MOCK_FRAME_CONTROL_LED_ON) == MPS_API_OK);
  TEST_ASSERT(PublishMock(MPS_MOCK_FRAME_CONTROL_LED_ON) ==
              MPS_API_ERR_BACKEND);

  stats = MPS_TxQueue_GetStats();
  TEST_ASSERT(stats != NULL);
  TEST_ASSERT(stats->control_failures == 1U);
  TEST_ASSERT(MPS_TxQueue_Count(MPS_API_TX_CLASS_CONTROL) == 1U);
  TEST_ASSERT(mps_free_count(&s_pool) == (MPS_BLOCK_COUNT - 1U));

  TEST_ASSERT(DequeueOne(&item) == 0);
  TEST_ASSERT(item.tx_class == MPS_API_TX_CLASS_CONTROL);
  TEST_ASSERT(ReleaseOne(&item) == 0);
  TEST_ASSERT(mps_free_count(&s_pool) == MPS_BLOCK_COUNT);
  return 0;
}

static int TestOtaFullBackpressuresAndDoesNotLeak(void)
{
  MPS_TxQueueItem_t item = MPS_TX_QUEUE_ITEM_INITIALIZER;
  const MPS_TxQueueStats_t *stats;

  ResetTxQueue();
  TEST_ASSERT(PublishMock(MPS_MOCK_FRAME_OTA_CHUNK_0) == MPS_API_OK);
  TEST_ASSERT(PublishMock(MPS_MOCK_FRAME_OTA_CHUNK_0) ==
              MPS_API_ERR_BACKEND);

  stats = MPS_TxQueue_GetStats();
  TEST_ASSERT(stats != NULL);
  TEST_ASSERT(stats->ota_backpressure == 1U);
  TEST_ASSERT(MPS_TxQueue_Count(MPS_API_TX_CLASS_OTA) == 1U);
  TEST_ASSERT(mps_free_count(&s_pool) == (MPS_BLOCK_COUNT - 1U));

  TEST_ASSERT(DequeueOne(&item) == 0);
  TEST_ASSERT(item.tx_class == MPS_API_TX_CLASS_OTA);
  TEST_ASSERT(ReleaseOne(&item) == 0);
  TEST_ASSERT(mps_free_count(&s_pool) == MPS_BLOCK_COUNT);
  return 0;
}

static int TestStateFullKeepsLatestState(void)
{
  MPS_TxQueueItem_t item = MPS_TX_QUEUE_ITEM_INITIALIZER;
  const MPS_TxQueueStats_t *stats;
  const uint8_t *payload;

  ResetTxQueue();
  TEST_ASSERT(PublishMock(MPS_MOCK_FRAME_BATTERY_80_PERCENT) == MPS_API_OK);
  TEST_ASSERT(PublishMock(MPS_MOCK_FRAME_BATTERY_81_PERCENT) == MPS_API_OK);

  stats = MPS_TxQueue_GetStats();
  TEST_ASSERT(stats != NULL);
  TEST_ASSERT(stats->state_overwrites == 1U);
  TEST_ASSERT(MPS_TxQueue_Count(MPS_API_TX_CLASS_STATE) == 1U);
  TEST_ASSERT(mps_free_count(&s_pool) == (MPS_BLOCK_COUNT - 1U));

  TEST_ASSERT(DequeueOne(&item) == 0);
  payload = (const uint8_t *)item.payload.ptr;
  TEST_ASSERT(item.tx_class == MPS_API_TX_CLASS_STATE);
  TEST_ASSERT(item.topic_id == MPS_TOPIC_SENSOR_BATTERY);
  TEST_ASSERT(item.payload_len == 1U);
  TEST_ASSERT(payload[0] == 81U);
  TEST_ASSERT(ReleaseOne(&item) == 0);
  TEST_ASSERT(mps_free_count(&s_pool) == MPS_BLOCK_COUNT);
  return 0;
}

static int TestStateOverwriteEvictsOldBlockBeforeAllocating(void)
{
  MPS_TxQueueItem_t item = MPS_TX_QUEUE_ITEM_INITIALIZER;
  MpsHandle_t fillers[MPS_BLOCK_COUNT];
  const uint8_t *payload;
  uint32_t filler_count = 0U;
  uint32_t i;

  ResetTxQueue();
  TEST_ASSERT(PublishMock(MPS_MOCK_FRAME_BATTERY_80_PERCENT) == MPS_API_OK);

  while (mps_free_count(&s_pool) > 0U) {
    fillers[filler_count] = (MpsHandle_t)MPS_HANDLE_INITIALIZER;
    TEST_ASSERT(mps_alloc(&s_pool, &fillers[filler_count]) == MPS_OK);
    filler_count++;
  }
  TEST_ASSERT(mps_free_count(&s_pool) == 0U);

  TEST_ASSERT(PublishMock(MPS_MOCK_FRAME_BATTERY_81_PERCENT) == MPS_API_OK);
  TEST_ASSERT(MPS_TxQueue_Count(MPS_API_TX_CLASS_STATE) == 1U);
  TEST_ASSERT(mps_free_count(&s_pool) == 0U);

  TEST_ASSERT(DequeueOne(&item) == 0);
  payload = (const uint8_t *)item.payload.ptr;
  TEST_ASSERT(item.topic_id == MPS_TOPIC_SENSOR_BATTERY);
  TEST_ASSERT(item.payload_len == 1U);
  TEST_ASSERT(payload[0] == 81U);
  TEST_ASSERT(ReleaseOne(&item) == 0);

  for (i = 0U; i < filler_count; i++) {
    TEST_ASSERT(mps_free(&s_pool, &fillers[i]) == MPS_OK);
  }
  TEST_ASSERT(mps_free_count(&s_pool) == MPS_BLOCK_COUNT);
  return 0;
}

static int TestLogFullDropsOldLog(void)
{
  MPS_TxQueueItem_t item = MPS_TX_QUEUE_ITEM_INITIALIZER;
  const MPS_TxQueueStats_t *stats;
  const uint8_t *payload;

  ResetTxQueue();
  TEST_ASSERT(PublishMock(MPS_MOCK_FRAME_LOG_DEBUG) == MPS_API_OK);
  TEST_ASSERT(PublishMock(MPS_MOCK_FRAME_LOG_ERROR) == MPS_API_OK);

  stats = MPS_TxQueue_GetStats();
  TEST_ASSERT(stats != NULL);
  TEST_ASSERT(stats->log_drops == 1U);
  TEST_ASSERT(MPS_TxQueue_Count(MPS_API_TX_CLASS_LOG) == 1U);
  TEST_ASSERT(mps_free_count(&s_pool) == (MPS_BLOCK_COUNT - 1U));

  TEST_ASSERT(DequeueOne(&item) == 0);
  payload = (const uint8_t *)item.payload.ptr;
  TEST_ASSERT(item.tx_class == MPS_API_TX_CLASS_LOG);
  TEST_ASSERT(item.topic_id == MPS_TOPIC_LOG);
  TEST_ASSERT(item.payload_len == 5U);
  TEST_ASSERT(memcmp(payload, "error", 5U) == 0);
  TEST_ASSERT(ReleaseOne(&item) == 0);
  TEST_ASSERT(mps_free_count(&s_pool) == MPS_BLOCK_COUNT);
  return 0;
}

static int TestDequeuePriorityIsControlOtaStateLog(void)
{
  MPS_TxQueueItem_t item = MPS_TX_QUEUE_ITEM_INITIALIZER;

  ResetTxQueue();
  TEST_ASSERT(PublishMock(MPS_MOCK_FRAME_LOG_DEBUG) == MPS_API_OK);
  TEST_ASSERT(PublishMock(MPS_MOCK_FRAME_BATTERY_80_PERCENT) == MPS_API_OK);
  TEST_ASSERT(PublishMock(MPS_MOCK_FRAME_OTA_CHUNK_0) == MPS_API_OK);
  TEST_ASSERT(PublishMock(MPS_MOCK_FRAME_CONTROL_LED_ON) == MPS_API_OK);
  TEST_ASSERT(mps_free_count(&s_pool) == (MPS_BLOCK_COUNT - 4U));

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

  TEST_ASSERT(MPS_TxQueue_DequeueNext(&item) == MPS_TX_QUEUE_ERR_EMPTY);
  TEST_ASSERT(mps_free_count(&s_pool) == MPS_BLOCK_COUNT);
  return 0;
}

static int TestPayloadTooLargeForPoolIsRejectedWithoutLeak(void)
{
  uint8_t payload[MPS_BLOCK_SIZE + 1U];
  const MPS_TxQueueStats_t *stats;

  ResetTxQueue();
  memset(payload, 0xA5, sizeof(payload));

  TEST_ASSERT(MPS_Publish("/sensor/temperature", payload, sizeof(payload)) ==
              MPS_API_ERR_BACKEND);
  stats = MPS_TxQueue_GetStats();
  TEST_ASSERT(stats != NULL);
  TEST_ASSERT(stats->alloc_failures == 1U);
  TEST_ASSERT(MPS_TxQueue_Count(MPS_API_TX_CLASS_STATE) == 0U);
  TEST_ASSERT(mps_free_count(&s_pool) == MPS_BLOCK_COUNT);
  return 0;
}

int main(void)
{
  TEST_ASSERT(TestControlFullReturnsFailureAndDoesNotLeak() == 0);
  TEST_ASSERT(TestOtaFullBackpressuresAndDoesNotLeak() == 0);
  TEST_ASSERT(TestStateFullKeepsLatestState() == 0);
  TEST_ASSERT(TestStateOverwriteEvictsOldBlockBeforeAllocating() == 0);
  TEST_ASSERT(TestLogFullDropsOldLog() == 0);
  TEST_ASSERT(TestDequeuePriorityIsControlOtaStateLog() == 0);
  TEST_ASSERT(TestPayloadTooLargeForPoolIsRejectedWithoutLeak() == 0);

  printf("PASS test_mps_tx_queue_flow\n");
  return 0;
}
