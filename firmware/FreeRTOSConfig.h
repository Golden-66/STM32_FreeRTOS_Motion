#pragma once
#include <stdint.h>

#define configUSE_PREEMPTION                    1
#define configUSE_PORT_OPTIMISED_TASK_SELECTION 0
#define configCPU_CLOCK_HZ                      16000000u
#define configTICK_RATE_HZ                      1000u
#define configMINIMAL_STACK_SIZE                128u
#define configTOTAL_HEAP_SIZE                   (12u * 1024u)
#define configMAX_PRIORITIES                    5u
#define configMAX_TASK_NAME_LEN                 12u
#define configUSE_IDLE_HOOK                     0
#define configUSE_TICK_HOOK                     0
#define configUSE_16_BIT_TICKS                  0
#define configUSE_TIMERS                        0
#define configSUPPORT_DYNAMIC_ALLOCATION        1
#define configPRIO_BITS                         4u
#define configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY 5u
#define configKERNEL_INTERRUPT_PRIORITY         (15u << (8u - configPRIO_BITS))
#define configMAX_SYSCALL_INTERRUPT_PRIORITY    (configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY << (8u - configPRIO_BITS))
#define INCLUDE_vTaskSuspend                    1

#ifdef __cplusplus
extern "C" {
#endif
void appFault(void) __attribute__((noreturn));
#ifdef __cplusplus
}
#endif
#define configASSERT(condition) do { if (!(condition)) appFault(); } while (0)

#define INCLUDE_vTaskDelay 1
#define INCLUDE_xTaskGetCurrentTaskHandle 1
