#ifndef __MPS_RX_POLICY_H__
#define __MPS_RX_POLICY_H__

#include <stdint.h>
#include "mps_protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    MPS_RX_POLICY_CLASS_INVALID = 0,
    MPS_RX_POLICY_CLASS_CONTROL,
    MPS_RX_POLICY_CLASS_OTA,
    MPS_RX_POLICY_CLASS_STATE,
    MPS_RX_POLICY_CLASS_LOG,
} MPS_RxPolicyClass_t;

typedef enum {
    MPS_RX_POLICY_ERROR_NONE = 0,
    MPS_RX_POLICY_ERROR_BAD_ARG,
    MPS_RX_POLICY_ERROR_BAD_PAYLOAD_LEN,
    MPS_RX_POLICY_ERROR_BAD_FRAME_TYPE,
    MPS_RX_POLICY_ERROR_BAD_TOPIC,
    MPS_RX_POLICY_ERROR_BAD_TYPE_TOPIC,
} MPS_RxPolicyError_t;

uint8_t MPS_RxPolicy_ClassifyFrame(const MPS_Frame_t *frame,
                                   MPS_RxPolicyClass_t *rx_class,
                                   MPS_RxPolicyError_t *error);
uint8_t MPS_RxPolicy_CanDropQueued(MPS_RxPolicyClass_t incoming_class,
                                   MPS_RxPolicyClass_t queued_class);

#ifdef __cplusplus
}
#endif

#endif /* __MPS_RX_POLICY_H__ */
