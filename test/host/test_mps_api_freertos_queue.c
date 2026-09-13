#include "mps_api.h"
#include "mps_api_platform.h"
#include "mps_mock_data.h"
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

static int TestFreertosPublishUsesMiddlewareTxQueue(void)
{
  const MPS_MockFrameSpec_t *spec;
  MPS_Frame_t frame;
  MPS_TxQueueItem_t item = MPS_TX_QUEUE_ITEM_INITIALIZER;
  const uint8_t *queued_payload;

  MPS_ApiPlatform_Init();

  spec = MPS_MockData_GetSpec(MPS_MOCK_FRAME_BATTERY_80_PERCENT);
  TEST_ASSERT(spec != NULL);
  TEST_ASSERT(MPS_MockData_BuildFrame(spec->id, &frame) != 0U);

  TEST_ASSERT(MPS_Publish(spec->topic_path, frame.payload, frame.payload_len) ==
              MPS_API_OK);
  TEST_ASSERT(MPS_TxQueue_Count(spec->tx_class) == 1U);
  TEST_ASSERT(MPS_TxQueue_DequeueNext(&item) == MPS_TX_QUEUE_OK);

  queued_payload = (const uint8_t *)item.payload.ptr;
  TEST_ASSERT(item.topic_id == spec->topic_id);
  TEST_ASSERT(item.frame_type == spec->frame_type);
  TEST_ASSERT(item.tx_class == spec->tx_class);
  TEST_ASSERT(item.payload_len == frame.payload_len);
  TEST_ASSERT(queued_payload != NULL);
  TEST_ASSERT(memcmp(queued_payload, frame.payload, frame.payload_len) == 0);
  TEST_ASSERT(MPS_TxQueue_ReleaseItem(&item) == MPS_TX_QUEUE_OK);
  return 0;
}

int main(void)
{
  TEST_ASSERT(TestFreertosPublishUsesMiddlewareTxQueue() == 0);

  printf("PASS test_mps_api_freertos_queue\n");
  return 0;
}
