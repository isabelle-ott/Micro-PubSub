#include "mps_api.h"
#include "mps_mock_data.h"
#include "mps_protocol.h"
#include "mps_retained.h"

#include <stdio.h>
#include <string.h>

#define TEST_ASSERT(expr)                                                     \
  do {                                                                        \
    if (!(expr)) {                                                            \
      printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);                 \
      return 1;                                                               \
    }                                                                         \
  } while (0)

typedef struct {
  uint32_t calls;
  const char *topic;
  uint8_t data[16];
  size_t len;
} CallbackCapture_t;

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

static int TestRetainedLateSubscriberReplay(void)
{
  const MPS_MockFrameSpec_t *spec;
  CallbackCapture_t capture;
  MPS_Frame_t frame;

  memset(&capture, 0, sizeof(capture));
  MPS_Retained_Init();
  spec = MPS_MockData_GetSpec(MPS_MOCK_FRAME_TEMPERATURE_25C);
  TEST_ASSERT(spec != NULL);
  TEST_ASSERT(MPS_MockData_BuildFrame(MPS_MOCK_FRAME_TEMPERATURE_25C,
                                      &frame) != 0U);

  TEST_ASSERT(MPS_Retained_UpdateFromFrame(&frame) != 0U);
  TEST_ASSERT(MPS_Retained_DeliverToSubscriber(spec->topic_id,
                                               spec->topic_path,
                                               CaptureCallback,
                                               &capture) != 0U);
  TEST_ASSERT(capture.calls == 1U);
  TEST_ASSERT(capture.topic == spec->topic_path);
  TEST_ASSERT(capture.len == spec->payload_len);
  TEST_ASSERT(capture.data[0] == 25U);
  return 0;
}

static int TestRetainedReplacementKeepsOldUntilValidNewFrame(void)
{
  const MPS_MockFrameSpec_t *spec;
  uint8_t oversized_payload[MPS_RETAINED_PAYLOAD_SIZE + 1U];
  CallbackCapture_t capture;
  MPS_Frame_t frame;

  MPS_Retained_Init();
  memset(oversized_payload, 0xA5, sizeof(oversized_payload));
  spec = MPS_MockData_GetSpec(MPS_MOCK_FRAME_BATTERY_80_PERCENT);
  TEST_ASSERT(spec != NULL);
  TEST_ASSERT(MPS_MockData_BuildFrame(MPS_MOCK_FRAME_BATTERY_80_PERCENT,
                                      &frame) != 0U);
  TEST_ASSERT(MPS_Retained_UpdateFromFrame(&frame) != 0U);

  frame.payload_len = MPS_FRAME_PAYLOAD_SIZE + 1U;
  TEST_ASSERT(MPS_Retained_UpdateFromFrame(&frame) == 0U);

  memset(&capture, 0, sizeof(capture));
  TEST_ASSERT(MPS_Retained_DeliverToSubscriber(spec->topic_id,
                                               spec->topic_path,
                                               CaptureCallback,
                                               &capture) != 0U);
  TEST_ASSERT(capture.calls == 1U);
  TEST_ASSERT(capture.data[0] == 80U);

  TEST_ASSERT(MPS_MockData_BuildFrame(MPS_MOCK_FRAME_BATTERY_80_PERCENT,
                                      &frame) != 0U);
  memcpy(frame.payload, oversized_payload, MPS_RETAINED_PAYLOAD_SIZE);
  frame.payload_len = (uint16_t)sizeof(oversized_payload);
  TEST_ASSERT(MPS_Retained_UpdateFromFrame(&frame) == 0U);
  memset(&capture, 0, sizeof(capture));
  TEST_ASSERT(MPS_Retained_DeliverToSubscriber(spec->topic_id,
                                               spec->topic_path,
                                               CaptureCallback,
                                               &capture) != 0U);
  TEST_ASSERT(capture.calls == 1U);
  TEST_ASSERT(capture.data[0] == 80U);

  spec = MPS_MockData_GetSpec(MPS_MOCK_FRAME_BATTERY_81_PERCENT);
  TEST_ASSERT(spec != NULL);
  TEST_ASSERT(MPS_MockData_BuildFrame(MPS_MOCK_FRAME_BATTERY_81_PERCENT,
                                      &frame) != 0U);
  TEST_ASSERT(MPS_Retained_UpdateFromFrame(&frame) != 0U);
  memset(&capture, 0, sizeof(capture));
  TEST_ASSERT(MPS_Retained_DeliverToSubscriber(spec->topic_id,
                                               spec->topic_path,
                                               CaptureCallback,
                                               &capture) != 0U);
  TEST_ASSERT(capture.calls == 1U);
  TEST_ASSERT(capture.data[0] == 81U);
  return 0;
}

static int TestOnlyConfiguredTopicsRetain(void)
{
  const MPS_MockFrameSpec_t *scenarios = NULL;
  MPS_Frame_t frame;
  size_t count = 0U;
  size_t i;

  MPS_Retained_Init();
  MPS_MockData_GetDefaultScenarios(&scenarios, &count);
  TEST_ASSERT(scenarios != NULL);

  for (i = 0U; i < count; i++) {
    if (scenarios[i].id == MPS_MOCK_FRAME_UNKNOWN_TOPIC) {
      continue;
    }
    if ((scenarios[i].id == MPS_MOCK_FRAME_BATTERY_81_PERCENT) ||
        (scenarios[i].id == MPS_MOCK_FRAME_SENSOR_GENERIC)) {
      continue;
    }

    TEST_ASSERT(MPS_Retained_IsTopic(scenarios[i].topic_id) ==
                scenarios[i].retain);
    TEST_ASSERT(MPS_MockData_BuildFrame(scenarios[i].id, &frame) != 0U);
    TEST_ASSERT(MPS_Retained_UpdateFromFrame(&frame) == scenarios[i].retain);
  }
  return 0;
}

int main(void)
{
  TEST_ASSERT(TestRetainedLateSubscriberReplay() == 0);
  TEST_ASSERT(TestRetainedReplacementKeepsOldUntilValidNewFrame() == 0);
  TEST_ASSERT(TestOnlyConfiguredTopicsRetain() == 0);

  printf("PASS test_mps_retained\n");
  return 0;
}
