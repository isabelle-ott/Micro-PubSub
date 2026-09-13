#include "mps_api.h"
#include "mps_api_platform.h"
#include "mps_topic_catalog.h"

#include <stddef.h>

#if defined(__GNUC__) || defined(__clang__)
#define MPS_API_WEAK __attribute__((weak))
#else
#define MPS_API_WEAK
#endif

uint8_t MPS_ApiResolveTopic(const char *topic, MPS_ApiTopicRoute_t *route)
{
  const MPS_TopicCatalogEntry_t *entry;

  if ((topic == NULL) || (topic[0] == '\0') || (route == NULL)) {
    return 0U;
  }

  entry = MPS_TopicCatalog_ResolvePath(topic);
  if (entry == NULL) {
    return 0U;
  }

  route->canonical_topic = entry->path;
  route->topic_id = entry->topic_id;
  route->tx_class = entry->tx_class;
  route->frame_type = entry->frame_type;
  return 1U;
}

int MPS_Publish(const char *topic, const void *data, size_t len)
{
  MPS_ApiTopicRoute_t route;

  if ((topic == NULL) || ((data == NULL) && (len > 0U))) {
    return MPS_API_ERR_BAD_ARG;
  }
  if (len > MPS_API_MAX_PAYLOAD_LEN) {
    return MPS_API_ERR_TOO_LARGE;
  }
  if (MPS_ApiResolveTopic(topic, &route) == 0U) {
    return MPS_API_ERR_UNKNOWN_TOPIC;
  }

  return MPS_ApiPlatformPublish(&route, data, len);
}

int MPS_Subscribe(const char *topic,
                  MPS_SubscribeCallback_t callback,
                  void *user)
{
  MPS_ApiTopicRoute_t route;

  if ((topic == NULL) || (callback == NULL)) {
    return MPS_API_ERR_BAD_ARG;
  }
  if (MPS_ApiResolveTopic(topic, &route) == 0U) {
    return MPS_API_ERR_UNKNOWN_TOPIC;
  }

  return MPS_ApiPlatformSubscribe(&route, callback, user);
}

MPS_API_WEAK void MPS_ApiPlatform_Init(void)
{
}

MPS_API_WEAK int MPS_ApiPlatformPublish(const MPS_ApiTopicRoute_t *route,
                                        const void *data,
                                        size_t len)
{
  (void)route;
  (void)data;
  (void)len;
  return MPS_API_ERR_BACKEND;
}

MPS_API_WEAK int MPS_ApiPlatformSubscribe(const MPS_ApiTopicRoute_t *route,
                                          MPS_SubscribeCallback_t callback,
                                          void *user)
{
  (void)route;
  (void)callback;
  (void)user;
  return MPS_API_ERR_BACKEND;
}
