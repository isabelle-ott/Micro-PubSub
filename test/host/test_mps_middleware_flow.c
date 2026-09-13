#include "mps_mock_data.h"
#include "mps_retained.h"
#include "mps_rx_policy.h"
#include "topic_tree.h"

#include <stddef.h>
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

#define FLOW_TEST_QUEUE_CAPACITY (4U)

typedef struct {
  MpsHandle_t items[FLOW_TEST_QUEUE_CAPACITY];
  uint32_t head;
  uint32_t count;
} FakeQueue_t;

typedef struct {
  uint32_t calls;
  const char *topic;
  uint8_t data[32];
  size_t len;
} CallbackCapture_t;

typedef struct {
  uint8_t accepted;
  MPS_RxPolicyClass_t rx_class;
  MPS_RxPolicyError_t error;
  uint8_t retained;
  uint8_t published;
  uint8_t dispatched;
} FlowResult_t;

typedef struct {
  MemPool_t pool;
  FakeQueue_t subscriber_queue;
} FlowHarness_t;

int mps_os_queue_send(MpsQueue_t queue, const void *item, uint32_t timeout)
{
  FakeQueue_t *fake_queue = (FakeQueue_t *)queue;
  uint32_t write_index;

  (void)timeout;

  if ((fake_queue == NULL) || (item == NULL) ||
      (fake_queue->count >= FLOW_TEST_QUEUE_CAPACITY)) {
    return 0;
  }

  write_index = (fake_queue->head + fake_queue->count) %
                FLOW_TEST_QUEUE_CAPACITY;
  fake_queue->items[write_index] = *(const MpsHandle_t *)item;
  fake_queue->count++;
  return MPS_PASS;
}

int mps_os_queue_receive(MpsQueue_t queue, void *item, uint32_t timeout)
{
  FakeQueue_t *fake_queue = (FakeQueue_t *)queue;

  (void)timeout;

  if ((fake_queue == NULL) || (item == NULL) || (fake_queue->count == 0U)) {
    return 0;
  }

  *(MpsHandle_t *)item = fake_queue->items[fake_queue->head];
  fake_queue->items[fake_queue->head] = (MpsHandle_t)MPS_HANDLE_INITIALIZER;
  fake_queue->head = (fake_queue->head + 1U) % FLOW_TEST_QUEUE_CAPACITY;
  fake_queue->count--;
  return MPS_PASS;
}

int mps_os_queue_send_isr(MpsQueue_t queue,
                          const void *item,
                          BaseType_t *higher_priority_task_woken)
{
  (void)higher_priority_task_woken;
  return mps_os_queue_send(queue, item, 0U);
}

int mps_os_queue_receive_isr(MpsQueue_t queue,
                             void *item,
                             BaseType_t *higher_priority_task_woken)
{
  (void)higher_priority_task_woken;
  return mps_os_queue_receive(queue, item, 0U);
}

static void CaptureCallback(const char *topic,
                            const void *data,
                            size_t len,
                            void *user)
{
  CallbackCapture_t *capture = (CallbackCapture_t *)user;

  capture->calls++;
  capture->topic = topic;
  capture->len = len;
  if ((data != NULL) && (len <= sizeof(capture->data))) {
    memcpy(capture->data, data, len);
  }
}

static void FakeQueue_Init(FakeQueue_t *queue)
{
  memset(queue, 0, sizeof(*queue));
}

static int BuildMockFrame(MPS_MockFrameId_t id,
                          const MPS_MockFrameSpec_t **spec,
                          MPS_Frame_t *frame)
{
  *spec = MPS_MockData_GetSpec(id);
  TEST_ASSERT(*spec != NULL);
  TEST_ASSERT(MPS_MockData_BuildFrame(id, frame) != 0U);
  return 0;
}

static QoS_Level_t FlowQosFromClass(MPS_RxPolicyClass_t rx_class)
{
  switch (rx_class) {
  case MPS_RX_POLICY_CLASS_CONTROL:
  case MPS_RX_POLICY_CLASS_OTA:
    return QOS_CTRL;
  case MPS_RX_POLICY_CLASS_STATE:
    return QOS_SENSOR;
  case MPS_RX_POLICY_CLASS_LOG:
  default:
    return QOS_LOG;
  }
}

