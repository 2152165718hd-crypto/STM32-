/**
 ******************************************************************************
 * @file    task_display.c
 * @brief   TFT LCD 仪表盘图形渲染任务实现
 *          - 基于 IOT_UI_PERIOD_MS (200ms / 5Hz) 恒定节拍唤醒
 *          - 读取系统统一只读快照 (iot_snapshot_t)，运行微缓存局部差分刷新
 *          - 彻底消除传统全屏擦除带来的屏幕频闪，降低 SPI1 与 DMA2 带宽负载
 *          - 静态分配任务控制块与任务堆栈 (Zero Dynamic Memory)
 ******************************************************************************
 */

#include "tasks/task_iot.h"
#include "ui/ui_renderer.h"
#include "iot/iot_state.h"
#include "app_config.h"
#include "FreeRTOS.h"
#include "task.h"

/* 静态任务控制块 (TCB) */
static StaticTask_t control;

/* 静态任务堆栈 (1536 个字 = 6144 字节，满足中文字模展开与图元渲染需求) */
static StackType_t stack[1536];

/**
 * @brief       仪表盘图形渲染任务主循环入口
 * @param[in]   arg: 任务创建参数 (未使用)
 * @note        【图形差分刷新与快照读取时序】：
 *              1. 任务启动初期调用 ui_renderer_init()，完成 ST7735 硬件初始化与基底清屏；
 *              2. 重新校准 wake 时间基准，随后进入 200ms 周期循环 (vTaskDelayUntil)；
 *              3. 每次唤醒调用 iot_state_get(&s) 提取包含全部传感器、定位与网络指标的统一快照；
 *              4. 传递至 ui_renderer_draw(&s)，在控件微缓存驱动下执行局部脏矩形比对重绘。
 */
static void run(void *arg)
{
    TickType_t wake = xTaskGetTickCount();
    (void)arg;

    /* 初始化 LCD 屏幕控制器与 UI 渲染微缓存 */
    ui_renderer_init();

    wake = xTaskGetTickCount();
    for (;;)
    {
        iot_snapshot_t s;

        /* 获取最新系统状态只读快照 */
        iot_state_get(&s);

        /* 执行局部微缓存差分重绘 */
        ui_renderer_draw(&s);

        /* 绝对延时锁定 200ms (5Hz) 屏幕刷新时基 */
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(IOT_UI_PERIOD_MS));
    }
}

/**
 * @brief       初始化并创建仪表盘渲染静态任务
 */
void task_display_init(void)
{
    configASSERT(xTaskCreateStatic(run, "display", 1536, NULL, 2, stack, &control));
}

