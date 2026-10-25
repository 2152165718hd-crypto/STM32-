/**
 ******************************************************************************
 * @file    TFT_Data.h
 * @brief   ST7735 TFT 屏幕内置点阵字库头文件
 *          - FontDef 等宽点阵字体元数据结构体定义
 *          - 标准 ASCII 7x10 等宽字体声明 (Font_7x10)
 *          - 标准 ASCII 11x18 等宽放大字体声明 (Font_11x18)
 *          - 自定义动态字模扩展描述符声明 (Font_Custom)
 ******************************************************************************
 */

#ifndef __TFT_DATA_H__
#define __TFT_DATA_H__

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 点阵字模描述结构体
 */
typedef struct
{
	const uint8_t width;        /*!< 字符点阵宽度 (像素) */
	const uint8_t height;       /*!< 字符点阵高度 (像素) */
	const uint32_t *data;       /*!< 点阵位图原始数据数组首地址 */
} FontDef;

/* 标准 ASCII 7x10 紧凑型英文字体 (常用于状态栏、小标题、参数标签) */
extern const FontDef Font_7x10;

/* 标准 ASCII 11x18 大字号英文字体 (常用于温湿度读数、大数值强调展示) */
extern const FontDef Font_11x18;

/* 自定义动态扩展字体占位符 */
extern const FontDef Font_Custom;

#ifdef __cplusplus
}
#endif

#endif /* __TFT_DATA_H__ */

