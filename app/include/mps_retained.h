#ifndef __MPS_RETAINED_H__
#define __MPS_RETAINED_H__

#include <stdint.h>
#include "mps_api.h"
#include "mps_protocol.h"

#ifndef MPS_RETAINED_PAYLOAD_SIZE
#define MPS_RETAINED_PAYLOAD_SIZE (64U)
#endif

#ifdef __cplusplus
extern "C" {
#endif

void MPS_Retained_Init(void);
uint8_t MPS_Retained_IsTopic(uint16_t topic_id);
uint8_t MPS_Retained_UpdateFromFrame(const MPS_Frame_t *frame);
uint8_t MPS_Retained_DeliverToSubscriber(uint16_t topic_id,
                                         const char *topic,
                                         MPS_SubscribeCallback_t callback,
                                         void *user);

#ifdef __cplusplus
}
#endif

#endif /* __MPS_RETAINED_H__ */
