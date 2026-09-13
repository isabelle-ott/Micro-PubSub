#ifndef SOC_MPS_PUBSUB_H
#define SOC_MPS_PUBSUB_H

#include "mem_pool.h"
#include "mps_api.h"
#include "mps_api_platform.h"
#include "mps_tx_queue.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef SOC_MPS_MAX_SUBSCRIBERS
#define SOC_MPS_MAX_SUBSCRIBERS 8U
#endif

typedef enum {
  SOC_MPS_PUBSUB_OK = 0,
  SOC_MPS_PUBSUB_ERR_BAD_ARG = -1,
  SOC_MPS_PUBSUB_ERR_UNKNOWN_TOPIC = -2,
  SOC_MPS_PUBSUB_ERR_TOO_LARGE = -3,
  SOC_MPS_PUBSUB_ERR_BACKPRESSURE = -4,
  SOC_MPS_PUBSUB_ERR_ALLOC = -5,
  SOC_MPS_PUBSUB_ERR_EMPTY = -6,
  SOC_MPS_PUBSUB_ERR_FULL = -7
} SocMpsPubSubStatus_t;

SocMpsPubSubStatus_t soc_mps_pubsub_init(MemPool_t *tx_pool);
SocMpsPubSubStatus_t soc_publish(const char *topic,
                                  const void *data,
                                  size_t len);
SocMpsPubSubStatus_t soc_subscribe(const char *topic,
                                    MPS_SubscribeCallback_t callback,
                                    void *user);
SocMpsPubSubStatus_t soc_dispatch_rx(uint16_t topic_id,
                                      uint8_t frame_type,
                                      const void *data,
                                      size_t len);
SocMpsPubSubStatus_t soc_tx_dequeue_next(MPS_TxQueueItem_t *out);
SocMpsPubSubStatus_t soc_tx_release_item(MPS_TxQueueItem_t *item);
uint32_t soc_tx_count(MPS_ApiTxClass_t tx_class);
const MPS_TxQueueStats_t *soc_tx_stats(void);

#ifdef __cplusplus
}
#endif

#endif /* SOC_MPS_PUBSUB_H */
