#ifndef MPS_TX_QUEUE_H
#define MPS_TX_QUEUE_H

#include "mem_pool.h"
#include "mps_api_platform.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef MPS_TX_QUEUE_CONTROL_DEPTH
#define MPS_TX_QUEUE_CONTROL_DEPTH 4U
#endif

#ifndef MPS_TX_QUEUE_OTA_DEPTH
#define MPS_TX_QUEUE_OTA_DEPTH 4U
#endif

#ifndef MPS_TX_QUEUE_STATE_DEPTH
#define MPS_TX_QUEUE_STATE_DEPTH 4U
#endif

#ifndef MPS_TX_QUEUE_LOG_DEPTH
#define MPS_TX_QUEUE_LOG_DEPTH 4U
#endif

#if (MPS_TX_QUEUE_CONTROL_DEPTH == 0U) || (MPS_TX_QUEUE_OTA_DEPTH == 0U) ||    \
    (MPS_TX_QUEUE_STATE_DEPTH == 0U) || (MPS_TX_QUEUE_LOG_DEPTH == 0U)
#error "MPS TX queue depths must be non-zero"
#endif

typedef enum {
  MPS_TX_QUEUE_OK = 0,
  MPS_TX_QUEUE_ERR_BAD_ARG = -1,
  MPS_TX_QUEUE_ERR_FULL = -2,
  MPS_TX_QUEUE_ERR_ALLOC = -3,
  MPS_TX_QUEUE_ERR_EMPTY = -4
} MPS_TxQueueStatus_t;

typedef struct {
  uint16_t topic_id;
  uint8_t frame_type;
  MPS_ApiTxClass_t tx_class;
  uint16_t payload_len;
  MpsHandle_t payload;
} MPS_TxQueueItem_t;

#define MPS_TX_QUEUE_ITEM_INITIALIZER                                          \
  { 0U, 0U, MPS_API_TX_CLASS_CONTROL, 0U, MPS_HANDLE_INITIALIZER }

typedef struct {
  uint32_t control_failures;
  uint32_t ota_backpressure;
  uint32_t state_overwrites;
  uint32_t log_drops;
  uint32_t alloc_failures;
} MPS_TxQueueStats_t;

void MPS_TxQueue_Init(MemPool_t *pool);
MPS_TxQueueStatus_t MPS_TxQueue_Publish(const MPS_ApiTopicRoute_t *route,
                                        const void *data,
                                        size_t len);
MPS_TxQueueStatus_t MPS_TxQueue_DequeueNext(MPS_TxQueueItem_t *out);
MPS_TxQueueStatus_t MPS_TxQueue_ReleaseItem(MPS_TxQueueItem_t *item);
uint32_t MPS_TxQueue_Count(MPS_ApiTxClass_t tx_class);
const MPS_TxQueueStats_t *MPS_TxQueue_GetStats(void);

#ifdef __cplusplus
}
#endif

#endif /* MPS_TX_QUEUE_H */
