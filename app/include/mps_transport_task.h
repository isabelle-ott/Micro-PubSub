#ifndef __MPS_TRANSPORT_TASK_H
#define __MPS_TRANSPORT_TASK_H

#include <stdint.h>
#include <stddef.h>
#include "FreeRTOS.h"
#include "mps_transport.h"
#include "task.h"

#define MPS_TRANSPORT_TASK_MAX_MSG_SIZE (4096U)

typedef enum {
    MPS_TX_CLASS_CONTROL = 0,
    MPS_TX_CLASS_OTA,
    MPS_TX_CLASS_STATE,
    MPS_TX_CLASS_LOG
} MPS_TxClass_t;

typedef struct {
    uint32_t state_overwrites;
    uint32_t log_overwrites;
    uint32_t state_dropped_logs;
    uint32_t alloc_failures;
    uint32_t enqueue_failures;
    uint32_t payload_alloc_failures;
    uint32_t control_failures;
    uint32_t ota_backpressure_failures;
    uint32_t tx_small_payload_high_water;
    uint32_t tx_large_payload_high_water;
} MPS_TransportTaskStats_t;

typedef struct {
    uint32_t tx_descriptor_bytes;
    uint32_t tx_payload_pool_bytes;
    uint32_t tx_queue_storage_bytes;
    uint32_t tx_task_stack_bytes;
    uint32_t tx_small_block_size;
    uint32_t tx_small_block_count;
    uint32_t tx_small_blocks_used;
    uint32_t tx_small_blocks_high_water;
    uint32_t tx_large_block_size;
    uint32_t tx_large_block_count;
    uint32_t tx_large_blocks_used;
    uint32_t tx_large_blocks_high_water;
    uint32_t rx_queue_storage_bytes;
    uint32_t rx_queue_item_bytes;
    uint32_t rx_queue_depth;
    uint32_t rx_frame_bytes;
    uint32_t dma_total_bytes;
    uint32_t dma_header_buffer_bytes;
    uint32_t dma_payload_buffer_bytes;
    uint32_t dma_pending_buffer_bytes;
    uint32_t fragment_buffer_bytes;
    uint32_t free_heap_bytes;
    uint32_t minimum_ever_free_heap_bytes;
    uint32_t transport_task_stack_high_water_bytes;
} MPS_TransportTaskRamStats_t;

void transport_task_create(void);
TaskHandle_t MPS_TransportTask_GetHandle(void);
uint8_t MPS_TransportTask_IsReady(void);
MPS_TransportResult_t MPS_TransportTask_GetLastInitResult(void);
const MPS_TransportTaskStats_t *MPS_TransportTask_GetStats(void);
void MPS_TransportTask_GetRamStats(MPS_TransportTaskRamStats_t *stats);
void MPS_TransportTask_SetTestPublishEnabled(uint8_t enabled);
void MPS_TransportTask_ToggleTestPublish(void);
uint8_t MPS_TransportTask_IsTestPublishEnabled(void);
int MCU_Publish(uint16_t topic_id, const void *data, size_t data_len);
int MCU_PublishClass(MPS_TxClass_t tx_class,
                     uint8_t frame_type,
                     uint16_t topic_id,
                     const void *data,
                     size_t data_len);
int MCU_PublishControl(uint16_t topic_id, const void *data, size_t data_len);
int MCU_PublishOta(uint16_t topic_id, const void *data, size_t data_len);
int MCU_PublishState(uint16_t topic_id, const void *data, size_t data_len);
int MCU_PublishLog(uint16_t topic_id, const void *data, size_t data_len);

#endif /* __MPS_TRANSPORT_TASK_H */
