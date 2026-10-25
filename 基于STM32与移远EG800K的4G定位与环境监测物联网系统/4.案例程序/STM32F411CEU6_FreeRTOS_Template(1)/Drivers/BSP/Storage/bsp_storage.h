/**
 * ******************************************************************************
 * @file    bsp_storage.h
 * @brief   STM32F411 片上 Flash 底层存储驱动头文件
 *          - 提供片上 Flash 指定地址的数据读取
 *          - 提供 32 位字对齐的安全 Flash 写入 (含跳过 0xFFFFFFFF 优化)
 *          - 提供专用配置扇区 (Sector 6 / Sector 7) 的擦除操作
 * ******************************************************************************
 */

#ifndef BSP_STORAGE_H
#define BSP_STORAGE_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief   从片上 Flash 绝对物理地址读取数据
 * @param   address: Flash 读取起始地址 (内部 Flash 映射为 0x08000000 起)
 * @param[out] data: 目标数据缓冲区指针
 * @param   size: 读取字节数
 * @note    STM32 内部 Flash 具备内存统一编址特性，直接调用 memcpy 进行内存映射拷贝。
 */
void bsp_storage_read(uint32_t address, void *data, size_t size);

/**
 * @brief   向片上 Flash 写入指定长度的数据
 * @param   address: 写入起始物理地址 (必须 4 字节对齐，且处于配置扇区合法范围内)
 * @param   data: 待写入数据源指针 (必须 4 字节对齐)
 * @param   size: 写入字节数 (必须是 4 的整数倍)
 * @retval  1: 写入成功; 0: 地址非法、对齐错误或 Flash 编程硬件失败
 * @note    【Flash 物理写入特性】：
 *          1. 写入前自动解锁 Flash 控制寄存器 (HAL_FLASH_Unlock)，完成后立即加锁。
 *          2. 遇到内容全为 0xFFFFFFFF 的字会自动跳过写入，避免对已擦除单元的冗余编程，提升写入速度并延长 Flash 寿命。
 */
int bsp_storage_write(uint32_t address, const void *data, size_t size);

/**
 * @brief   擦除指定的配置存储扇区 (Bank)
 * @param   bank: 扇区编号 (0 对应 Sector 6，1 对应 Sector 7)
 * @retval  1: 擦除成功; 0: 参数错误或擦除失败
 * @note    Sector 6 (128KB, 0x08040000) 与 Sector 7 (128KB, 0x08060000) 专门保留用于磨损均衡日志存储。
 */
int bsp_storage_erase(unsigned bank);

#ifdef __cplusplus
}
#endif

#endif /* BSP_STORAGE_H */
