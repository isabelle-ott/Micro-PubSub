#include "mps_router_task.h"
#include "mps_api_platform.h"
#include "mps_retained.h"
#include "mps_rx_policy.h"
#include "mps_topic.h"
#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"
#include <string.h>

#define MPS_ROUTER_TASK_STACK_WORDS  (512U)
#define MPS_ROUTER_TASK_PRIORITY     (2U)
#define MPS_ROUTER_RX_QUEUE_DEPTH    (4U)
#define MPS_ROUTER_SUB_QUEUE_DEPTH   (4U)
#define MPS_ROUTER_MAX_SUBSCRIPTIONS (8U)
#define MPS_ROUTER_IDLE_WAIT_MS      (50U)

typedef struct {
    uint16_t topic_id;
    const char *topic;
    MPS_SubscribeCallback_t callback;
    void *user;
} MPS_SubRequest_t;

typedef struct {
    uint8_t in_use;
    uint16_t topic_id;
    const char *topic;
    MPS_SubscribeCallback_t callback;
    void *user;
} MPS_Subscription_t;

static StaticTask_t s_router_task_buf;
static StackType_t s_router_task_stack[MPS_ROUTER_TASK_STACK_WORDS];
static TaskHandle_t s_router_task = NULL;

static StaticQueue_t s_router_rx_queue_buf;
static uint8_t s_router_rx_queue_storage[
    MPS_ROUTER_RX_QUEUE_DEPTH * sizeof(MPS_Frame_t)] __attribute__((aligned(4)));
static QueueHandle_t s_router_rx_queue = NULL;
static StaticQueue_t s_router_sub_queue_buf;
static uint8_t s_router_sub_queue_storage[
    MPS_ROUTER_SUB_QUEUE_DEPTH * sizeof(MPS_SubRequest_t)]
    __attribute__((aligned(4)));
static QueueHandle_t s_router_sub_queue = NULL;
static MPS_RouterTaskStats_t s_router_stats;
static MPS_Subscription_t s_subscriptions[MPS_ROUTER_MAX_SUBSCRIPTIONS];
static uint8_t s_router_retained_initialized;

static void router_task_entry(void *argument);
static void router_task_create_queue(void);
static void router_task_process_sub_requests(void);
static void router_task_apply_sub_request(const MPS_SubRequest_t *request);
static void router_task_dispatch_frame(const MPS_Frame_t *frame);
static void router_task_dispatch_subscribers(const MPS_Frame_t *frame);
static void router_task_deliver_retained(const MPS_SubRequest_t *request);
static void router_task_count_policy_error(MPS_RxPolicyError_t error);
static uint8_t router_task_make_room_for(MPS_RxPolicyClass_t incoming_class);

void MPS_RouterTask_Create(void)
{
    router_task_create_queue();

    if (s_router_retained_initialized == 0U) {
        MPS_Retained_Init();
        s_router_retained_initialized = 1U;
    }

    if (s_router_task != NULL) {
        return;
    }

    s_router_task = xTaskCreateStatic(router_task_entry,
                                      "mps_router",
                                      MPS_ROUTER_TASK_STACK_WORDS,
                                      NULL,
                                      MPS_ROUTER_TASK_PRIORITY,
                                      s_router_task_stack,
                                      &s_router_task_buf);
    configASSERT(s_router_task != NULL);
}

uint8_t MPS_RouterTask_PostFrame(const MPS_Frame_t *frame)
{
    MPS_RxPolicyClass_t incoming_class;
    MPS_RxPolicyError_t error;

    if ((frame == NULL) || (s_router_rx_queue == NULL)) {
        router_task_count_policy_error(MPS_RX_POLICY_ERROR_BAD_ARG);
        s_router_stats.dropped_frames++;
        return 0U;
    }

    if (MPS_RxPolicy_ClassifyFrame(frame, &incoming_class, &error) == 0U) {
        router_task_count_policy_error(error);
        s_router_stats.dropped_frames++;
        return 0U;
    }

    if (xQueueSend(s_router_rx_queue, frame, 0U) != pdPASS) {
        (void)router_task_make_room_for(incoming_class);
        if (xQueueSend(s_router_rx_queue, frame, 0U) != pdPASS) {
            s_router_stats.queue_full_drops++;
            s_router_stats.dropped_frames++;
            return 0U;
        }
    }

    return 1U;
}

