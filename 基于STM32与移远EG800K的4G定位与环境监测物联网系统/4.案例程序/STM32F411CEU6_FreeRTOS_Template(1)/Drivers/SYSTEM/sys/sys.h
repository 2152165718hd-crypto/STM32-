/**
 ******************************************************************************
 * @file    sys.h
 * @brief   系统控制中枢与硬件基础服务头文件
 *          - 96MHz 系统时钟与 48MHz USB 专用时钟树初始化
 *          - HSE 硬件故障与 16MHz HSI 自动平滑降级机制
 *          - 芯片出厂唯一 96 位 UID 与 Flash/SRAM 规格查询
 *          - 内核 NVIC 中断分组、待机模式与软复位控制
 ******************************************************************************
 */

#ifndef SYSTEM_SYS_H
#define SYSTEM_SYS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 系统时钟状态枚举
 */
typedef enum
{
    SYS_CLOCK_HSE_OK = 0,       /*!< 外部 25MHz 高速晶振正常，成功倍频至 96MHz 主频与 48MHz USB 时钟 */
    SYS_CLOCK_HSI_DEGRADED,     /*!< 外部晶振失效或 PLL 超时，已安全降级至 16MHz 内部 RC 振荡器 */
    SYS_CLOCK_FAILED            /*!< 时钟配置彻底失败 (连 HSI 回退也无法完成) */
} sys_clock_status_t;

/**
 * @brief 系统引导错误码枚举
 */
typedef enum
{
    SYS_BOOT_OK = 0,            /*!< 引导一切正常 */
    SYS_BOOT_CLOCK_DEGRADED,    /*!< 时钟处于降级模式 (USB 被迫禁用，LED 双闪报警) */
    SYS_BOOT_USB_FAILED         /*!< USB 外设初始化失败 */
} sys_boot_error_t;

/* 系统时钟当前运行状态 */
extern volatile sys_clock_status_t g_sys_clock_status;

/* 系统引导健康状态 */
extern volatile sys_boot_error_t g_sys_boot_error;

/* 时钟初始化失败时的底层 HAL 错误码记录 */
extern volatile uint32_t g_sys_clock_error;

/**
 * @brief 芯片硬件属性与规格快照结构体
 */
typedef struct
{
    uint32_t cpu_hz;    /*!< CPU 核心当前工作主频 (Hz) */
    uint16_t flash_kb;  /*!< 芯片出厂硬件 Flash 实际容量 (KB) */
    uint16_t sram_kb;   /*!< 芯片片上 SRAM 容量 (KB, STM32F411 恒定为 128KB) */
    uint32_t uid[3];    /*!< 芯片出厂烧录的 96 位硬件唯一身份标识符 (3 个 32 位字) */
} sys_device_info_t;

/**
 * @brief       获取当前 CPU 核心运行主频
 * @return      uint32_t: 当前时钟频率 (单位: Hz，正常模式为 96000000)
 */
uint32_t sys_get_clock_hz(void);

/**
 * @brief       查询芯片硬件规格信息 (读取系统只读寄存器)
 * @param[out]  info: 接收设备硬件信息的结构体指针
 */
void sys_get_device_info(sys_device_info_t *info);

/**
 * @brief       配置 STM32F411 系统时钟树 (96MHz CPU + 48MHz USB)
 * @return      sys_clock_status_t: 返回时钟状态 (HSE_OK / HSI_DEGRADED / FAILED)
 * @note        【时钟拓扑与降级设计】：
 *              1. 外部 25MHz 晶振 (HSE) -> M=25 分频得 1MHz -> N=192 倍频得 192MHz VCO 时钟；
 *              2. VCO 经过 P=2 分频得到 96MHz 系统主频 (SYSCLK / HCLK)；
 *              3. VCO 经过 Q=4 分频得到严格等于 48MHz 的 USB OTG FS 专用时钟；
 *              4. 若外部晶振无法起振，自动启用 16MHz 内部 HSI 降级，避免系统变砖。
 */
sys_clock_status_t sys_stm32_clock_init(void);

/**
 * @brief       初始化 NVIC 中断优先级分组为 Group 4 (全抢占无响应子优先级)
 * @note        FreeRTOS 官方针对 Cortex-M4 架构的强制要求。
 */
void sys_nvic_init(void);

/**
 * @brief       设置中断向量表基地址与偏移量
 * @param[in]   baseaddr: 基地址 (如 FLASH_BASE 0x08000000 或 SRAM_BASE 0x20000000)
 * @param[in]   offset: 偏移字节数 (需 512 字节对齐)
 */
void sys_nvic_set_vector_table(uint32_t baseaddr, uint32_t offset);

/**
 * @brief 执行 WFI (Wait For Interrupt) 指令进入低功耗睡眠等待
 */
void sys_wfi_set(void);

/**
 * @brief 关闭全局中断 (CPSID I)
 */
void sys_intx_disable(void);

/**
 * @brief 开启全局中断 (CPSIE I)
 */
void sys_intx_enable(void);

/**
 * @brief 设置主堆栈指针 (MSP) 寄存器值
 * @param[in] addr: 新的栈顶内存地址
 */
void sys_msr_msp(uint32_t addr);

/**
 * @brief 进入超低功耗待机模式 (Standby Mode)
 */
void sys_standby(void);

/**
 * @brief 触发 Cortex-M4 硬件系统级软复位 (NVIC_SystemReset)
 */
void sys_soft_reset(void);

#ifdef __cplusplus
}
#endif

#endif /* SYSTEM_SYS_H */
