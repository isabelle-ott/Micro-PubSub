#include "mps_mock_data.h"
#include "mps_topic.h"

#include <string.h>

static const uint8_t kTemperature25C[] = {25U, 0U};
static const uint8_t kBattery80Percent[] = {80U};
static const uint8_t kBattery81Percent[] = {81U};
static const uint8_t kBootEvent[] = {0x01U, 0x00U, 0x00U, 0x00U};
static const uint8_t kControlLedOn[] = {0x01U};
static const uint8_t kOtaStatusOffset0[] = {
    0x00U, 0x00U, 0x00U, 0x00U, /* offset */
    0x00U, 0x00U,               /* status */
    0x00U, 0x00U                /* error */
};
static const uint8_t kLogDebug[] = {'d', 'e', 'b', 'u', 'g'};
static const uint8_t kLogError[] = {'e', 'r', 'r', 'o', 'r'};

static const MPS_MockFrameSpec_t s_mock_specs[] = {
    {MPS_MOCK_FRAME_SENSOR_GENERIC,
     "sensor_generic",
     "/sensor",
     MPS_TOPIC_SENSOR,
     MPS_FRAME_TYPE_TOPIC_NORMAL,
     MPS_API_TX_CLASS_STATE,
     0U,
     0U},
    {MPS_MOCK_FRAME_TEMPERATURE_25C,
     "temperature_25c",
     "/sensor/temperature",
     MPS_TOPIC_SENSOR_TEMPERATURE,
     MPS_FRAME_TYPE_TOPIC_NORMAL,
     MPS_API_TX_CLASS_STATE,
     1U,
     (uint16_t)sizeof(kTemperature25C)},
    {MPS_MOCK_FRAME_BATTERY_80_PERCENT,
     "battery_80_percent",
     "/sensor/battery",
     MPS_TOPIC_SENSOR_BATTERY,
     MPS_FRAME_TYPE_TOPIC_NORMAL,
     MPS_API_TX_CLASS_STATE,
     1U,
     (uint16_t)sizeof(kBattery80Percent)},
    {MPS_MOCK_FRAME_BATTERY_81_PERCENT,
     "battery_81_percent",
     "/sensor/battery",
     MPS_TOPIC_SENSOR_BATTERY,
     MPS_FRAME_TYPE_TOPIC_NORMAL,
     MPS_API_TX_CLASS_STATE,
     1U,
     (uint16_t)sizeof(kBattery81Percent)},
    {MPS_MOCK_FRAME_BOOT_EVENT,
     "boot_event",
     "/sys/boot_event",
     MPS_TOPIC_BOOT_EVENT,
     MPS_FRAME_TYPE_TOPIC_NORMAL,
     MPS_API_TX_CLASS_STATE,
     1U,
     (uint16_t)sizeof(kBootEvent)},
    {MPS_MOCK_FRAME_CONTROL_LED_ON,
     "control_led_on",
     "/cmd/control",
     MPS_TOPIC_CONTROL,
     MPS_FRAME_TYPE_TOPIC_NORMAL,
     MPS_API_TX_CLASS_CONTROL,
     0U,
     (uint16_t)sizeof(kControlLedOn)},
    {MPS_MOCK_FRAME_OTA_CTRL_START,
     "ota_ctrl_start",
     "/sys/ota/ctrl",
     MPS_TOPIC_OTA_CTRL,
     MPS_FRAME_TYPE_OTA_CTRL,
     MPS_API_TX_CLASS_CONTROL,
     0U,
     (uint16_t)sizeof(MPS_OtaStartPayload_t)},
    {MPS_MOCK_FRAME_OTA_STATUS_OFFSET_0,
     "ota_status_offset_0",
     "/sys/ota/status",
     MPS_TOPIC_OTA_STATUS,
     MPS_FRAME_TYPE_TOPIC_NORMAL,
     MPS_API_TX_CLASS_STATE,
     0U,
     (uint16_t)sizeof(kOtaStatusOffset0)},
    {MPS_MOCK_FRAME_OTA_CHUNK_0,
     "ota_chunk_0",
     "/sys/ota/chunk",
     MPS_TOPIC_OTA_CHUNK,
     MPS_FRAME_TYPE_OTA_CHUNK,
     MPS_API_TX_CLASS_OTA,
     0U,
     (uint16_t)(sizeof(MPS_OtaChunkHeader_t) + 16U)},
    {MPS_MOCK_FRAME_LOG_DEBUG,
     "log_debug",
     "/log/debug",
     MPS_TOPIC_LOG,
     MPS_FRAME_TYPE_TOPIC_NORMAL,
     MPS_API_TX_CLASS_LOG,
     0U,
     (uint16_t)sizeof(kLogDebug)},
    {MPS_MOCK_FRAME_LOG_ERROR,
     "log_error",
     "/log/error",
     MPS_TOPIC_LOG,
     MPS_FRAME_TYPE_TOPIC_NORMAL,
     MPS_API_TX_CLASS_LOG,
     0U,
     (uint16_t)sizeof(kLogError)},
    {MPS_MOCK_FRAME_UNKNOWN_TOPIC,
     "unknown_topic",
     "/unknown",
     0xFFFFU,
     MPS_FRAME_TYPE_TOPIC_NORMAL,
     MPS_API_TX_CLASS_LOG,
     0U,
     1U},
};

