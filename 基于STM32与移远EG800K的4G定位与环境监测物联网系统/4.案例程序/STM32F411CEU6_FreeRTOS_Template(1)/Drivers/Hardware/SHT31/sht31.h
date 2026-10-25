/**
 * ******************************************************************************
 * @file    sht31.h
 * @brief   Sensirion SHT31 高精度数字温湿度传感器驱动头文件
 *          - I2C 硬件地址动态探测 (0x44 与 0x45)
 *          - 高重复性单次测量 (Single Shot Mode)
 *          - 物理量物理范围边界安全校验 (-40°C ~ 125°C, 0% ~ 100% RH)
 * ******************************************************************************
 */

#ifndef SHT31_H
#define SHT31_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief   初始化 SHT31 传感器
 * @retval  1: 初始化成功且已识别到 SHT31; 0: 未响应或硬件故障
 * @note    自动执行 I2C 总线死锁恢复，并轮询 0x44 (ADDR接地) 与 0x45 (ADDR接VCC) 双地址。
 */
int sht31_init(void);

/**
 * @brief   读取当前温度与相对湿度测量值 (高重复性单次采样)
 * @param[out] temperature_milli: 输出温度值 (单位: 毫摄氏度 m°C, 即真实温度 * 1000)
 * @param[out] humidity_milli: 输出相对湿度值 (单位: 毫百分比 m%RH, 即真实湿度 * 1000)
 * @retval  1: 读取成功且数值在传感器物理极限范围之内; 0: 传感器无应答、CRC校验失败或数值异常
 */
int sht31_read(int32_t *temperature_milli, int32_t *humidity_milli);

/**
 * @brief   获取当前成功识别的 SHT31 I2C 设备物理从机地址
 * @retval  从机 7 位 I2C 地址 (0x44 或 0x45; 若未初始化成功则返回 0)
 */
uint8_t sht31_address(void);

#ifdef __cplusplus
}
#endif

#endif /* SHT31_H */
