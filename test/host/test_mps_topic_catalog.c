#include "mps_api_platform.h"
#include "mps_protocol.h"
#include "mps_topic.h"
#include "mps_topic_catalog.h"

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

typedef struct {
  const char *path;
  uint16_t topic_id;
  uint8_t frame_type;
  MPS_ApiTxClass_t tx_class;
  uint8_t retain;
  MPS_TopicDirection_t direction;
} ExpectedTopic_t;

static const ExpectedTopic_t kExpectedTopics[] = {
    {"/cmd/control",
     MPS_TOPIC_CONTROL,
     MPS_FRAME_TYPE_TOPIC_NORMAL,
     MPS_API_TX_CLASS_CONTROL,
     0U,
     MPS_TOPIC_DIRECTION_SOC_TO_MCU},
    {"/sys/ota/ctrl",
     MPS_TOPIC_OTA_CTRL,
     MPS_FRAME_TYPE_OTA_CTRL,
     MPS_API_TX_CLASS_CONTROL,
     0U,
     MPS_TOPIC_DIRECTION_SOC_TO_MCU},
    {"/sys/ota/chunk",
     MPS_TOPIC_OTA_CHUNK,
     MPS_FRAME_TYPE_OTA_CHUNK,
     MPS_API_TX_CLASS_OTA,
     0U,
     MPS_TOPIC_DIRECTION_SOC_TO_MCU},
    {"/sys/ota/status",
     MPS_TOPIC_OTA_STATUS,
     MPS_FRAME_TYPE_TOPIC_NORMAL,
     MPS_API_TX_CLASS_STATE,
     0U,
     MPS_TOPIC_DIRECTION_MCU_TO_SOC},
    {"/sensor/temperature",
     MPS_TOPIC_SENSOR_TEMPERATURE,
     MPS_FRAME_TYPE_TOPIC_NORMAL,
     MPS_API_TX_CLASS_STATE,
     1U,
     MPS_TOPIC_DIRECTION_MCU_TO_SOC},
    {"/sensor/battery",
     MPS_TOPIC_SENSOR_BATTERY,
     MPS_FRAME_TYPE_TOPIC_NORMAL,
     MPS_API_TX_CLASS_STATE,
     1U,
     MPS_TOPIC_DIRECTION_MCU_TO_SOC},
    {"/sys/boot_event",
     MPS_TOPIC_BOOT_EVENT,
     MPS_FRAME_TYPE_TOPIC_NORMAL,
     MPS_API_TX_CLASS_STATE,
     1U,
     MPS_TOPIC_DIRECTION_MCU_TO_SOC},
    {"/log/debug",
     MPS_TOPIC_LOG,
     MPS_FRAME_TYPE_TOPIC_NORMAL,
     MPS_API_TX_CLASS_LOG,
     0U,
     MPS_TOPIC_DIRECTION_MCU_TO_SOC},
    {"/log/error",
     MPS_TOPIC_LOG,
     MPS_FRAME_TYPE_TOPIC_NORMAL,
     MPS_API_TX_CLASS_LOG,
     0U,
     MPS_TOPIC_DIRECTION_MCU_TO_SOC},
};

static int TestCatalogRowsAreFrozen(void)
{
  size_t i;

  TEST_ASSERT(MPS_TopicCatalog_Count() ==
              (sizeof(kExpectedTopics) / sizeof(kExpectedTopics[0])));

  for (i = 0U; i < MPS_TopicCatalog_Count(); i++) {
    const MPS_TopicCatalogEntry_t *entry = MPS_TopicCatalog_Get(i);
    const ExpectedTopic_t *expected = &kExpectedTopics[i];

    TEST_ASSERT(entry != NULL);
    TEST_ASSERT(strcmp(entry->path, expected->path) == 0);
    TEST_ASSERT(entry->topic_id == expected->topic_id);
    TEST_ASSERT(entry->frame_type == expected->frame_type);
    TEST_ASSERT(entry->tx_class == expected->tx_class);
    TEST_ASSERT(entry->retain == expected->retain);
    TEST_ASSERT(entry->direction == expected->direction);
    TEST_ASSERT(entry->max_payload_len <= MPS_API_MAX_PAYLOAD_LEN);
  }

  return 0;
}

