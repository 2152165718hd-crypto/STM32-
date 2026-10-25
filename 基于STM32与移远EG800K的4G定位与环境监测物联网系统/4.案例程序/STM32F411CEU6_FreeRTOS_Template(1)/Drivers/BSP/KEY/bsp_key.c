/**
 * ******************************************************************************
 * @file    bsp_key.c
 * @brief   STM32F411 板载四按键物理层驱动实现文件
 *          - SW1: PB14 (上翻 / 编辑周期递增)
 *          - SW2: PA8  (下翻 / 编辑周期递减)
 *          - SW3: PB15 (进入编辑 / 确认保存 / 长按2秒触发快速上报)
 *          - SW4: PA9  (返回首页 / 编辑取消)
 *          - 配置上拉输入 (低电平有效)
 * ******************************************************************************
 */

#include "BSP/KEY/bsp_key.h"
#include "stm32f4xx_hal.h"

/**
 * @brief   初始化四路独立按键对应的 GPIO 引脚
 * @note    引脚分配:
 *          - PA8  (SW2): 浮空输入带内部上拉
 *          - PA9  (SW4): 浮空输入带内部上拉
 *          - PB14 (SW1): 浮空输入带内部上拉
 *          - PB15 (SW3): 浮空输入带内部上拉
 */
void bsp_key_init(void)
{
    GPIO_InitTypeDef g = {0};

    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();

    g.Mode = GPIO_MODE_INPUT;
    g.Pull = GPIO_PULLUP;
    g.Speed = GPIO_SPEED_FREQ_LOW;

    /* 初始化 PA8 (SW2), PA9 (SW4) */
    g.Pin = GPIO_PIN_8 | GPIO_PIN_9;
    HAL_GPIO_Init(GPIOA, &g);

    /* 初始化 PB14 (SW1), PB15 (SW3) */
    g.Pin = GPIO_PIN_14 | GPIO_PIN_15;
    HAL_GPIO_Init(GPIOB, &g);
}

/**
 * @brief   读取当前四按键的组合按下状态位图 (Bitmask)
 * @retval  8 位状态位图:
 *          - BIT0 (0x01): SW1 (PB14) 是否按下
 *          - BIT1 (0x02): SW2 (PA8)  是否按下
 *          - BIT2 (0x04): SW3 (PB15) 是否按下
 *          - BIT3 (0x08): SW4 (PA9)  是否按下
 * @note    按键硬件为低电平有效 (按下时引脚接地为 0)，读取时取反合成位图。
 */
uint8_t bsp_key_read_mask(void)
{
    return (uint8_t)(((GPIOB->IDR & GPIO_PIN_14) ? 0U : 1U) |
                     ((GPIOA->IDR & GPIO_PIN_8)  ? 0U : 2U) |
                     ((GPIOB->IDR & GPIO_PIN_15) ? 0U : 4U) |
                     ((GPIOA->IDR & GPIO_PIN_9)  ? 0U : 8U));
}

/**
 * @brief   单按键兼容读取函数 (读取 SW1 主按键)
 * @retval  KEY_PRESSED (1) 或 KEY_RELEASED (0)
 */
uint8_t bsp_key_read(void)
{
    return (bsp_key_read_mask() & 1U) ? KEY_PRESSED : KEY_RELEASED;
}
