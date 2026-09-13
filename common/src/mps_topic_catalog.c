#include "mps_topic_catalog.h"
#include "mps_protocol.h"
#include "mps_topic.h"

#include <string.h>

static const MPS_TopicCatalogEntry_t s_topic_catalog[] = {
    {"/cmd/control",
     "control",
     MPS_TOPIC_CONTROL,
     MPS_FRAME_TYPE_TOPIC_NORMAL,
     MPS_API_TX_CLASS_CONTROL,
     0U,
     MPS_TOPIC_DIRECTION_SOC_TO_MCU,
     MPS_FRAME_PAYLOAD_SIZE},
    {"/sys/ota/ctrl",
     "ota_ctrl",
     MPS_TOPIC_OTA_CTRL,
     MPS_FRAME_TYPE_OTA_CTRL,
     MPS_API_TX_CLASS_CONTROL,
     0U,
     MPS_TOPIC_DIRECTION_SOC_TO_MCU,
     MPS_FRAME_PAYLOAD_SIZE},
    {"/sys/ota/chunk",
     "ota_chunk",
     MPS_TOPIC_OTA_CHUNK,
     MPS_FRAME_TYPE_OTA_CHUNK,
     MPS_API_TX_CLASS_OTA,
     0U,
     MPS_TOPIC_DIRECTION_SOC_TO_MCU,
     MPS_FRAME_PAYLOAD_SIZE},
    {"/sys/ota/status",
     "ota_status",
     MPS_TOPIC_OTA_STATUS,
     MPS_FRAME_TYPE_TOPIC_NORMAL,
     MPS_API_TX_CLASS_STATE,
     0U,
     MPS_TOPIC_DIRECTION_MCU_TO_SOC,
     MPS_FRAME_PAYLOAD_SIZE},
    {"/sensor/temperature",
     "sensor_temperature",
     MPS_TOPIC_SENSOR_TEMPERATURE,
     MPS_FRAME_TYPE_TOPIC_NORMAL,
     MPS_API_TX_CLASS_STATE,
     1U,
     MPS_TOPIC_DIRECTION_MCU_TO_SOC,
     MPS_FRAME_PAYLOAD_SIZE},
    {"/sensor/battery",
     "sensor_battery",
     MPS_TOPIC_SENSOR_BATTERY,
     MPS_FRAME_TYPE_TOPIC_NORMAL,
     MPS_API_TX_CLASS_STATE,
     1U,
     MPS_TOPIC_DIRECTION_MCU_TO_SOC,
     MPS_FRAME_PAYLOAD_SIZE},
    {"/sys/boot_event",
     "boot_event",
     MPS_TOPIC_BOOT_EVENT,
     MPS_FRAME_TYPE_TOPIC_NORMAL,
     MPS_API_TX_CLASS_STATE,
     1U,
     MPS_TOPIC_DIRECTION_MCU_TO_SOC,
     MPS_FRAME_PAYLOAD_SIZE},
    {"/log/debug",
     "log",
     MPS_TOPIC_LOG,
     MPS_FRAME_TYPE_TOPIC_NORMAL,
     MPS_API_TX_CLASS_LOG,
     0U,
     MPS_TOPIC_DIRECTION_MCU_TO_SOC,
     MPS_FRAME_PAYLOAD_SIZE},
    {"/log/error",
     "log",
     MPS_TOPIC_LOG,
     MPS_FRAME_TYPE_TOPIC_NORMAL,
     MPS_API_TX_CLASS_LOG,
     0U,
     MPS_TOPIC_DIRECTION_MCU_TO_SOC,
     MPS_FRAME_PAYLOAD_SIZE},
};

static uint8_t string_equals(const char *left, const char *right)
{
  if ((left == NULL) || (right == NULL)) {
    return 0U;
  }

  return (strcmp(left, right) == 0) ? 1U : 0U;
}

static uint8_t has_path_prefix(const char *path, const char *prefix)
{
  size_t prefix_len;

  if ((path == NULL) || (prefix == NULL)) {
    return 0U;
  }

  prefix_len = strlen(prefix);
  if (strncmp(path, prefix, prefix_len) != 0) {
    return 0U;
  }

  return ((path[prefix_len] == '\0') || (path[prefix_len] == '/')) ? 1U : 0U;
}

size_t MPS_TopicCatalog_Count(void)
{
  return sizeof(s_topic_catalog) / sizeof(s_topic_catalog[0]);
}

const MPS_TopicCatalogEntry_t *MPS_TopicCatalog_Get(size_t index)
{
  if (index >= MPS_TopicCatalog_Count()) {
    return NULL;
  }

  return &s_topic_catalog[index];
}

