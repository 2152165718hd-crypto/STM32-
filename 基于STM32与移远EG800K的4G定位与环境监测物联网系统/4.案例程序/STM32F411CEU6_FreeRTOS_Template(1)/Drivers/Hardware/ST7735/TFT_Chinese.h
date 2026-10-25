/**
 ******************************************************************************
 * @file    TFT_Chinese.h
 * @brief   ST7735 TFT 中英文混合文本渲染引擎头文件
 *          - UTF-8 变长编码流解码与 Unicode 码点识别
 *          - 16x16 宋体中文字模点阵检索与渲染
 *          - 7x10 ASCII 字符与 16x16 汉字基线垂直居中对齐
 *          - 文本像素跨距测量与矩形视口边界裁剪
 ******************************************************************************
 */

#ifndef TFT_CHINESE_H
#define TFT_CHINESE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief       计算 UTF-8 字符串在屏幕上渲染所需的总像素宽度
 * @param[in]   text: 以 '\0' 结尾的 UTF-8 编码字符串指针
 * @retval      uint16_t: 渲染该字符串所需的像素总宽度 (ASCII 占 7 像素，汉字占 16 像素)
 */
uint16_t ST7735_TextWidth(const char *text);

/**
 * @brief       在指定边界宽度限制内绘制 UTF-8 中英文混合文本 (超出宽度自动截断)
 * @param[in]   x: 起始列坐标
 * @param[in]   y: 起始行坐标
 * @param[in]   width: 最大允许绘制的像素跨距宽度 (超出部分不予绘制)
 * @param[in]   text: 以 '\0' 结尾的 UTF-8 编码字符串
 * @param[in]   color: 文本前景色 (RGB565)
 * @param[in]   background: 文本背景色 (RGB565)
 */
void ST7735_DrawTextWithin(uint16_t x, uint16_t y, uint16_t width, const char *text, uint16_t color, uint16_t background);

/**
 * @brief       在指定坐标绘制 UTF-8 中英文混合文本 (以屏幕最右边界作为天然截断边界)
 * @param[in]   x: 起始列坐标
 * @param[in]   y: 起始行坐标
 * @param[in]   text: 以 '\0' 结尾的 UTF-8 编码字符串
 * @param[in]   color: 文本前景色 (RGB565)
 * @param[in]   background: 文本背景色 (RGB565)
 */
void ST7735_DrawText(uint16_t x, uint16_t y, const char *text, uint16_t color, uint16_t background);

#ifdef __cplusplus
}
#endif

#endif /* TFT_CHINESE_H */

