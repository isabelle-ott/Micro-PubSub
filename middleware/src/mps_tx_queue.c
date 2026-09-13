#include "mps_tx_queue.h"

#include <string.h>

#ifdef TEST
#define MPS_TX_QUEUE_ENTER_CRITICAL() do { } while (0)
#define MPS_TX_QUEUE_EXIT_CRITICAL() do { } while (0)
#else
#include "FreeRTOS.h"
#include "task.h"
#define MPS_TX_QUEUE_ENTER_CRITICAL() taskENTER_CRITICAL()
#define MPS_TX_QUEUE_EXIT_CRITICAL() taskEXIT_CRITICAL()
#endif

typedef struct {
  MPS_TxQueueItem_t items[MPS_TX_QUEUE_CONTROL_DEPTH];
  uint32_t head;
  uint32_t count;
} MPS_ControlQueue_t;

typedef struct {
  MPS_TxQueueItem_t items[MPS_TX_QUEUE_OTA_DEPTH];
  uint32_t head;
  uint32_t count;
} MPS_OtaQueue_t;

typedef struct {
  MPS_TxQueueItem_t items[MPS_TX_QUEUE_STATE_DEPTH];
  uint32_t head;
  uint32_t count;
} MPS_StateQueue_t;

typedef struct {
  MPS_TxQueueItem_t items[MPS_TX_QUEUE_LOG_DEPTH];
  uint32_t head;
  uint32_t count;
} MPS_LogQueue_t;

static MemPool_t *s_pool;
static MPS_ControlQueue_t s_control_queue;
static MPS_OtaQueue_t s_ota_queue;
static MPS_StateQueue_t s_state_queue;
static MPS_LogQueue_t s_log_queue;
static MPS_TxQueueStats_t s_stats;

static void item_invalidate(MPS_TxQueueItem_t *item)
{
  if (item == NULL) {
    return;
  }

  *item = (MPS_TxQueueItem_t)MPS_TX_QUEUE_ITEM_INITIALIZER;
}

static uint32_t class_capacity(MPS_ApiTxClass_t tx_class)
{
  switch (tx_class) {
  case MPS_API_TX_CLASS_CONTROL:
    return MPS_TX_QUEUE_CONTROL_DEPTH;
  case MPS_API_TX_CLASS_OTA:
    return MPS_TX_QUEUE_OTA_DEPTH;
  case MPS_API_TX_CLASS_STATE:
    return MPS_TX_QUEUE_STATE_DEPTH;
  case MPS_API_TX_CLASS_LOG:
    return MPS_TX_QUEUE_LOG_DEPTH;
  default:
    return 0U;
  }
}

static MPS_TxQueueItem_t *class_items(MPS_ApiTxClass_t tx_class)
{
  switch (tx_class) {
  case MPS_API_TX_CLASS_CONTROL:
    return s_control_queue.items;
  case MPS_API_TX_CLASS_OTA:
    return s_ota_queue.items;
  case MPS_API_TX_CLASS_STATE:
    return s_state_queue.items;
  case MPS_API_TX_CLASS_LOG:
    return s_log_queue.items;
  default:
    return NULL;
  }
}

static uint32_t *class_head(MPS_ApiTxClass_t tx_class)
{
  switch (tx_class) {
  case MPS_API_TX_CLASS_CONTROL:
    return &s_control_queue.head;
  case MPS_API_TX_CLASS_OTA:
    return &s_ota_queue.head;
  case MPS_API_TX_CLASS_STATE:
    return &s_state_queue.head;
  case MPS_API_TX_CLASS_LOG:
    return &s_log_queue.head;
  default:
    return NULL;
  }
}

static uint32_t *class_count(MPS_ApiTxClass_t tx_class)
{
  switch (tx_class) {
  case MPS_API_TX_CLASS_CONTROL:
    return &s_control_queue.count;
  case MPS_API_TX_CLASS_OTA:
    return &s_ota_queue.count;
  case MPS_API_TX_CLASS_STATE:
    return &s_state_queue.count;
  case MPS_API_TX_CLASS_LOG:
    return &s_log_queue.count;
  default:
    return NULL;
  }
}

static void count_enqueue_failure(MPS_ApiTxClass_t tx_class)
{
  if (tx_class == MPS_API_TX_CLASS_CONTROL) {
    s_stats.control_failures++;
  } else if (tx_class == MPS_API_TX_CLASS_OTA) {
    s_stats.ota_backpressure++;
  }
}

static uint8_t class_drops_oldest(MPS_ApiTxClass_t tx_class)
{
  return ((tx_class == MPS_API_TX_CLASS_STATE) ||
          (tx_class == MPS_API_TX_CLASS_LOG))
             ? 1U
             : 0U;
}

