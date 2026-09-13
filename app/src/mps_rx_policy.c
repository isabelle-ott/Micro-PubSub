#include "mps_rx_policy.h"
#include "mps_topic_catalog.h"
#include <stddef.h>

static void set_result(MPS_RxPolicyClass_t *rx_class,
                       MPS_RxPolicyError_t *error,
                       MPS_RxPolicyClass_t class_value,
                       MPS_RxPolicyError_t error_value)
{
    if (rx_class != NULL) {
        *rx_class = class_value;
    }
    if (error != NULL) {
        *error = error_value;
    }
}

uint8_t MPS_RxPolicy_ClassifyFrame(const MPS_Frame_t *frame,
                                   MPS_RxPolicyClass_t *rx_class,
                                   MPS_RxPolicyError_t *error)
{
    if (frame == NULL) {
        set_result(rx_class,
                   error,
                   MPS_RX_POLICY_CLASS_INVALID,
                   MPS_RX_POLICY_ERROR_BAD_ARG);
        return 0U;
    }

    if (MPS_Frame_IsPayloadLenValid(frame->payload_len) == 0U) {
        set_result(rx_class,
                   error,
                   MPS_RX_POLICY_CLASS_INVALID,
                   MPS_RX_POLICY_ERROR_BAD_PAYLOAD_LEN);
        return 0U;
    }

    if ((frame->frame_type == MPS_FRAME_TYPE_FRAGMENT) ||
        (MPS_Frame_IsFrameTypeValid(frame->frame_type) == 0U)) {
        set_result(rx_class,
                   error,
                   MPS_RX_POLICY_CLASS_INVALID,
                   MPS_RX_POLICY_ERROR_BAD_FRAME_TYPE);
        return 0U;
    }

    if (MPS_TopicCatalog_IsKnownId(frame->topic_id) == 0U) {
        set_result(rx_class,
                   error,
                   MPS_RX_POLICY_CLASS_INVALID,
                   MPS_RX_POLICY_ERROR_BAD_TOPIC);
        return 0U;
    }

    switch (frame->frame_type) {
    case MPS_FRAME_TYPE_TOPIC_NORMAL:
        {
            const MPS_TopicCatalogEntry_t *entry;

            entry = MPS_TopicCatalog_FindByFrame(frame->topic_id,
                                                 frame->frame_type);
            if (entry == NULL) {
                break;
            }

            switch (entry->tx_class) {
            case MPS_API_TX_CLASS_CONTROL:
                set_result(rx_class,
                           error,
                           MPS_RX_POLICY_CLASS_CONTROL,
                           MPS_RX_POLICY_ERROR_NONE);
                return 1U;
            case MPS_API_TX_CLASS_STATE:
                set_result(rx_class,
                           error,
                           MPS_RX_POLICY_CLASS_STATE,
                           MPS_RX_POLICY_ERROR_NONE);
                return 1U;
            case MPS_API_TX_CLASS_LOG:
                set_result(rx_class,
                           error,
                           MPS_RX_POLICY_CLASS_LOG,
                           MPS_RX_POLICY_ERROR_NONE);
                return 1U;
            default:
                break;
            }
        }
        break;
    case MPS_FRAME_TYPE_OTA_CTRL:
    case MPS_FRAME_TYPE_OTA_CHUNK:
    case MPS_FRAME_TYPE_SYS_ACK:
        {
            const MPS_TopicCatalogEntry_t *entry;

            entry = MPS_TopicCatalog_FindByFrame(frame->topic_id,
                                                 frame->frame_type);
            if (entry == NULL) {
                break;
            }

            if (entry->tx_class == MPS_API_TX_CLASS_CONTROL) {
                set_result(rx_class,
                           error,
                           MPS_RX_POLICY_CLASS_CONTROL,
                           MPS_RX_POLICY_ERROR_NONE);
                return 1U;
            }
            if (entry->tx_class == MPS_API_TX_CLASS_OTA) {
                set_result(rx_class,
                           error,
                           MPS_RX_POLICY_CLASS_OTA,
                           MPS_RX_POLICY_ERROR_NONE);
                return 1U;
            }
            if (entry->tx_class == MPS_API_TX_CLASS_STATE) {
                set_result(rx_class,
                           error,
                           MPS_RX_POLICY_CLASS_STATE,
                           MPS_RX_POLICY_ERROR_NONE);
                return 1U;
            }
        }
        break;
    default:
        break;
    }

    set_result(rx_class,
               error,
               MPS_RX_POLICY_CLASS_INVALID,
               MPS_RX_POLICY_ERROR_BAD_TYPE_TOPIC);
    return 0U;
}

uint8_t MPS_RxPolicy_CanDropQueued(MPS_RxPolicyClass_t incoming_class,
                                   MPS_RxPolicyClass_t queued_class)
{
    if ((incoming_class == MPS_RX_POLICY_CLASS_CONTROL) ||
        (incoming_class == MPS_RX_POLICY_CLASS_OTA)) {
        return ((queued_class == MPS_RX_POLICY_CLASS_LOG) ||
                (queued_class == MPS_RX_POLICY_CLASS_STATE))
                   ? 1U
                   : 0U;
    }

    if (incoming_class == MPS_RX_POLICY_CLASS_STATE) {
        return (queued_class == MPS_RX_POLICY_CLASS_LOG) ? 1U : 0U;
    }

    return 0U;
}