static const MPS_MockFrameSpec_t *find_spec(MPS_MockFrameId_t id)
{
  size_t i;

  for (i = 0U; i < (sizeof(s_mock_specs) / sizeof(s_mock_specs[0])); i++) {
    if (s_mock_specs[i].id == id) {
      return &s_mock_specs[i];
    }
  }

  return NULL;
}

static void fill_ota_start(uint8_t *payload)
{
  MPS_OtaStartPayload_t *start = (MPS_OtaStartPayload_t *)payload;

  memset(start, 0, sizeof(*start));
  start->cmd = MPS_OTA_CMD_BEGIN;
  start->chunk_size = MPS_Frame_GetOtaChunkMaxDataLen();
  start->image_size = 1024U;
  start->image_crc32 = 0x12345678U;
  start->image_version = 1U;
}

static void fill_ota_chunk(uint8_t *payload)
{
  MPS_OtaChunkHeader_t *chunk = (MPS_OtaChunkHeader_t *)payload;
  uint8_t *data = &payload[sizeof(MPS_OtaChunkHeader_t)];
  uint8_t i;

  memset(chunk, 0, sizeof(*chunk));
  chunk->offset = 0U;
  chunk->chunk_len = 16U;

  for (i = 0U; i < 16U; i++) {
    data[i] = (uint8_t)(0xA0U + i);
  }
  chunk->chunk_crc16 = MPS_Crc16Ccitt(data, 16U);
}

static void fill_payload(MPS_MockFrameId_t id, MPS_Frame_t *frame)
{
  switch (id) {
  case MPS_MOCK_FRAME_SENSOR_GENERIC:
    break;
  case MPS_MOCK_FRAME_TEMPERATURE_25C:
    memcpy(frame->payload, kTemperature25C, sizeof(kTemperature25C));
    break;
  case MPS_MOCK_FRAME_BATTERY_80_PERCENT:
    memcpy(frame->payload, kBattery80Percent, sizeof(kBattery80Percent));
    break;
  case MPS_MOCK_FRAME_BATTERY_81_PERCENT:
    memcpy(frame->payload, kBattery81Percent, sizeof(kBattery81Percent));
    break;
  case MPS_MOCK_FRAME_BOOT_EVENT:
    memcpy(frame->payload, kBootEvent, sizeof(kBootEvent));
    break;
  case MPS_MOCK_FRAME_CONTROL_LED_ON:
    memcpy(frame->payload, kControlLedOn, sizeof(kControlLedOn));
    break;
  case MPS_MOCK_FRAME_OTA_CTRL_START:
    fill_ota_start(frame->payload);
    break;
  case MPS_MOCK_FRAME_OTA_STATUS_OFFSET_0:
    memcpy(frame->payload, kOtaStatusOffset0, sizeof(kOtaStatusOffset0));
    break;
  case MPS_MOCK_FRAME_OTA_CHUNK_0:
    fill_ota_chunk(frame->payload);
    break;
  case MPS_MOCK_FRAME_LOG_DEBUG:
    memcpy(frame->payload, kLogDebug, sizeof(kLogDebug));
    break;
  case MPS_MOCK_FRAME_LOG_ERROR:
    memcpy(frame->payload, kLogError, sizeof(kLogError));
    break;
  case MPS_MOCK_FRAME_UNKNOWN_TOPIC:
    frame->payload[0] = 0xEEU;
    break;
  default:
    break;
  }
}

void MPS_MockData_GetDefaultScenarios(const MPS_MockFrameSpec_t **scenarios,
                                      size_t *count)
{
  if (scenarios != NULL) {
    *scenarios = s_mock_specs;
  }
  if (count != NULL) {
    *count = sizeof(s_mock_specs) / sizeof(s_mock_specs[0]);
  }
}

const MPS_MockFrameSpec_t *MPS_MockData_GetSpec(MPS_MockFrameId_t id)
{
  return find_spec(id);
}

uint8_t MPS_MockData_BuildFrame(MPS_MockFrameId_t id, MPS_Frame_t *frame)
{
  const MPS_MockFrameSpec_t *spec = find_spec(id);

  if ((spec == NULL) || (frame == NULL) ||
      (spec->payload_len > MPS_FRAME_PAYLOAD_SIZE)) {
    return 0U;
  }

  memset(frame, 0, sizeof(*frame));
  frame->magic_word = MPS_MAGIC_WORD;
  frame->version = MPS_PROTOCOL_VERSION;
  frame->frame_type = spec->frame_type;
  frame->topic_id = spec->topic_id;
  frame->payload_len = spec->payload_len;
  fill_payload(id, frame);
  return 1U;
}

uint8_t MPS_MockData_BuildWire(MPS_MockFrameId_t id,
                               uint8_t *wire,
                               uint16_t wire_capacity,
                               uint16_t *wire_len)
{
  MPS_Frame_t frame;

  if (MPS_MockData_BuildFrame(id, &frame) == 0U) {
    return 0U;
  }

  return MPS_Frame_Encode(&frame, wire, wire_capacity, wire_len);
}
