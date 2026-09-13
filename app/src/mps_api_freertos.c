#include "mps_api.h"
#include "mps_api_platform.h"

#ifndef MPS_FREERTOS_USE_MIDDLEWARE_TX_QUEUE
#define MPS_FREERTOS_USE_MIDDLEWARE_TX_QUEUE (1U)
#endif

#if (MPS_FREERTOS_USE_MIDDLEWARE_TX_QUEUE != 0U)
#include "mem_pool.h"
#include "mps_tx_queue.h"
#endif

#if (!defined(TEST)) || (MPS_FREERTOS_USE_MIDDLEWARE_TX_QUEUE == 0U)
#include "mps_transport_task.h"
#endif

#if (MPS_FREERTOS_USE_MIDDLEWARE_TX_QUEUE != 0U)
static MemPool_t s_api_tx_pool;
static uint8_t s_api_platform_initialized;
#endif

void MPS_ApiPlatform_Init(void)
{
#if (MPS_FREERTOS_USE_MIDDLEWARE_TX_QUEUE != 0U)
  mps_init(&s_api_tx_pool);
  MPS_TxQueue_Init(&s_api_tx_pool);
  s_api_platform_initialized = 1U;
#endif
}

#if (MPS_FREERTOS_USE_MIDDLEWARE_TX_QUEUE == 0U)
static uint8_t api_to_transport_class(MPS_ApiTxClass_t api_class,
                                      MPS_TxClass_t *transport_class)
{
  if (transport_class == NULL) {
    return 0U;
  }

  switch (api_class) {
  case MPS_API_TX_CLASS_CONTROL:
    *transport_class = MPS_TX_CLASS_CONTROL;
    return 1U;
  case MPS_API_TX_CLASS_OTA:
    *transport_class = MPS_TX_CLASS_OTA;
    return 1U;
  case MPS_API_TX_CLASS_STATE:
    *transport_class = MPS_TX_CLASS_STATE;
    return 1U;
  case MPS_API_TX_CLASS_LOG:
    *transport_class = MPS_TX_CLASS_LOG;
    return 1U;
  default:
    return 0U;
  }
}
#endif

int MPS_ApiPlatformPublish(const MPS_ApiTopicRoute_t *route,
                           const void *data,
                           size_t len)
{
#if (MPS_FREERTOS_USE_MIDDLEWARE_TX_QUEUE != 0U)
  MPS_TxQueueStatus_t status;

  if ((s_api_platform_initialized == 0U) ||
      (route == NULL) ||
      ((data == NULL) && (len > 0U))) {
    return MPS_API_ERR_BAD_ARG;
  }

  status = MPS_TxQueue_Publish(route, data, len);
  if (status != MPS_TX_QUEUE_OK) {
    return MPS_API_ERR_BACKEND;
  }

#ifndef TEST
  if (MPS_TransportTask_GetHandle() != NULL) {
    xTaskNotifyGive(MPS_TransportTask_GetHandle());
  }
#endif

  return MPS_API_OK;
#else
  MPS_TxClass_t tx_class;

  if ((route == NULL) ||
      ((data == NULL) && (len > 0U)) ||
      (len > MPS_TRANSPORT_TASK_MAX_MSG_SIZE) ||
      (api_to_transport_class(route->tx_class, &tx_class) == 0U)) {
    return MPS_API_ERR_BAD_ARG;
  }

  return (MCU_PublishClass(tx_class,
                           route->frame_type,
                           route->topic_id,
                           data,
                           len) == 0)
             ? MPS_API_OK
             : MPS_API_ERR_BACKEND;
#endif
}
