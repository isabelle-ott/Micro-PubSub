#include "mps_transport_task.h"
#include "mps_transport.h"
#include "mps_protocol.h"
#include "mps_fragmentation.h"
#include "mps_tx_queue.h"
#include "usart_log.h"
#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"
#include <string.h>
#include "mps_router_task.h"

#define TRANSPORT_TASK_STACK_WORDS  (1024U)
#define TRANSPORT_TASK_PRIORITY     (3U)
#define TX_QUEUE_CONTROL_DEPTH      (2U)
#define TX_QUEUE_OTA_DEPTH          (1U)
#define TX_QUEUE_STATE_DEPTH        (2U)
#define TX_QUEUE_LOG_DEPTH          (2U)
#define TX_SLOT_COUNT               (TX_QUEUE_CONTROL_DEPTH + TX_QUEUE_OTA_DEPTH + \
                                     TX_QUEUE_STATE_DEPTH + TX_QUEUE_LOG_DEPTH)
#define TX_QUEUE_CONTROL_WAIT_MS    (10U)
#define TX_QUEUE_OTA_WAIT_MS        (50U)
#ifndef MPS_FREERTOS_USE_MIDDLEWARE_TX_QUEUE
#define MPS_FREERTOS_USE_MIDDLEWARE_TX_QUEUE (1U)
#endif
#if (MPS_FREERTOS_USE_MIDDLEWARE_TX_QUEUE != 0U)
#define MPS_TRANSPORT_TASK_USE_LEGACY_TX_QUEUE (0U)
#else
#define MPS_TRANSPORT_TASK_USE_LEGACY_TX_QUEUE (1U)
#endif
#ifndef MPS_TRANSPORT_TASK_USE_COMPACT_TX_POOL
#define MPS_TRANSPORT_TASK_USE_COMPACT_TX_POOL (0U)
#endif
#define TX_SMALL_PAYLOAD_SIZE       (MPS_FRAME_PAYLOAD_SIZE)
#define TX_SMALL_PAYLOAD_BLOCKS     (TX_QUEUE_CONTROL_DEPTH + TX_QUEUE_STATE_DEPTH + \
                                     TX_QUEUE_LOG_DEPTH)
#define TX_LARGE_PAYLOAD_BLOCKS     (2U)
#define TX_PAYLOAD_NONE             (0U)
#define TX_PAYLOAD_SMALL            (1U)
#define TX_PAYLOAD_LARGE            (2U)
#define TRANSPORT_INIT_RETRY_MS     (100U)
#ifndef MPS_TRANSPORT_TASK_TEST_PUBLISH_DEFAULT_ENABLED
#define MPS_TRANSPORT_TASK_TEST_PUBLISH_DEFAULT_ENABLED (0U)
#endif
#define TEST_PUBLISH_TOPIC_ID       (1U)
#define TEST_PUBLISH_PERIOD_MS      (1000U)
#define TEST_PAYLOAD_PREFIX         "mps-reliable-link "
#define TEST_PAYLOAD_PREFIX_LEN     ((uint16_t)(sizeof(TEST_PAYLOAD_PREFIX) - 1U))
#define TEST_PAYLOAD_SEQUENCE_LEN   (4U)
#define TEST_PAYLOAD_LEN            (TEST_PAYLOAD_PREFIX_LEN + TEST_PAYLOAD_SEQUENCE_LEN)

static TaskHandle_t  g_transportTaskHandle = NULL;
static StackType_t   g_transportTaskStack[TRANSPORT_TASK_STACK_WORDS];
static StaticTask_t  g_transportTaskBuffer;
static volatile uint8_t s_transport_ready;
static volatile MPS_TransportResult_t s_last_init_result = MPS_TRANSPORT_BUSY;
static volatile uint8_t s_test_publish_enabled =
    MPS_TRANSPORT_TASK_TEST_PUBLISH_DEFAULT_ENABLED;

typedef struct {
    uint8_t tx_class;
    uint8_t frame_type;
#if (MPS_TRANSPORT_TASK_USE_LEGACY_TX_QUEUE != 0U)
    uint8_t payload_kind;
    uint8_t payload_index;
#endif
    uint16_t topic_id;
    uint16_t len;
#if (MPS_TRANSPORT_TASK_USE_LEGACY_TX_QUEUE != 0U)
    uint16_t payload_capacity;
#endif
    uint8_t *data;
#if (MPS_FREERTOS_USE_MIDDLEWARE_TX_QUEUE != 0U)
    MPS_TxQueueItem_t queue_item;
#endif
#if ((MPS_TRANSPORT_TASK_USE_LEGACY_TX_QUEUE != 0U) && \
     (MPS_TRANSPORT_TASK_USE_COMPACT_TX_POOL == 0U))
    uint8_t data_storage[MPS_TRANSPORT_TASK_MAX_MSG_SIZE];
#endif
} MPS_TxItem_t;

#if (MPS_TRANSPORT_TASK_USE_LEGACY_TX_QUEUE != 0U)
static StaticQueue_t s_control_queue_buf;
static StaticQueue_t s_ota_queue_buf;
static StaticQueue_t s_state_queue_buf;
static StaticQueue_t s_log_queue_buf;
static uint8_t s_control_queue_storage[TX_QUEUE_CONTROL_DEPTH * sizeof(uint8_t)]
    __attribute__((aligned(4)));
static uint8_t s_ota_queue_storage[TX_QUEUE_OTA_DEPTH * sizeof(uint8_t)]
    __attribute__((aligned(4)));
static uint8_t s_state_queue_storage[TX_QUEUE_STATE_DEPTH * sizeof(uint8_t)]
    __attribute__((aligned(4)));
static uint8_t s_log_queue_storage[TX_QUEUE_LOG_DEPTH * sizeof(uint8_t)]
    __attribute__((aligned(4)));
static QueueHandle_t s_control_queue = NULL;
static QueueHandle_t s_ota_queue = NULL;
static QueueHandle_t s_state_queue = NULL;
static QueueHandle_t s_log_queue = NULL;

