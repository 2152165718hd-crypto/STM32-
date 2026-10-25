/**
 ******************************************************************************
 * @file    bsp_led.c
 * @brief   板级支持包 - 板载 LED 驱动实现
 *          适用于 STM32F411CEU6 (WeAct BlackPill, PC13 低电平点亮)
 ******************************************************************************
 */

#include "BSP/LED/bsp_led.h"
#include "stm32f4xx_hal.h"

#define LED_PIN          GPIO_PIN_13
#define LED_PORT         GPIOC
#define LED_CLK_ENABLE() __HAL_RCC_GPIOC_CLK_ENABLE()
#define BSP_LED_ON()     HAL_GPIO_WritePin(LED_PORT, LED_PIN, GPIO_PIN_RESET)
#define BSP_LED_OFF()    HAL_GPIO_WritePin(LED_PORT, LED_PIN, GPIO_PIN_SET)
#define BSP_LED_TOGGLE() HAL_GPIO_TogglePin(LED_PORT, LED_PIN)

/**
 * @brief       板载 LED 硬件初始化
 * @retval      无
 * @note        【硬件电路与配置】：
 *              1. 核心板原理图上 LED 阴极连接至单片机 PC13，阳极经限流电阻接 3.3V；
 *              2. 配置 PC13 为 GPIO_MODE_OUTPUT_PP (推挽输出)，速度配置为 LOW 以降低高频噪声；
 *              3. 上电初始化后立即输出高电平 (BSP_LED_OFF)，避免上电瞬间 LED 异常闪烁。
 */
void bsp_led_init(void)
{
    GPIO_InitTypeDef gpio_init_struct = {0};

    /* 1. 使能 GPIOC 外设时钟 */
    LED_CLK_ENABLE();

    /* 2. 配置 PC13 引脚为推挽输出模式 */
    gpio_init_struct.Pin = LED_PIN;
    gpio_init_struct.Mode = GPIO_MODE_OUTPUT_PP;
    gpio_init_struct.Pull = GPIO_NOPULL;
    gpio_init_struct.Speed = GPIO_SPEED_FREQ_LOW;

    HAL_GPIO_Init(LED_PORT, &gpio_init_struct);

    /* 3. 初始状态置高电平 (LED 熄灭) */
    BSP_LED_OFF();
}

/**
 * @brief       点亮 LED
 * @retval      无
 */
void bsp_led_on(void)
{
    BSP_LED_ON();
}

/**
 * @brief       熄灭 LED
 * @retval      无
 */
void bsp_led_off(void)
{
    BSP_LED_OFF();
}

/**
 * @brief       翻转 LED 状态
 * @retval      无
 */
void bsp_led_toggle(void)
{
    BSP_LED_TOGGLE();
}

/**
 * @brief       致命故障时的纯硬件寄存器级死循环高频闪烁报警
 * @retval      无 (永不返回)
 * @note        【纯寄存器级直接操作与硬件防御机制】：
 *              1. 绝对独立性：发生 HardFault 时，系统可能处于时钟崩溃、HAL 全局变量被破坏或
 *                 SysTick 停摆的极端状态。此函数完全规避任何 HAL API 与 C 运行时库调用；
 *              2. 时钟总线同步：直接置位 `RCC->AHB1ENR_GPIOCEN` 开启 GPIOC 时钟，并通过空读一次
 *                 AHB1ENR 寄存器吸收 Cortex-M4 内部写缓冲区的时钟同步延迟；
 *              3. 引脚模式强制配置：通过位操作将 GPIOC MODER 的 Bit 26-27 置为 01 (通用输出)，
 *                 将 OTYPER 的 Bit 13 清零 (推挽输出)；
 *              4. 纯软件轮询闪烁：
 *                 - 向 GPIOC->BSRR 写入 `1UL << 29` (即 BR13，置低电平，LED 点亮)；
 *                 - 循环 300,000 次 volatile 空循环延迟；
 *                 - 向 GPIOC->BSRR 写入 `1UL << 13` (即 BS13，置高电平，LED 熄灭)；
 *                 - 循环 300,000 次空循环延迟，提供约 2~3Hz 的清晰可见死机告警闪烁。
 */
void bsp_led_fault_halt(void)
{
    /* 1. 直接配置寄存器开启 GPIOC 外设时钟，并通过虚读消除写缓冲延迟 */
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOCEN;
    (void)RCC->AHB1ENR;

    /* 2. 直接将 PC13 配置为通用推挽输出模式 */
    GPIOC->MODER = (GPIOC->MODER & ~(3UL << 26)) | (1UL << 26);
    GPIOC->OTYPER &= ~(1UL << 13);

    /* 3. 进入纯 CPU 软件周期死循环交替闪烁 */
    for (;;)
    {
        /* 拉低 PC13 (点亮 LED) */
        GPIOC->BSRR = 1UL << 29;
        for (volatile uint32_t i = 0U; i < 300000U; ++i) { }

        /* 拉高 PC13 (熄灭 LED) */
        GPIOC->BSRR = 1UL << 13;
        for (volatile uint32_t i = 0U; i < 300000U; ++i) { }
    }
}
