#ifndef __MPS_TOPICS_H__
#define __MPS_TOPICS_H__

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    MPS_TOPIC_SENSOR     = 1U,
    MPS_TOPIC_CONTROL    = 2U,
    MPS_TOPIC_LOG        = 3U,
    MPS_TOPIC_OTA_CTRL   = 4U,
    MPS_TOPIC_OTA_CHUNK  = 5U,
    MPS_TOPIC_OTA_STATUS = 6U,
    MPS_TOPIC_SENSOR_TEMPERATURE = 7U,
    MPS_TOPIC_SENSOR_BATTERY     = 8U,
    MPS_TOPIC_BOOT_EVENT         = 9U,
} MPS_TopicId_t;

uint8_t MPS_Topic_IsKnown(uint16_t topic_id);
const char *MPS_Topic_Name(uint16_t topic_id);

#ifdef __cplusplus
}
#endif

#endif /* __MPS_TOPICS_H__ */
