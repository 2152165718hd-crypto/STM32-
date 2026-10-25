#ifndef __KEY_H
#define __KEY_H

#include "stm32f1xx_hal.h"

/* Pin, polarity and peripheral configuration for this driver. */
#define KEY_UP_PORT GPIOB
#define KEY_UP_PIN GPIO_PIN_12
#define KEY_DOWN_PORT GPIOB
#define KEY_DOWN_PIN GPIO_PIN_13
#define KEY_ENTER_PORT GPIOB
#define KEY_ENTER_PIN GPIO_PIN_14
#define KEY_BACK_PORT GPIOB
#define KEY_BACK_PIN GPIO_PIN_15
#define KEY_GPIO_PULL GPIO_PULLUP
#define KEY_PRESSED_LEVEL GPIO_PIN_RESET
#define KEY_SCAN_TIM_INSTANCE TIM2
#define KEY_SCAN_TIM_CLK_ENABLE() __HAL_RCC_TIM2_CLK_ENABLE()
#define KEY_SCAN_TIM_IRQn TIM2_IRQn
#define KEY_SCAN_TIM_IRQHandler TIM2_IRQHandler

/* 移植时在本头文件修改引脚、按下电平和扫描定时器。 */

/* ============ 可选：自动释放 JTAG 占用引脚 ============
 * 当按键使用 PA15/PB3/PB4 时，默认自动执行 NOJTAG 重映射（保留 SWD）。
 */
#ifndef KEY_AUTO_DISABLE_JTAG_FOR_SWJ_PINS
#define KEY_AUTO_DISABLE_JTAG_FOR_SWJ_PINS 1u
#endif

/* ============ 按键扫描定时器配置 ============ */
#ifndef KEY_SCAN_TIM_PRESCALER
#define KEY_SCAN_TIM_PRESCALER 7199u
#endif

#ifndef KEY_SCAN_TIM_PERIOD
#define KEY_SCAN_TIM_PERIOD 99u
#endif

#ifndef KEY_SCAN_TIM_IRQ_PREEMPT_PRIO
#define KEY_SCAN_TIM_IRQ_PREEMPT_PRIO 1u
#endif

#ifndef KEY_SCAN_TIM_IRQ_SUB_PRIO
#define KEY_SCAN_TIM_IRQ_SUB_PRIO 0u
#endif

/* ============ 按键事件定义 ============ */
typedef enum
{
    KEY_NONE = 0,
    KEY_UP,
    KEY_DOWN,
    KEY_ENTER,
    KEY_BACK,
    KEY_ENTER_LONG,
    KEY_BACK_LONG
} KeyEvent_t;

/* ============ 函数声明 ============ */
void Key_Init(void);
void Key_IRQHandler(void);
KeyEvent_t Key_Scan(void);
void Key_TimerCallback(TIM_HandleTypeDef *htim); /* 需在 HAL_TIM_PeriodElapsedCallback 中调用 */

#endif
