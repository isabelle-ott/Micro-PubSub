#include "sd_log_task.h"

#include <stdarg.h>
#include <stdio.h>

#include "task.h"

#define SYSTEM_TASK_SD_LOG_TASK_STACK_WORDS 1024U
#define SYSTEM_TASK_SD_LOG_TASK_PRIORITY (2U)
static StackType_t g_sdlogTaskStack[SYSTEM_TASK_SD_LOG_TASK_STACK_WORDS];
static TaskHandle_t g_sdlogTaskHandle = NULL;
static StaticTask_t g_sdlogTaskBuffer;

#define SD_LOG_TASK_PERIOD_MS 20000U

static sd_log_state_t s_sd_log_state = SD_LOG_STATE_CONNECTING;
static uint8_t s_pending_flush = 0U;

static void sd_log_task_entry(void *argument);
static void sd_log_task_flush_current_state(void);
static void sd_log_task_write_formatted(sd_log_file_t file, const char *fmt, va_list args);
static void sd_log_task_write_connecting_snapshot(void);

static void sd_log_task_create(void) {
  g_sdlogTaskHandle = xTaskCreateStatic(sd_log_task_entry,
                                        "sd_log_task",
                                        SYSTEM_TASK_SD_LOG_TASK_STACK_WORDS,
                                        NULL,
                                        SYSTEM_TASK_SD_LOG_TASK_PRIORITY,
                                        g_sdlogTaskStack,
                                        &g_sdlogTaskBuffer);
  configASSERT(g_sdlogTaskHandle != NULL);
}

void sd_log_task_start(void) {
  sd_log_task_create();
}


void sd_log_task_set_state(sd_log_state_t state) {
  s_sd_log_state = state;
  (void)sd_log_set_state(state);
  if (state != SD_LOG_STATE_CONNECTING) {
    s_pending_flush = 1U;
    if (g_sdlogTaskHandle != NULL) {
      (void)xTaskNotifyGive(g_sdlogTaskHandle);
    }
  }
}

void sd_log_task_write_connecting(const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  sd_log_task_write_formatted(SD_LOG_TYPE_CONNECTING, fmt, args);
  va_end(args);
}

void sd_log_task_write_error(const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  sd_log_task_write_formatted(SD_LOG_TYPE_ERROR, fmt, args);
  va_end(args);
  s_pending_flush = 1U;
  if (g_sdlogTaskHandle != NULL) {
    (void)xTaskNotifyGive(g_sdlogTaskHandle);
  }
}

void sd_log_task_write_disconnect(const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  sd_log_task_write_formatted(SD_LOG_TYPE_DISCONNECT, fmt, args);
  va_end(args);
  s_pending_flush = 1U;
  if (g_sdlogTaskHandle != NULL) {
    (void)xTaskNotifyGive(g_sdlogTaskHandle);
  }
}

void sd_log_task_request_flush(void) {
  s_pending_flush = 1U;
  if (g_sdlogTaskHandle != NULL) {
    (void)xTaskNotifyGive(g_sdlogTaskHandle);
  }
}

static void sd_log_task_write_formatted(sd_log_file_t file, const char *fmt, va_list args) {
  char buffer[SD_LOG_BUFFER_SIZE];
  int len = vsnprintf(buffer, sizeof(buffer), fmt, args);
  if (len <= 0) {
    return;
  }
  if ((size_t)len >= sizeof(buffer)) {
    len = (int)(sizeof(buffer) - 1U);
    buffer[sizeof(buffer) - 1U] = '\0';
  }
  (void)sd_log_write_buffer(file, (const uint8_t *)buffer, (size_t)len);
  if (file != SD_LOG_TYPE_CONNECTING) {
    (void)sd_log_force_flush();
  }
}

static void sd_log_task_flush_current_state(void) {
  if (s_pending_flush == 0U) {
    return;
  }

  (void)sd_log_force_flush();
  s_pending_flush = 0U;
}

static void sd_log_task_write_connecting_snapshot(void) {
  TickType_t tick = xTaskGetTickCount();
  UBaseType_t free_stack = uxTaskGetStackHighWaterMark(NULL);

  (void)sd_log_write(SD_LOG_TYPE_CONNECTING,
                     "S %lu %lu %u\r\n",
                     (unsigned long)tick,
                     (unsigned long)free_stack,
                     (unsigned int)s_sd_log_state);

  s_pending_flush = 1U;
}

static void sd_log_task_entry(void *argument) {
  (void)argument;

  for (;;) {
    sd_log_task_write_connecting_snapshot();
    sd_log_task_flush_current_state();
    vTaskDelay(pdMS_TO_TICKS(SD_LOG_TASK_PERIOD_MS));
  }

}
