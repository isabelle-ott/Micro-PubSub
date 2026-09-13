#ifndef __MPS_ROUTER_TASK_H__
#define __MPS_ROUTER_TASK_H__

#include <stdint.h>
#include "mps_protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

void MPS_RouterTask_Create(void);
uint8_t MPS_RouterTask_PostFrame(const MPS_Frame_t *frame);
uint32_t MPS_RouterTask_GetDroppedFrames(void);

typedef struct {
    uint32_t dropped_frames;
    uint32_t bad_arg_frames;
    uint32_t bad_payload_len_frames;
    uint32_t bad_frame_type_frames;
    uint32_t bad_topic_frames;
    uint32_t bad_type_topic_frames;
    uint32_t queue_full_drops;
    uint32_t qos_log_drops;
    uint32_t qos_state_drops;
} MPS_RouterTaskStats_t;

const MPS_RouterTaskStats_t *MPS_RouterTask_GetStats(void);

#ifdef __cplusplus
}
#endif

#endif /* __MPS_ROUTER_TASK_H__ */
