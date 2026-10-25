/**
 ******************************************************************************
 * @file    task_heartbeat.c
 * @brief   系统心跳指示灯任务实现
 *          - 基于 125ms 恒定节拍的心跳状态机
 *          - 正常模式：500ms 周期翻转呼吸闪烁 (1Hz)
 *          - 降级告警模式：每秒两次急促短促双闪 (Double-Flash)，直观指示时钟降级或 USB 故障
 *          - 支持临界区保护的手动与自动控制平滑切换
 ******************************************************************************
 */

#include "tasks/task_heartbeat.h"
#include "FreeRTOS.h"
#include "task.h"
#include "BSP/LED/bsp_led.h"
#include "console/console.h"
#include "SYSTEM/sys/sys.h"
#include "app_config.h"

/* 是否处于自动心跳控制模式标志 (1: 自动模式; 0: 手动接管保持) */
static volatile uint8_t s_auto = 1U;

/**
 * @brief       切换心跳指示灯工作模式
 * @param[in]   mode: 工作模式 (AUTO / ON / OFF / TOGGLE)
 * @note        通过 taskENTER_CRITICAL / taskEXIT_CRITICAL 临界区保护，
 *              防止与心跳任务产生数据竞争。
 */
void heartbeat_led_control(heartbeat_led_mode_t mode)
{
    taskENTER_CRITICAL();
    s_auto = (uint8_t)(mode == HEARTBEAT_LED_AUTO);
    if (mode == HEARTBEAT_LED_ON) bsp_led_on();
    else if (mode == HEARTBEAT_LED_OFF) bsp_led_off();
    else if (mode == HEARTBEAT_LED_TOGGLE) bsp_led_toggle();
    taskEXIT_CRITICAL();
}

/**
 * @brief       系统心跳指示灯主任务入口
 * @note        【心跳节奏与双闪算法实现】：
 *              1. 任务基准节拍：调用 vTaskDelayUntil 保证严格无累积漂移的 125ms 定时；
 *              2. 正常运行模式 (g_sys_boot_error == SYS_BOOT_OK)：
 *                 - 表达式 `(count & 3U) == 0U` 每 4 次循环成立一次 (4 × 125ms = 500ms)；
 *                 - 此时执行 bsp_led_toggle()，呈现 500ms 亮、500ms 灭的 1Hz 稳定心跳规律；
 *              3. 降级警示模式 (g_sys_boot_error != SYS_BOOT_OK)：
 *                 - 8 个循环为 1 秒 (8 × 125ms = 1000ms)；
 *                 - 表达式 `(count & 7U) == 0U || (count & 7U) == 2U`：
 *                   * 0ms: 点亮 LED (维持 125ms)；
 *                   * 125ms: 熄灭 LED (维持 125ms)；
 *                   * 250ms: 再次点亮 LED (维持 125ms)；
 *                   * 375ms ~ 1000ms: 熄灭 LED (维持 625ms)；
 *                 - 形成极为鲜明的每秒“双闪”警示效果，即便在无上位机连接时，开发者也能一眼
 *                   判断出板子外部晶振未起振、主频已降级或 USB 启动失败！
 */
static void heartbeat_task_entry(void *argument)
{
    uint32_t count = 0U;
    TickType_t previous = xTaskGetTickCount();
    (void)argument;

    for (;;)
    {
        taskENTER_CRITICAL();
        if (s_auto)
        {
            if (g_sys_boot_error != SYS_BOOT_OK)
            {
                /* 降级警示模式：每秒两次急促短闪 (双闪) */
                if ((count & 7U) == 0U || (count & 7U) == 2U) bsp_led_on();
                else bsp_led_off();
            }
            else if ((count & 3U) == 0U)
            {
                /* 正常运行模式：500ms 周期翻转闪烁 */
                bsp_led_toggle();
            }
        }
        taskEXIT_CRITICAL();

        /* 精确延时 125ms (无累积相位误差) */
        vTaskDelayUntil(&previous, pdMS_TO_TICKS(125U));
        ++count;

#if HEARTBEAT_LOG_ENABLED
        /* 可选周期性心跳日志输出 (每 5 秒打印一次) */
        if ((count % 40U) == 0U)
        {
            (void)console_printf("[Heartbeat] tick=%lu\r\n", (unsigned long)xTaskGetTickCount());
        }
#endif
    }
}

/**
 * @brief       创建心跳指示灯任务
 * @note        优先级为 2，堆栈大小 256 字 (1024 字节)。
 */
void task_heartbeat_init(void)
{
    configASSERT(xTaskCreate(heartbeat_task_entry, "heartbeat", 256U, NULL, 2U, NULL) == pdPASS);
}
