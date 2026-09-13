#include "mps_mvp_router.h"
#include "mps_api.h"
#include "mps_error_log.h"
#include "mps_ota_topic_adapter.h"
#include "mps_topic.h"
#include "led.h"
#include "FreeRTOS.h"
#include "task.h"
#include "usart_log.h"
#include <string.h>
#include <stdint.h>

#define MPS_MVP_ROUTER_UNKNOWN_CMD (-1)

typedef enum {
    MPS_CONTROL_CMD_UNKNOWN = 0,
    MPS_CONTROL_CMD_LED_ON,
    MPS_CONTROL_CMD_LED_OFF,
    MPS_CONTROL_CMD_LED_TOGGLE
} MPS_ControlCommand_t;

static void mvp_router_log_error(const char *event, int result)
{
    MPS_ErrorLog_Record(event, result, (uint32_t)xTaskGetTickCount());
}

static uint8_t control_ascii_lower(uint8_t value)
{
    if ((value >= (uint8_t)'A') && (value <= (uint8_t)'Z')) {
        return (uint8_t)(value + ((uint8_t)'a' - (uint8_t)'A'));
    }

    return value;
}

static uint8_t control_is_space(uint8_t value)
{
    return ((value == (uint8_t)' ') || (value == (uint8_t)'\t') ||
            (value == (uint8_t)'\r') || (value == (uint8_t)'\n')) ? 1U : 0U;
}

static uint8_t control_token_equals(const uint8_t *payload,
                                    size_t len,
                                    size_t offset,
                                    const char *token)
{
    size_t i = 0U;

    if ((payload == NULL) || (token == NULL)) {
        return 0U;
    }

    while (token[i] != '\0') {
        if (((offset + i) >= len) ||
            (control_ascii_lower(payload[offset + i]) !=
             (uint8_t)token[i])) {
            return 0U;
        }
        i++;
    }

    return (((offset + i) == len) ||
            (control_is_space(payload[offset + i]) != 0U)) ? 1U : 0U;
}

static MPS_ControlCommand_t control_parse_command(const uint8_t *payload,
                                                  size_t len)
{
    size_t offset = 0U;

    if ((payload == NULL) || (len == 0U)) {
        return MPS_CONTROL_CMD_UNKNOWN;
    }

    while ((offset < len) && (control_is_space(payload[offset]) != 0U)) {
        offset++;
    }
    if (offset >= len) {
        return MPS_CONTROL_CMD_UNKNOWN;
    }

    if (payload[offset] == (uint8_t)'1') {
        return MPS_CONTROL_CMD_LED_ON;
    }
    if (payload[offset] == (uint8_t)'0') {
        return MPS_CONTROL_CMD_LED_OFF;
    }
    if ((control_ascii_lower(payload[offset]) == (uint8_t)'t') &&
        (((offset + 1U) == len) ||
         (control_is_space(payload[offset + 1U]) != 0U))) {
        return MPS_CONTROL_CMD_LED_TOGGLE;
    }

    if (control_token_equals(payload, len, offset, "on") != 0U) {
        return MPS_CONTROL_CMD_LED_ON;
    }
    if (control_token_equals(payload, len, offset, "off") != 0U) {
        return MPS_CONTROL_CMD_LED_OFF;
    }
    if (control_token_equals(payload, len, offset, "toggle") != 0U) {
        return MPS_CONTROL_CMD_LED_TOGGLE;
    }

    if (control_token_equals(payload, len, offset, "led") != 0U) {
        offset += 3U;
        while ((offset < len) && (control_is_space(payload[offset]) != 0U)) {
            offset++;
        }

        if (control_token_equals(payload, len, offset, "on") != 0U) {
            return MPS_CONTROL_CMD_LED_ON;
        }
        if (control_token_equals(payload, len, offset, "off") != 0U) {
            return MPS_CONTROL_CMD_LED_OFF;
        }
        if (control_token_equals(payload, len, offset, "toggle") != 0U) {
            return MPS_CONTROL_CMD_LED_TOGGLE;
        }
    }

    return MPS_CONTROL_CMD_UNKNOWN;
}