static MPS_TxItem_t s_tx_slots[TX_SLOT_COUNT];
static uint8_t s_tx_slot_used[TX_SLOT_COUNT];
#if (MPS_TRANSPORT_TASK_USE_COMPACT_TX_POOL != 0U)
static uint8_t s_tx_small_payload[TX_SMALL_PAYLOAD_BLOCKS][TX_SMALL_PAYLOAD_SIZE]
    __attribute__((aligned(4)));
static uint8_t s_tx_large_payload[TX_LARGE_PAYLOAD_BLOCKS]
                                 [MPS_TRANSPORT_TASK_MAX_MSG_SIZE]
    __attribute__((aligned(4)));
static uint8_t s_tx_small_payload_used[TX_SMALL_PAYLOAD_BLOCKS];
static uint8_t s_tx_large_payload_used[TX_LARGE_PAYLOAD_BLOCKS];
static uint8_t s_tx_small_payload_used_count;
static uint8_t s_tx_large_payload_used_count;
static uint8_t s_tx_small_payload_high_water;
static uint8_t s_tx_large_payload_high_water;
#endif
#endif
static MPS_TransportTaskStats_t s_task_stats;
static MPS_TxItem_t s_active_tx;
static uint8_t  s_active_tx_valid;
static uint8_t  s_tx_waiting_ack;
static uint8_t  s_tx_frag_index;
static uint8_t  s_tx_total_frags;
static uint16_t s_tx_msg_id;
static uint16_t s_next_msg_id;
static uint32_t s_next_test_sequence;
static TickType_t s_next_test_publish_tick;

static void transport_task_entry(void *argument);
static void transport_task_wait_until_ready(void);
static void transport_task_process_rx(void);
static void transport_task_process_tx(void);
#if (MPS_TRANSPORT_TASK_USE_LEGACY_TX_QUEUE != 0U)
static void transport_task_create_tx_queues(void);
static QueueHandle_t transport_task_get_queue(MPS_TxClass_t tx_class);
static TickType_t transport_task_get_queue_wait(MPS_TxClass_t tx_class);
static uint8_t transport_task_prepare_slot(MPS_TxClass_t tx_class,
                                           size_t data_len);
static uint8_t transport_task_alloc_slot_with_payload(MPS_TxClass_t tx_class,
                                                      size_t data_len);
static uint8_t transport_task_alloc_payload(MPS_TxClass_t tx_class,
                                            size_t data_len,
                                            MPS_TxItem_t *item);
#if (MPS_TRANSPORT_TASK_USE_COMPACT_TX_POOL != 0U)
static uint8_t transport_task_alloc_small_payload(MPS_TxItem_t *item);
static uint8_t transport_task_alloc_large_payload(MPS_TxItem_t *item);
#endif
static uint8_t transport_task_take_free_slot(void);
static uint8_t transport_task_evict_oldest_queued(MPS_TxClass_t tx_class,
                                                  MPS_TxClass_t incoming_class);
static void transport_task_mark_slot_free(uint8_t slot);
static void transport_task_release_slot(uint8_t slot);
static void transport_task_release_slot_descriptor(uint8_t slot);
static void transport_task_count_overwrite(MPS_TxClass_t incoming_class,
                                           MPS_TxClass_t dropped_class);
static uint8_t transport_task_enqueue(uint8_t slot, MPS_TxClass_t tx_class);
#endif
static void transport_task_release_payload(MPS_TxItem_t *item);
static void transport_task_release_active_tx(void);
static void transport_task_count_publish_failure(MPS_TxClass_t tx_class);
static uint8_t transport_task_load_next_tx(void);
#if (MPS_FREERTOS_USE_MIDDLEWARE_TX_QUEUE != 0U)
static uint8_t transport_task_load_middleware_tx(void);
#endif
static uint8_t transport_task_get_total_frags(uint16_t len);
static void transport_task_build_fragment(MPS_Frame_t *frame);
static uint8_t transport_task_has_queued_tx(void);
static void transport_task_maybe_publish_test_frame(void);
static void transport_task_put_be32(uint8_t *destination, uint32_t value);

/* =========================================================================
 * Public API
 * ========================================================================= */

TaskHandle_t MPS_TransportTask_GetHandle(void)
{
    return g_transportTaskHandle;
}

uint8_t MPS_TransportTask_IsReady(void)
{
    return s_transport_ready;
}

MPS_TransportResult_t MPS_TransportTask_GetLastInitResult(void)
{
    return s_last_init_result;
}

const MPS_TransportTaskStats_t *MPS_TransportTask_GetStats(void)
{
    return &s_task_stats;
}

