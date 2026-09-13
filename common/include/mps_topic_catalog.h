#ifndef __MPS_TOPIC_CATALOG_H__
#define __MPS_TOPIC_CATALOG_H__

#include "mps_api_platform.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  MPS_TOPIC_DIRECTION_MCU_TO_SOC = 0,
  MPS_TOPIC_DIRECTION_SOC_TO_MCU,
  MPS_TOPIC_DIRECTION_BIDIRECTIONAL
} MPS_TopicDirection_t;

typedef struct {
  const char *path;
  const char *name;
  uint16_t topic_id;
  uint8_t frame_type;
  MPS_ApiTxClass_t tx_class;
  uint8_t retain;
  MPS_TopicDirection_t direction;
  uint16_t max_payload_len;
} MPS_TopicCatalogEntry_t;

size_t MPS_TopicCatalog_Count(void);
const MPS_TopicCatalogEntry_t *MPS_TopicCatalog_Get(size_t index);
const MPS_TopicCatalogEntry_t *MPS_TopicCatalog_FindByPath(const char *path);
const MPS_TopicCatalogEntry_t *MPS_TopicCatalog_ResolvePath(const char *path);
const MPS_TopicCatalogEntry_t *MPS_TopicCatalog_FindById(uint16_t topic_id);
const MPS_TopicCatalogEntry_t *MPS_TopicCatalog_FindByFrame(uint16_t topic_id,
                                                           uint8_t frame_type);
uint8_t MPS_TopicCatalog_IsKnownId(uint16_t topic_id);
uint8_t MPS_TopicCatalog_ShouldRetain(uint16_t topic_id);
const char *MPS_TopicCatalog_Name(uint16_t topic_id);

#ifdef __cplusplus
}
#endif

#endif /* __MPS_TOPIC_CATALOG_H__ */
