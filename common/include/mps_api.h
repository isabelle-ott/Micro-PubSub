#ifndef __MPS_API_H__
#define __MPS_API_H__

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MPS_API_MAX_PAYLOAD_LEN (4096U)

typedef enum {
  MPS_API_OK = 0,
  MPS_API_ERR_BAD_ARG = -1,
  MPS_API_ERR_UNKNOWN_TOPIC = -2,
  MPS_API_ERR_TOO_LARGE = -3,
  MPS_API_ERR_BACKEND = -4
} MPS_ApiResult_t;

typedef void (*MPS_SubscribeCallback_t)(const char *topic,
                                        const void *data,
                                        size_t len,
                                        void *user);

int MPS_Publish(const char *topic, const void *data, size_t len);
int MPS_Subscribe(const char *topic, MPS_SubscribeCallback_t callback, void *user);

#ifdef __cplusplus
}
#endif

#endif /* __MPS_API_H__ */
