/**
 * ******************************************************************************
 * @file    bsp_storage.c
 * @brief   STM32F411 片上 Flash 底层存储驱动实现文件
 *          - 实现内部 Flash 物理地址映射读取
 *          - 实现单字 (32位) 编程写入与越界检查
 *          - 实现 Sector 6 / Sector 7 独立扇区擦除
 * ******************************************************************************
 */

#include "BSP/Storage/bsp_storage.h"
#include "stm32f4xx_hal.h"
#include "app_config.h"
#include <string.h>

/**
 * @brief   从片上 Flash 绝对物理地址读取数据
 * @param   address: Flash 读取起始物理地址
 * @param[out] data: 目标数据缓冲区指针
 * @param   size: 读取字节数
 */
void bsp_storage_read(uint32_t address, void *data, size_t size)
{
    memcpy(data, (const void *)address, size);
}

/**
 * @brief   向片上 Flash 写入指定长度的数据 (4 字节字对齐)
 * @param   address: 写入起始物理地址
 * @param   data: 待写入数据源指针
 * @param   size: 写入字节数 (必须 4 字节整数倍)
 * @retval  1: 写入成功; 0: 校验失败或硬件编程出错
 * @note    【边界检查与安全防护】：
 *          1. 严格检查起始地址与长度是否 4 字节对齐。
 *          2. 限制写入地址只能位于配置保留扇区内 (>= IOT_CONFIG_BANK0 且 < 0x08080000)，
 *             杜绝程序误写覆盖位于 Sector 0~5 的代码运行区。
 *          3. 遍历写入时，跳过 0xFFFFFFFF 字，仅编程改动位，提高写入效率并减小 Flash 擦写损耗。
 */
int bsp_storage_write(uint32_t address, const void *data, size_t size)
{
    const uint32_t *words = data;
    int ok = 1;

    /* 4字节对齐及配置扇区边界有效性检查 */
    if ((address & 3U) || (size & 3U) || address < IOT_CONFIG_BANK0 ||
        size > (0x08080000UL - address) || address >= 0x08080000UL)
        return 0;

    /* 解锁 Flash 控制寄存器以允许编程操作 */
    if (HAL_FLASH_Unlock() != HAL_OK)
        return 0;

    for (size_t i = 0; i < size / 4; i++)
    {
        /* 若数据字全为 0xFFFFFFFF，由于擦除后的 Flash 单元默认为 0xFFFFFFFF，无需重复编程 */
        if (words[i] == 0xFFFFFFFFUL)
            continue;

        /* 按 32 位字执行 Flash 物理编程 */
        if (HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD, address + (uint32_t)i * 4, words[i]) !=
            HAL_OK)
        {
            ok = 0;
            break;
        }
    }

    /* 编程完毕立即加锁，保护 Flash 免受跑飞代码篡改 */
    (void)HAL_FLASH_Lock();
    return ok;
}

/**
 * @brief   擦除指定的配置存储扇区 (Bank 0 / Bank 1)
 * @param   bank: 扇区编号 (0: Sector 6, 1: Sector 7)
 * @retval  1: 擦除成功; 0: 失败
 * @note    【电压范围配置说明】：
 *          使用 FLASH_VOLTAGE_RANGE_3 (2.7V ~ 3.6V)，允许以 32 位并行字方式快速擦除整个 128KB 扇区。
 */
int bsp_storage_erase(unsigned bank)
{
    FLASH_EraseInitTypeDef erase = {0};
    uint32_t error;
    HAL_StatusTypeDef status;

    if (bank > 1 || HAL_FLASH_Unlock() != HAL_OK)
        return 0;

    erase.TypeErase = FLASH_TYPEERASE_SECTORS;
    /* Bank 0 映射至 Sector 6 (0x08040000)，Bank 1 映射至 Sector 7 (0x08060000) */
    erase.Sector = bank ? FLASH_SECTOR_7 : FLASH_SECTOR_6;
    erase.NbSectors = 1;
    erase.VoltageRange = FLASH_VOLTAGE_RANGE_3;

    status = HAL_FLASHEx_Erase(&erase, &error);
    (void)HAL_FLASH_Lock();

    return status == HAL_OK;
}
