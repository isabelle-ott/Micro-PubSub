#ifndef MPS_ERROR_LOG_H
#define MPS_ERROR_LOG_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void MPS_ErrorLog_Reset(void);
void MPS_ErrorLog_Record(const char *event, int result, uint32_t tick);

#ifdef __cplusplus
}
#endif

#endif /* MPS_ERROR_LOG_H */
