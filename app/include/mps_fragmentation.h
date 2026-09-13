#ifndef __MPS_FRAGMENTATION_H__
#define __MPS_FRAGMENTATION_H__

#include "mps_protocol.h"
#include "mps_transport.h"

#define MPS_FRAG_HEADER_SIZE            (8U)
#define MPS_FRAG_MAX_PAYLOAD            (MPS_FRAME_PAYLOAD_SIZE - MPS_FRAG_HEADER_SIZE)
#define MPS_FRAG_MAX_MESSAGE_SIZE       (4096U)
#define MPS_FRAG_MAX_FRAGMENTS          (32U)
#define MPS_FRAG_REASSEMBLY_TIMEOUT_MS  (5000U)

typedef struct __attribute__((packed, aligned(4))) {
    uint16_t message_id;            //消息的主题
    uint8_t  orig_frame_type;       //原始帧类型
    uint8_t  frag_index;            //碎片索引
    uint8_t  total_frags;           //总碎片数
    uint8_t  reserved;              //保留字段
    uint16_t total_len;             //总长度
} MPS_FragHeader_t;

MPS_TransportResult_t MPS_Frag_Send(uint8_t  frame_type,
                                    uint16_t topic_id,
                                    const uint8_t *data,
                                    uint16_t len,
                                    uint32_t timeout_ms);

uint8_t         MPS_Frag_Feed(const MPS_Frame_t *fragment,
                               uint32_t current_tick_ms);
uint8_t         MPS_Frag_GetFrameType(void);
uint16_t        MPS_Frag_GetTopicId(void);
const uint8_t  *MPS_Frag_GetData(void);
uint16_t        MPS_Frag_GetDataLen(void);
uint32_t        MPS_Frag_GetBufferBytes(void);
void            MPS_Frag_Reset(void);
void            MPS_Frag_Prune(uint32_t current_tick_ms);

#endif
