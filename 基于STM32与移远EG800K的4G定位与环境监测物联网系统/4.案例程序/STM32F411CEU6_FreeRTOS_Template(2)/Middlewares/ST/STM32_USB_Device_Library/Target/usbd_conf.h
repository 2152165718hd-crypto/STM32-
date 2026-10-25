/**
 ******************************************************************************
 * @file    usbd_conf.h
 * @brief   USB Device 底层低级驱动配置头文件
 *          针对 STM32F411 全速 OTG 控制器定制编译宏与系统依赖
 ******************************************************************************
 */

#ifndef __USBD_CONF_H
#define __USBD_CONF_H

#include "stm32f4xx_hal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 启用 USB 全速物理层模式 (Embedded Full-Speed PHY)
 */
#define USE_USB_FS

/* ====================================================================
 * USB 协议栈核心尺寸与特性参数
 * ==================================================================== */
#define USBD_MAX_NUM_INTERFACES               2       /*!< CDC 类占用 2 个接口 (控制通信接口 CCI + 数据接口 DCI) */
#define USBD_MAX_NUM_CONFIGURATION            1       /*!< 支持的最大配置数 (标准 1 组配置) */
#define USBD_MAX_STR_DESC_SIZ                 0x100   /*!< 字符串描述符最大缓冲区大小 (256 字节) */
#define USBD_SELF_POWERED                     0       /*!< 默认通过 USB 总线供电 */
#define USBD_DEBUG_LEVEL                      0       /*!< 协议栈调试日志等级 (0: 关闭) */

/* ====================================================================
 * 协议栈内存管理与时延函数映射
 * ==================================================================== */

/**
 * @brief       单实例静态 CDC 类对象分配器 (中断安全，完全替代动态 malloc)
 * @param[in]   size: 申请内存字节数
 * @return      void*: 成功返回预分配的静态控制块地址；超限返回 NULL
 */
void *USBD_StaticAlloc(uint32_t size);

/**
 * @brief       静态 CDC 类对象释放器 (重置分配标志位)
 * @param[in]   object: 待释放的对象指针
 */
void USBD_StaticFree(void *object);

#define USBD_malloc                           USBD_StaticAlloc
#define USBD_free                             USBD_StaticFree
#define USBD_memset                           memset
#define USBD_memcpy                           memcpy
#define USBD_Delay                            HAL_Delay

#ifdef __cplusplus
}
#endif

#endif /* __USBD_CONF_H */
