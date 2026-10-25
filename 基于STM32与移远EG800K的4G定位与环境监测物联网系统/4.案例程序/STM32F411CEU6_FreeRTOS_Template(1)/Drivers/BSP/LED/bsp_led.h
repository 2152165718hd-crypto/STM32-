/**
 ******************************************************************************
 * @file    bsp_led.h
 * @brief   板级支持包 - 板载 LED 底层引脚控制头文件
 *          适用于 STM32F411CEU6 (WeAct BlackPill 核心板)
 *          - 板载 LED 硬件引脚：PC13
 *          - 电气逻辑特性：低电平点亮 (Active Low)，高电平熄灭
 ******************************************************************************
 */

#ifndef __BSP_LED_H
#define __BSP_LED_H

#ifdef __cplusplus
extern "C" {
#endif

/* ====================================================================
 * 函数声明
 * ==================================================================== */

/**
 * @brief       板载 LED 硬件引脚初始化
 * @note        使能 GPIOC 外设时钟，将 PC13 配置为通用推挽输出 (Push-Pull)，
 *              无上下拉，初始输出高电平 (默认熄灭状态)。
 */
void bsp_led_init(void);

/**
 * @brief       点亮板载 LED (PC13 输出低电平)
 */
void bsp_led_on(void);

/**
 * @brief       熄灭板载 LED (PC13 输出高电平)
 */
void bsp_led_off(void);

/**
 * @brief       翻转板载 LED 亮灭状态 (PC13 电平取反)
 */
void bsp_led_toggle(void);

/**
 * @brief       致命故障时的纯硬件寄存器级死循环高频闪烁报警
 * @note        【独立与极端鲁棒性设计】：
 *              永不返回。内部完全使用直接寄存器操作，绝对不依赖 HAL 库状态、SysTick 滴答、
 *              中断、动态内存、延时服务或先前的任何板级初始化状态。
 */
void bsp_led_fault_halt(void);

#ifdef __cplusplus
}
#endif

#endif /* __BSP_LED_H */