static void FlowHarness_Init(FlowHarness_t *harness)
{
  mps_init(&harness->pool);
  FakeQueue_Init(&harness->subscriber_queue);
  TopicTree_Init(&harness->pool);
  MPS_Retained_Init();
}

static uint8_t FlowAllocPayloadBlock(FlowHarness_t *harness,
                                     const MPS_MockFrameSpec_t *spec,
                                     const MPS_Frame_t *frame,
                                     MpsHandle_t *payload)
{
  if ((harness == NULL) || (spec == NULL) || (frame == NULL) ||
      (payload == NULL) || (frame->payload_len > MPS_BLOCK_SIZE)) {
    return 0U;
  }

  if (Topic_AllocPayload(spec->topic_path, payload) != MPS_OK) {
    return 0U;
  }

  if (frame->payload_len > 0U) {
    memcpy(payload->ptr, frame->payload, frame->payload_len);
  }
  return 1U;
}

static uint8_t FlowDrainDispatch(FlowHarness_t *harness,
                                 const MPS_MockFrameSpec_t *spec,
                                 MPS_SubscribeCallback_t callback,
                                 void *user)
{
  MpsHandle_t subscriber = MPS_HANDLE_INITIALIZER;

  if ((harness == NULL) || (spec == NULL) || (callback == NULL)) {
    return 0U;
  }

  if (mps_os_queue_receive(&harness->subscriber_queue, &subscriber, 0U) !=
      MPS_PASS) {
    return 0U;
  }

  callback(spec->topic_path, subscriber.ptr, spec->payload_len, user);
  return (mps_free(&harness->pool, &subscriber) == MPS_OK) ? 1U : 0U;
}

static FlowResult_t RunReceiveFlow(FlowHarness_t *harness,
                                   const MPS_Frame_t *frame,
                                   const MPS_MockFrameSpec_t *spec,
                                   MPS_SubscribeCallback_t callback,
                                   void *user)
{
  FlowResult_t result;
  MpsHandle_t payload = MPS_HANDLE_INITIALIZER;

  memset(&result, 0, sizeof(result));
  result.rx_class = MPS_RX_POLICY_CLASS_INVALID;
  result.error = MPS_RX_POLICY_ERROR_NONE;

  result.accepted =
      MPS_RxPolicy_ClassifyFrame(frame, &result.rx_class, &result.error);
  if (result.accepted == 0U) {
    return result;
  }

  if (Topic_Register(spec->topic_path, FlowQosFromClass(result.rx_class)) == 0) {
    return result;
  }

  if (callback != NULL) {
    if (Topic_Subscribe(spec->topic_path, &harness->subscriber_queue) == 0) {
      return result;
    }
  }

  if (FlowAllocPayloadBlock(harness, spec, frame, &payload) == 0U) {
    return result;
  }

  result.retained = MPS_Retained_UpdateFromFrame(frame);
  result.published =
      Topic_Publish(spec->topic_path, &payload) ? 1U : 0U;

  if (callback != NULL) {
    result.dispatched = FlowDrainDispatch(harness, spec, callback, user);
  }
  return result;
}

static int TestTemperatureDispatch(void)
{
  const MPS_MockFrameSpec_t *spec;
  CallbackCapture_t capture;
  FlowHarness_t harness;
  FlowResult_t result;
  MPS_Frame_t frame;

  FlowHarness_Init(&harness);
  memset(&capture, 0, sizeof(capture));
  TEST_ASSERT(BuildMockFrame(MPS_MOCK_FRAME_TEMPERATURE_25C,
                             &spec,
                             &frame) == 0);

  result = RunReceiveFlow(&harness, &frame, spec, CaptureCallback, &capture);

  TEST_ASSERT(result.accepted != 0U);
  TEST_ASSERT(result.rx_class == MPS_RX_POLICY_CLASS_STATE);
  TEST_ASSERT(result.error == MPS_RX_POLICY_ERROR_NONE);
  TEST_ASSERT(result.retained != 0U);
  TEST_ASSERT(result.published != 0U);
  TEST_ASSERT(result.dispatched != 0U);
  TEST_ASSERT(capture.calls == 1U);
  TEST_ASSERT(strcmp(capture.topic, spec->topic_path) == 0);
  TEST_ASSERT(capture.len == 2U);
  TEST_ASSERT(capture.data[0] == 25U);
  TEST_ASSERT(capture.data[1] == 0U);
  TEST_ASSERT(mps_free_count(&harness.pool) == MPS_BLOCK_COUNT);
  return 0;
}