uint32_t MPS_RouterTask_GetDroppedFrames(void)
{
    return s_router_stats.dropped_frames;
}

const MPS_RouterTaskStats_t *MPS_RouterTask_GetStats(void)
{
    return &s_router_stats;
}

int MPS_ApiPlatformSubscribe(const MPS_ApiTopicRoute_t *route,
                             MPS_SubscribeCallback_t callback,
                             void *user)
{
    MPS_SubRequest_t request;

    if ((route == NULL) || (callback == NULL) ||
        (MPS_Topic_IsKnown(route->topic_id) == 0U)) {
        return MPS_API_ERR_BAD_ARG;
    }

    router_task_create_queue();

    request.topic_id = route->topic_id;
    request.topic = route->canonical_topic;
    request.callback = callback;
    request.user = user;

    if (xQueueSend(s_router_sub_queue, &request, 0U) != pdPASS) {
        return MPS_API_ERR_BACKEND;
    }

    return MPS_API_OK;
}

static void router_task_entry(void *argument)
{
    MPS_Frame_t frame;

    (void)argument;

    for (;;) {
        router_task_process_sub_requests();

        if (xQueueReceive(s_router_rx_queue,
                          &frame,
                          pdMS_TO_TICKS(MPS_ROUTER_IDLE_WAIT_MS)) == pdPASS) {
            router_task_dispatch_frame(&frame);
        }
    }
}

static void router_task_create_queue(void)
{
    if (s_router_rx_queue != NULL) {
        return;
    }

    s_router_rx_queue = xQueueCreateStatic(MPS_ROUTER_RX_QUEUE_DEPTH,
                                           sizeof(MPS_Frame_t),
                                           s_router_rx_queue_storage,
                                           &s_router_rx_queue_buf);
    configASSERT(s_router_rx_queue != NULL);

    s_router_sub_queue = xQueueCreateStatic(MPS_ROUTER_SUB_QUEUE_DEPTH,
                                            sizeof(MPS_SubRequest_t),
                                            s_router_sub_queue_storage,
                                            &s_router_sub_queue_buf);
    configASSERT(s_router_sub_queue != NULL);
}

static void router_task_process_sub_requests(void)
{
    MPS_SubRequest_t request;

    while ((s_router_sub_queue != NULL) &&
           (xQueueReceive(s_router_sub_queue, &request, 0U) == pdPASS)) {
        router_task_apply_sub_request(&request);
    }
}

static void router_task_apply_sub_request(const MPS_SubRequest_t *request)
{
    uint32_t i;
    int32_t free_index = -1;

    if ((request == NULL) || (request->callback == NULL) ||
        (MPS_Topic_IsKnown(request->topic_id) == 0U)) {
        return;
    }

    for (i = 0U; i < MPS_ROUTER_MAX_SUBSCRIPTIONS; i++) {
        if (s_subscriptions[i].in_use != 0U) {
            if ((s_subscriptions[i].topic_id == request->topic_id) &&
                (s_subscriptions[i].callback == request->callback) &&
                (s_subscriptions[i].user == request->user)) {
                s_subscriptions[i].topic = request->topic;
                return;
            }
        } else if (free_index < 0) {
            free_index = (int32_t)i;
        }
    }

    if (free_index < 0) {
        return;
    }

    s_subscriptions[(uint32_t)free_index].in_use = 1U;
    s_subscriptions[(uint32_t)free_index].topic_id = request->topic_id;
    s_subscriptions[(uint32_t)free_index].topic = request->topic;
    s_subscriptions[(uint32_t)free_index].callback = request->callback;
    s_subscriptions[(uint32_t)free_index].user = request->user;

    router_task_deliver_retained(request);
}

