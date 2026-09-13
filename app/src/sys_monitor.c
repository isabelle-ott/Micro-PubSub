#include "sys_monitor.h"
#include "mps_transport_task.h"
#include "systemTask.h"
#include "usart_log.h"
#include "FreeRTOS.h"
#include "task.h"
#include "cmsis_os2.h"

#define SYSTEM_TASK_SYS_MONITOR_STACK_WORDS   (256U)
#define SYSTEM_TASK_SYS_MONITOR_PRIORITY      (1U)
#define SYS_MONITOR_PRINT_INTERVAL_MS         (10000U)
#define SYS_MONITOR_DISABLED_POLL_MS          (1000U)

static StaticTask_t g_sysMonitorTaskBuffer;
static StackType_t g_sysMonitorTaskStack[SYSTEM_TASK_SYS_MONITOR_STACK_WORDS];
static TaskHandle_t g_sysMonitorTaskHandle = NULL;
static volatile uint8_t s_sys_monitor_output_enabled = 0U;

static void SysMonitor_PrintSnapshot(void)
{
    static char task_list_buffer[1024];  //使用static降低任务栈，放在.bss段
    MPS_TransportTaskRamStats_t ram_stats;
    const MPS_TransportTaskStats_t *tx_stats;

    MPS_TransportTask_GetRamStats(&ram_stats);
    tx_stats = MPS_TransportTask_GetStats();
    vTaskList(task_list_buffer);

    xxx_print_log_f("\r\n--- System Monitor [%u] ---\r\n", (unsigned int)HAL_GetTick());
    xxx_print_log_f("Name\t\tState\tPri\tStack\tNum\r\n");
    xxx_print_log_f("%s", task_list_buffer);
    xxx_print_log_f("Free Heap: %u Bytes\r\n", (unsigned int)xPortGetFreeHeapSize());
    xxx_print_log_f("MPS RAM: tx_desc=%lu tx_pool=%lu tx_q=%lu rx_q=%lu dma=%lu frag=%lu\r\n",
                    (unsigned long)ram_stats.tx_descriptor_bytes,
                    (unsigned long)ram_stats.tx_payload_pool_bytes,
                    (unsigned long)ram_stats.tx_queue_storage_bytes,
                    (unsigned long)ram_stats.rx_queue_storage_bytes,
                    (unsigned long)ram_stats.dma_total_bytes,
                    (unsigned long)ram_stats.fragment_buffer_bytes);
    xxx_print_log_f("MPS RAM: heap_free=%lu heap_min=%lu tx_stack_hw=%lu small=%lu/%lu hw=%lu large=%lu/%lu hw=%lu\r\n",
                    (unsigned long)ram_stats.free_heap_bytes,
                    (unsigned long)ram_stats.minimum_ever_free_heap_bytes,
                    (unsigned long)ram_stats.transport_task_stack_high_water_bytes,
                    (unsigned long)ram_stats.tx_small_blocks_used,
                    (unsigned long)ram_stats.tx_small_block_count,
                    (unsigned long)ram_stats.tx_small_blocks_high_water,
                    (unsigned long)ram_stats.tx_large_blocks_used,
                    (unsigned long)ram_stats.tx_large_block_count,
                    (unsigned long)ram_stats.tx_large_blocks_high_water);
    xxx_print_log_f("MPS Tx: state_ovr=%lu log_ovr=%lu state_drop_log=%lu ctrl_fail=%lu ota_bp_fail=%lu alloc_fail=%lu payload_fail=%lu enqueue_fail=%lu\r\n",
                    (unsigned long)tx_stats->state_overwrites,
                    (unsigned long)tx_stats->log_overwrites,
                    (unsigned long)tx_stats->state_dropped_logs,
                    (unsigned long)tx_stats->control_failures,
                    (unsigned long)tx_stats->ota_backpressure_failures,
                    (unsigned long)tx_stats->alloc_failures,
                    (unsigned long)tx_stats->payload_alloc_failures,
                    (unsigned long)tx_stats->enqueue_failures);
    xxx_print_log_f("---------------------------\r\n");
}

void SysMonitor_Task(void *argument)
{
    (void)argument;

    for(;;)
    {
        if (s_sys_monitor_output_enabled != 0U) {
            SysMonitor_PrintSnapshot();
            osDelay(SYS_MONITOR_PRINT_INTERVAL_MS);
        } else {
            osDelay(SYS_MONITOR_DISABLED_POLL_MS);
        }
    }
}

void SysMonitor_SetOutputEnabled(uint8_t enabled)
{
    s_sys_monitor_output_enabled = (enabled != 0U) ? 1U : 0U;
}

void SysMonitor_ToggleOutput(void)
{
    s_sys_monitor_output_enabled =
        (s_sys_monitor_output_enabled == 0U) ? 1U : 0U;
}

uint8_t SysMonitor_IsOutputEnabled(void)
{
    return s_sys_monitor_output_enabled;
}

void SysMonitor_PrintOnce(void)
{
    SysMonitor_PrintSnapshot();
}


static void SystemTask_CreateSysMonitorTask(void)
{
  g_sysMonitorTaskHandle = xTaskCreateStatic(SysMonitor_Task,
                                              "SysMonitor_Task",
                                              SYSTEM_TASK_SYS_MONITOR_STACK_WORDS,
                                              NULL,
                                              SYSTEM_TASK_SYS_MONITOR_PRIORITY,
                                              g_sysMonitorTaskStack,
                                              &g_sysMonitorTaskBuffer);
}

void SysMonitor_Task_Start(void)
{
    SystemTask_CreateSysMonitorTask();
}