void MPS_TransportTask_GetRamStats(MPS_TransportTaskRamStats_t *stats)
{
    MPS_TransportMemoryStats_t transport_stats;
#if (MPS_TRANSPORT_TASK_USE_COMPACT_TX_POOL != 0U)
    uint8_t small_used;
    uint8_t large_used;
    uint8_t small_high_water;
    uint8_t large_high_water;
#endif

    if (stats == NULL) {
        return;
    }

    memset(stats, 0, sizeof(*stats));
    MPS_Transport_GetMemoryStats(&transport_stats);

#if (MPS_TRANSPORT_TASK_USE_COMPACT_TX_POOL != 0U)
    taskENTER_CRITICAL();
    small_used = s_tx_small_payload_used_count;
    large_used = s_tx_large_payload_used_count;
    small_high_water = s_tx_small_payload_high_water;
    large_high_water = s_tx_large_payload_high_water;
    taskEXIT_CRITICAL();
#endif

    stats->tx_descriptor_bytes = (uint32_t)sizeof(s_active_tx);
#if (MPS_TRANSPORT_TASK_USE_COMPACT_TX_POOL != 0U)
    stats->tx_payload_pool_bytes =
        (uint32_t)(sizeof(s_tx_small_payload) + sizeof(s_tx_large_payload));
#else
    stats->tx_payload_pool_bytes = 0U;
#endif
#if (MPS_TRANSPORT_TASK_USE_LEGACY_TX_QUEUE != 0U)
    stats->tx_queue_storage_bytes =
        (uint32_t)(sizeof(s_control_queue_storage) +
                   sizeof(s_ota_queue_storage) +
                   sizeof(s_state_queue_storage) +
                   sizeof(s_log_queue_storage));
#else
    stats->tx_queue_storage_bytes = 0U;
#endif
    stats->tx_task_stack_bytes = (uint32_t)sizeof(g_transportTaskStack);
    stats->tx_small_block_size = TX_SMALL_PAYLOAD_SIZE;
#if (MPS_TRANSPORT_TASK_USE_COMPACT_TX_POOL != 0U)
    stats->tx_small_block_count = TX_SMALL_PAYLOAD_BLOCKS;
    stats->tx_small_blocks_used = small_used;
    stats->tx_small_blocks_high_water = small_high_water;
    stats->tx_large_block_size = MPS_TRANSPORT_TASK_MAX_MSG_SIZE;
    stats->tx_large_block_count = TX_LARGE_PAYLOAD_BLOCKS;
    stats->tx_large_blocks_used = large_used;
    stats->tx_large_blocks_high_water = large_high_water;
#else
    stats->tx_small_block_count = 0U;
    stats->tx_small_blocks_used = 0U;
    stats->tx_small_blocks_high_water = 0U;
    stats->tx_large_block_size = MPS_TRANSPORT_TASK_MAX_MSG_SIZE;
    stats->tx_large_block_count = 0U;
    stats->tx_large_blocks_used = 0U;
    stats->tx_large_blocks_high_water = 0U;
#endif
    stats->rx_queue_storage_bytes = transport_stats.rx_queue_storage_bytes;
    stats->rx_queue_item_bytes = transport_stats.rx_queue_item_bytes;
    stats->rx_queue_depth = transport_stats.rx_queue_depth;
    stats->rx_frame_bytes = transport_stats.rx_frame_bytes;
    stats->dma_total_bytes = transport_stats.dma_total_bytes;
    stats->dma_header_buffer_bytes = transport_stats.dma_header_buffer_bytes;
    stats->dma_payload_buffer_bytes = transport_stats.dma_payload_buffer_bytes;
    stats->dma_pending_buffer_bytes = transport_stats.dma_pending_buffer_bytes;
    stats->fragment_buffer_bytes = MPS_Frag_GetBufferBytes();
    stats->free_heap_bytes = (uint32_t)xPortGetFreeHeapSize();
    stats->minimum_ever_free_heap_bytes =
        (uint32_t)xPortGetMinimumEverFreeHeapSize();
    if (g_transportTaskHandle != NULL) {
        stats->transport_task_stack_high_water_bytes =
            (uint32_t)(uxTaskGetStackHighWaterMark(g_transportTaskHandle) *
                       sizeof(StackType_t));
    }
}

void MPS_TransportTask_SetTestPublishEnabled(uint8_t enabled)
{
    s_test_publish_enabled = (enabled != 0U) ? 1U : 0U;
    s_next_test_publish_tick = xTaskGetTickCount();
    if (g_transportTaskHandle != NULL) {
        xTaskNotifyGive(g_transportTaskHandle);
    }
}

void MPS_TransportTask_ToggleTestPublish(void)
{
    MPS_TransportTask_SetTestPublishEnabled(
        (s_test_publish_enabled == 0U) ? 1U : 0U);
}

uint8_t MPS_TransportTask_IsTestPublishEnabled(void)
{
    return s_test_publish_enabled;
}

void transport_task_create(void)
{
    if (g_transportTaskHandle != NULL) {
        return;
    }

#if (MPS_TRANSPORT_TASK_USE_LEGACY_TX_QUEUE != 0U)
    transport_task_create_tx_queues();
#endif

    g_transportTaskHandle = xTaskCreateStatic(transport_task_entry,
                                              "transport_task",
                                              TRANSPORT_TASK_STACK_WORDS,
                                              NULL,
                                              TRANSPORT_TASK_PRIORITY,
                                              g_transportTaskStack,
                                              &g_transportTaskBuffer);
    configASSERT(g_transportTaskHandle != NULL);
}

int MCU_Publish(uint16_t topic_id, const void *data, size_t data_len)
{
    return MCU_PublishState(topic_id, data, data_len);
}

int MCU_PublishClass(MPS_TxClass_t tx_class,
                     uint8_t frame_type,
                     uint16_t topic_id,
                     const void *data,
                     size_t data_len)
{
#if (MPS_TRANSPORT_TASK_USE_LEGACY_TX_QUEUE == 0U)
    MPS_ApiTopicRoute_t route;
    MPS_TxQueueStatus_t status;

    if (((data == NULL) && (data_len > 0U)) ||
        (tx_class > MPS_TX_CLASS_LOG) ||
        (data_len > MPS_BLOCK_SIZE) ||
        (data_len > UINT16_MAX)) {
        return -1;
    }

    memset(&route, 0, sizeof(route));
    route.topic_id = topic_id;
    route.frame_type = frame_type;
    route.tx_class = (MPS_ApiTxClass_t)tx_class;
    status = MPS_TxQueue_Publish(&route, data, data_len);
    if (status != MPS_TX_QUEUE_OK) {
        transport_task_count_publish_failure(tx_class);
        return -1;
    }

    if (g_transportTaskHandle != NULL) {
        xTaskNotifyGive(g_transportTaskHandle);
    }
    return 0;
#else
    uint8_t slot;

    if (((data == NULL) && (data_len > 0U)) ||
        (tx_class > MPS_TX_CLASS_LOG) ||
        (data_len > MPS_TRANSPORT_TASK_MAX_MSG_SIZE)) {
        return -1;
    }
    if (transport_task_get_queue(tx_class) == NULL) {
        transport_task_create_tx_queues();
    }

    slot = transport_task_prepare_slot(tx_class, data_len);
    if (slot >= TX_SLOT_COUNT) {
        s_task_stats.alloc_failures++;
        transport_task_count_publish_failure(tx_class);
        return -1;
    }

    s_tx_slots[slot].tx_class = (uint8_t)tx_class;
    s_tx_slots[slot].frame_type = frame_type;
    s_tx_slots[slot].topic_id = topic_id;
    s_tx_slots[slot].len = (uint16_t)data_len;
    if (data_len > 0U) {
        memcpy(s_tx_slots[slot].data, data, data_len);
    }

    if (transport_task_enqueue(slot, tx_class) == 0U) {
        transport_task_release_slot(slot);
        s_task_stats.enqueue_failures++;
        transport_task_count_publish_failure(tx_class);
        return -1;
    }

    if (g_transportTaskHandle != NULL) {
        xTaskNotifyGive(g_transportTaskHandle);
    }
    return 0;
#endif
}

