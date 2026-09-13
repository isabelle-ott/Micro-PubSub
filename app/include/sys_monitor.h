#ifndef __SYS_MONITOR_H
#define __SYS_MONITOR_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void SysMonitor_Task(void *argument);
void SysMonitor_Task_Start(void);
void SysMonitor_SetOutputEnabled(uint8_t enabled);
void SysMonitor_ToggleOutput(void);
uint8_t SysMonitor_IsOutputEnabled(void);
void SysMonitor_PrintOnce(void);

#ifdef __cplusplus
}
#endif


#endif /* __SYS_MONITOR_H */
