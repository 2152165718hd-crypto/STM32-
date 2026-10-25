/**
 ******************************************************************************
 * @file    stm32f4xx_it.h
 * @brief   系统异常与中断服务头文件
 *          - Cortex-M4 内核异常服务函数声明 (NMI, HardFault, MemManage, BusFault, UsageFault, SysTick)
 *          - 外设中断服务函数声明 (OTG_FS_IRQHandler)
 *          - FreeRTOS 运行时钩子与断言失败捕获接口
 *          - 注：vApplicationStackOverflowHook 由 FreeRTOS 官方 task.h 统一声明，
 *            此处不再重复声明，以避免与 TaskHandle_t 类型产生原型冲突。
 ******************************************************************************
 */

#ifndef __STM32F4xx_IT_H
#define __STM32F4xx_IT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ====================================================================
 * Cortex-M4 内核标准异常服务函数声明
 * ==================================================================== */
void NMI_Handler(void);
void HardFault_Handler(void);
void MemManage_Handler(void);
void BusFault_Handler(void);
void UsageFault_Handler(void);
void DebugMon_Handler(void);
void SysTick_Handler(void);

/* ====================================================================
 * 芯片外设中断服务函数声明
 * ==================================================================== */
void OTG_FS_IRQHandler(void);

/* ====================================================================
 * FreeRTOS 异常处理、监控钩子与断言函数声明
 * ==================================================================== */

/**
 * @brief  FreeRTOS 动态内存申请失败钩子函数
 * @note   当系统堆内存耗尽导致 pvPortMalloc() 返回 NULL 时由内核自动触发。
 */
void vApplicationMallocFailedHook(void);

/**
 * @brief  系统级断言失败处理函数 (configASSERT 宏展开目标)
 * @param  pcFile: 触发断言的源文件路径/文件名
 * @param  ulLine: 触发断言的源码行号
 */
void vAssertCalled(const char *pcFile, uint32_t ulLine);

#ifdef __cplusplus
}
#endif

#endif /* __STM32F4xx_IT_H */