static uint8_t class_is_full(MPS_ApiTxClass_t tx_class)
{
  uint32_t *count = class_count(tx_class);
  uint32_t capacity = class_capacity(tx_class);

  return ((count != NULL) && (capacity > 0U) && (*count == capacity)) ? 1U
                                                                      : 0U;
}

static MPS_TxQueueStatus_t release_payload(MPS_TxQueueItem_t *item)
{
  MpsStatus_t status;

  if ((item == NULL) || (item->payload.ptr == NULL)) {
    return MPS_TX_QUEUE_ERR_BAD_ARG;
  }

  status = mps_free(s_pool, &item->payload);
  item_invalidate(item);

  return (status == MPS_OK) ? MPS_TX_QUEUE_OK : MPS_TX_QUEUE_ERR_BAD_ARG;
}

static MPS_TxQueueStatus_t drop_oldest_queued(MPS_ApiTxClass_t tx_class)
{
  MPS_TxQueueItem_t *items = class_items(tx_class);
  uint32_t *head = class_head(tx_class);
  uint32_t *count = class_count(tx_class);
  uint32_t capacity = class_capacity(tx_class);
  MPS_TxQueueItem_t dropped;

  if ((items == NULL) || (head == NULL) || (count == NULL) ||
      (capacity == 0U) || (*count == 0U)) {
    return MPS_TX_QUEUE_ERR_BAD_ARG;
  }

  dropped = items[*head];
  item_invalidate(&items[*head]);
  *head = (*head + 1U) % capacity;
  (*count)--;

  if (tx_class == MPS_API_TX_CLASS_STATE) {
    s_stats.state_overwrites++;
  } else {
    s_stats.log_drops++;
  }

  return release_payload(&dropped);
}

static MPS_TxQueueStatus_t enqueue_drop_oldest(MPS_ApiTxClass_t tx_class,
                                               const MPS_TxQueueItem_t *item)
{
  MPS_TxQueueItem_t *items = class_items(tx_class);
  uint32_t *head = class_head(tx_class);
  uint32_t *count = class_count(tx_class);
  uint32_t capacity = class_capacity(tx_class);
  uint32_t index;

  if ((items == NULL) || (head == NULL) || (count == NULL) ||
      (item == NULL) || (capacity == 0U)) {
    return MPS_TX_QUEUE_ERR_BAD_ARG;
  }

  if ((*count == capacity) && (drop_oldest_queued(tx_class) != MPS_TX_QUEUE_OK)) {
    return MPS_TX_QUEUE_ERR_BAD_ARG;
  }

  index = (*head + *count) % capacity;
  items[index] = *item;
  (*count)++;
  return MPS_TX_QUEUE_OK;
}

static MPS_TxQueueStatus_t enqueue_fail_when_full(MPS_ApiTxClass_t tx_class,
                                                  const MPS_TxQueueItem_t *item)
{
  MPS_TxQueueItem_t *items = class_items(tx_class);
  uint32_t *head = class_head(tx_class);
  uint32_t *count = class_count(tx_class);
  uint32_t capacity = class_capacity(tx_class);
  uint32_t index;

  if ((items == NULL) || (head == NULL) || (count == NULL) ||
      (item == NULL) || (capacity == 0U)) {
    return MPS_TX_QUEUE_ERR_BAD_ARG;
  }

  if (*count == capacity) {
    count_enqueue_failure(tx_class);
    return MPS_TX_QUEUE_ERR_FULL;
  }

  index = (*head + *count) % capacity;
  items[index] = *item;
  (*count)++;
  return MPS_TX_QUEUE_OK;
}

static MPS_TxQueueStatus_t enqueue_item(const MPS_TxQueueItem_t *item)
{
  if (item == NULL) {
    return MPS_TX_QUEUE_ERR_BAD_ARG;
  }

  if (item->tx_class == MPS_API_TX_CLASS_STATE ||
      item->tx_class == MPS_API_TX_CLASS_LOG) {
    return enqueue_drop_oldest(item->tx_class, item);
  }

  return enqueue_fail_when_full(item->tx_class, item);
}

static MPS_TxQueueStatus_t dequeue_class(MPS_ApiTxClass_t tx_class,
                                         MPS_TxQueueItem_t *out)
{
  MPS_TxQueueItem_t *items = class_items(tx_class);
  uint32_t *head = class_head(tx_class);
  uint32_t *count = class_count(tx_class);
  uint32_t capacity = class_capacity(tx_class);

  if ((items == NULL) || (head == NULL) || (count == NULL) ||
      (out == NULL) || (capacity == 0U)) {
    return MPS_TX_QUEUE_ERR_BAD_ARG;
  }

  if (*count == 0U) {
    return MPS_TX_QUEUE_ERR_EMPTY;
  }

  *out = items[*head];
  item_invalidate(&items[*head]);
  *head = (*head + 1U) % capacity;
  (*count)--;
  return MPS_TX_QUEUE_OK;
}

