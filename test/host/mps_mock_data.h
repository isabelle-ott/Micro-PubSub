#ifndef __MPS_MOCK_DATA_H__
#define __MPS_MOCK_DATA_H__

#include "mps_api_platform.h"
#include "mps_protocol.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  MPS_MOCK_FRAME_SENSOR_GENERIC = 0,
  MPS_MOCK_FRAME_TEMPERATURE_25C,
  MPS_MOCK_FRAME_BATTERY_80_PERCENT,
  MPS_MOCK_FRAME_BATTERY_81_PERCENT,
  MPS_MOCK_FRAME_BOOT_EVENT,
  MPS_MOCK_FRAME_CONTROL_LED_ON,
  MPS_MOCK_FRAME_OTA_CTRL_START,
  MPS_MOCK_FRAME_OTA_STATUS_OFFSET_0,
  MPS_MOCK_FRAME_OTA_CHUNK_0,
  MPS_MOCK_FRAME_LOG_DEBUG,
  MPS_MOCK_FRAME_LOG_ERROR,
  MPS_MOCK_FRAME_UNKNOWN_TOPIC,
  MPS_MOCK_FRAME_COUNT
} MPS_MockFrameId_t;

typedef struct {
  MPS_MockFrameId_t id;
  const char *name;
  const char *topic_path;
  uint16_t topic_id;
  uint8_t frame_type;
  MPS_ApiTxClass_t tx_class;
  uint8_t retain;
  uint16_t payload_len;
} MPS_MockFrameSpec_t;

void MPS_MockData_GetDefaultScenarios(const MPS_MockFrameSpec_t **scenarios,
                                      size_t *count);
const MPS_MockFrameSpec_t *MPS_MockData_GetSpec(MPS_MockFrameId_t id);
uint8_t MPS_MockData_BuildFrame(MPS_MockFrameId_t id, MPS_Frame_t *frame);
uint8_t MPS_MockData_BuildWire(MPS_MockFrameId_t id,
                               uint8_t *wire,
                               uint16_t wire_capacity,
                               uint16_t *wire_len);

#ifdef __cplusplus
}
#endif

#endif /* __MPS_MOCK_DATA_H__ */
