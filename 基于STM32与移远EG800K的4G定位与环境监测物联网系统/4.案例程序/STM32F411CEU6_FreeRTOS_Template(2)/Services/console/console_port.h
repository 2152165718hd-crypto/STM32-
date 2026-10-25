/**
 ******************************************************************************
 * @file    console_port.h
 * @brief   控制台与 USB CDC 跨模块内部适配集成接口 (Integration Port Header)
 *          连接 Core 中断入口、ST Target 协议栈适配器与 Fault 故障诊断服务。
 *          严格禁止 HAL 硬件句柄或 FreeRTOS 内核对象穿透此接口。
 ******************************************************************************
 */

#ifndef SERVICES_CONSOLE_PORT_H
#define SERVICES_CONSOLE_PORT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief USB 总线生命周期事件枚举 (由 ST Target 层回调触发并上报)
 */
typedef enum
{
    USB_CDC_BUS_RESET,          /*!< USB 总线复位事件 */
    USB_CDC_BUS_DISCONNECT,     /*!< USB 物理断开或 VBUS 掉电事件 */
    USB_CDC_BUS_SUSPEND,        /*!< USB 总线挂起休眠事件 */
    USB_CDC_BUS_RESUME          /*!< USB 总线唤醒恢复事件 */
} usb_cdc_bus_event_t;

/**
 * @brief USB 全局中断统一分发入口 (由 Core/stm32f4xx_it.c 转发调用)
 */
void usb_cdc_irq_handler(void);

/**
 * @brief USB 总线事件通知接口 (由 Middlewares Target 适配层调用)
 */
void usb_cdc_bus_event(usb_cdc_bus_event_t event);

/**
 * @brief 标记系统进入致命故障模式 (由 Services/fault/fault.c 在崩溃时调用)
 */
void usb_cdc_fault_enter(void);

/**
 * @brief 查询系统当前是否处于致命故障模式
 * @retval 1: 处于故障状态; 0: 正常运行
 */
uint8_t usb_cdc_in_fault(void);

/**
 * @brief 故障状态下的极简无中断轮询发送数据
 */
void usb_cdc_poll_send(const uint8_t *buffer, uint16_t length);

/**
 * @brief 故障状态下的极简无中断轮询发送字符串
 */
void usb_cdc_poll_send_str(const char *str);

#ifdef __cplusplus
}
#endif

#endif /* SERVICES_CONSOLE_PORT_H */
