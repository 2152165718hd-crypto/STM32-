/**
 ******************************************************************************
 * @file    task_gnss.c
 * @brief   GNSS 卫星定位定时轮询请求任务实现
 *          - 基于 1000ms (1Hz) 定时基准向业务请求队列投递 IOT_REQ_GNSS 请求
 *          - 依赖 iot_request_submit() 原生请求合并去重机制 (Request Coalescing)
 *          - 防止重复排队与内存膨胀，保持 Modem 服务任务负载均衡
 *          - 静态分配任务控制块与任务堆栈 (Zero Dynamic Memory)
 ******************************************************************************
 */

#include "tasks/task_iot.h"
#include "iot/iot_state.h"
#include "FreeRTOS.h"
#include "task.h"

/* 静态任务控制块 (TCB) */
static StaticTask_t control;

/* 静态任务堆栈 (384 个字 = 1536 字节) */
static StackType_t stack[384];

/**
 * @brief       GNSS 定时轮询任务主循环入口
 * @param[in]   arg: 任务创建参数 (未使用)
 * @note        【请求合并去重与定位调度协同】：
 *              1. 任务每隔 1000ms (1Hz) 唤醒一次，向 iot_state 请求队列投递 IOT_REQ_GNSS；
 *              2. 内部队列由 FreeRTOS 临界区保护；若队列中已存在未处理的 IOT_REQ_GNSS 请求，
 *                 iot_request_submit() 自动丢弃重复请求 (Coalesce)，绝不发生队列阻塞或溢出；
 *              3. Modem 状态机在适当时机弹出该请求并下发 `AT+QGPSLOC=2` 获取最新高精度位置。
 */
static void run(void *arg)
{
    TickType_t wake = xTaskGetTickCount();
    iot_request_t request = {IOT_REQ_GNSS, 0, 0, {0}};
    (void)arg;

    request.kind = IOT_REQ_GNSS;

    for (;;)
    {
        /* 投递 GNSS 查询请求 (已内置防抖合并) */
        (void)iot_request_submit(&request);

        /* 绝对延时锁定 1 秒周期 */
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(1000));
    }
}

/**
 * @brief       初始化并创建 GNSS 定时轮询静态任务
 */
void task_gnss_init(void)
{
    configASSERT(xTaskCreateStatic(run, "gnss", 384, NULL, 3, stack, &control));
}

