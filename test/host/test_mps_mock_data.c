#include "mps_mock_data.h"
#include "mps_protocol.h"
#include "mps_topic.h"

#include <stdio.h>
#include <string.h>

#define TEST_ASSERT(expr)                                                     \
  do {                                                                        \
    if (!(expr)) {                                                            \
      printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);                 \
      return 1;                                                               \
    }                                                                         \
  } while (0)

static int TestBuildsNamedFrames(void)
{
  MPS_Frame_t frame;

  TEST_ASSERT(MPS_MockData_BuildFrame(MPS_MOCK_FRAME_TEMPERATURE_25C,
                                      &frame) != 0U);
  TEST_ASSERT(frame.topic_id == MPS_TOPIC_SENSOR_TEMPERATURE);
  TEST_ASSERT(frame.frame_type == MPS_FRAME_TYPE_TOPIC_NORMAL);
  TEST_ASSERT(frame.payload_len == 2U);
  TEST_ASSERT(frame.payload[0] == 25U);
  TEST_ASSERT(frame.payload[1] == 0U);

  TEST_ASSERT(MPS_MockData_BuildFrame(MPS_MOCK_FRAME_BATTERY_80_PERCENT,
                                      &frame) != 0U);
  TEST_ASSERT(frame.topic_id == MPS_TOPIC_SENSOR_BATTERY);
  TEST_ASSERT(frame.payload_len == 1U);
  TEST_ASSERT(frame.payload[0] == 80U);

  TEST_ASSERT(MPS_MockData_BuildFrame(MPS_MOCK_FRAME_OTA_CHUNK_0,
                                      &frame) != 0U);
  TEST_ASSERT(frame.topic_id == MPS_TOPIC_OTA_CHUNK);
  TEST_ASSERT(frame.frame_type == MPS_FRAME_TYPE_OTA_CHUNK);
  TEST_ASSERT(frame.payload_len > sizeof(MPS_OtaChunkHeader_t));

  TEST_ASSERT(MPS_MockData_BuildFrame(MPS_MOCK_FRAME_UNKNOWN_TOPIC,
                                      &frame) != 0U);
  TEST_ASSERT(frame.topic_id == 0xFFFFU);

  return 0;
}

static int TestGetsScenarioList(void)
{
  const MPS_MockFrameSpec_t *scenarios = NULL;
  size_t count = 0U;
  size_t i;
  uint8_t saw_temperature = 0U;
  uint8_t saw_log = 0U;
  uint8_t saw_ota = 0U;

  MPS_MockData_GetDefaultScenarios(&scenarios, &count);
  TEST_ASSERT(scenarios != NULL);
  TEST_ASSERT(count >= 8U);

  for (i = 0U; i < count; i++) {
    TEST_ASSERT(scenarios[i].name != NULL);
    TEST_ASSERT(scenarios[i].topic_path != NULL);
    if (scenarios[i].id == MPS_MOCK_FRAME_TEMPERATURE_25C) {
      saw_temperature = 1U;
    }
    if (scenarios[i].id == MPS_MOCK_FRAME_LOG_DEBUG) {
      saw_log = 1U;
    }
    if (scenarios[i].id == MPS_MOCK_FRAME_OTA_CHUNK_0) {
      saw_ota = 1U;
    }
  }

  TEST_ASSERT(saw_temperature != 0U);
  TEST_ASSERT(saw_log != 0U);
  TEST_ASSERT(saw_ota != 0U);
  return 0;
}

static int TestEncodesWireImage(void)
{
  MPS_Frame_t decoded;
  uint8_t wire[MPS_FRAME_MAX_WIRE_SIZE];
  uint16_t wire_len = 0U;

  TEST_ASSERT(MPS_MockData_BuildWire(MPS_MOCK_FRAME_LOG_ERROR,
                                     wire,
                                     sizeof(wire),
                                     &wire_len) != 0U);
  TEST_ASSERT(wire_len == MPS_Frame_GetWireLen(5U));
  TEST_ASSERT(MPS_Frame_Decode(wire, wire_len, &decoded) != 0U);
  TEST_ASSERT(decoded.topic_id == MPS_TOPIC_LOG);
  TEST_ASSERT(decoded.payload_len == 5U);
  TEST_ASSERT(memcmp(decoded.payload, "error", 5U) == 0);

  TEST_ASSERT(MPS_MockData_BuildWire(MPS_MOCK_FRAME_LOG_ERROR,
                                     wire,
                                     4U,
                                     &wire_len) == 0U);
  TEST_ASSERT(MPS_MockData_BuildWire(MPS_MOCK_FRAME_LOG_ERROR,
                                     NULL,
                                     sizeof(wire),
                                     &wire_len) == 0U);
  return 0;
}

int main(void)
{
  TEST_ASSERT(TestBuildsNamedFrames() == 0);
  TEST_ASSERT(TestGetsScenarioList() == 0);
  TEST_ASSERT(TestEncodesWireImage() == 0);

  printf("PASS test_mps_mock_data\n");
  return 0;
}