static int TestTemperatureRetainedReplay(void)
{
  const MPS_MockFrameSpec_t *spec;
  CallbackCapture_t capture;
  FlowHarness_t harness;
  FlowResult_t result;
  MPS_Frame_t frame;

  FlowHarness_Init(&harness);
  memset(&capture, 0, sizeof(capture));
  TEST_ASSERT(BuildMockFrame(MPS_MOCK_FRAME_TEMPERATURE_25C,
                             &spec,
                             &frame) == 0);

  result = RunReceiveFlow(&harness, &frame, spec, NULL, NULL);
  TEST_ASSERT(result.accepted != 0U);
  TEST_ASSERT(result.rx_class == MPS_RX_POLICY_CLASS_STATE);
  TEST_ASSERT(result.retained != 0U);
  TEST_ASSERT(result.published != 0U);
  TEST_ASSERT(result.dispatched == 0U);

  TEST_ASSERT(MPS_Retained_DeliverToSubscriber(spec->topic_id,
                                               spec->topic_path,
                                               CaptureCallback,
                                               &capture) != 0U);
  TEST_ASSERT(capture.calls == 1U);
  TEST_ASSERT(strcmp(capture.topic, spec->topic_path) == 0);
  TEST_ASSERT(capture.len == spec->payload_len);
  TEST_ASSERT(capture.data[0] == 25U);
  TEST_ASSERT(capture.data[1] == 0U);
  TEST_ASSERT(mps_free_count(&harness.pool) == MPS_BLOCK_COUNT);
  return 0;
}

static int TestBatteryRetainedReplacement(void)
{
  const MPS_MockFrameSpec_t *spec80;
  const MPS_MockFrameSpec_t *spec81;
  CallbackCapture_t capture;
  FlowHarness_t harness;
  FlowResult_t result;
  MPS_Frame_t frame;

  FlowHarness_Init(&harness);
  memset(&capture, 0, sizeof(capture));

  TEST_ASSERT(BuildMockFrame(MPS_MOCK_FRAME_BATTERY_80_PERCENT,
                             &spec80,
                             &frame) == 0);
  result = RunReceiveFlow(&harness, &frame, spec80, NULL, NULL);
  TEST_ASSERT(result.accepted != 0U);
  TEST_ASSERT(result.rx_class == MPS_RX_POLICY_CLASS_STATE);
  TEST_ASSERT(result.retained != 0U);
  TEST_ASSERT(result.published != 0U);

  TEST_ASSERT(BuildMockFrame(MPS_MOCK_FRAME_BATTERY_81_PERCENT,
                             &spec81,
                             &frame) == 0);
  result = RunReceiveFlow(&harness, &frame, spec81, NULL, NULL);
  TEST_ASSERT(result.accepted != 0U);
  TEST_ASSERT(result.rx_class == MPS_RX_POLICY_CLASS_STATE);
  TEST_ASSERT(result.retained != 0U);
  TEST_ASSERT(result.published != 0U);

  TEST_ASSERT(MPS_Retained_DeliverToSubscriber(spec81->topic_id,
                                               spec81->topic_path,
                                               CaptureCallback,
                                               &capture) != 0U);
  TEST_ASSERT(capture.calls == 1U);
  TEST_ASSERT(strcmp(capture.topic, spec81->topic_path) == 0);
  TEST_ASSERT(capture.len == spec81->payload_len);
  TEST_ASSERT(capture.data[0] == 81U);
  TEST_ASSERT(mps_free_count(&harness.pool) == MPS_BLOCK_COUNT);
  return 0;
}

