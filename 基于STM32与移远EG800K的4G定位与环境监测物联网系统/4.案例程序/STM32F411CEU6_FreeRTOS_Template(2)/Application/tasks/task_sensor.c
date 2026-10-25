/**
 ******************************************************************************
 * @file    task_sensor.c
 * @brief   SHT31 温湿度环境传感器周期性采集任务实现
 *          - 基于 IOT_SENSOR_PERIOD_MS (1000ms / 1Hz) 严格无漂移周期唤醒
 *          - 软件 I2C 总线自动锁死探测与 9 个 SCL 时钟脉冲自愈恢复
 *          - 读取毫摄氏度温度与千分之一相对湿度，同步更新至统一业务状态机
 *          - 静态分配任务控制块与任务堆栈 (Zero Dynamic Memory)
 ******************************************************************************
 */

#include "tasks/task_iot.h"
#include "Hardware/SHT31/sht31.h"
#include "iot/iot_state.h"
#include "app_config.h"
#include "FreeRTOS.h"
#include "task.h"

/* 静态任务控制块 (TCB) */
static StaticTask_t control;

/* 静态任务堆栈 (768 个字 = 3072 字节) */
static StackType_t stack[768];

/**
 * @brief       温湿度传感器采集任务主循环入口
 * @param[in]   arg: 任务创建参数 (未使用)
 * @note        【传感器周期性采集与状态机同步机制】：
 *              1. 上电初期调用 sht31_init()，自动探测 0x44 / 0x45 设备地址并读取状态寄存器；
 *              2. 采用 vTaskDelayUntil 严格锁定 1000ms 定时周期，避免任务累积时基漂移；
 *              3. 单次读取 (sht31_read) 若成功，获得毫度温度 (0.001 ℃) 与千分相对湿度 (0.001 %RH)；
 *              4. 调用 iot_state_sensor(t, h, ok) 更新业务状态机快照，并刷新 TTL 有效期。
 */
static void run(void *arg)
{
    TickType_t wake = xTaskGetTickCount();
    (void)arg;

    /* 初始化 SHT31 传感器外设 */
    (void)sht31_init();

    for (;;)
    {
        int32_t t = 0, h = 0;
        int ok = sht31_read(&t, &h);

        /* 向业务状态机提交最新温湿度读数及有效性标志 */
        iot_state_sensor(t, h, ok);

        /* 绝对延时等待下一采样周期 */
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(IOT_SENSOR_PERIOD_MS));
    }
}

/**
 * @brief       初始化并创建温湿度采集静态任务
 */
void task_sensor_init(void)
{
    configASSERT(xTaskCreateStatic(run, "sensor", 768, NULL, 4, stack, &control));
}

