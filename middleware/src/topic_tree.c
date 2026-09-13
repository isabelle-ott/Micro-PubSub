#include "topic_tree.h"

#include <string.h>

#ifndef TEST
    #include "FreeRTOS.h"
    #include "task.h"
#endif

static TopicNode_t g_topic_pool[MAX_TOPICS];
static MemPool_t *g_topic_mem_pool = NULL;

typedef enum {
    DELIVERY_ACCEPTED = 0,
    DELIVERY_POLICY_DROP,
    DELIVERY_FAILED
} DeliveryStatus_t;

static bool _topic_name_valid(const char *topic_name)
{
    size_t i;

    if ((topic_name == NULL) || (topic_name[0] == '\0')) {
        return false;
    }

    for (i = 0u; i < TOPIC_NAME_MAX_LEN; i++) {
        if (topic_name[i] == '\0') {
            return true;
        }
    }

    return false;
}

static bool _qos_valid(QoS_Level_t qos)
{
    return (qos == QOS_LOG) || (qos == QOS_SENSOR) || (qos == QOS_CTRL);
}

static int32_t _find_topic_index_unlocked(const char *topic_name)
{
    uint32_t i;

    for (i = 0u; i < MAX_TOPICS; i++) {
        if (g_topic_pool[i].is_used &&
            (strncmp(topic_name, g_topic_pool[i].name, TOPIC_NAME_MAX_LEN) == 0)) {
            return (int32_t)i;
        }
    }

    return -1;
}

static bool _snapshot_task(const char *topic_name, QoS_Level_t *qos,
                           MpsQueue_t *queues, uint32_t *queue_count)
{
    int32_t index;
    uint32_t i;

    *queue_count = 0u;
    Mps_TaskEnterCritical();
    index = _find_topic_index_unlocked(topic_name);
    if (index >= 0) {
        TopicNode_t *topic = &g_topic_pool[(uint32_t)index];

        *qos = topic->qos;
        for (i = 0u; i < MAX_SUBSCRIBERS_PER_TOPIC; i++) {
            if (topic->subscribers[i].is_used && (topic->subscribers[i].queue != NULL)) {
                queues[*queue_count] = topic->subscribers[i].queue;
                (*queue_count)++;
            }
        }
    }
    Mps_TaskExitCritical();

    return index >= 0;
}

static bool _snapshot_isr(const char *topic_name, QoS_Level_t *qos,
                          MpsQueue_t *queues, uint32_t *queue_count)
{
    MpsIsrLockToken_t saved;
    int32_t index;
    uint32_t i;

    *queue_count = 0u;
    saved = Mps_EnterCriticalFromISR();
    index = _find_topic_index_unlocked(topic_name);
    if (index >= 0) {
        TopicNode_t *topic = &g_topic_pool[(uint32_t)index];

        *qos = topic->qos;
        for (i = 0u; i < MAX_SUBSCRIBERS_PER_TOPIC; i++) {
            if (topic->subscribers[i].is_used && (topic->subscribers[i].queue != NULL)) {
                queues[*queue_count] = topic->subscribers[i].queue;
                (*queue_count)++;
            }
        }
    }
    Mps_ExitCriticalFromISR(saved);

    return index >= 0;
}

static bool _lookup_qos_task(const char *topic_name, QoS_Level_t *qos)
{
    int32_t index;

    Mps_TaskEnterCritical();
    index = _find_topic_index_unlocked(topic_name);
    if (index >= 0) {
        *qos = g_topic_pool[(uint32_t)index].qos;
    }
    Mps_TaskExitCritical();

    return index >= 0;
}

static bool _replace_oldest_task(MpsQueue_t queue, const MpsHandle_t *replacement)
{
    MpsHandle_t evicted = MPS_HANDLE_INITIALIZER;
    bool evicted_owned = false;
    bool replaced = false;

    Mps_TaskEnterCritical();
    if (mps_os_queue_receive(queue, &evicted, 0u) == MPS_PASS) {
        evicted_owned = true;
        if (mps_os_queue_send(queue, replacement, 0u) == MPS_PASS) {
            replaced = true;
        } else if (mps_os_queue_send(queue, &evicted, 0u) == MPS_PASS) {
            evicted_owned = false;
        }
    }
    Mps_TaskExitCritical();

    if (evicted_owned) {
        (void)mps_free(g_topic_mem_pool, &evicted);
    }
    return replaced;
}