int MCU_PublishControl(uint16_t topic_id, const void *data, size_t data_len)
{
    return MCU_PublishClass(MPS_TX_CLASS_CONTROL,
                            MPS_FRAME_TYPE_TOPIC_NORMAL,
                            topic_id,
                            data,
                            data_len);
}

int MCU_PublishOta(uint16_t topic_id, const void *data, size_t data_len)
{
    return MCU_PublishClass(MPS_TX_CLASS_OTA,
                            MPS_FRAME_TYPE_OTA_CHUNK,
                            topic_id,
                            data,
                            data_len);
}

int MCU_PublishState(uint16_t topic_id, const void *data, size_t data_len)
{
    return MCU_PublishClass(MPS_TX_CLASS_STATE,
                            MPS_FRAME_TYPE_TOPIC_NORMAL,
                            topic_id,
                            data,
                            data_len);
}

int MCU_PublishLog(uint16_t topic_id, const void *data, size_t data_len)
{
    return MCU_PublishClass(MPS_TX_CLASS_LOG,
                            MPS_FRAME_TYPE_TOPIC_NORMAL,
                            topic_id,
                            data,
                            data_len);
}

/* =========================================================================
 * Task entry
 * ========================================================================= */

static void transport_task_entry(void *argument)
{
    (void)argument;

    transport_task_wait_until_ready();

    for (;;)
    {
        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(100U));

        /* ---- SoC-initiated inbound transfer ---- */
        if (MPS_Transport_ConsumeIntFlag() != 0U) {
            MPS_TransportResult_t r;
            r = MPS_Transport_ProcessInt(MPS_TRANSPORT_SPI_DMA_TX_TIMEOUT_MS);
            if (r == MPS_TRANSPORT_OK) {
                while (MPS_Transport_ReceiveFrame(&g_transport_rx_frame, 0U) != 0U) {
                    transport_task_process_rx();
                }
            }
        }

        (void)MPS_Transport_Service(MPS_TRANSPORT_SPI_DMA_TX_TIMEOUT_MS);
        while (MPS_Transport_ReceiveFrame(&g_transport_rx_frame, 0U) != 0U) {
            transport_task_process_rx();
        }

        transport_task_maybe_publish_test_frame();

        /* ---- MCU-initiated outbound transfer ---- */
        transport_task_process_tx();

        /* ---- Housekeeping ---- */
        MPS_Frag_Prune((uint32_t)xTaskGetTickCount());
    }
}

static void transport_task_wait_until_ready(void)
{
    TickType_t retry_ticks = pdMS_TO_TICKS(TRANSPORT_INIT_RETRY_MS);

    if (retry_ticks == 0U) {
        retry_ticks = 1U;
    }

    s_transport_ready = 0U;
    for (;;)
    {
        MPS_TransportResult_t result = MPS_Transport_Init();
        s_last_init_result = result;
        if (result == MPS_TRANSPORT_OK) {
            s_transport_ready = 1U;
            s_next_test_publish_tick = xTaskGetTickCount();
            if (MPS_Transport_IsLogEnabled() != 0U) {
                xxx_print_log_f("[SPI][TASK] ready test_pub=%u log=%u\r\n",
                                (unsigned int)s_test_publish_enabled,
                                (unsigned int)MPS_Transport_IsLogEnabled());
                MPS_Transport_DumpPins("ready");
            }
            return;
        }

        vTaskDelay(retry_ticks);
    }
}

static void transport_task_process_tx(void)
{
    MPS_Frame_t frame;
    MPS_TransportResult_t result;

    if ((s_active_tx_valid == 0U) && (transport_task_load_next_tx() == 0U)) {
        return;
    }

    if (s_tx_waiting_ack != 0U) {
        if (MPS_Transport_HasPendingTx() != 0U) {
            return;
        }

        s_tx_waiting_ack = 0U;
        s_tx_frag_index++;
        if (s_tx_frag_index >= s_tx_total_frags) {
            transport_task_release_active_tx();
            return;
        }
    }

    if (MPS_Transport_HasPendingTx() != 0U) {
        return;
    }

    transport_task_build_fragment(&frame);
    result = MPS_Transport_SendFrameBlocking(&frame,
                                             MPS_TRANSPORT_SPI_DMA_TX_TIMEOUT_MS);
    if (MPS_Transport_HasPendingTx() != 0U) {
        s_tx_waiting_ack = 1U;
        return;
    }

    if (result == MPS_TRANSPORT_OK) {
        s_tx_waiting_ack = 0U;
        s_tx_frag_index++;
        if (s_tx_frag_index >= s_tx_total_frags) {
            transport_task_release_active_tx();
        }
    }
}

