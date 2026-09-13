#ifndef TOPIC_TREE_H
#define TOPIC_TREE_H

#include "mem_pool.h"

#include <stdbool.h>
#include <stdint.h>

/* OS adaptation --------------------------------------------------------- */
#ifdef TEST
    typedef void *MpsQueue_t;
    typedef long BaseType_t;
    typedef unsigned long MpsIsrLockToken_t;

    #define MPS_PASS 1

    int mps_os_queue_send(MpsQueue_t queue, const void *item, uint32_t timeout);
    int mps_os_queue_receive(MpsQueue_t queue, void *item, uint32_t timeout);
    int mps_os_queue_send_isr(MpsQueue_t queue, const void *item,
                              BaseType_t *higher_priority_task_woken);
    int mps_os_queue_receive_isr(MpsQueue_t queue, void *item,
                                 BaseType_t *higher_priority_task_woken);

    #define Mps_TaskEnterCritical() do { } while (0)
    #define Mps_TaskExitCritical() do { } while (0)
    #define Mps_EnterCriticalFromISR() (0ul)
    #define Mps_ExitCriticalFromISR(x) do { (void)(x); } while (0)
#else
    #include "FreeRTOS.h"
    #include "queue.h"
    #include "task.h"

    typedef QueueHandle_t MpsQueue_t;
    typedef UBaseType_t MpsIsrLockToken_t;

    #define MPS_PASS pdPASS
    #define mps_os_queue_send(q, item, timeout) xQueueSend((q), (item), (timeout))
    #define mps_os_queue_receive(q, item, timeout) xQueueReceive((q), (item), (timeout))
    #define mps_os_queue_send_isr(q, item, woken) xQueueSendFromISR((q), (item), (woken))
    #define mps_os_queue_receive_isr(q, item, woken) xQueueReceiveFromISR((q), (item), (woken))
    #define Mps_TaskEnterCritical() taskENTER_CRITICAL()
    #define Mps_TaskExitCritical() taskEXIT_CRITICAL()
    #define Mps_EnterCriticalFromISR() taskENTER_CRITICAL_FROM_ISR()
    #define Mps_ExitCriticalFromISR(x) taskEXIT_CRITICAL_FROM_ISR(x)
#endif

/* Capacity and QoS configuration --------------------------------------- */
#define MAX_TOPICS 16u
#define MAX_SUBSCRIBERS_PER_TOPIC 8u
#define TOPIC_NAME_MAX_LEN 32u

/** Maximum number of 1 ms retry delays when a control payload cannot allocate. */
#define MAX_CTRL_ALLOC_RETRY 10u

/** Maximum queue-send wait in ticks for task-context control delivery. */
#define MAX_CTRL_PUBLISH_WAIT_TICKS 10u

typedef enum {
    /** Drop this delivery if no memory or subscriber queue capacity is available. */
    QOS_LOG = 0,
    /**
     * On a full subscriber queue, replace its oldest queued handle with the latest.
     * A sensor subscriber queue must be dedicated to one sensor topic because queue
     * entries contain handles rather than topic identifiers.
     */
    QOS_SENSOR,
    /**
     * Retry allocation briefly and wait briefly on task-context queue delivery.
     * ISR publication never waits and reports failure if a queue is full.
     */
    QOS_CTRL
} QoS_Level_t;

typedef struct {
    bool is_used;
    MpsQueue_t queue;
} SubscriberNode_t;

typedef struct {
    bool is_used;
    char name[TOPIC_NAME_MAX_LEN];
    QoS_Level_t qos;
    SubscriberNode_t subscribers[MAX_SUBSCRIBERS_PER_TOPIC];
} TopicNode_t;

/**
 * Reset the registry and bind the memory pool. This function must run during
 * initialization, before task or ISR publication starts.
 */
void TopicTree_Init(MemPool_t *pool_ptr);

/** Register a topic from task context. Re-registration requires identical QoS. */
bool Topic_Register(const char *topic_name, QoS_Level_t qos);

/** Add a queue subscriber from task context; duplicate subscriptions are idempotent. */
bool Topic_Subscribe(const char *topic_name, MpsQueue_t queue);

/**
 * Publish in task context. Once the topic is found, this function always consumes
 * the publisher's handle, including when delivery reports failure.
 */
bool Topic_Publish(const char *topic_name, MpsHandle_t *payload);

/**
 * Publish in ISR context. Once the topic is found, this function always consumes
 * the publisher's handle. No control-queue wait is performed from an ISR.
 */
bool Topic_PublishFromISR(const char *topic_name, MpsHandle_t *payload,
                          BaseType_t *higher_priority_task_woken);

/** Allocate one payload for a previously registered topic in task context. */
MpsStatus_t Topic_AllocPayload(const char *topic_name, MpsHandle_t *out);

#endif /* TOPIC_TREE_H */
