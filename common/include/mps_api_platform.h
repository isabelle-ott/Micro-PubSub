#ifndef __MPS_API_PLATFORM_H__
#define __MPS_API_PLATFORM_H__

#include "mps_api.h"
#include "mps_protocol.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  MPS_API_TX_CLASS_CONTROL = 0,
  MPS_API_TX_CLASS_OTA,
  MPS_API_TX_CLASS_STATE,
  MPS_API_TX_CLASS_LOG
} MPS_ApiTxClass_t;

typedef struct {
  const char *canonical_topic;
  uint16_t topic_id;
  MPS_ApiTxClass_t tx_class;
  uint8_t frame_type;
} MPS_ApiTopicRoute_t;

uint8_t MPS_ApiResolveTopic(const char *topic, MPS_ApiTopicRoute_t *route);

void MPS_ApiPlatform_Init(void);
int MPS_ApiPlatformPublish(const MPS_ApiTopicRoute_t *route,
                           const void *data,
                           size_t len);
int MPS_ApiPlatformSubscribe(const MPS_ApiTopicRoute_t *route,
                             MPS_SubscribeCallback_t callback,
                             void *user);

#ifdef __cplusplus
}
#endif

#endif /* __MPS_API_PLATFORM_H__ */
