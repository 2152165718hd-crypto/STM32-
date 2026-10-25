/**
 ******************************************************************************
 * @file    app_main.c
 * @brief   应用层业务中枢与任务调度管理实现
 *          - 提供 FreeRTOS 内核空闲任务与定时器守护任务的静态内存分配接口
 *          - 创建业务任务 (心跳指示灯任务、CLI 交互终端任务)
 *          - 启动 FreeRTOS 多任务抢占式调度器
 ******************************************************************************
 */

#include "app_main.h"
#include "tasks/task_heartbeat.h"
#include "tasks/task_cli.h"
#include "tasks/task_iot.h"
#include "iot/iot_state.h"
#include "SYSTEM/sys/sys.h"
#include "fault/fault.h"
#include "FreeRTOS.h"
#include "task.h"

/**
 * @brief       为 FreeRTOS 内核空闲任务 (Idle Task) 提供静态内存与堆栈空间
 * @param[out]  tcb: 指向空闲任务任务控制块 (TCB) 静态实例的指针
 * @param[out]  stack: 指向空闲任务静态堆栈数组首地址的指针
 * @param[out]  words: 静态堆栈大小 (以 32 位字为单位)
 * @note        【静态内存分配核心考量】：
 *              当 configSUPPORT_STATIC_ALLOCATION 配置为 1 时，FreeRTOS 内核强制要求用户
 *              实现此回调。将空闲任务与定时器任务的内存完全静态化绑定，确保操作系统核心基础
 *              守护任务的启动彻底脱离对 heap_4 堆内存的依赖，防止因堆耗尽而导致操作系统无法启动。
 */
void vApplicationGetIdleTaskMemory(StaticTask_t **tcb, StackType_t **stack, uint32_t *words)
{
    static StaticTask_t idle_tcb;
    static StackType_t idle_stack[configMINIMAL_STACK_SIZE];

    *tcb = &idle_tcb;
    *stack = idle_stack;
    *words = configMINIMAL_STACK_SIZE;
}

/**
 * @brief       为 FreeRTOS 软件定时器后台服务守护任务 (Tmr Svc) 提供静态内存与堆栈空间
 * @param[out]  tcb: 指向定时器任务控制块 (TCB) 静态实例的指针
 * @param[out]  stack: 指向定时器任务静态堆栈数组首地址的指针
 * @param[out]  words: 静态堆栈大小 (以 32 位字为单位)
 */
void vApplicationGetTimerTaskMemory(StaticTask_t **tcb, StackType_t **stack, uint32_t *words)
{
    static StaticTask_t timer_tcb;
    static StackType_t timer_stack[configTIMER_TASK_STACK_DEPTH];

    *tcb = &timer_tcb;
    *stack = timer_stack;
    *words = configTIMER_TASK_STACK_DEPTH;
}

/**
 * @brief       应用层总入口函数
 * @retval      无
 * @note        【业务任务组装与调度启动流程】：
 *              1. 创建心跳监控任务 task_heartbeat：负责驱动板载 LED 规律闪烁，提供系统存活指示；
 *              2. 检查系统引导健康状态：仅在时钟与底层启动完全正常 (SYS_BOOT_OK) 时才激活 CLI 任务；
 *                 若处于时钟降级或 USB 硬件故障模式，则跳过 CLI 任务创建，由心跳任务双闪示警；
 *              3. 启动 FreeRTOS 多任务调度器 (vTaskStartScheduler)；
 *              4. 故障保护：正常情况下调度器启动后绝不返回；若因堆空间不足导致启动失败，
 *                 立即调用 fault_stop 记录 FAULT_SCHEDULER_FAILED 并停机。
 */
void app_main(void)
{
    iot_state_init();
    /* 1. 初始化并创建心跳呼吸指示灯任务 */
    task_heartbeat_init();

    if (g_sys_clock_status == SYS_CLOCK_HSE_OK)
    {
        task_modem_init();
        task_keys_init();
        task_sensor_init();
        task_gnss_init();
        task_display_init();
    }

    /* 2. 底层一切正常时创建 USB CDC 命令行终端交互任务 */
    if (g_sys_boot_error == SYS_BOOT_OK)
    {
        task_cli_init();
    }

    /* 3. 启动 FreeRTOS 多任务调度器 (接管 CPU 控制权) */
    vTaskStartScheduler();

    /* 4. 若由于堆内存不足等原因调度器启动失败并退出，记录故障现场 */
    fault_stop(FAULT_SCHEDULER_FAILED, 0U, 0U);
}