#if (MPS_TRANSPORT_TASK_USE_LEGACY_TX_QUEUE != 0U)
static void transport_task_create_tx_queues(void)
{
    if (s_control_queue == NULL) {
        s_control_queue = xQueueCreateStatic(TX_QUEUE_CONTROL_DEPTH,
                                             sizeof(uint8_t),
                                             s_control_queue_storage,
                                             &s_control_queue_buf);
        configASSERT(s_control_queue != NULL);
    }
    if (s_ota_queue == NULL) {
        s_ota_queue = xQueueCreateStatic(TX_QUEUE_OTA_DEPTH,
                                         sizeof(uint8_t),
                                         s_ota_queue_storage,
                                         &s_ota_queue_buf);
        configASSERT(s_ota_queue != NULL);
    }
    if (s_state_queue == NULL) {
        s_state_queue = xQueueCreateStatic(TX_QUEUE_STATE_DEPTH,
                                           sizeof(uint8_t),
                                           s_state_queue_storage,
                                           &s_state_queue_buf);
        configASSERT(s_state_queue != NULL);
    }
    if (s_log_queue == NULL) {
        s_log_queue = xQueueCreateStatic(TX_QUEUE_LOG_DEPTH,
                                         sizeof(uint8_t),
                                         s_log_queue_storage,
                                         &s_log_queue_buf);
        configASSERT(s_log_queue != NULL);
    }
}

static QueueHandle_t transport_task_get_queue(MPS_TxClass_t tx_class)
{
    switch (tx_class) {
    case MPS_TX_CLASS_CONTROL:
        return s_control_queue;
    case MPS_TX_CLASS_OTA:
        return s_ota_queue;
    case MPS_TX_CLASS_STATE:
        return s_state_queue;
    case MPS_TX_CLASS_LOG:
        return s_log_queue;
    default:
        return NULL;
    }
}

static TickType_t transport_task_get_queue_wait(MPS_TxClass_t tx_class)
{
    switch (tx_class) {
    case MPS_TX_CLASS_CONTROL:
        return pdMS_TO_TICKS(TX_QUEUE_CONTROL_WAIT_MS);
    case MPS_TX_CLASS_OTA:
        return pdMS_TO_TICKS(TX_QUEUE_OTA_WAIT_MS);
    default:
        return 0U;
    }
}

static uint8_t transport_task_prepare_slot(MPS_TxClass_t tx_class,
                                           size_t data_len)
{
    uint8_t slot;
    TickType_t start_tick = 0U;
    TickType_t wait_ticks = transport_task_get_queue_wait(tx_class);
    TickType_t delay_ticks = pdMS_TO_TICKS(1U);
    uint8_t scheduler_running =
        (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) ? 1U : 0U;

    if (delay_ticks == 0U) {
        delay_ticks = 1U;
    }
    if ((tx_class == MPS_TX_CLASS_OTA) && (scheduler_running != 0U)) {
        start_tick = xTaskGetTickCount();
    }

    for (;;) {
        slot = transport_task_alloc_slot_with_payload(tx_class, data_len);
        if (slot < TX_SLOT_COUNT) {
            return slot;
        }

        if (tx_class == MPS_TX_CLASS_STATE) {
            if ((transport_task_evict_oldest_queued(MPS_TX_CLASS_STATE,
                                                    tx_class) != 0U) ||
                (transport_task_evict_oldest_queued(MPS_TX_CLASS_LOG,
                                                    tx_class) != 0U)) {
                continue;
            }
            return TX_SLOT_COUNT;
        }

        if (tx_class == MPS_TX_CLASS_LOG) {
            if (transport_task_evict_oldest_queued(MPS_TX_CLASS_LOG,
                                                   tx_class) != 0U) {
                continue;
            }
            return TX_SLOT_COUNT;
        }

        if ((tx_class != MPS_TX_CLASS_OTA) ||
            (scheduler_running == 0U) ||
            (wait_ticks == 0U)) {
            return TX_SLOT_COUNT;
        }

        if ((xTaskGetTickCount() - start_tick) >= wait_ticks) {
            return TX_SLOT_COUNT;
        }
        vTaskDelay(delay_ticks);
    }
}

static uint8_t transport_task_alloc_slot_with_payload(MPS_TxClass_t tx_class,
                                                      size_t data_len)
{
    uint8_t slot = transport_task_take_free_slot();

    if (slot >= TX_SLOT_COUNT) {
        return TX_SLOT_COUNT;
    }

    memset(&s_tx_slots[slot], 0, sizeof(s_tx_slots[slot]));
    if (transport_task_alloc_payload(tx_class,
                                     data_len,
                                     &s_tx_slots[slot]) == 0U) {
        s_task_stats.payload_alloc_failures++;
        memset(&s_tx_slots[slot], 0, sizeof(s_tx_slots[slot]));
        transport_task_mark_slot_free(slot);
        return TX_SLOT_COUNT;
    }

    return slot;
}

static uint8_t transport_task_alloc_payload(MPS_TxClass_t tx_class,
                                            size_t data_len,
                                            MPS_TxItem_t *item)
{
    if (item == NULL) {
        return 0U;
    }

    item->payload_kind = TX_PAYLOAD_NONE;
    item->payload_index = 0xFFU;
    item->payload_capacity = 0U;
    item->data = NULL;

    if (data_len == 0U) {
        return 1U;
    }
    if (data_len > MPS_TRANSPORT_TASK_MAX_MSG_SIZE) {
        return 0U;
    }

#if (MPS_TRANSPORT_TASK_USE_COMPACT_TX_POOL == 0U)
    (void)tx_class;
    item->payload_capacity = MPS_TRANSPORT_TASK_MAX_MSG_SIZE;
    item->data = item->data_storage;
    return 1U;
#else
    if ((tx_class != MPS_TX_CLASS_OTA) &&
        (data_len <= TX_SMALL_PAYLOAD_SIZE)) {
        return transport_task_alloc_small_payload(item);
    }

    return transport_task_alloc_large_payload(item);
#endif
}

