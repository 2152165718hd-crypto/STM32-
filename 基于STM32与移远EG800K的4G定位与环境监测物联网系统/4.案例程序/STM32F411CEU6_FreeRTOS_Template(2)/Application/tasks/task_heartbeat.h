/**
 ******************************************************************************
 * @file    task_heartbeat.h
 * @brief   系统心跳指示灯任务头文件
 *          - 板载 LED 运行模式枚举 (自动心跳 / 手动常亮 / 手动常灭 / 翻转)
 *          - 任务初始化与模式切换控制接口
 ******************************************************************************
 */

#ifndef TASK_HEARTBEAT_H
#define TASK_HEARTBEAT_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 板载心跳指示灯工作模式枚举
 */
typedef enum
{
    HEARTBEAT_LED_AUTO,     /*!< 自动模式：由心跳任务规律控制闪烁 (正常 500ms 翻转，降级时双闪) */
    HEARTBEAT_LED_ON,       /*!< 手动模式：强制点亮 LED 并暂停自动闪烁 */
    HEARTBEAT_LED_OFF,      /*!< 手动模式：强制熄灭 LED 并暂停自动闪烁 */
    HEARTBEAT_LED_TOGGLE    /*!< 手动模式：单次翻转 LED 状态并保持手动 */
} heartbeat_led_mode_t;

/**
 * @brief       初始化并创建系统心跳指示灯任务
 * @retval      无
 */
void task_heartbeat_init(void);

/**
 * @brief       控制心跳指示灯工作模式 (支持命令行或业务任务动态切换)
 * @param[in]   mode: 期望设定的工作模式
 */
void heartbeat_led_control(heartbeat_led_mode_t mode);

#ifdef __cplusplus
}
#endif

#endif /* TASK_HEARTBEAT_H */