static bool _replace_oldest_isr(MpsQueue_t queue, const MpsHandle_t *replacement,
                                BaseType_t *higher_priority_task_woken)
{
    MpsHandle_t evicted = MPS_HANDLE_INITIALIZER;
    MpsIsrLockToken_t saved;
    bool evicted_owned = false;
    bool replaced = false;

    saved = Mps_EnterCriticalFromISR();
    if (mps_os_queue_receive_isr(queue, &evicted, higher_priority_task_woken) == MPS_PASS) {
        evicted_owned = true;
        if (mps_os_queue_send_isr(queue, replacement, higher_priority_task_woken) == MPS_PASS) {
            replaced = true;
        } else if (mps_os_queue_send_isr(queue, &evicted,
                                         higher_priority_task_woken) == MPS_PASS) {
            evicted_owned = false;
        }
    }
    Mps_ExitCriticalFromISR(saved);

    if (evicted_owned) {
        (void)mps_free_isr(g_topic_mem_pool, &evicted);
    }
    return replaced;
}

static DeliveryStatus_t _deliver_task(QoS_Level_t qos, MpsQueue_t queue,
                                      MpsHandle_t *payload)
{
    MpsHandle_t subscriber = *payload;
    uint32_t timeout = (qos == QOS_CTRL) ? MAX_CTRL_PUBLISH_WAIT_TICKS : 0u;

    if (mps_add_ref(g_topic_mem_pool, &subscriber) != MPS_OK) {
        return DELIVERY_FAILED;
    }

    if (mps_os_queue_send(queue, &subscriber, timeout) == MPS_PASS) {
        return DELIVERY_ACCEPTED;
    }

    if ((qos == QOS_SENSOR) && _replace_oldest_task(queue, &subscriber)) {
        return DELIVERY_ACCEPTED;
    }

    (void)mps_free(g_topic_mem_pool, &subscriber);
    return (qos == QOS_LOG) ? DELIVERY_POLICY_DROP : DELIVERY_FAILED;
}

static DeliveryStatus_t _deliver_isr(QoS_Level_t qos, MpsQueue_t queue,
                                     MpsHandle_t *payload,
                                     BaseType_t *higher_priority_task_woken)
{
    MpsHandle_t subscriber = *payload;

    if (mps_add_ref_isr(g_topic_mem_pool, &subscriber) != MPS_OK) {
        return DELIVERY_FAILED;
    }

    if (mps_os_queue_send_isr(queue, &subscriber, higher_priority_task_woken) == MPS_PASS) {
        return DELIVERY_ACCEPTED;
    }

    if ((qos == QOS_SENSOR) &&
        _replace_oldest_isr(queue, &subscriber, higher_priority_task_woken)) {
        return DELIVERY_ACCEPTED;
    }

    (void)mps_free_isr(g_topic_mem_pool, &subscriber);
    return (qos == QOS_LOG) ? DELIVERY_POLICY_DROP : DELIVERY_FAILED;
}

void TopicTree_Init(MemPool_t *pool_ptr)
{
    Mps_TaskEnterCritical();
    (void)memset(g_topic_pool, 0, sizeof(g_topic_pool));
    g_topic_mem_pool = pool_ptr;
    Mps_TaskExitCritical();
}

bool Topic_Register(const char *topic_name, QoS_Level_t qos)
{
    int32_t existing;
    int32_t free_index = -1;
    uint32_t i;
    bool result = false;

    if (!_topic_name_valid(topic_name) || !_qos_valid(qos)) {
        return false;
    }

    Mps_TaskEnterCritical();
    existing = _find_topic_index_unlocked(topic_name);
    if (existing >= 0) {
        result = (g_topic_pool[(uint32_t)existing].qos == qos);
    } else {
        for (i = 0u; i < MAX_TOPICS; i++) {
            if (!g_topic_pool[i].is_used) {
                free_index = (int32_t)i;
                break;
            }
        }

        if (free_index >= 0) {
            TopicNode_t *topic = &g_topic_pool[(uint32_t)free_index];
            size_t name_size = strlen(topic_name) + 1u;

            (void)memset(topic, 0, sizeof(*topic));
            (void)memcpy(topic->name, topic_name, name_size);
            topic->qos = qos;
            topic->is_used = true;
            result = true;
        }
    }
    Mps_TaskExitCritical();

    return result;
}

