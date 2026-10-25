/**
 * ******************************************************************************
 * @file    bsp_i2c.h
 * @brief   STM32F411 软件模拟 I2C 总线底层驱动头文件 (用于 SHT31 温湿度传感器)
 *          - 引脚配置: PB12 (SCL 开漏推挽输出), PB13 (SDA 开漏推挽输出)
 *          - 提供微秒级高精度时钟延时
 *          - 提供 9 脉冲 I2C 总线死锁自愈恢复算法接口
 * ******************************************************************************
 */

#ifndef BSP_I2C_H
#define BSP_I2C_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief   初始化软件模拟 I2C GPIO 引脚 (PB12/PB13 开漏输出模式)
 */
void bsp_i2c_init(void);

/**
 * @brief   设置 I2C SCL 时钟总线电平状态
 * @param   released: 1 释放总线为高电平 (依赖外部/内部上拉), 0 强行下拉为低电平
 */
void bsp_i2c_scl(int released);

/**
 * @brief   设置 I2C SDA 数据总线电平状态
 * @param   released: 1 释放总线为高电平, 0 强行下拉为低电平
 */
void bsp_i2c_sda(int released);

/**
 * @brief   读取当前 SCL 引脚物理电平
 * @retval  1: 高电平; 0: 低电平
 */
uint8_t bsp_i2c_read_scl(void);

/**
 * @brief   读取当前 SDA 引脚物理电平
 * @retval  1: 高电平; 0: 低电平
 */
uint8_t bsp_i2c_read_sda(void);

/**
 * @brief   微秒级精确延时函数
 * @param   us: 延时微秒数
 */
void bsp_i2c_delay_us(uint32_t us);

/**
 * @brief   执行 I2C 总线硬件死锁自愈恢复时序 (9 SCL Clock Pulses)
 * @retval  1: 总线恢复正常 (SCL 与 SDA 均被释放回高电平); 0: 无法恢复硬件故障
 * @note    【I2C 总线死锁机理与解决算法】：
 *          当主控 MCU 复位时，若从机 (SHT31) 刚好正在输出 ACK 或低电平数据位，SDA 被从机拉低。
 *          MCU 复位后发起 START 条件失败导致总线死锁。
 *          算法通过手动翻转 SCL 输出最多 9 个时钟脉冲，迫使从机移位寄存器输出完毕并释放 SDA，
 *          随后发送标准的 STOP 终止时序，实现总线 100% 自动恢复。
 */
int bsp_i2c_recover(void);

#ifdef __cplusplus
}
#endif

#endif /* BSP_I2C_H */
