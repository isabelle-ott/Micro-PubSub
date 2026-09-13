#include "mps_mock_data.h"
#include "mps_rx_policy.h"

#include <stdio.h>

#define TEST_ASSERT(expr)                                                     \
  do {                                                                        \
    if (!(expr)) {                                                            \
      printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);                 \
      return 1;                                                               \
    }                                                                         \
  } while (0)

static int AssertClassifies(MPS_MockFrameId_t id,
                            MPS_RxPolicyClass_t expected_class)
{
  MPS_Frame_t frame;
  MPS_RxPolicyClass_t rx_class = MPS_RX_POLICY_CLASS_INVALID;
  MPS_RxPolicyError_t error = MPS_RX_POLICY_ERROR_BAD_ARG;

  TEST_ASSERT(MPS_MockData_BuildFrame(id, &frame) != 0U);
  TEST_ASSERT(MPS_RxPolicy_ClassifyFrame(&frame, &rx_class, &error) != 0U);
  TEST_ASSERT(rx_class == expected_class);
  TEST_ASSERT(error == MPS_RX_POLICY_ERROR_NONE);
  return 0;
}

static int TestClassifiesValidFrames(void)
{
  TEST_ASSERT(AssertClassifies(MPS_MOCK_FRAME_CONTROL_LED_ON,
                               MPS_RX_POLICY_CLASS_CONTROL) == 0);
  TEST_ASSERT(AssertClassifies(MPS_MOCK_FRAME_OTA_CTRL_START,
                               MPS_RX_POLICY_CLASS_CONTROL) == 0);
  TEST_ASSERT(AssertClassifies(MPS_MOCK_FRAME_OTA_CHUNK_0,
                               MPS_RX_POLICY_CLASS_OTA) == 0);
  TEST_ASSERT(AssertClassifies(MPS_MOCK_FRAME_SENSOR_GENERIC,
                               MPS_RX_POLICY_CLASS_STATE) == 0);
  TEST_ASSERT(AssertClassifies(MPS_MOCK_FRAME_TEMPERATURE_25C,
                               MPS_RX_POLICY_CLASS_STATE) == 0);
  TEST_ASSERT(AssertClassifies(MPS_MOCK_FRAME_BATTERY_80_PERCENT,
                               MPS_RX_POLICY_CLASS_STATE) == 0);
  TEST_ASSERT(AssertClassifies(MPS_MOCK_FRAME_BOOT_EVENT,
                               MPS_RX_POLICY_CLASS_STATE) == 0);
  TEST_ASSERT(AssertClassifies(MPS_MOCK_FRAME_OTA_STATUS_OFFSET_0,
                               MPS_RX_POLICY_CLASS_STATE) == 0);
  TEST_ASSERT(AssertClassifies(MPS_MOCK_FRAME_LOG_DEBUG,
                               MPS_RX_POLICY_CLASS_LOG) == 0);
  return 0;
}

static int TestRejectsInvalidDispatchFrames(void)
{
  MPS_Frame_t frame;
  MPS_RxPolicyClass_t rx_class = MPS_RX_POLICY_CLASS_LOG;
  MPS_RxPolicyError_t error = MPS_RX_POLICY_ERROR_NONE;

  TEST_ASSERT(MPS_MockData_BuildFrame(MPS_MOCK_FRAME_SENSOR_GENERIC,
                                      &frame) != 0U);
  frame.frame_type = MPS_FRAME_TYPE_FRAGMENT;
  TEST_ASSERT(MPS_RxPolicy_ClassifyFrame(&frame, &rx_class, &error) == 0U);
  TEST_ASSERT(rx_class == MPS_RX_POLICY_CLASS_INVALID);
  TEST_ASSERT(error == MPS_RX_POLICY_ERROR_BAD_FRAME_TYPE);

  TEST_ASSERT(MPS_MockData_BuildFrame(MPS_MOCK_FRAME_LOG_DEBUG, &frame) != 0U);
  frame.frame_type = MPS_FRAME_TYPE_OTA_CHUNK;
  TEST_ASSERT(MPS_RxPolicy_ClassifyFrame(&frame, &rx_class, &error) == 0U);
  TEST_ASSERT(error == MPS_RX_POLICY_ERROR_BAD_TYPE_TOPIC);

  TEST_ASSERT(MPS_MockData_BuildFrame(MPS_MOCK_FRAME_UNKNOWN_TOPIC,
                                      &frame) != 0U);
  TEST_ASSERT(MPS_RxPolicy_ClassifyFrame(&frame, &rx_class, &error) == 0U);
  TEST_ASSERT(error == MPS_RX_POLICY_ERROR_BAD_TOPIC);

  TEST_ASSERT(MPS_MockData_BuildFrame(MPS_MOCK_FRAME_SENSOR_GENERIC,
                                      &frame) != 0U);
  frame.payload_len = MPS_FRAME_PAYLOAD_SIZE + 1U;
  TEST_ASSERT(MPS_RxPolicy_ClassifyFrame(&frame, &rx_class, &error) == 0U);
  TEST_ASSERT(error == MPS_RX_POLICY_ERROR_BAD_PAYLOAD_LEN);

  return 0;
}

static int TestQueueFullDropPolicy(void)
{
  TEST_ASSERT(MPS_RxPolicy_CanDropQueued(MPS_RX_POLICY_CLASS_CONTROL,
                                         MPS_RX_POLICY_CLASS_LOG) != 0U);
  TEST_ASSERT(MPS_RxPolicy_CanDropQueued(MPS_RX_POLICY_CLASS_OTA,
                                         MPS_RX_POLICY_CLASS_LOG) != 0U);
  TEST_ASSERT(MPS_RxPolicy_CanDropQueued(MPS_RX_POLICY_CLASS_CONTROL,
                                         MPS_RX_POLICY_CLASS_STATE) != 0U);
  TEST_ASSERT(MPS_RxPolicy_CanDropQueued(MPS_RX_POLICY_CLASS_STATE,
                                         MPS_RX_POLICY_CLASS_LOG) != 0U);
  TEST_ASSERT(MPS_RxPolicy_CanDropQueued(MPS_RX_POLICY_CLASS_LOG,
                                         MPS_RX_POLICY_CLASS_CONTROL) == 0U);
  TEST_ASSERT(MPS_RxPolicy_CanDropQueued(MPS_RX_POLICY_CLASS_LOG,
                                         MPS_RX_POLICY_CLASS_OTA) == 0U);
  TEST_ASSERT(MPS_RxPolicy_CanDropQueued(MPS_RX_POLICY_CLASS_STATE,
                                         MPS_RX_POLICY_CLASS_CONTROL) == 0U);
  return 0;
}

int main(void)
{
  TEST_ASSERT(TestClassifiesValidFrames() == 0);
  TEST_ASSERT(TestRejectsInvalidDispatchFrames() == 0);
  TEST_ASSERT(TestQueueFullDropPolicy() == 0);

  printf("PASS test_mps_rx_policy\n");
  return 0;
}