bool Topic_Subscribe(const char *topic_name, MpsQueue_t queue)
{
    int32_t index;
    int32_t free_index = -1;
    uint32_t i;
    bool result = false;

    if (!_topic_name_valid(topic_name) || (queue == NULL)) {
        return false;
    }

    Mps_TaskEnterCritical();
    index = _find_topic_index_unlocked(topic_name);
    if (index >= 0) {
        TopicNode_t *topic = &g_topic_pool[(uint32_t)index];

        for (i = 0u; i < MAX_SUBSCRIBERS_PER_TOPIC; i++) {
            if (topic->subscribers[i].is_used) {
                if (topic->subscribers[i].queue == queue) {
                    result = true;
                    break;
                }
            } else if (free_index < 0) {
                free_index = (int32_t)i;
            }
        }

        if (!result && (free_index >= 0)) {
            topic->subscribers[(uint32_t)free_index].queue = queue;
            topic->subscribers[(uint32_t)free_index].is_used = true;
            result = true;
        }
    }
    Mps_TaskExitCritical();

    return result;
}

bool Topic_Publish(const char *topic_name, MpsHandle_t *payload)
{
    MpsQueue_t queues[MAX_SUBSCRIBERS_PER_TOPIC];
    QoS_Level_t qos;
    uint32_t count;
    uint32_t i;
    bool delivered = true;

    if (!_topic_name_valid(topic_name) || (payload == NULL) || (payload->ptr == NULL) ||
        (g_topic_mem_pool == NULL)) {
        return false;
    }

    if (!_snapshot_task(topic_name, &qos, queues, &count)) {
        return false;
    }

    for (i = 0u; i < count; i++) {
        if (_deliver_task(qos, queues[i], payload) == DELIVERY_FAILED) {
            delivered = false;
        }
    }

    if (mps_free(g_topic_mem_pool, payload) != MPS_OK) {
        return false;
    }

    return delivered;
}

bool Topic_PublishFromISR(const char *topic_name, MpsHandle_t *payload,
                          BaseType_t *higher_priority_task_woken)
{
    MpsQueue_t queues[MAX_SUBSCRIBERS_PER_TOPIC];
    QoS_Level_t qos;
    uint32_t count;
    uint32_t i;
    bool delivered = true;

    if (!_topic_name_valid(topic_name) || (payload == NULL) || (payload->ptr == NULL) ||
        (g_topic_mem_pool == NULL)) {
        return false;
    }

    if (!_snapshot_isr(topic_name, &qos, queues, &count)) {
        return false;
    }

    for (i = 0u; i < count; i++) {
        if (_deliver_isr(qos, queues[i], payload, higher_priority_task_woken) ==
            DELIVERY_FAILED) {
            delivered = false;
        }
    }

    if (mps_free_isr(g_topic_mem_pool, payload) != MPS_OK) {
        return false;
    }

    return delivered;
}

MpsStatus_t Topic_AllocPayload(const char *topic_name, MpsHandle_t *out)
{
    QoS_Level_t qos;
    uint32_t retry_count = 0u;

    if ((g_topic_mem_pool == NULL) || !_topic_name_valid(topic_name) || (out == NULL)) {
        return MPS_ERR_INVALID;
    }

    if (!_lookup_qos_task(topic_name, &qos)) {
        return MPS_ERR_NOT_FOUND;
    }

    while (true) {
        MpsStatus_t status = mps_alloc(g_topic_mem_pool, out);

        if (status == MPS_OK) {
            return MPS_OK;
        }

        switch (qos) {
            case QOS_LOG:
            case QOS_SENSOR:
                return MPS_ERR_FULL;

            case QOS_CTRL:
                if (retry_count >= MAX_CTRL_ALLOC_RETRY) {
                    return MPS_ERR_FULL;
                }
                retry_count++;
#ifndef TEST
                vTaskDelay(pdMS_TO_TICKS(1u));
#endif
                break;

            default:
                return MPS_ERR_INVALID;
        }
    }
}
