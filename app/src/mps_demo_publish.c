#include "mps_demo_publish.h"
#include "mps_api.h"
#include "FreeRTOS.h"
#include "portmacro.h"
#include "task.h"
#include <string.h>
#include <stdint.h>

#define DEMO_PUB_STACK_WORDS (512)
#define DEMO_PUB_PRIORITY (2)
#define DEMO_PUB_PERIOD_MS (1000)  //发布的周期

static StaticTask_t s_demo_pub_task_buf;
static  StackType_t s_demo_pub_stack[DEMO_PUB_STACK_WORDS];
static  TaskHandle_t s_demo_pub_task = NULL;
static  uint32_t s_demo_seq;

//通过位移运算将32位整数转换为大端字节序
static void put_be32(uint8_t out[4], uint32_t value)
{
    out[0] = (uint8_t)((value >> 24) & 0xFFU);
    out[1] = (uint8_t)((value >> 16) & 0xFFU);
    out[2] = (uint8_t)((value >> 8) & 0xFFU);
    out[3] = (uint8_t)(value & 0xFFU);  
}

static void demo_publish_task(void *argument)
{
    (void)argument;

    for(;;){
        uint8_t payload[16];
        memcpy(payload, "sensor:",7U);
        put_be32(&payload[7], s_demo_seq);
        payload[11] = 25U;
        payload[12] = 80U;
        payload[13] = 0U;
        payload[14] = 0U;
        payload[15] = 0U;
        (void)MPS_Publish("/sensor", payload, sizeof(payload));
        s_demo_seq++;
        vTaskDelay(pdMS_TO_TICKS(DEMO_PUB_PERIOD_MS));
    }
}

void MPS_DemoPbulish_TaskStart(void)
{
    if (s_demo_pub_task != NULL) {
        return;
    }
    s_demo_pub_task = xTaskCreateStatic(demo_publish_task,
                                        "demo_publish_task",
                                        DEMO_PUB_STACK_WORDS,
                                        NULL,
                                        DEMO_PUB_PRIORITY,
                                        s_demo_pub_stack,
                                        &s_demo_pub_task_buf);
    configASSERT(s_demo_pub_task != NULL);
}
