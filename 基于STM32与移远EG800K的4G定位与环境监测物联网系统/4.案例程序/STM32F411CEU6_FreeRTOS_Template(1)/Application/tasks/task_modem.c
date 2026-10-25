/**
 ******************************************************************************
 * @file    task_modem.c
 * @brief   4G 通信模组与 OneNET 物联网云平台服务主任务实现
 *          - 基于 5ms 高频调度节拍驱动 EG800K AT 命令状态机 (modem_service_poll)
 *          - 集成 33 项状态迁移机、URC 实时分发、MQTT 遥测上报与属性下发应答
 *          - 驱动多源定位子系统 (GNSS + LBS Wi-Fi/基站定位) 轮询交互
 *          - 静态分配任务控制块与任务堆栈 (Zero Dynamic Memory)
 ******************************************************************************
 */

#include "tasks/task_iot.h"
#include "modem/modem_service.h"
#include "FreeRTOS.h"
#include "task.h"

/* 静态任务控制块 (TCB) */
static StaticTask_t control;

/* 静态任务堆栈 (2048 个字 = 8192 字节，满足复杂 JSON 物模型组包与 AT 流式解析需求) */
static StackType_t stack[2048];

/**
 * @brief       4G 模组与云平台服务主任务运行入口
 * @param[in]   arg: 任务创建参数 (未使用)
 * @note        【模组状态机驱动与轮询周期】：
 *              1. 任务启动调用 modem_service_init()，复位通信状态、初始化双 Bank 配置日志；
 *              2. 主循环中以 5ms (pdMS_TO_TICKS(5)) 节拍连续调用 modem_service_poll()；
 *              3. 轮询过程负责：
 *                 - 消费 USART1 DMA 环形缓冲区中的 AT 回复行与 URC 主动上报；
 *                 - 推进 4G 模组开机同步、SIM 卡检测、PDP 激活与 OneNET MQTT 登录握手；
 *                 - 处理上报周期到期或按键触发的传感器遥测物模型 JSON 上报；
 *                 - 响应并执行云端下发的设备属性修改指令，触发双 Bank Flash 磨损均衡持久化。
 */
static void run(void *arg)
{
    (void)arg;

    /* 初始化 4G 模组服务上下文、配置存储与状态机 */
    modem_service_init();

    for (;;)
    {
        /* 轮询推进 AT 状态机、URC 派发与云端消息流 */
        modem_service_poll();

        /* 短暂让出 CPU 5ms，保障低优先级显示与采集任务获得时间片 */
        vTaskDelay(pdMS_TO_TICKS(5));
    }
}

/**
 * @brief       初始化并创建 4G Modem 服务核心静态任务 (优先级 6，全系统最高业务优先级)
 */
void task_modem_init(void)
{
    configASSERT(xTaskCreateStatic(run, "modem", 2048, NULL, 6, stack, &control));
}

