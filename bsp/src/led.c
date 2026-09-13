#include "led.h"
#include "main.h"
#include "cmsis_os2.h"
#include <stdint.h>

#define LED_TASK_PERIOD_MS   (1000U)

static uint8_t s_d1_led_on;

void led_toggle(void)
{
    HAL_GPIO_TogglePin(sysLED_GPIO_Port, sysLED_Pin);
    osDelay(LED_TASK_PERIOD_MS);
}

void D1_LED_set(int8_t status)
{
    switch (status) {
        case 1:
            s_d1_led_on = 1U;
            HAL_GPIO_WritePin(BUG_LED_GPIO_Port, BUG_LED_Pin, GPIO_PIN_RESET);
            break;
        case 0:
            s_d1_led_on = 0U;
            HAL_GPIO_WritePin(BUG_LED_GPIO_Port, BUG_LED_Pin, GPIO_PIN_SET);
            break;
        case -1:
            s_d1_led_on = (s_d1_led_on == 0U) ? 1U : 0U;
            HAL_GPIO_WritePin(BUG_LED_GPIO_Port,
                              BUG_LED_Pin,
                              (s_d1_led_on != 0U) ? GPIO_PIN_RESET
                                                  : GPIO_PIN_SET);
            break;
        default:
            break;
    }
}
