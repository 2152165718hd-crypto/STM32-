/**
 ******************************************************************************
 * @file    bsp_usb.h
 * @brief   板级支持包 - USB OTG FS 全速底层控制器硬件驱动头文件
 *          - STM32F411 USB OTG FS 专用 Packet RAM FIFO 硬件空间划分
 *          - USB 全局中断优先级配置与掩码控制
 *          - IN 端点硬件传输中止 (EP Abort) 与 FIFO 清刷
 *          - 致命故障状态下的应急单包有界硬件轮询发送接口
 ******************************************************************************
 */

#ifndef BSP_USB_H
#define BSP_USB_H

#include "stm32f4xx_hal.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* USB OTG FS 硬件 PCD 控制句柄 (仅供 BSP 内部及 ST Target 适配层共享，严禁任务直接访问) */
extern PCD_HandleTypeDef hpcd_USB_OTG_FS;

/**
 * @brief USB OTG FS 硬件中断优先级配置 (取值 6)
 *        【FreeRTOS 系统调用安全边界约束】：
 *        FreeRTOS 的 configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY 为 5。
 *        Cortex-M4 优先级数值越小优先级越高；数值 6 大于 5，意味着 USB 中断处于
 *        FreeRTOS 临界区安全管理范围内，允许在其中断回调中安全调用以 "FromISR" 结尾的 API。
 */
#define BSP_USB_IRQ_PRIORITY 6U

/**
 * @brief       初始化板载 USB OTG FS 物理控制器与专用 Packet RAM FIFO 分区
 * @param[in]   context: 协议栈上层回传的不透明上下文指针 (传给 pData)
 * @return      HAL_StatusTypeDef: HAL_OK 表示初始化成功
 */
HAL_StatusTypeDef bsp_usb_init(void *context);

/**
 * @brief       USB OTG FS 全局中断服务分发函数 (调用 HAL_PCD_IRQHandler)
 */
void bsp_usb_irq_handler(void);

/**
 * @brief       关闭 USB OTG FS 硬件中断响应 (带 DSB / ISB 内存与指令屏障)
 */
void bsp_usb_irq_disable(void);

/**
 * @brief       使能 USB OTG FS 硬件中断响应
 */
void bsp_usb_irq_enable(void);

/**
 * @brief       安全中止指定 IN 端点当前正在执行的硬件传输
 * @param[in]   endpoint: IN 端点逻辑地址 (如 CDC_IN_EP 0x81)
 * @retval      1: 成功中止传输并清刷 FIFO
 *              0: 中止失败或端点参数非法
 * @note        调用者须在关闭 USB 中断或互斥保护下调用。
 */
uint8_t bsp_usb_abort_transmit(uint8_t endpoint);

/**
 * @brief       致命崩溃 (HardFault) 状态下的极简单包有界硬件轮询发送
 * @param[in]   endpoint: IN 端点地址
 * @param[in]   buffer: 待发送数据首地址
 * @param[in]   length: 数据字节长度 (单包不得超过 63 字节)
 * @note        【极端安全边界保证】：
 *              在全局关中断模式下运行，直接将数据写入端点 FIFO 并轮询等待完成，
 *              内置 DWT 周期 (20ms) 与 200,000 次循环双重超时硬约束，即使 USB 拔出也绝不卡死。
 */
void bsp_usb_fault_send(uint8_t endpoint, const uint8_t *buffer, uint16_t length);

#ifdef __cplusplus
}
#endif

#endif /* BSP_USB_H */