const MPS_TopicCatalogEntry_t *MPS_TopicCatalog_FindByPath(const char *path)
{
  size_t i;

  if ((path == NULL) || (path[0] == '\0')) {
    return NULL;
  }

  for (i = 0U; i < MPS_TopicCatalog_Count(); i++) {
    if (string_equals(path, s_topic_catalog[i].path) != 0U) {
      return &s_topic_catalog[i];
    }
  }

  return NULL;
}

const MPS_TopicCatalogEntry_t *MPS_TopicCatalog_ResolvePath(const char *path)
{
  const MPS_TopicCatalogEntry_t *entry;

  if ((path == NULL) || (path[0] == '\0')) {
    return NULL;
  }

  entry = MPS_TopicCatalog_FindByPath(path);
  if (entry != NULL) {
    return entry;
  }

  if (string_equals(path, "sensor") != 0U) {
    static const MPS_TopicCatalogEntry_t sensor_alias = {
        "/sensor",
        "sensor",
        MPS_TOPIC_SENSOR,
        MPS_FRAME_TYPE_TOPIC_NORMAL,
        MPS_API_TX_CLASS_STATE,
        0U,
        MPS_TOPIC_DIRECTION_MCU_TO_SOC,
        MPS_FRAME_PAYLOAD_SIZE};
    return &sensor_alias;
  }

  if (has_path_prefix(path, "/sensor") != 0U) {
    static const MPS_TopicCatalogEntry_t sensor_alias = {
        "/sensor",
        "sensor",
        MPS_TOPIC_SENSOR,
        MPS_FRAME_TYPE_TOPIC_NORMAL,
        MPS_API_TX_CLASS_STATE,
        0U,
        MPS_TOPIC_DIRECTION_MCU_TO_SOC,
        MPS_FRAME_PAYLOAD_SIZE};
    return &sensor_alias;
  }

  if ((string_equals(path, "control") != 0U) ||
      (has_path_prefix(path, "/control") != 0U)) {
    return MPS_TopicCatalog_FindByPath("/cmd/control");
  }

  if ((string_equals(path, "log") != 0U) ||
      (has_path_prefix(path, "/log") != 0U)) {
    return MPS_TopicCatalog_FindByPath("/log/debug");
  }

  return NULL;
}

const MPS_TopicCatalogEntry_t *MPS_TopicCatalog_FindById(uint16_t topic_id)
{
  size_t i;

  if (topic_id == MPS_TOPIC_SENSOR) {
    static const MPS_TopicCatalogEntry_t sensor_alias = {
        "/sensor",
        "sensor",
        MPS_TOPIC_SENSOR,
        MPS_FRAME_TYPE_TOPIC_NORMAL,
        MPS_API_TX_CLASS_STATE,
        0U,
        MPS_TOPIC_DIRECTION_MCU_TO_SOC,
        MPS_FRAME_PAYLOAD_SIZE};
    return &sensor_alias;
  }

  for (i = 0U; i < MPS_TopicCatalog_Count(); i++) {
    if (s_topic_catalog[i].topic_id == topic_id) {
      return &s_topic_catalog[i];
    }
  }

  return NULL;
}

const MPS_TopicCatalogEntry_t *MPS_TopicCatalog_FindByFrame(uint16_t topic_id,
                                                           uint8_t frame_type)
{
  size_t i;

  if ((topic_id == MPS_TOPIC_SENSOR) &&
      (frame_type == MPS_FRAME_TYPE_TOPIC_NORMAL)) {
    return MPS_TopicCatalog_FindById(topic_id);
  }

  for (i = 0U; i < MPS_TopicCatalog_Count(); i++) {
    if ((s_topic_catalog[i].topic_id == topic_id) &&
        (s_topic_catalog[i].frame_type == frame_type)) {
      return &s_topic_catalog[i];
    }
  }

  if ((frame_type == MPS_FRAME_TYPE_SYS_ACK) &&
      ((topic_id == MPS_TOPIC_CONTROL) ||
       (topic_id == MPS_TOPIC_OTA_STATUS))) {
    return MPS_TopicCatalog_FindById(topic_id);
  }

  return NULL;
}

uint8_t MPS_TopicCatalog_IsKnownId(uint16_t topic_id)
{
  return (MPS_TopicCatalog_FindById(topic_id) != NULL) ? 1U : 0U;
}

uint8_t MPS_TopicCatalog_ShouldRetain(uint16_t topic_id)
{
  size_t i;

  for (i = 0U; i < MPS_TopicCatalog_Count(); i++) {
    if ((s_topic_catalog[i].topic_id == topic_id) &&
        (s_topic_catalog[i].retain != 0U)) {
      return 1U;
    }
  }

  return 0U;
}

const char *MPS_TopicCatalog_Name(uint16_t topic_id)
{
  const MPS_TopicCatalogEntry_t *entry = MPS_TopicCatalog_FindById(topic_id);

  return (entry != NULL) ? entry->name : "unknown";
}
