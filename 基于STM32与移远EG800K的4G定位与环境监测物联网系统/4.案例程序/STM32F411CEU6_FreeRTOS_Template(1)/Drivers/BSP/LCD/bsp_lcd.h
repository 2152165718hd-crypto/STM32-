/**
 * ******************************************************************************
 * @file    bsp_lcd.h
 * @brief   STM32F411 与 ST7735 1.8寸 TFT 彩屏物理接口驱动头文件 (SPI1 + DMA)
 *          - 引脚配置: PA1 (背光), PA2 (CS), PA3 (DC/命令数据选择), PA4 (复位), PA5 (SCK), PA7 (MOSI)
 *          - SPI1 单线仅发送主机模式 (SPI_DIRECTION_1LINE)
 *          - DMA2 Stream3 Channel3 高速屏幕图像缓冲区刷新
 *          - 小数据块直接轮询与大图像块 DMA 自动分流优化
 * ******************************************************************************
 */

#ifndef BSP_LCD_H
#define BSP_LCD_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief   初始化 LCD 硬件接口 (GPIO、SPI1 与 DMA2 Stream3)
 * @retval  1: 初始化成功; 0: 硬件初始化失败
 */
int bsp_lcd_init(void);

/**
 * @brief   设置 LCD 片选信号 (CS)
 * @param   active: 1 选中使能 (PA2 输出低电平), 0 释放闲置 (PA2 输出高电平)
 */
void bsp_lcd_cs(int active);

/**
 * @brief   设置 LCD 命令/数据选择信号 (DC / RS)
 * @param   data: 1 数据传输 (PA3 输出高电平), 0 命令传输 (PA3 输出低电平)
 */
void bsp_lcd_dc(int data);

/**
 * @brief   控制 LCD 硬件复位信号 (RES)
 * @param   released: 1 释放复位正常运行 (PA4 高电平), 0 强制复位 (PA4 低电平)
 */
void bsp_lcd_reset(int released);

/**
 * @brief   控制屏幕背光开关 (BLK)
 * @param   on: 1 点亮背光 (PA1 高电平), 0 关闭背光 (PA1 低电平)
 */
void bsp_lcd_backlight(int on);

/**
 * @brief   毫秒级阻塞延时函数
 * @param   ms: 延时毫秒数
 */
void bsp_lcd_delay_ms(uint32_t ms);

/**
 * @brief   向 LCD 屏幕物理发送原始字节数据流 (支持轮询与 DMA 智能分流)
 * @param   data: 待发送数据首地址
 * @param   size: 字节数
 * @retval  1: 发送成功; 0: 发送超时或硬件错误
 * @note    【分流机制】：小于 64 字节直接通过 SPI 阻塞轮询发送；大于等于 64 字节自动启用 DMA2 Stream3 传输。
 */
int bsp_lcd_write(const uint8_t *data, size_t size);

/**
 * @brief   获取 LCD 通信物理错误累计次数
 * @retval  错误计数值
 */
uint32_t bsp_lcd_errors(void);

/**
 * @brief   DMA2 Stream3 (SPI1_TX) 中断服务处理函数
 */
void bsp_lcd_dma_irq(void);

#ifdef __cplusplus
}
#endif

#endif /* BSP_LCD_H */