#if (MPS_TRANSPORT_TASK_USE_COMPACT_TX_POOL != 0U)
static uint8_t transport_task_alloc_small_payload(MPS_TxItem_t *item)
{
    uint8_t index;
    uint8_t result = 0U;

    taskENTER_CRITICAL();
    for (index = 0U; index < TX_SMALL_PAYLOAD_BLOCKS; index++) {
        if (s_tx_small_payload_used[index] == 0U) {
            s_tx_small_payload_used[index] = 1U;
            s_tx_small_payload_used_count++;
            if (s_tx_small_payload_used_count > s_tx_small_payload_high_water) {
                s_tx_small_payload_high_water = s_tx_small_payload_used_count;
                s_task_stats.tx_small_payload_high_water =
                    s_tx_small_payload_high_water;
            }
            item->payload_kind = TX_PAYLOAD_SMALL;
            item->payload_index = index;
            item->payload_capacity = TX_SMALL_PAYLOAD_SIZE;
            item->data = s_tx_small_payload[index];
            result = 1U;
            break;
        }
    }
    taskEXIT_CRITICAL();

    return result;
}
#endif

#if (MPS_TRANSPORT_TASK_USE_COMPACT_TX_POOL != 0U)
static uint8_t transport_task_alloc_large_payload(MPS_TxItem_t *item)
{
    uint8_t index;
    uint8_t result = 0U;

    taskENTER_CRITICAL();
    for (index = 0U; index < TX_LARGE_PAYLOAD_BLOCKS; index++) {
        if (s_tx_large_payload_used[index] == 0U) {
            s_tx_large_payload_used[index] = 1U;
            s_tx_large_payload_used_count++;
            if (s_tx_large_payload_used_count > s_tx_large_payload_high_water) {
                s_tx_large_payload_high_water = s_tx_large_payload_used_count;
                s_task_stats.tx_large_payload_high_water =
                    s_tx_large_payload_high_water;
            }
            item->payload_kind = TX_PAYLOAD_LARGE;
            item->payload_index = index;
            item->payload_capacity = MPS_TRANSPORT_TASK_MAX_MSG_SIZE;
            item->data = s_tx_large_payload[index];
            result = 1U;
            break;
        }
    }
    taskEXIT_CRITICAL();

    return result;
}
#endif

static uint8_t transport_task_take_free_slot(void)
{
    uint8_t slot;
    uint8_t result = TX_SLOT_COUNT;

    taskENTER_CRITICAL();
    for (slot = 0U; slot < TX_SLOT_COUNT; slot++) {
        if (s_tx_slot_used[slot] == 0U) {
            s_tx_slot_used[slot] = 1U;
            result = slot;
            break;
        }
    }
    taskEXIT_CRITICAL();

    return result;
}

static uint8_t transport_task_evict_oldest_queued(MPS_TxClass_t tx_class,
                                                  MPS_TxClass_t incoming_class)
{
    QueueHandle_t queue = transport_task_get_queue(tx_class);
    uint8_t dropped_slot;
    MPS_TxClass_t dropped_class;

    if (queue == NULL) {
        return 0U;
    }
    if (xQueueReceive(queue, &dropped_slot, 0U) != pdPASS) {
        return 0U;
    }
    if (dropped_slot >= TX_SLOT_COUNT) {
        return 0U;
    }

    dropped_class = (MPS_TxClass_t)s_tx_slots[dropped_slot].tx_class;
    transport_task_release_slot(dropped_slot);
    transport_task_count_overwrite(incoming_class, dropped_class);
    return 1U;
}

static void transport_task_mark_slot_free(uint8_t slot)
{
    if (slot >= TX_SLOT_COUNT) {
        return;
    }

    taskENTER_CRITICAL();
    s_tx_slot_used[slot] = 0U;
    taskEXIT_CRITICAL();
}

static void transport_task_release_slot(uint8_t slot)
{
    if (slot >= TX_SLOT_COUNT) {
        return;
    }

    transport_task_release_payload(&s_tx_slots[slot]);
    memset(&s_tx_slots[slot], 0, sizeof(s_tx_slots[slot]));
    transport_task_mark_slot_free(slot);
}

static void transport_task_release_slot_descriptor(uint8_t slot)
{
    if (slot >= TX_SLOT_COUNT) {
        return;
    }

    memset(&s_tx_slots[slot], 0, sizeof(s_tx_slots[slot]));
    transport_task_mark_slot_free(slot);
}

static void transport_task_count_overwrite(MPS_TxClass_t incoming_class,
                                           MPS_TxClass_t dropped_class)
{
    if (incoming_class == MPS_TX_CLASS_STATE) {
        if (dropped_class == MPS_TX_CLASS_LOG) {
            s_task_stats.state_dropped_logs++;
        } else {
            s_task_stats.state_overwrites++;
        }
    } else if (incoming_class == MPS_TX_CLASS_LOG) {
        s_task_stats.log_overwrites++;
    }
}

static uint8_t transport_task_enqueue(uint8_t slot, MPS_TxClass_t tx_class)
{
    QueueHandle_t queue = transport_task_get_queue(tx_class);
    uint8_t dropped_slot;
    MPS_TxClass_t dropped_class;
    TickType_t wait_ticks;

    if ((slot >= TX_SLOT_COUNT) || (queue == NULL)) {
        return 0U;
    }

    wait_ticks = transport_task_get_queue_wait(tx_class);
    /* Queue-full policy:
     * Control waits briefly and fails, OTA waits for backpressure,
     * State overwrites old State/Log, and Log drops old Log.
     */
    if (xQueueSend(queue, &slot, wait_ticks) == pdPASS) {
        return 1U;
    }

    if ((tx_class != MPS_TX_CLASS_STATE) && (tx_class != MPS_TX_CLASS_LOG)) {
        return 0U;
    }

    if (xQueueReceive(queue, &dropped_slot, 0U) != pdPASS) {
        return 0U;
    }
    dropped_class = (dropped_slot < TX_SLOT_COUNT)
                        ? (MPS_TxClass_t)s_tx_slots[dropped_slot].tx_class
                        : tx_class;
    transport_task_release_slot(dropped_slot);
    transport_task_count_overwrite(tx_class, dropped_class);
    return (xQueueSend(queue, &slot, 0U) == pdPASS) ? 1U : 0U;
}
#endif

