/**
 ******************************************************************************
 * @file    usbd_desc.h
 * @brief   USB CDC 虚拟串口描述符头文件
 *          声明标准设备描述符表结构与全局变量
 ******************************************************************************
 */

#ifndef __USBD_DESC_H
#define __USBD_DESC_H

#include "usbd_def.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 序列号字符串描述符字节长度 (Unicode UTF-16LE 编码)
 */
#define USB_SIZ_STRING_SERIAL   0x1A

/**
 * @brief 虚拟串口 (VCP) 标准描述符结构体导出
 */
extern USBD_DescriptorsTypeDef VCP_Desc;

#ifdef __cplusplus
}
#endif

#endif /* __USBD_DESC_H */