static int TestLogNotRetained(void)
{
  const MPS_MockFrameSpec_t *spec;
  CallbackCapture_t dispatch_capture;
  CallbackCapture_t replay_capture;
  FlowHarness_t harness;
  FlowResult_t result;
  MPS_Frame_t frame;

  FlowHarness_Init(&harness);
  memset(&dispatch_capture, 0, sizeof(dispatch_capture));
  memset(&replay_capture, 0, sizeof(replay_capture));
  TEST_ASSERT(BuildMockFrame(MPS_MOCK_FRAME_LOG_DEBUG, &spec, &frame) == 0);

  result = RunReceiveFlow(&harness,
                          &frame,
                          spec,
                          CaptureCallback,
                          &dispatch_capture);

  TEST_ASSERT(result.accepted != 0U);
  TEST_ASSERT(result.rx_class == MPS_RX_POLICY_CLASS_LOG);
  TEST_ASSERT(result.retained == 0U);
  TEST_ASSERT(result.published != 0U);
  TEST_ASSERT(result.dispatched != 0U);
  TEST_ASSERT(dispatch_capture.calls == 1U);
  TEST_ASSERT(strcmp(dispatch_capture.topic, spec->topic_path) == 0);
  TEST_ASSERT(dispatch_capture.len == spec->payload_len);
  TEST_ASSERT(memcmp(dispatch_capture.data, "debug", 5U) == 0);

  TEST_ASSERT(MPS_Retained_DeliverToSubscriber(spec->topic_id,
                                               spec->topic_path,
                                               CaptureCallback,
                                               &replay_capture) == 0U);
  TEST_ASSERT(replay_capture.calls == 0U);
  TEST_ASSERT(mps_free_count(&harness.pool) == MPS_BLOCK_COUNT);
  return 0;
}

static int TestOtaChunkClassifiedAsOta(void)
{
  const MPS_MockFrameSpec_t *spec;
  FlowHarness_t harness;
  FlowResult_t result;
  MPS_Frame_t frame;

  FlowHarness_Init(&harness);
  TEST_ASSERT(BuildMockFrame(MPS_MOCK_FRAME_OTA_CHUNK_0, &spec, &frame) == 0);

  result = RunReceiveFlow(&harness, &frame, spec, NULL, NULL);

  TEST_ASSERT(result.accepted != 0U);
  TEST_ASSERT(result.rx_class == MPS_RX_POLICY_CLASS_OTA);
  TEST_ASSERT(result.error == MPS_RX_POLICY_ERROR_NONE);
  TEST_ASSERT(result.retained == 0U);
  TEST_ASSERT(result.published != 0U);
  TEST_ASSERT(mps_free_count(&harness.pool) == MPS_BLOCK_COUNT);
  return 0;
}

static int TestInvalidTopicRejected(void)
{
  const MPS_MockFrameSpec_t *spec;
  CallbackCapture_t capture;
  FlowHarness_t harness;
  FlowResult_t result;
  MPS_Frame_t frame;

  FlowHarness_Init(&harness);
  memset(&capture, 0, sizeof(capture));
  TEST_ASSERT(BuildMockFrame(MPS_MOCK_FRAME_UNKNOWN_TOPIC, &spec, &frame) == 0);

  result = RunReceiveFlow(&harness, &frame, spec, CaptureCallback, &capture);

  TEST_ASSERT(result.accepted == 0U);
  TEST_ASSERT(result.rx_class == MPS_RX_POLICY_CLASS_INVALID);
  TEST_ASSERT(result.error == MPS_RX_POLICY_ERROR_BAD_TOPIC);
  TEST_ASSERT(result.retained == 0U);
  TEST_ASSERT(result.published == 0U);
  TEST_ASSERT(result.dispatched == 0U);
  TEST_ASSERT(capture.calls == 0U);
  TEST_ASSERT(mps_free_count(&harness.pool) == MPS_BLOCK_COUNT);
  return 0;
}

int main(void)
{
  TEST_ASSERT(TestTemperatureDispatch() == 0);
  TEST_ASSERT(TestTemperatureRetainedReplay() == 0);
  TEST_ASSERT(TestBatteryRetainedReplacement() == 0);
  TEST_ASSERT(TestLogNotRetained() == 0);
  TEST_ASSERT(TestOtaChunkClassifiedAsOta() == 0);
  TEST_ASSERT(TestInvalidTopicRejected() == 0);

  printf("PASS test_mps_middleware_flow\n");
  return 0;
}
