#ifndef MPS_OTA_TOPIC_ADAPTER_H
#define MPS_OTA_TOPIC_ADAPTER_H

#include "mps_protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  MPS_OTA_TOPIC_ADAPTER_OK = 0,
  MPS_OTA_TOPIC_ADAPTER_ERR_BAD_ARG = -1,
  MPS_OTA_TOPIC_ADAPTER_ERR_NOT_OTA = -2,
  MPS_OTA_TOPIC_ADAPTER_ERR_RECEIVER = -3,
  MPS_OTA_TOPIC_ADAPTER_ERR_PUBLISH = -4
} MPS_OtaTopicAdapterResult_t;

void MPS_OtaTopicAdapter_Init(void);
MPS_OtaTopicAdapterResult_t MPS_OtaTopicAdapter_HandleFrame(
    const MPS_Frame_t *frame);

#ifdef __cplusplus
}
#endif

#endif /* MPS_OTA_TOPIC_ADAPTER_H */