static int TestLookupByPathAndAlias(void)
{
  const MPS_TopicCatalogEntry_t *entry;
  MPS_ApiTopicRoute_t route;

  entry = MPS_TopicCatalog_FindByPath("/sensor/temperature");
  TEST_ASSERT(entry != NULL);
  TEST_ASSERT(entry->topic_id == MPS_TOPIC_SENSOR_TEMPERATURE);
  TEST_ASSERT(entry->retain != 0U);

  entry = MPS_TopicCatalog_FindByPath("/sensor/temperature/raw");
  TEST_ASSERT(entry == NULL);

  entry = MPS_TopicCatalog_ResolvePath("/sensor/temperature");
  TEST_ASSERT(entry != NULL);
  TEST_ASSERT(entry->topic_id == MPS_TOPIC_SENSOR_TEMPERATURE);

  entry = MPS_TopicCatalog_ResolvePath("/log/warn");
  TEST_ASSERT(entry != NULL);
  TEST_ASSERT(entry->topic_id == MPS_TOPIC_LOG);
  TEST_ASSERT(strcmp(entry->path, "/log/debug") == 0);

  entry = MPS_TopicCatalog_ResolvePath("log");
  TEST_ASSERT(entry != NULL);
  TEST_ASSERT(entry->topic_id == MPS_TOPIC_LOG);

  entry = MPS_TopicCatalog_ResolvePath("/sensor/unknown");
  TEST_ASSERT(entry != NULL);
  TEST_ASSERT(entry->topic_id == MPS_TOPIC_SENSOR);

  entry = MPS_TopicCatalog_ResolvePath("/not/registered");
  TEST_ASSERT(entry == NULL);

  TEST_ASSERT(MPS_ApiResolveTopic("/sys/ota/chunk", &route) != 0U);
  TEST_ASSERT(route.topic_id == MPS_TOPIC_OTA_CHUNK);
  TEST_ASSERT(route.frame_type == MPS_FRAME_TYPE_OTA_CHUNK);
  TEST_ASSERT(route.tx_class == MPS_API_TX_CLASS_OTA);
  TEST_ASSERT(strcmp(route.canonical_topic, "/sys/ota/chunk") == 0);

  return 0;
}

static int TestLookupByFrameAndRetainPolicy(void)
{
  const MPS_TopicCatalogEntry_t *entry;

  entry = MPS_TopicCatalog_FindByFrame(MPS_TOPIC_OTA_CHUNK,
                                       MPS_FRAME_TYPE_OTA_CHUNK);
  TEST_ASSERT(entry != NULL);
  TEST_ASSERT(entry->tx_class == MPS_API_TX_CLASS_OTA);
  TEST_ASSERT(entry->retain == 0U);

  entry = MPS_TopicCatalog_FindByFrame(MPS_TOPIC_OTA_CHUNK,
                                       MPS_FRAME_TYPE_TOPIC_NORMAL);
  TEST_ASSERT(entry == NULL);

  TEST_ASSERT(MPS_TopicCatalog_IsKnownId(MPS_TOPIC_SENSOR_BATTERY) != 0U);
  TEST_ASSERT(MPS_TopicCatalog_IsKnownId(0xFFFFU) == 0U);
  TEST_ASSERT(MPS_Topic_IsKnown(MPS_TOPIC_BOOT_EVENT) != 0U);
  TEST_ASSERT(MPS_Topic_IsKnown(0xFFFFU) == 0U);

  TEST_ASSERT(MPS_TopicCatalog_ShouldRetain(MPS_TOPIC_SENSOR_TEMPERATURE) != 0U);
  TEST_ASSERT(MPS_TopicCatalog_ShouldRetain(MPS_TOPIC_SENSOR_BATTERY) != 0U);
  TEST_ASSERT(MPS_TopicCatalog_ShouldRetain(MPS_TOPIC_BOOT_EVENT) != 0U);
  TEST_ASSERT(MPS_TopicCatalog_ShouldRetain(MPS_TOPIC_LOG) == 0U);
  TEST_ASSERT(MPS_TopicCatalog_ShouldRetain(MPS_TOPIC_OTA_CHUNK) == 0U);
  TEST_ASSERT(MPS_TopicCatalog_ShouldRetain(MPS_TOPIC_OTA_CTRL) == 0U);

  return 0;
}

static int TestTopicIdsDoNotConflictExceptAllowedAliases(void)
{
  size_t i;
  size_t j;

  for (i = 0U; i < MPS_TopicCatalog_Count(); i++) {
    const MPS_TopicCatalogEntry_t *left = MPS_TopicCatalog_Get(i);
    TEST_ASSERT(left != NULL);

    for (j = i + 1U; j < MPS_TopicCatalog_Count(); j++) {
      const MPS_TopicCatalogEntry_t *right = MPS_TopicCatalog_Get(j);
      TEST_ASSERT(right != NULL);

      if (left->topic_id == right->topic_id) {
        TEST_ASSERT(left->topic_id == MPS_TOPIC_LOG);
        TEST_ASSERT(left->frame_type == right->frame_type);
        TEST_ASSERT(left->tx_class == right->tx_class);
      }
    }
  }

  return 0;
}

int main(void)
{
  TEST_ASSERT(TestCatalogRowsAreFrozen() == 0);
  TEST_ASSERT(TestLookupByPathAndAlias() == 0);
  TEST_ASSERT(TestLookupByFrameAndRetainPolicy() == 0);
  TEST_ASSERT(TestTopicIdsDoNotConflictExceptAllowedAliases() == 0);

  printf("PASS test_mps_topic_catalog\n");
  return 0;
}
