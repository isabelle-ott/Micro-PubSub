#include "mps_api.h"
#include "mps_api_platform.h"
#include "mps_mock_data.h"
#include "mps_protocol.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define TEST_ASSERT(expr)                                                     \
  do {                                                                        \
    if (!(expr)) {                                                            \
      printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);                 \
      return 1;                                                               \
    }                                                                         \
  } while (0)

static MPS_ApiTopicRoute_t s_publish_route;
static const void *s_publish_data;
static size_t s_publish_len;
static MPS_ApiTopicRoute_t s_subscribe_route;
static MPS_SubscribeCallback_t s_subscribe_callback;
static void *s_subscribe_user;

int MPS_ApiPlatformPublish(const MPS_ApiTopicRoute_t *route,
                           const void *data,
                           size_t len)
{
  if (route == NULL) {
    return MPS_API_ERR_BAD_ARG;
  }

  s_publish_route = *route;
  s_publish_data = data;
  s_publish_len = len;
  return MPS_API_OK;
}

int MPS_ApiPlatformSubscribe(const MPS_ApiTopicRoute_t *route,
                             MPS_SubscribeCallback_t callback,
                             void *user)
{
  if ((route == NULL) || (callback == NULL)) {
    return MPS_API_ERR_BAD_ARG;
  }

  s_subscribe_route = *route;
  s_subscribe_callback = callback;
  s_subscribe_user = user;
  return MPS_API_OK;
}

static void ResetCapture(void)
{
  memset(&s_publish_route, 0, sizeof(s_publish_route));
  s_publish_data = NULL;
  s_publish_len = 0U;
  memset(&s_subscribe_route, 0, sizeof(s_subscribe_route));
  s_subscribe_callback = NULL;
  s_subscribe_user = NULL;
}

static void DummyCallback(const char *topic,
                          const void *data,
                          size_t len,
                          void *user)
{
  (void)topic;
  (void)data;
  (void)len;
  (void)user;
}

static int AssertRouteMatchesSpec(const MPS_ApiTopicRoute_t *route,
                                  const MPS_MockFrameSpec_t *spec)
{
  TEST_ASSERT(route != NULL);
  TEST_ASSERT(spec != NULL);
  TEST_ASSERT(route->topic_id == spec->topic_id);
  TEST_ASSERT(route->tx_class == spec->tx_class);
  TEST_ASSERT(route->frame_type == spec->frame_type);
  TEST_ASSERT(strcmp(route->canonical_topic, spec->topic_path) == 0);
  return 0;
}

static int TestPublishRoutesByTopicName(void)
{
  const MPS_MockFrameSpec_t *scenarios = NULL;
  MPS_Frame_t frame;
  size_t count = 0U;
  size_t i;

  MPS_MockData_GetDefaultScenarios(&scenarios, &count);
  TEST_ASSERT(scenarios != NULL);

  for (i = 0U; i < count; i++) {
    if (scenarios[i].id == MPS_MOCK_FRAME_UNKNOWN_TOPIC) {
      continue;
    }

    ResetCapture();
    TEST_ASSERT(MPS_MockData_BuildFrame(scenarios[i].id, &frame) != 0U);
    TEST_ASSERT(MPS_Publish(scenarios[i].topic_path,
                            frame.payload,
                            frame.payload_len) == MPS_API_OK);
    TEST_ASSERT(AssertRouteMatchesSpec(&s_publish_route, &scenarios[i]) == 0);
    TEST_ASSERT(s_publish_data == frame.payload);
    TEST_ASSERT(s_publish_len == frame.payload_len);
  }

  return 0;
}

static int TestPublishRejectsBadInputs(void)
{
  uint8_t payload[1] = {0U};

  TEST_ASSERT(MPS_Publish(NULL, payload, sizeof(payload)) ==
              MPS_API_ERR_BAD_ARG);
  TEST_ASSERT(MPS_Publish("/sensor", NULL, sizeof(payload)) ==
              MPS_API_ERR_BAD_ARG);
  TEST_ASSERT(MPS_Publish("/unknown", payload, sizeof(payload)) ==
              MPS_API_ERR_UNKNOWN_TOPIC);
  TEST_ASSERT(MPS_Publish("/sensor", payload,
                          (size_t)MPS_API_MAX_PAYLOAD_LEN + 1U) ==
              MPS_API_ERR_TOO_LARGE);

  return 0;
}

static int TestSubscribeRoutesByTopicName(void)
{
  const MPS_MockFrameSpec_t *scenarios = NULL;
  size_t count = 0U;
  size_t i;
  int user_value = 17;

  MPS_MockData_GetDefaultScenarios(&scenarios, &count);
  TEST_ASSERT(scenarios != NULL);

  for (i = 0U; i < count; i++) {
    if (scenarios[i].id == MPS_MOCK_FRAME_UNKNOWN_TOPIC) {
      continue;
    }

    ResetCapture();
    TEST_ASSERT(MPS_Subscribe(scenarios[i].topic_path,
                              DummyCallback,
                              &user_value) == MPS_API_OK);
    TEST_ASSERT(AssertRouteMatchesSpec(&s_subscribe_route, &scenarios[i]) == 0);
    TEST_ASSERT(s_subscribe_callback == DummyCallback);
    TEST_ASSERT(s_subscribe_user == &user_value);
  }

  TEST_ASSERT(MPS_Subscribe(NULL, DummyCallback, NULL) ==
              MPS_API_ERR_BAD_ARG);
  TEST_ASSERT(MPS_Subscribe("/sensor", NULL, NULL) ==
              MPS_API_ERR_BAD_ARG);
  TEST_ASSERT(MPS_Subscribe("/not/registered", DummyCallback, NULL) ==
              MPS_API_ERR_UNKNOWN_TOPIC);

  return 0;
}

int main(void)
{
  TEST_ASSERT(TestPublishRoutesByTopicName() == 0);
  TEST_ASSERT(TestPublishRejectsBadInputs() == 0);
  TEST_ASSERT(TestSubscribeRoutesByTopicName() == 0);

  printf("PASS test_mps_api\n");
  return 0;
}