static void transport_task_release_payload(MPS_TxItem_t *item)
{
    if (item == NULL) {
        return;
    }

#if (MPS_FREERTOS_USE_MIDDLEWARE_TX_QUEUE != 0U)
    if (item->queue_item.payload.ptr != NULL) {
        (void)MPS_TxQueue_ReleaseItem(&item->queue_item);
    }
#else
    if (item->payload_kind == TX_PAYLOAD_NONE) {
        return;
    }

#if (MPS_TRANSPORT_TASK_USE_COMPACT_TX_POOL != 0U)
    taskENTER_CRITICAL();
    if ((item->payload_kind == TX_PAYLOAD_SMALL) &&
        (item->payload_index < TX_SMALL_PAYLOAD_BLOCKS)) {
        if (s_tx_small_payload_used[item->payload_index] != 0U) {
            s_tx_small_payload_used[item->payload_index] = 0U;
            if (s_tx_small_payload_used_count > 0U) {
                s_tx_small_payload_used_count--;
            }
        }
    } else if ((item->payload_kind == TX_PAYLOAD_LARGE) &&
               (item->payload_index < TX_LARGE_PAYLOAD_BLOCKS)) {
        if (s_tx_large_payload_used[item->payload_index] != 0U) {
            s_tx_large_payload_used[item->payload_index] = 0U;
            if (s_tx_large_payload_used_count > 0U) {
                s_tx_large_payload_used_count--;
            }
        }
    }
    taskEXIT_CRITICAL();
#endif

    item->payload_kind = TX_PAYLOAD_NONE;
    item->payload_index = 0xFFU;
    item->payload_capacity = 0U;
#endif
    item->data = NULL;
}

static void transport_task_release_active_tx(void)
{
    if (s_active_tx_valid == 0U) {
        return;
    }

    transport_task_release_payload(&s_active_tx);
    memset(&s_active_tx, 0, sizeof(s_active_tx));
    s_active_tx_valid = 0U;
    s_tx_waiting_ack = 0U;
    s_tx_frag_index = 0U;
    s_tx_total_frags = 0U;
}

static void transport_task_count_publish_failure(MPS_TxClass_t tx_class)
{
    if (tx_class == MPS_TX_CLASS_CONTROL) {
        s_task_stats.control_failures++;
    } else if (tx_class == MPS_TX_CLASS_OTA) {
        s_task_stats.ota_backpressure_failures++;
    }
}

static uint8_t transport_task_load_next_tx(void)
{
#if (MPS_TRANSPORT_TASK_USE_LEGACY_TX_QUEUE != 0U)
    uint8_t slot;
#endif

#if (MPS_FREERTOS_USE_MIDDLEWARE_TX_QUEUE != 0U)
    if (transport_task_load_middleware_tx() != 0U) {
        return 1U;
    }
#endif

#if (MPS_TRANSPORT_TASK_USE_LEGACY_TX_QUEUE != 0U)
    if ((s_control_queue != NULL) &&
        (xQueueReceive(s_control_queue, &slot, 0U) == pdPASS)) {
        /* Control messages have the highest priority. */
    } else if ((s_ota_queue != NULL) &&
               (xQueueReceive(s_ota_queue, &slot, 0U) == pdPASS)) {
    } else if ((s_state_queue != NULL) &&
               (xQueueReceive(s_state_queue, &slot, 0U) == pdPASS)) {
    } else if ((s_log_queue != NULL) &&
               (xQueueReceive(s_log_queue, &slot, 0U) == pdPASS)) {
    } else {
        return 0U;
    }

    if (slot >= TX_SLOT_COUNT) {
        return 0U;
    }

    s_active_tx = s_tx_slots[slot];
#if (MPS_TRANSPORT_TASK_USE_COMPACT_TX_POOL == 0U)
    s_active_tx.data = s_active_tx.data_storage;
#endif
    transport_task_release_slot_descriptor(slot);
    s_tx_frag_index = 0U;
    s_tx_total_frags = transport_task_get_total_frags(s_active_tx.len);
    s_tx_msg_id = s_next_msg_id;
    s_next_msg_id++;
    s_tx_waiting_ack = 0U;
    s_active_tx_valid = 1U;
    return 1U;
#else
    return 0U;
#endif
}

#if (MPS_FREERTOS_USE_MIDDLEWARE_TX_QUEUE != 0U)
static uint8_t transport_task_load_middleware_tx(void)
{
    MPS_TxQueueItem_t item = MPS_TX_QUEUE_ITEM_INITIALIZER;

    if (MPS_TxQueue_DequeueNext(&item) != MPS_TX_QUEUE_OK) {
        return 0U;
    }

    memset(&s_active_tx, 0, sizeof(s_active_tx));
    s_active_tx.tx_class = (uint8_t)item.tx_class;
    s_active_tx.frame_type = item.frame_type;
    s_active_tx.topic_id = item.topic_id;
    s_active_tx.len = item.payload_len;
    s_active_tx.data = (uint8_t *)item.payload.ptr;
    s_active_tx.queue_item = item;
    s_tx_frag_index = 0U;
    s_tx_total_frags = transport_task_get_total_frags(s_active_tx.len);
    s_tx_msg_id = s_next_msg_id;
    s_next_msg_id++;
    s_tx_waiting_ack = 0U;
    s_active_tx_valid = 1U;
    return 1U;
}
#endif

static uint8_t transport_task_get_total_frags(uint16_t len)
{
    uint16_t total;

    total = (uint16_t)((len + MPS_FRAG_MAX_PAYLOAD - 1U) /
                       MPS_FRAG_MAX_PAYLOAD);
    if (total == 0U) {
        total = 1U;
    }
    if (total > MPS_FRAG_MAX_FRAGMENTS) {
        total = MPS_FRAG_MAX_FRAGMENTS;
    }

    return (uint8_t)total;
}

