/**
 ******************************************************************************
 * @file    ui_renderer.h
 * @brief   TFT LCD 仪表盘图形渲染引擎与多页面卡片视图头文件
 *          - 基于微缓存 (Widget Differential Cache) 的局部差分刷新机制
 *          - 4 套专业卡片布局 (环境监测、高精定位与卫星诊断、4G 与 MQTT 链路、参数设置)
 *          - 160x128 横屏全景布局与沉浸式暗黑科技风格调色盘
 ******************************************************************************
 */

#ifndef UI_RENDERER_H
#define UI_RENDERER_H

#include "iot/iot_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief       初始化 UI 渲染引擎及 LCD 显示硬件
 * @note        完成 ST7735 控制器上电配置、全屏暗黑背景填充、重置局部刷新控件缓存。
 */
void ui_renderer_init(void);

/**
 * @brief       依据最新系统快照渲染当前活动卡片页面
 * @param[in]   snapshot: 包含传感器、定位、网络、配置与按键状态的统一只读快照指针
 * @note        采用局部差分重绘技术，仅当文本、颜色或对齐发生变更时才向 SPI 发送像素，
 *              彻底消除全屏刷新带来的闪烁感，并大幅节约 SPI 总线带宽与 CPU 负载。
 */
void ui_renderer_draw(const iot_snapshot_t *snapshot);

#ifdef __cplusplus
}
#endif

#endif /* UI_RENDERER_H */

