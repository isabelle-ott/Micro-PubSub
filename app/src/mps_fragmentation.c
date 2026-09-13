#include "mps_fragmentation.h"
#include "mps_transport_task.h"
#include <string.h>
#include <stddef.h>

static uint8_t  s_frag_buf[MPS_FRAG_MAX_MESSAGE_SIZE];
static uint16_t s_frag_total_len;
static uint8_t  s_frag_total_frags;
static uint16_t s_frag_msg_id;
static uint32_t s_frag_bitmask;
static uint32_t s_frag_start_tick;
static uint8_t  s_frag_active;      //1:正在封装，0：现在空闲
static uint8_t  s_frag_orig_frame_type;
static uint16_t s_frag_orig_topic_id;

MPS_TransportResult_t MPS_Frag_Send(uint8_t  frame_type,
                                    uint16_t topic_id,
                                    const uint8_t *data,
                                    uint16_t len,
                                    uint32_t timeout_ms)
{
    MPS_TxClass_t tx_class;

    (void)timeout_ms;
    if (data == NULL && len > 0U) {
        return MPS_TRANSPORT_BAD_ARG;
    }
    if (len > MPS_FRAG_MAX_MESSAGE_SIZE) {
        return MPS_TRANSPORT_BAD_ARG;
    }

    switch (frame_type) {
    case MPS_FRAME_TYPE_OTA_CTRL:
    case MPS_FRAME_TYPE_SYS_ACK:
        tx_class = MPS_TX_CLASS_CONTROL;
        break;
    case MPS_FRAME_TYPE_OTA_CHUNK:
        tx_class = MPS_TX_CLASS_OTA;
        break;
    default:
        tx_class = MPS_TX_CLASS_STATE;
        break;
    }

    return (MCU_PublishClass(tx_class, frame_type, topic_id, data, len) == 0)
               ? MPS_TRANSPORT_OK
               : MPS_TRANSPORT_BUSY;
}

uint8_t MPS_Frag_Feed(const MPS_Frame_t *fragment, uint32_t current_tick_ms)
{
    const MPS_FragHeader_t *fh;
    uint16_t data_len;
    uint16_t offset;
    uint32_t expected_mask;

    if (fragment == NULL) {
        return 0U;
    }
    if (fragment->frame_type != MPS_FRAME_TYPE_FRAGMENT) {
        return 0U;
    }
    if (fragment->payload_len < MPS_FRAG_HEADER_SIZE) {
        return 0U;
    }
    if (fragment->payload_len > MPS_FRAME_PAYLOAD_SIZE) {
        return 0U;
    }

    fh = (const MPS_FragHeader_t *)fragment->payload;  //这里换一种方式去读取同一块内存

    if (fh->frag_index >= fh->total_frags) {
        return 0U;
    }
    //由于使用的是32位bitmap所以不能够大于32
    if (fh->total_frags == 0U || fh->total_frags > MPS_FRAG_MAX_FRAGMENTS) {
        return 0U;
    }
    if (fh->total_len > MPS_FRAG_MAX_MESSAGE_SIZE) {
        return 0U;
    }

    data_len = fragment->payload_len - MPS_FRAG_HEADER_SIZE;
    offset   = (uint16_t)(fh->frag_index * MPS_FRAG_MAX_PAYLOAD);

    if (offset + data_len > fh->total_len) {
        return 0U;
    }

    if (s_frag_active != 0U && fh->message_id != s_frag_msg_id) {
        MPS_Frag_Reset();
    }

    if (s_frag_active == 0U) {
        s_frag_msg_id          = fh->message_id;
        s_frag_total_frags     = fh->total_frags;
        s_frag_total_len       = fh->total_len;
        s_frag_orig_frame_type = fh->orig_frame_type;
        s_frag_orig_topic_id   = fragment->topic_id;
        s_frag_bitmask         = 0U;
        s_frag_active          = 1U;
        s_frag_start_tick      = current_tick_ms;
    }

    if ((s_frag_bitmask & ((uint32_t)1U << fh->frag_index)) != 0U) {
        return 0U;
    }

    memcpy(&s_frag_buf[offset],
           fragment->payload + MPS_FRAG_HEADER_SIZE,
           data_len);
    s_frag_bitmask |= ((uint32_t)1U << fh->frag_index);

    if (fh->total_frags >= 32U) {
        expected_mask = 0xFFFFFFFFU;
    } else {
        expected_mask = ((uint32_t)1U << fh->total_frags) - 1U;
    }

    if ((s_frag_bitmask & expected_mask) == expected_mask) {
        return 1U;
    }

    return 0U;
}

uint8_t MPS_Frag_GetFrameType(void)
{
    return s_frag_orig_frame_type;
}

uint16_t MPS_Frag_GetTopicId(void)
{
    return s_frag_orig_topic_id;
}

const uint8_t *MPS_Frag_GetData(void)
{
    return s_frag_buf;
}

uint16_t MPS_Frag_GetDataLen(void)
{
    return s_frag_total_len;
}

uint32_t MPS_Frag_GetBufferBytes(void)
{
    return (uint32_t)sizeof(s_frag_buf);
}

void MPS_Frag_Reset(void)
{
    s_frag_active      = 0U;
    s_frag_bitmask     = 0U;
    s_frag_total_len   = 0U;
    s_frag_total_frags = 0U;
    s_frag_msg_id      = 0U;
}

void MPS_Frag_Prune(uint32_t current_tick_ms)
{
    if (s_frag_active != 0U) {
        if ((current_tick_ms - s_frag_start_tick) > MPS_FRAG_REASSEMBLY_TIMEOUT_MS) {
            MPS_Frag_Reset();
        }
    }
}
