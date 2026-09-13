#include "mps_error_log.h"

#include <stdint.h>
#include <string.h>

#ifndef TEST
#include "FreeRTOS.h"
#include "sd_log_task.h"
#include "task.h"
#define MPS_ERROR_LOG_LOCK() taskENTER_CRITICAL()
#define MPS_ERROR_LOG_UNLOCK() taskEXIT_CRITICAL()
#else
#define MPS_ERROR_LOG_LOCK() ((void)0)
#define MPS_ERROR_LOG_UNLOCK() ((void)0)
void sd_log_task_write_error(const char *fmt, ...);
#endif

#define MPS_ERROR_LOG_REPEAT_COUNT (4U)
#define MPS_ERROR_LOG_MAX_EVENTS (16U)

typedef struct {
  const char *event;
  int result;
  uint32_t count;
} MPS_ErrorLogCounter_t;

static MPS_ErrorLogCounter_t s_error_counters[MPS_ERROR_LOG_MAX_EVENTS];

typedef struct {
  const char *event;
  const char *code;
} MPS_ErrorLogCode_t;

static const MPS_ErrorLogCode_t s_error_codes[] = {
    {"ack_dropped_before_payload", "adbp"},
    {"ack_missing_after_header", "amh"},
    {"ack_missing_payload", "amp"},
    {"ack_release_after_payload", "arap"},
    {"ack_release_before_header", "arbh"},
    {"ack_release_no_payload", "arnp"},
    {"bad_header", "bhdr"},
    {"control_sub_failed", "subctl"},
    {"control_unknown", "ctlunk"},
    {"header_dma_start", "hdma"},
    {"header_exchange", "hex"},
    {"ota_chunk_failed", "otachk"},
    {"ota_chunk_sub_failed", "subchk"},
    {"ota_ctrl_failed", "otactl"},
    {"ota_ctrl_sub_failed", "subota"},
    {"payload_crc", "pcrc"},
    {"payload_dma_start", "pdma"},
    {"payload_exchange", "pex"},
    {"rx_queue_full", "rxq"},
    {"seq_error", "seq"},
    {"spi_busy_after_payload", "sbp"},
};

static uint8_t IsSameError(const MPS_ErrorLogCounter_t *counter,
                           const char *event,
                           int result)
{
  if ((counter == NULL) || (counter->event == NULL) || (event == NULL)) {
    return 0U;
  }
  return ((counter->result == result) &&
          (strcmp(counter->event, event) == 0)) ? 1U : 0U;
}

static MPS_ErrorLogCounter_t *FindOrAllocateCounter(const char *event,
                                                    int result)
{
  uint32_t index;
  MPS_ErrorLogCounter_t *free_counter = NULL;

  for (index = 0U; index < MPS_ERROR_LOG_MAX_EVENTS; index++) {
    if (IsSameError(&s_error_counters[index], event, result) != 0U) {
      return &s_error_counters[index];
    }
    if ((free_counter == NULL) && (s_error_counters[index].event == NULL)) {
      free_counter = &s_error_counters[index];
    }
  }

  if (free_counter == NULL) {
    free_counter = &s_error_counters[0];
  }

  free_counter->event = event;
  free_counter->result = result;
  free_counter->count = 0U;
  return free_counter;
}

static const char *GetShortErrorCode(const char *event)
{
  uint32_t index;

  if (event == NULL) {
    return "null";
  }

  for (index = 0U;
       index < (uint32_t)(sizeof(s_error_codes) / sizeof(s_error_codes[0]));
       index++) {
    if (strcmp(s_error_codes[index].event, event) == 0) {
      return s_error_codes[index].code;
    }
  }

  return event;
}

void MPS_ErrorLog_Reset(void)
{
  MPS_ERROR_LOG_LOCK();
  memset(s_error_counters, 0, sizeof(s_error_counters));
  MPS_ERROR_LOG_UNLOCK();
}

void MPS_ErrorLog_Record(const char *event, int result, uint32_t tick)
{
  MPS_ErrorLogCounter_t *counter;
  uint32_t count;
  uint8_t should_write;

  if (event == NULL) {
    return;
  }

  MPS_ERROR_LOG_LOCK();
  counter = FindOrAllocateCounter(event, result);
  if (counter->count < UINT32_MAX) {
    counter->count++;
  }
  count = counter->count;
  should_write = ((count % MPS_ERROR_LOG_REPEAT_COUNT) == 0U) ? 1U : 0U;
  MPS_ERROR_LOG_UNLOCK();

  if (should_write == 0U) {
    return;
  }

  sd_log_task_write_error("E %lu %s %d %lu\r\n",
                          (unsigned long)tick,
                          GetShortErrorCode(event),
                          result,
                          (unsigned long)count);
}