void MPS_TxQueue_Init(MemPool_t *pool)
{
  MPS_TX_QUEUE_ENTER_CRITICAL();
  s_pool = pool;
  (void)memset(&s_control_queue, 0, sizeof(s_control_queue));
  (void)memset(&s_ota_queue, 0, sizeof(s_ota_queue));
  (void)memset(&s_state_queue, 0, sizeof(s_state_queue));
  (void)memset(&s_log_queue, 0, sizeof(s_log_queue));
  (void)memset(&s_stats, 0, sizeof(s_stats));
  MPS_TX_QUEUE_EXIT_CRITICAL();
}

MPS_TxQueueStatus_t MPS_TxQueue_Publish(const MPS_ApiTopicRoute_t *route,
                                        const void *data,
                                        size_t len)
{
  MPS_TxQueueItem_t item = MPS_TX_QUEUE_ITEM_INITIALIZER;
  MPS_TxQueueStatus_t status;

  MPS_TX_QUEUE_ENTER_CRITICAL();
  if ((s_pool == NULL) || (route == NULL) ||
      ((data == NULL) && (len > 0U)) ||
      (route->tx_class > MPS_API_TX_CLASS_LOG)) {
    MPS_TX_QUEUE_EXIT_CRITICAL();
    return MPS_TX_QUEUE_ERR_BAD_ARG;
  }

  if (len > MPS_BLOCK_SIZE || len > UINT16_MAX) {
    s_stats.alloc_failures++;
    MPS_TX_QUEUE_EXIT_CRITICAL();
    return MPS_TX_QUEUE_ERR_ALLOC;
  }

  if ((class_drops_oldest(route->tx_class) != 0U) &&
      (class_is_full(route->tx_class) != 0U) &&
      (mps_free_count(s_pool) == 0U) &&
      (drop_oldest_queued(route->tx_class) != MPS_TX_QUEUE_OK)) {
    MPS_TX_QUEUE_EXIT_CRITICAL();
    return MPS_TX_QUEUE_ERR_ALLOC;
  }

  if (mps_alloc(s_pool, &item.payload) != MPS_OK) {
    s_stats.alloc_failures++;
    MPS_TX_QUEUE_EXIT_CRITICAL();
    return MPS_TX_QUEUE_ERR_ALLOC;
  }

  if (len > 0U) {
    (void)memcpy(item.payload.ptr, data, len);
  }
  item.topic_id = route->topic_id;
  item.frame_type = route->frame_type;
  item.tx_class = route->tx_class;
  item.payload_len = (uint16_t)len;

  status = enqueue_item(&item);
  if (status != MPS_TX_QUEUE_OK) {
    (void)release_payload(&item);
  }

  MPS_TX_QUEUE_EXIT_CRITICAL();
  return status;
}

MPS_TxQueueStatus_t MPS_TxQueue_DequeueNext(MPS_TxQueueItem_t *out)
{
  MPS_TxQueueStatus_t status;

  if (out == NULL) {
    return MPS_TX_QUEUE_ERR_BAD_ARG;
  }

  MPS_TX_QUEUE_ENTER_CRITICAL();
  item_invalidate(out);
  status = dequeue_class(MPS_API_TX_CLASS_CONTROL, out);
  if (status != MPS_TX_QUEUE_ERR_EMPTY) {
    MPS_TX_QUEUE_EXIT_CRITICAL();
    return status;
  }

  status = dequeue_class(MPS_API_TX_CLASS_OTA, out);
  if (status != MPS_TX_QUEUE_ERR_EMPTY) {
    MPS_TX_QUEUE_EXIT_CRITICAL();
    return status;
  }

  status = dequeue_class(MPS_API_TX_CLASS_STATE, out);
  if (status != MPS_TX_QUEUE_ERR_EMPTY) {
    MPS_TX_QUEUE_EXIT_CRITICAL();
    return status;
  }

  status = dequeue_class(MPS_API_TX_CLASS_LOG, out);
  MPS_TX_QUEUE_EXIT_CRITICAL();
  return status;
}

MPS_TxQueueStatus_t MPS_TxQueue_ReleaseItem(MPS_TxQueueItem_t *item)
{
  MPS_TxQueueStatus_t status;

  MPS_TX_QUEUE_ENTER_CRITICAL();
  status = release_payload(item);
  MPS_TX_QUEUE_EXIT_CRITICAL();
  return status;
}

uint32_t MPS_TxQueue_Count(MPS_ApiTxClass_t tx_class)
{
  uint32_t *count = class_count(tx_class);
  uint32_t value;

  MPS_TX_QUEUE_ENTER_CRITICAL();
  value = (count != NULL) ? *count : 0U;
  MPS_TX_QUEUE_EXIT_CRITICAL();
  return value;
}

const MPS_TxQueueStats_t *MPS_TxQueue_GetStats(void)
{
  return &s_stats;
}
