/**
 * ******************************************************************************
 * @file    bsp_i2c.c
 * @brief   STM32F411 软件模拟 I2C 总线底层驱动实现文件 (SHT31 传感器物理层)
 *          - 实现 GPIO 开漏输出与上拉配置 (PB12: SCL, PB13: SDA)
 *          - 实现总线高低电平控制与输入回读
 *          - 实现基于 DWT / SysTick 的微秒级延时
 *          - 实现 9 脉冲 I2C 死锁自愈恢复算法
 * ******************************************************************************
 */

#include "BSP/I2C/bsp_i2c.h"
#include "stm32f4xx_hal.h"
#include "SYSTEM/delay/delay.h"

/**
 * @brief   初始化软件模拟 I2C GPIO 引脚
 * @note    PB12 (SCL) 与 PB13 (SDA) 均配置为 GPIO_MODE_OUTPUT_OD (开漏输出) 伴随内部上拉，
 *          完全符合 I2C 物理层线与 (Wired-AND) 逻辑要求。
 */
void bsp_i2c_init(void)
{
    GPIO_InitTypeDef g = {0};

    __HAL_RCC_GPIOB_CLK_ENABLE();

    /* 默认释放总线为高阻高电平 */
    GPIOB->BSRR = GPIO_PIN_12 | GPIO_PIN_13;

    g.Pin = GPIO_PIN_12 | GPIO_PIN_13;
    g.Mode = GPIO_MODE_OUTPUT_OD;
    g.Pull = GPIO_PULLUP;
    g.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOB, &g);
}

/**
 * @brief   设置 I2C SCL 时钟总线电平状态
 * @param   released: 1 释放总线为高电平, 0 强行下拉为低电平
 */
void bsp_i2c_scl(int released)
{
    GPIOB->BSRR = released ? GPIO_PIN_12 : ((uint32_t)GPIO_PIN_12 << 16);
}

/**
 * @brief   设置 I2C SDA 数据总线电平状态
 * @param   released: 1 释放总线为高电平, 0 强行下拉为低电平
 */
void bsp_i2c_sda(int released)
{
    GPIOB->BSRR = released ? GPIO_PIN_13 : ((uint32_t)GPIO_PIN_13 << 16);
}

/**
 * @brief   读取当前 SCL 引脚物理电平
 * @retval  1: 高电平; 0: 低电平
 */
uint8_t bsp_i2c_read_scl(void)
{
    return (GPIOB->IDR & GPIO_PIN_12) != 0;
}

/**
 * @brief   读取当前 SDA 引脚物理电平
 * @retval  1: 高电平; 0: 低电平
 */
uint8_t bsp_i2c_read_sda(void)
{
    return (GPIOB->IDR & GPIO_PIN_13) != 0;
}

/**
 * @brief   微秒级精确延时函数
 * @param   us: 延时微秒数
 */
void bsp_i2c_delay_us(uint32_t us)
{
    if (us >= 1000U)
        delay_ms((us + 999U) / 1000U);
    else
        delay_us(us);
}

/**
 * @brief   执行 I2C 总线硬件死锁自愈恢复时序 (9 SCL Clock Pulses)
 * @retval  1: 恢复成功 (SCL 与 SDA 均成功回到高电平); 0: 硬件损坏无法恢复
 * @note    【死锁解除流程细节】：
 *          1. 释放 SDA 和 SCL 为高电平，延时 10us 等待总线电平上升；
 *          2. 循环检查 SDA 电平：若 SDA 仍被从机拉低，最多产生 9 个 SCL 时钟周期；
 *          3. 在每个周期内，SCL 输出低电平 10us 后再拉高 10us，促使从机移位寄存器前进一个 bit；
 *             从机输出完当前正在发送的字节后，会在第九个时钟周期释放 SDA；
 *          4. 从机释放 SDA 后，算法模拟标准 STOP 停止条件：
 *             - 先拉低 SDA (SCL 为高时拉低为 START，此处 SCL 保持并控制顺序)；
 *             - SCL 拉高后释放 SDA 拉高，产生上升沿 STOP 条件；
 *          5. 最终检测 SCL 与 SDA 是否均恢复为高电平闲置状态。
 */
int bsp_i2c_recover(void)
{
    bsp_i2c_sda(1);
    bsp_i2c_scl(1);
    delay_us(10);

    /* 若从机拉低 SDA，连续输出最多 9 个 SCL 时钟脉冲促使其释放总线 */
    for (unsigned i = 0; i < 9 && !bsp_i2c_read_sda(); i++)
    {
        bsp_i2c_scl(0);
        delay_us(10);
        bsp_i2c_scl(1);
        delay_us(10);
    }

    /* 发送 I2C STOP 停止时序以彻底复位从机总线状态机 */
    bsp_i2c_sda(0);
    delay_us(5);
    bsp_i2c_scl(1);
    delay_us(5);
    bsp_i2c_sda(1);

    return bsp_i2c_read_scl() && bsp_i2c_read_sda();
}