static void transport_task_build_fragment(MPS_Frame_t *frame)
{
    uint16_t offset;
    uint16_t chunk;
    MPS_FragHeader_t *fragment_header;

    memset(frame, 0, sizeof(*frame));
    frame->magic_word = MPS_MAGIC_WORD;
    frame->version = MPS_PROTOCOL_VERSION;
    frame->frame_type = MPS_FRAME_TYPE_FRAGMENT;
    frame->topic_id = s_active_tx.topic_id;

    fragment_header = (MPS_FragHeader_t *)frame->payload;
    fragment_header->message_id = s_tx_msg_id;
    fragment_header->orig_frame_type = s_active_tx.frame_type;
    fragment_header->frag_index = s_tx_frag_index;
    fragment_header->total_frags = s_tx_total_frags;
    fragment_header->reserved = 0U;
    fragment_header->total_len = s_active_tx.len;

    offset = (uint16_t)(s_tx_frag_index * MPS_FRAG_MAX_PAYLOAD);
    chunk = (uint16_t)(s_active_tx.len - offset);
    if (chunk > MPS_FRAG_MAX_PAYLOAD) {
        chunk = MPS_FRAG_MAX_PAYLOAD;
    }

    if ((chunk > 0U) && (s_active_tx.data != NULL)) {
        memcpy(frame->payload + MPS_FRAG_HEADER_SIZE,
               s_active_tx.data + offset,
               chunk);
    }
    frame->payload_len = (uint16_t)(MPS_FRAG_HEADER_SIZE + chunk);
}

static void transport_task_maybe_publish_test_frame(void)
{
    MPS_Frame_t frame;
    uint8_t payload[TEST_PAYLOAD_LEN];
    TickType_t now;
    MPS_TransportResult_t result;

    if (s_test_publish_enabled == 0U) {
        return;
    }
    if ((s_active_tx_valid != 0U) ||
        (MPS_Transport_HasPendingTx() != 0U) ||
        (transport_task_has_queued_tx() != 0U)) {
        return;
    }

    now = xTaskGetTickCount();
    if ((int32_t)(now - s_next_test_publish_tick) < 0) {
        return;
    }

    memcpy(payload, TEST_PAYLOAD_PREFIX, TEST_PAYLOAD_PREFIX_LEN);
    transport_task_put_be32(&payload[TEST_PAYLOAD_PREFIX_LEN],
                            s_next_test_sequence);

    memset(&frame, 0, sizeof(frame));
    frame.magic_word = MPS_MAGIC_WORD;
    frame.version = MPS_PROTOCOL_VERSION;
    frame.frame_type = MPS_FRAME_TYPE_TOPIC_NORMAL;
    frame.topic_id = TEST_PUBLISH_TOPIC_ID;
    frame.payload_len = (uint16_t)sizeof(payload);
    memcpy(frame.payload, payload, sizeof(payload));

    result = MPS_Transport_SendFrameBlocking(
        &frame, MPS_TRANSPORT_SPI_DMA_TX_TIMEOUT_MS);
    if ((result == MPS_TRANSPORT_OK) ||
        (MPS_Transport_HasPendingTx() != 0U)) {
        s_next_test_sequence++;
        s_next_test_publish_tick = now + pdMS_TO_TICKS(TEST_PUBLISH_PERIOD_MS);
    }
}

static uint8_t transport_task_has_queued_tx(void)
{
#if (MPS_FREERTOS_USE_MIDDLEWARE_TX_QUEUE != 0U)
    if ((MPS_TxQueue_Count(MPS_API_TX_CLASS_CONTROL) != 0U) ||
        (MPS_TxQueue_Count(MPS_API_TX_CLASS_OTA) != 0U) ||
        (MPS_TxQueue_Count(MPS_API_TX_CLASS_STATE) != 0U) ||
        (MPS_TxQueue_Count(MPS_API_TX_CLASS_LOG) != 0U)) {
        return 1U;
    }
#endif

#if (MPS_TRANSPORT_TASK_USE_LEGACY_TX_QUEUE != 0U)
    if ((s_control_queue != NULL) &&
        (uxQueueMessagesWaiting(s_control_queue) != 0U)) {
        return 1U;
    }
    if ((s_ota_queue != NULL) &&
        (uxQueueMessagesWaiting(s_ota_queue) != 0U)) {
        return 1U;
    }
    if ((s_state_queue != NULL) &&
        (uxQueueMessagesWaiting(s_state_queue) != 0U)) {
        return 1U;
    }
    if ((s_log_queue != NULL) &&
        (uxQueueMessagesWaiting(s_log_queue) != 0U)) {
        return 1U;
    }
#endif
    return 0U;
}

static void transport_task_put_be32(uint8_t *destination, uint32_t value)
{
    destination[0] = (uint8_t)((value >> 24) & 0xFFU);
    destination[1] = (uint8_t)((value >> 16) & 0xFFU);
    destination[2] = (uint8_t)((value >> 8) & 0xFFU);
    destination[3] = (uint8_t)(value & 0xFFU);
}

/* =========================================================================
 * RX dispatch
 * ========================================================================= */

static void transport_task_process_rx(void)
{
    if (g_transport_rx_frame.frame_type == MPS_FRAME_TYPE_FRAGMENT)
    {
        TickType_t now = xTaskGetTickCount();
        if (MPS_Frag_Feed(&g_transport_rx_frame, (uint32_t)now) != 0U)
        {
            uint16_t reassembled_len = MPS_Frag_GetDataLen();
            g_transport_rx_frame.frame_type  = MPS_Frag_GetFrameType();
            g_transport_rx_frame.topic_id    = MPS_Frag_GetTopicId();
            g_transport_rx_frame.payload_len = reassembled_len;
            if (reassembled_len > MPS_FRAME_PAYLOAD_SIZE) {
                MPS_Frag_Reset();
            } else {
                memcpy(g_transport_rx_frame.payload,
                       MPS_Frag_GetData(),
                       reassembled_len);
                MPS_Frag_Reset();
            }
        }
        else
        {
            g_transport_rx_ready = 0U;
        }
    }

    if (g_transport_rx_ready != 0U) {
        (void)MPS_RouterTask_PostFrame(&g_transport_rx_frame);
    }
    g_transport_rx_ready = 0U;
}