static void control_led_callback(const char *topic,
                                 const void *data,
                                 size_t len,
                                 void *user)
{
    const uint8_t *payload = (const uint8_t *)data;
    MPS_ControlCommand_t command;

    (void)topic;
    (void)user;

    if ((payload == NULL) || (len == 0U)) {
        return;
    }

    command = control_parse_command(payload, len);
    switch (command) {
    case MPS_CONTROL_CMD_LED_ON:
        D1_LED_set(1);
        xxx_print_log_f("[MPS][RX] control LED on\r\n");
        break;
    case MPS_CONTROL_CMD_LED_OFF:
        D1_LED_set(0);
        xxx_print_log_f("[MPS][RX] control LED off\r\n");
        break;
    case MPS_CONTROL_CMD_LED_TOGGLE:
        D1_LED_set(-1);
        xxx_print_log_f("[MPS][RX] control LED toggle\r\n");
        break;
    case MPS_CONTROL_CMD_UNKNOWN:
    default:
        mvp_router_log_error("control_unknown", MPS_MVP_ROUTER_UNKNOWN_CMD);
        break;
    }
}

static void ota_ctrl_callback(const char *topic,
                              const void *data,
                              size_t len,
                              void *user)
{
    MPS_Frame_t frame;

    (void)topic;
    (void)user;

    if ((data == NULL) || (len > MPS_FRAME_PAYLOAD_SIZE)) {
        return;
    }

    memset(&frame, 0, sizeof(frame));
    frame.magic_word = MPS_MAGIC_WORD;
    frame.version = MPS_PROTOCOL_VERSION;
    frame.frame_type = MPS_FRAME_TYPE_OTA_CTRL;
    frame.topic_id = MPS_TOPIC_OTA_CTRL;
    frame.payload_len = (uint16_t)len;
    if (len != 0U) {
        memcpy(frame.payload, data, len);
    }

    MPS_OtaTopicAdapterResult_t status = MPS_OtaTopicAdapter_HandleFrame(&frame);
    if (status != MPS_OTA_TOPIC_ADAPTER_OK) {
        mvp_router_log_error("ota_ctrl_failed", (int)status);
    }
}

static void ota_chunk_callback(const char *topic,
                               const void *data,
                               size_t len,
                               void *user)
{
    MPS_Frame_t frame;

    (void)topic;
    (void)user;

    if ((data == NULL) || (len > MPS_FRAME_PAYLOAD_SIZE)) {
        return;
    }

    memset(&frame, 0, sizeof(frame));
    frame.magic_word = MPS_MAGIC_WORD;
    frame.version = MPS_PROTOCOL_VERSION;
    frame.frame_type = MPS_FRAME_TYPE_OTA_CHUNK;
    frame.topic_id = MPS_TOPIC_OTA_CHUNK;
    frame.payload_len = (uint16_t)len;
    memcpy(frame.payload, data, len);

    MPS_OtaTopicAdapterResult_t status = MPS_OtaTopicAdapter_HandleFrame(&frame);
    if (status != MPS_OTA_TOPIC_ADAPTER_OK) {
        mvp_router_log_error("ota_chunk_failed", (int)status);
    }
}

void MPS_MvpRouter_RegisterDemoSubscribers(void)
{
    MPS_OtaTopicAdapter_Init();

    int status;

    status = MPS_Subscribe("/cmd/control", control_led_callback, NULL);
    if (status != MPS_API_OK) {
        mvp_router_log_error("control_sub_failed", (int)status);
    }
    status = MPS_Subscribe("/sys/ota/ctrl", ota_ctrl_callback, NULL);
    if (status != MPS_API_OK) {
        mvp_router_log_error("ota_ctrl_sub_failed", (int)status);
    }
    status = MPS_Subscribe("/sys/ota/chunk", ota_chunk_callback, NULL);
    if (status != MPS_API_OK) {
        mvp_router_log_error("ota_chunk_sub_failed", (int)status);
    }
}
