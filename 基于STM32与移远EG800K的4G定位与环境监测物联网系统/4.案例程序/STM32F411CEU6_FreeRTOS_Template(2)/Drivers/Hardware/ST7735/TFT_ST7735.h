/**
 * ******************************************************************************
 * @file    TFT_ST7735.h
 * @brief   ST7735 1.8寸 TFT 彩屏驱动器件层头文件 (160x128 横屏显示)
 *          - 分辨率与方向控制 (默认 160x128 横屏 ROTATION_90, 兼容 ROTATION_270)
 *          - ST7735 芯片物理窗口偏移修正 (X=2, Y=1)
 *          - 16 位真彩色 RGB565 颜色定义与色彩合成宏
 *          - 基础绘图图形库 API (画点、画线、矩形、填充、单字符、字符串、位图渲染)
 * ******************************************************************************
 */

#ifndef ST7735_H
#define ST7735_H

#include <stdint.h>
#include <stddef.h>
#include "Hardware/ST7735/TFT_Data.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief   SPI DMA 块传输单次最大字节缓冲区大小
 */
#define ST7735_TX_BUFFER_SIZE   1024U

/**
 * @brief   ST7735 内部显存物理行与列地址偏移量 (由硬件玻璃贴片位置决定)
 */
#define ST7735_XSTART           2
#define ST7735_YSTART           1

/**
 * @brief   屏幕物理长宽标称规格 (竖屏物理基准为 128x160)
 */
#define ST7735_WIDTH            128
#define ST7735_HEIGHT           160

/* 屏幕旋转方向模式定义 */
#define ST7735_ROTATION_0       0U  /*!< 0° 竖屏 (128x160) */
#define ST7735_ROTATION_90      1U  /*!< 90° 横屏 (160x128, 当前工程默认) */
#define ST7735_ROTATION_180     2U  /*!< 180° 倒立竖屏 */
#define ST7735_ROTATION_270     3U  /*!< 270° 反向横屏 (若屏幕硬件反向贴装时使用) */

#ifndef ST7735_ROTATION
#define ST7735_ROTATION         ST7735_ROTATION_90
#endif

/* 轴向镜像翻转开关: 1=翻转, 0=不翻转 */
#define ST7735_FLIP_X           1
#define ST7735_FLIP_Y           1

/* 像素格式与颜色模式 */
#define ST7735_MADCTL_RGB       0x00
#define ST7735_MADCTL_BGR       0x08
#define ST7735_MADCTL_MODE      ST7735_MADCTL_RGB

/* 颜色反转模式 (0: 正常, 1: 反色) */
#define ST7735_INVERSE          0

/* 常用 RGB565 颜色宏定义 (16位) */
#define ST7735_BLACK            0x0000
#define ST7735_BLUE             0x001F
#define ST7735_RED              0xF800
#define ST7735_GREEN            0x07E0
#define ST7735_CYAN             0x07FF
#define ST7735_MAGENTA          0xF81F
#define ST7735_YELLOW           0xFFE0
#define ST7735_WHITE            0xFFFF

/**
 * @brief   RGB888 24位真彩色转换为 RGB565 16位颜色宏
 * @param   r: 红色分量 (0~255, 取高5位)
 * @param   g: 绿色分量 (0~255, 取高6位)
 * @param   b: 蓝色分量 (0~255, 取高5位)
 */
#define ST7735_COLOR565(r, g, b) (((r & 0xF8) << 8) | ((g & 0xFC) << 3) | ((b & 0xF8) >> 3))

/**
 * @brief   初始化 ST7735 屏幕控制器 (执行软复位、退出休眠、色彩模式及电源初始化序列)
 */
void ST7735_Init(void);

/**
 * @brief   设置屏幕显示旋转方向
 * @param   rotation: ST7735_ROTATION_0, 90, 180, 270
 */
void ST7735_SetRotation(uint8_t rotation);

/**
 * @brief   获取当前旋转方向下的屏幕可视宽度 (横屏时为 160)
 */
uint16_t ST7735_GetWidth(void);

/**
 * @brief   获取当前旋转方向下的屏幕可视高度 (横屏时为 128)
 */
uint16_t ST7735_GetHeight(void);

/**
 * @brief   设置屏幕背光状态 (1: 打开, 0: 关闭)
 */
void ST7735_Backlight(uint8_t on);

/**
 * @brief   在屏幕指定绝对坐标点绘制单个像素
 * @param   x: 横坐标 (0 ~ Width-1)
 * @param   y: 纵坐标 (0 ~ Height-1)
 * @param   color: RGB565 颜色值
 */
void ST7735_DrawPixel(uint16_t x, uint16_t y, uint16_t color);

/**
 * @brief   在指定区域填充单色实心矩形
 * @param   x: 起始横坐标
 * @param   y: 起始纵坐标
 * @param   width: 矩形宽度
 * @param   height: 矩形高度
 * @param   color: 填充 RGB565 颜色
 */
void ST7735_DrawRectangle(uint16_t x, uint16_t y, uint16_t width, uint16_t height, uint16_t color);

/**
 * @brief   绘制单个 ASCII 字符
 * @param   x: 起始横坐标
 * @param   y: 起始纵坐标
 * @param   c: ASCII 字符 ('A' ~ 'z')
 * @param   color: 字符前景色
 * @param   bgColor: 字符背景色
 * @param   font: 所选字体点阵模型指针 (Font_7x10, Font_11x18 等)
 */
void ST7735_DrawChar(uint16_t x, uint16_t y, char c, uint16_t color, uint16_t bgColor, const FontDef *font);

/**
 * @brief   绘制 ASCII 字符串
 * @param   x: 起始横坐标
 * @param   y: 起始纵坐标
 * @param   str: 字符串首地址
 * @param   color: 前景色
 * @param   bgColor: 背景色
 * @param   font: 字体模型
 */
void ST7735_DrawString(uint16_t x, uint16_t y, const char *str, uint16_t color, uint16_t bgColor, const FontDef *font);

/**
 * @brief   以纯色快速填充整屏
 * @param   color: RGB565 颜色值
 */
void ST7735_FillScreen(uint16_t color);

/**
 * @brief   在指定窗口区域绘制 16 位 RGB565 格式图像位图
 * @param   x: 起始横坐标
 * @param   y: 起始纵坐标
 * @param   width: 图像宽度
 * @param   height: 图像高度
 * @param   image: RGB565 大端字节流图像指针
 */
void ST7735_DrawImage(uint16_t x, uint16_t y, uint16_t width, uint16_t height, const uint8_t *image);

#ifdef __cplusplus
}
#endif

#endif /* ST7735_H */
