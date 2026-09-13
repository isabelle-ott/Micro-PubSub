#include "mps_retained.h"
#include "mps_topic_catalog.h"
#include <stddef.h>
#include <string.h>

#if defined(__GNUC__) || defined(__clang__)
#define MPS_RETAINED_STORAGE __attribute__((section(".ccmram"), aligned(4)))
#else
#define MPS_RETAINED_STORAGE
#endif

#define MPS_RETAINED_SLOT_COUNT (3U)

typedef struct {
    uint8_t valid;
    uint8_t frame_type;
    uint16_t topic_id;
    uint16_t payload_len;
    uint8_t payload[MPS_RETAINED_PAYLOAD_SIZE];
} MPS_RetainedSlot_t;

static MPS_RetainedSlot_t s_retained_slots[MPS_RETAINED_SLOT_COUNT]
    MPS_RETAINED_STORAGE;

static MPS_RetainedSlot_t *retained_find_slot(uint16_t topic_id)
{
    uint32_t i;

    for (i = 0U; i < MPS_RETAINED_SLOT_COUNT; i++) {
        if (s_retained_slots[i].topic_id == topic_id) {
            return &s_retained_slots[i];
        }
    }

    return NULL;
}

void MPS_Retained_Init(void)
{
    size_t catalog_index;
    uint32_t retained_index = 0U;

    memset(s_retained_slots, 0, sizeof(s_retained_slots));
    for (catalog_index = 0U;
         (catalog_index < MPS_TopicCatalog_Count()) &&
         (retained_index < MPS_RETAINED_SLOT_COUNT);
         catalog_index++) {
        const MPS_TopicCatalogEntry_t *entry =
            MPS_TopicCatalog_Get(catalog_index);

        if ((entry != NULL) && (entry->retain != 0U)) {
            s_retained_slots[retained_index].valid = 0U;
            s_retained_slots[retained_index].frame_type = 0U;
            s_retained_slots[retained_index].topic_id = entry->topic_id;
            s_retained_slots[retained_index].payload_len = 0U;
            retained_index++;
        }
    }
}

uint8_t MPS_Retained_IsTopic(uint16_t topic_id)
{
    return (retained_find_slot(topic_id) != NULL) ? 1U : 0U;
}

uint8_t MPS_Retained_UpdateFromFrame(const MPS_Frame_t *frame)
{
    MPS_RetainedSlot_t *slot;

    if ((frame == NULL) ||
        (frame->frame_type != MPS_FRAME_TYPE_TOPIC_NORMAL) ||
        (MPS_TopicCatalog_ShouldRetain(frame->topic_id) == 0U) ||
        (MPS_Frame_IsPayloadLenValid(frame->payload_len) == 0U) ||
        (frame->payload_len > MPS_RETAINED_PAYLOAD_SIZE)) {
        return 0U;
    }

    slot = retained_find_slot(frame->topic_id);
    if (slot == NULL) {
        return 0U;
    }

    if (frame->payload_len > 0U) {
        memcpy(slot->payload, frame->payload, frame->payload_len);
    }
    slot->frame_type = frame->frame_type;
    slot->payload_len = frame->payload_len;
    slot->valid = 1U;
    return 1U;
}

uint8_t MPS_Retained_DeliverToSubscriber(uint16_t topic_id,
                                         const char *topic,
                                         MPS_SubscribeCallback_t callback,
                                         void *user)
{
    MPS_RetainedSlot_t *slot = retained_find_slot(topic_id);

    if ((slot == NULL) || (slot->valid == 0U) || (callback == NULL)) {
        return 0U;
    }

    callback(topic, slot->payload, slot->payload_len, user);
    return 1U;
}