static void router_task_dispatch_frame(const MPS_Frame_t *frame)
{
    MPS_RxPolicyClass_t rx_class;
    MPS_RxPolicyError_t error;

    if (MPS_RxPolicy_ClassifyFrame(frame, &rx_class, &error) == 0U) {
        router_task_count_policy_error(error);
        s_router_stats.dropped_frames++;
        return;
    }

    (void)MPS_Retained_UpdateFromFrame(frame);
    router_task_dispatch_subscribers(frame);
}

static void router_task_deliver_retained(const MPS_SubRequest_t *request)
{
    if (request == NULL) {
        return;
    }

    (void)MPS_Retained_DeliverToSubscriber(request->topic_id,
                                           request->topic,
                                           request->callback,
                                           request->user);
}

static void router_task_count_policy_error(MPS_RxPolicyError_t error)
{
    switch (error) {
    case MPS_RX_POLICY_ERROR_BAD_ARG:
        s_router_stats.bad_arg_frames++;
        break;
    case MPS_RX_POLICY_ERROR_BAD_PAYLOAD_LEN:
        s_router_stats.bad_payload_len_frames++;
        break;
    case MPS_RX_POLICY_ERROR_BAD_FRAME_TYPE:
        s_router_stats.bad_frame_type_frames++;
        break;
    case MPS_RX_POLICY_ERROR_BAD_TOPIC:
        s_router_stats.bad_topic_frames++;
        break;
    case MPS_RX_POLICY_ERROR_BAD_TYPE_TOPIC:
        s_router_stats.bad_type_topic_frames++;
        break;
    default:
        break;
    }
}

static uint8_t router_task_make_room_for(MPS_RxPolicyClass_t incoming_class)
{
    UBaseType_t queued_count;
    UBaseType_t index;
    MPS_Frame_t queued_frame;
    MPS_RxPolicyClass_t queued_class;
    MPS_RxPolicyError_t error;
    uint8_t dropped = 0U;

    if ((s_router_rx_queue == NULL) ||
        (incoming_class == MPS_RX_POLICY_CLASS_LOG) ||
        (incoming_class == MPS_RX_POLICY_CLASS_INVALID)) {
        return 0U;
    }

    queued_count = uxQueueMessagesWaiting(s_router_rx_queue);
    for (index = 0U; index < queued_count; index++) {
        if (xQueueReceive(s_router_rx_queue, &queued_frame, 0U) != pdPASS) {
            break;
        }

        if (MPS_RxPolicy_ClassifyFrame(&queued_frame,
                                       &queued_class,
                                       &error) == 0U) {
            router_task_count_policy_error(error);
            s_router_stats.dropped_frames++;
            dropped = 1U;
            continue;
        }

        if ((dropped == 0U) &&
            (MPS_RxPolicy_CanDropQueued(incoming_class, queued_class) != 0U)) {
            s_router_stats.dropped_frames++;
            if (queued_class == MPS_RX_POLICY_CLASS_LOG) {
                s_router_stats.qos_log_drops++;
            } else if (queued_class == MPS_RX_POLICY_CLASS_STATE) {
                s_router_stats.qos_state_drops++;
            }
            dropped = 1U;
            continue;
        }

        (void)xQueueSend(s_router_rx_queue, &queued_frame, 0U);
    }

    return dropped;
}

static void router_task_dispatch_subscribers(const MPS_Frame_t *frame)
{
    uint32_t i;

    if (frame == NULL) {
        return;
    }

    for (i = 0U; i < MPS_ROUTER_MAX_SUBSCRIPTIONS; i++) {
        if ((s_subscriptions[i].in_use != 0U) &&
            (s_subscriptions[i].topic_id == frame->topic_id) &&
            (s_subscriptions[i].callback != NULL)) {
            s_subscriptions[i].callback(s_subscriptions[i].topic,
                                        frame->payload,
                                        frame->payload_len,
                                        s_subscriptions[i].user);
        }
    }
}
