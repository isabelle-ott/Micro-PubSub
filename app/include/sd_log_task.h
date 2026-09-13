#ifndef __SD_LOG_TASK_H
#define __SD_LOG_TASK_H

#include "sd_log.h"

#ifdef __cplusplus
extern "C" {
#endif

void sd_log_task_set_state(sd_log_state_t state);
void sd_log_task_write_connecting(const char *fmt, ...);
void sd_log_task_write_error(const char *fmt, ...);
void sd_log_task_write_disconnect(const char *fmt, ...);
void sd_log_task_request_flush(void);
void sd_log_task_start(void);

#ifdef __cplusplus
}
#endif

#endif /* __SD_LOG_TASK_H */
