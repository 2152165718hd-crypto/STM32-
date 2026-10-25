/**
 ******************************************************************************
 * @file    task_keys.c
 * @brief   4 路板载物理按键扫描与 UI 视图模型驱动任务实现
 *          - 10ms 严格无漂移周期唤醒 (pdMS_TO_TICKS(10))，运行 30ms 软件消抖与多级加速
 *          - 驱动 UI 页面导航路由与参数调节状态机 (ui_model_handle)
 *          - 配置保存事务跟踪：下发 IOT_REQ_CONFIG 请求并等待双 Bank Flash 提交完成
 *          - 支持 SW3 确认键 2000ms 长按触发即时上报 (IOT_REQ_REPORT)
 *          - 静态分配任务控制块与任务堆栈 (Zero Dynamic Memory)
 ******************************************************************************
 */

#include "tasks/task_iot.h"
#include "ui/key_input.h"
#include "BSP/KEY/bsp_key.h"
#include "iot/iot_state.h"
#include "FreeRTOS.h"
#include "task.h"

/* 静态任务控制块 (TCB) */
static StaticTask_t control;

/* 静态任务堆栈 (512 个字 = 2048 字节) */
static StackType_t stack[512];

/**
 * @brief       按键扫描与 UI 模型驱动任务主循环入口
 * @param[in]   arg: 任务创建参数 (未使用)
 * @note        【按键交互与系统状态机联动时序】：
 *              1. 10ms 节拍读取：调用 bsp_key_read_mask() 获取 4 路按键电平，
 *                 传入 key_input_sample() 完成滤波消抖并合成 UP/DOWN/OK/BACK/长按/连发事件；
 *              2. 配置保存异步状态机跟踪 (saving)：
 *                 - 当用户在 UI 界面点击 OK 保存上报周期时，触发 UI_ACTION_SAVE；
 *                 - 组装 IOT_REQ_CONFIG 请求并向 Modem 任务请求队列投递；
 *                 - 若投递成功，置位 saving 标志并锁定 UI，防止用户在 Flash 写入中途误操作；
 *                 - 后台 Flash 双 Bank 磨损均衡提交完毕后 (`!s.config_pending`)，解除锁定并退出编辑态；
 *              3. 长按即时上报：
 *                 - 捕获到 UI_ACTION_REPORT 动作时，立即向队列投递 IOT_REQ_REPORT 请求；
 *              4. 状态同步：调用 iot_state_ui() 与 iot_state_location_details() 将当前页码、
 *                 编辑状态与卫星详情子视图标志广播至系统全局快照供显示任务读取。
 */
static void run(void *arg)
{
    key_input_t input = {0};
    ui_model_t model = {0};
    uint8_t saving = 0;
    TickType_t wake = xTaskGetTickCount();
    (void)arg;

    for (;;)
    {
        iot_snapshot_t s;
        iot_request_t r = {IOT_REQ_GNSS, 0, 0, {0}};

        /* 获取最新系统状态快照 */
        iot_state_get(&s);

        /* 10ms 采样按键电平并合成按键事件 */
        uint16_t events =
            key_input_sample(&input, bsp_key_read_mask(), (uint32_t)xTaskGetTickCount());
        unsigned action;

        /* 若正在进行 Flash 保存，等待保存完毕后退出编辑态 */
        if (saving && !s.config_pending)
        {
            saving = 0;
            if (s.local_save_ok)
            {
                model.editing = 0;
            }
        }

        /* 运行 UI 状态机，根据按键事件推进页面路由与编辑状态 */
        action = saving ? UI_ACTION_NONE : ui_model_handle(&model, events, s.report_interval);

        /* 执行 UI 状态机输出动作 */
        if (action == UI_ACTION_SAVE)
        {
            r.kind = IOT_REQ_CONFIG;
            r.value = model.interval;
            iot_state_local_save(1, 1);
            if (iot_request_submit(&r))
            {
                saving = 1;
            }
            else
            {
                iot_state_local_save(0, 0);
            }
        }
        else if (action == UI_ACTION_REPORT)
        {
            r.kind = IOT_REQ_REPORT;
            (void)iot_request_submit(&r);
        }

        /* 将最新 UI 交互状态同步至系统快照 */
        iot_state_ui(model.page, model.editing, model.interval);
        iot_state_location_details(model.details);

        /* 严格锁定 10ms 扫描时钟基准 */
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(10));
    }
}

/**
 * @brief       初始化并创建按键扫描静态任务
 */
void task_keys_init(void)
{
    configASSERT(xTaskCreateStatic(run, "keys", 512, NULL, 5, stack, &control));
}

