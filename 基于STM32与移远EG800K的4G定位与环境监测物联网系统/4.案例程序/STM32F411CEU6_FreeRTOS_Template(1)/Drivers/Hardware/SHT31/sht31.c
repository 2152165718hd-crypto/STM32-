/**
 * ******************************************************************************
 * @file    sht31.c
 * @brief   Sensirion SHT31 高精度数字温湿度传感器驱动实现文件
 *          - 实现总线自愈与双 I2C 硬件地址探测 (0x44 / 0x45)
 *          - 调用 Sensirion 官方驱动库执行单次高重复性温湿度读取
 *          - 执行传感器物理范围越界检验与 CRC8 校验保护
 * ******************************************************************************
 */

#include "Hardware/SHT31/sht31.h"
#include "sht3x_i2c.h"
#include "sensirion_i2c_hal.h"
#include "BSP/I2C/bsp_i2c.h"

/* 记录当前识别并握手成功的 SHT31 从机地址 (0x44 或 0x45) */
static uint8_t address = 0;

/**
 * @brief   初始化 SHT31 传感器
 * @retval  1: 初始化成功; 0: 未检测到传感器
 * @note    【初始化流程】：
 *          1. 调用 sensirion_i2c_hal_init 初始化底层 GPIO；
 *          2. 调用 bsp_i2c_recover 消除可能由上次复位残留的总线死锁状态；
 *          3. 依次探测 0x44 (ADDR引脚接GND) 与 0x45 (ADDR引脚接VDD)：
 *             调用 sht3x_read_status_register 读取芯片状态寄存器；
 *             若读取成功且通过 CRC8 校验，则确定该地址为有效设备地址并返回 1。
 */
int sht31_init(void)
{
    uint16_t status;

    sensirion_i2c_hal_init();
    (void)bsp_i2c_recover();

    address = 0;
    for (uint8_t a = 0x44; a <= 0x45; a++)
    {
        sht3x_init(a);
        if (!sht3x_read_status_register(&status))
        {
            address = a;
            return 1;
        }
    }
    return 0;
}

/**
 * @brief   读取当前温度与相对湿度测量值 (毫级定点数)
 * @param[out] temperature_milli: 输出温度值 (单位: 毫摄氏度 m°C)
 * @param[out] humidity_milli: 输出相对湿度值 (单位: 毫百分比 m%RH)
 * @retval  1: 读取成功且数据在物理界限内; 0: 失败或脱机
 * @note    【物理边界与校验】：
 *          - SHT31 物理测量极限为: -40°C ~ +125°C (-40000 ~ 125000 m°C)，
 *            相对湿度为: 0% ~ 100% RH (0 ~ 100000 m%RH)；
 *          - 若读取失败或数值超界，清零已记录的设备地址，触发下次重新探测初始化。
 */
int sht31_read(int32_t *temperature_milli, int32_t *humidity_milli)
{
    int16_t status;

    /* 若尚未探测到地址，尝试自动初始化重新枚举 */
    if (!address && !sht31_init())
        return 0;

    /* 发送单次测量指令 (高重复性，关闭时钟拉伸 Clock Stretching) */
    status = sht3x_measure_single_shot(REPEATABILITY_HIGH, false, temperature_milli, humidity_milli);

    /* 校验通信状态与物理范围有效性 */
    if (status || *temperature_milli < -40000 || *temperature_milli > 125000 ||
        *humidity_milli < 0 || *humidity_milli > 100000)
    {
        address = 0;
        return 0;
    }

    return 1;
}

/**
 * @brief   获取当前识别到的 SHT31 I2C 地址
 * @retval  0x44 或 0x45
 */
uint8_t sht31_address(void)
{
    return address;
}
