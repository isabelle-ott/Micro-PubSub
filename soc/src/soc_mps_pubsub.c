#include "soc_mps_pubsub.h"

#include "mps_topic_catalog.h"

#include <string.h>

typedef struct {
  uint8_t in_use;
  MPS_ApiTopicRoute_t route;
  MPS_SubscribeCallback_t callback;
  void *user;
} SocSubscription_t;

static uint8_t s_initialized;
static SocSubscription_t s_subscribers[SOC_MPS_MAX_SUBSCRIBERS];

static SocMpsPubSubStatus_t map_tx_queue_status(MPS_TxQueueStatus_t status)
{
  switch (status) {
  case MPS_TX_QUEUE_OK:
    return SOC_MPS_PUBSUB_OK;
  case MPS_TX_QUEUE_ERR_BAD_ARG:
    return SOC_MPS_PUBSUB_ERR_BAD_ARG;
  case MPS_TX_QUEUE_ERR_FULL:
    return SOC_MPS_PUBSUB_ERR_BACKPRESSURE;
  case MPS_TX_QUEUE_ERR_ALLOC:
    return SOC_MPS_PUBSUB_ERR_ALLOC;
  case MPS_TX_QUEUE_ERR_EMPTY:
    return SOC_MPS_PUBSUB_ERR_EMPTY;
  default:
    return SOC_MPS_PUBSUB_ERR_BAD_ARG;
  }
}

static uint8_t routes_match_frame(const MPS_ApiTopicRoute_t *route,
                                  uint16_t topic_id,
                                  uint8_t frame_type)
{
  if (route == NULL) {
    return 0U;
  }

  return ((route->topic_id == topic_id) && (route->frame_type == frame_type))
             ? 1U
             : 0U;
}

SocMpsPubSubStatus_t soc_mps_pubsub_init(MemPool_t *tx_pool)
{
  if (tx_pool == NULL) {
    return SOC_MPS_PUBSUB_ERR_BAD_ARG;
  }

  MPS_TxQueue_Init(tx_pool);
  (void)memset(s_subscribers, 0, sizeof(s_subscribers));
  s_initialized = 1U;
  return SOC_MPS_PUBSUB_OK;
}

SocMpsPubSubStatus_t soc_publish(const char *topic,
                                  const void *data,
                                  size_t len)
{
  MPS_ApiTopicRoute_t route;

  if ((s_initialized == 0U) || (topic == NULL) ||
      ((data == NULL) && (len > 0U))) {
    return SOC_MPS_PUBSUB_ERR_BAD_ARG;
  }

  if (len > MPS_API_MAX_PAYLOAD_LEN) {
    return SOC_MPS_PUBSUB_ERR_TOO_LARGE;
  }

  if (MPS_ApiResolveTopic(topic, &route) == 0U) {
    return SOC_MPS_PUBSUB_ERR_UNKNOWN_TOPIC;
  }

  return map_tx_queue_status(MPS_TxQueue_Publish(&route, data, len));
}

SocMpsPubSubStatus_t soc_subscribe(const char *topic,
                                    MPS_SubscribeCallback_t callback,
                                    void *user)
{
  MPS_ApiTopicRoute_t route;
  uint32_t i;

  if ((s_initialized == 0U) || (topic == NULL) || (callback == NULL)) {
    return SOC_MPS_PUBSUB_ERR_BAD_ARG;
  }

  if (MPS_ApiResolveTopic(topic, &route) == 0U) {
    return SOC_MPS_PUBSUB_ERR_UNKNOWN_TOPIC;
  }

  for (i = 0U; i < SOC_MPS_MAX_SUBSCRIBERS; i++) {
    if (s_subscribers[i].in_use == 0U) {
      s_subscribers[i].in_use = 1U;
      s_subscribers[i].route = route;
      s_subscribers[i].callback = callback;
      s_subscribers[i].user = user;
      return SOC_MPS_PUBSUB_OK;
    }
  }

  return SOC_MPS_PUBSUB_ERR_FULL;
}

SocMpsPubSubStatus_t soc_dispatch_rx(uint16_t topic_id,
                                      uint8_t frame_type,
                                      const void *data,
                                      size_t len)
{
  const MPS_TopicCatalogEntry_t *entry;
  uint32_t i;
  uint8_t dispatched = 0U;

  if ((s_initialized == 0U) || ((data == NULL) && (len > 0U))) {
    return SOC_MPS_PUBSUB_ERR_BAD_ARG;
  }

  entry = MPS_TopicCatalog_FindByFrame(topic_id, frame_type);
  if (entry == NULL) {
    return SOC_MPS_PUBSUB_ERR_UNKNOWN_TOPIC;
  }

  for (i = 0U; i < SOC_MPS_MAX_SUBSCRIBERS; i++) {
    if ((s_subscribers[i].in_use != 0U) &&
        (routes_match_frame(&s_subscribers[i].route,
                            topic_id,
                            frame_type) != 0U)) {
      s_subscribers[i].callback(entry->path,
                                data,
                                len,
                                s_subscribers[i].user);
      dispatched = 1U;
    }
  }

  return (dispatched != 0U) ? SOC_MPS_PUBSUB_OK
                            : SOC_MPS_PUBSUB_ERR_UNKNOWN_TOPIC;
}

SocMpsPubSubStatus_t soc_tx_dequeue_next(MPS_TxQueueItem_t *out)
{
  if ((s_initialized == 0U) || (out == NULL)) {
    return SOC_MPS_PUBSUB_ERR_BAD_ARG;
  }

  return map_tx_queue_status(MPS_TxQueue_DequeueNext(out));
}

SocMpsPubSubStatus_t soc_tx_release_item(MPS_TxQueueItem_t *item)
{
  if ((s_initialized == 0U) || (item == NULL)) {
    return SOC_MPS_PUBSUB_ERR_BAD_ARG;
  }

  return map_tx_queue_status(MPS_TxQueue_ReleaseItem(item));
}

uint32_t soc_tx_count(MPS_ApiTxClass_t tx_class)
{
  if (s_initialized == 0U) {
    return 0U;
  }

  return MPS_TxQueue_Count(tx_class);
}

const MPS_TxQueueStats_t *soc_tx_stats(void)
{
  if (s_initialized == 0U) {
    return NULL;
  }

  return MPS_TxQueue_GetStats();
}
