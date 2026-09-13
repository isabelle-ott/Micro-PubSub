#ifndef __SD_LOG_H
#define __SD_LOG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "ff.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SD_LOG_FILE_CONNECTING "connecting.log"
#define SD_LOG_FILE_ERROR "error.log"
#define SD_LOG_FILE_DISCONNECT "disconnect.log"
#define SD_LOG_FILE_MAX_SIZE (10UL * 1024UL * 1024UL)
#define SD_LOG_BUFFER_SIZE 2048U

typedef enum {
  SD_LOG_STATE_CONNECTING = 0,
  SD_LOG_STATE_ERROR,
  SD_LOG_STATE_DISCONNECT,
} sd_log_state_t;

typedef enum {
  SD_LOG_TYPE_CONNECTING = 0,
  SD_LOG_TYPE_ERROR,
  SD_LOG_TYPE_DISCONNECT,
} sd_log_file_t;

FRESULT sd_log_init(void);
FRESULT sd_log_write(sd_log_file_t file, const char *fmt, ...);
FRESULT sd_log_write_buffer(sd_log_file_t file, const uint8_t *data, size_t len);
FRESULT sd_log_force_flush(void);
FRESULT sd_log_set_state(sd_log_state_t state);
sd_log_state_t sd_log_get_state(void);

#ifdef __cplusplus
}
#endif

#endif /* __SD_LOG_H */
