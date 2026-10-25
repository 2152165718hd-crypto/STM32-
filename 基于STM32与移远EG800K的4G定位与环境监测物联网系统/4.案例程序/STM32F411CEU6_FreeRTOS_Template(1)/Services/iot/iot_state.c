/**
 * ******************************************************************************
 * @file    iot_state.c
 * @brief   物联网系统全局状态机与跨任务中枢管理实现文件
 *          - 实现互斥锁保护的全局运行态数据操作
 *          - 实现快照模式 (Copy-on-Read) 与动态数据老化 (Stale) 校验
 *          - 实现防队列溢出的请求去重合并算法 (Request Coalescing)
 *          - 实现 FreeRTOS 事件标志组通知机制
 * ******************************************************************************
 */

#include "iot/iot_state.h"
#include "config/config_store.h"
#include "cloud_credentials.h"
#include "app_config.h"
#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"
#include "queue.h"
#include "event_groups.h"
#include <string.h>

/* 全局单例运行状态对象 */
static iot_snapshot_t state;

/* 保护 state 的互斥信号量及静态内存 */
static SemaphoreHandle_t lock;
static StaticSemaphore_t lock_mem;

/* 跨任务异步请求队列及静态内存 */
static QueueHandle_t requests;
static StaticQueue_t queue_mem;
static uint8_t queue_data[IOT_REQUEST_DEPTH * sizeof(iot_request_t)];

/* 全局事件广播标志组及静态内存 */
static EventGroupHandle_t events;
static StaticEventGroup_t event_mem;

/* 记录当前已入队等待处理的请求类型位图 (BIT0: GNSS, BIT1: REPORT)，用于合并去重 */
static uint8_t queued_events;

/**
 * @brief   获取全局状态互斥锁 (最多等待 100ms)
 */
static void take(void)
{
    configASSERT(xSemaphoreTake(lock, pdMS_TO_TICKS(100)) == pdTRUE);
}

/**
 * @brief   释放全局状态互斥锁
 */
static void give(void)
{
    configASSERT(xSemaphoreGive(lock) == pdTRUE);
}

/**
 * @brief   获取当前系统的事件组状态位图
 * @retval  32 位事件组位图
 */
uint32_t iot_state_events(void)
{
    return (uint32_t)xEventGroupGetBits(events);
}

/**
 * @brief   初始化 IoT 全局状态管理中枢
 * @note    使用静态内存分配所有 RTOS 核心对象，杜绝堆碎片风险。
 */
void iot_state_init(void)
{
    memset(&state, 0, sizeof(state));
    queued_events = 0;
    state.csq = 99;
    state.location.accuracy_m = -1;
    state.gnss_status.used = state.gnss_status.visible = state.gnss_status.hdop_centi = state.gnss_status.cn0 = -1;
    state.cloud_configured = CLOUD_CONFIGURED;

    /* 从片上 Flash 磨损均衡日志中加载保存的上报周期和版本序号 */
    config_store_load(&state.report_interval, &state.config_sequence);
    state.edit_interval = (uint16_t)state.report_interval;
    state.config_save_ok = state.local_save_ok = 1;

    /* 创建静态互斥锁、消息队列及事件组 */
    lock = xSemaphoreCreateMutexStatic(&lock_mem);
    requests = xQueueCreateStatic(IOT_REQUEST_DEPTH, sizeof(iot_request_t), queue_data, &queue_mem);
    events = xEventGroupCreateStatic(&event_mem);

    configASSERT(lock && requests && events);
}

/**
 * @brief   获取系统当前状态快照 (线程安全无死锁设计)
 * @param[out] snapshot: 输出快照结构体缓存
 * @note    【设计优势】：
 *          1. 仅在内存拷贝短时间内持有互斥锁，平均耗时仅数微秒，几乎零阻塞。
 *          2. 在锁外执行 TTL 生存期检查与老化判定：
 *             - 温湿度超过 IOT_SENSOR_STALE_MS 未更新则标记失效；
 *             - GNSS 超过 IOT_GNSS_STALE_MS 未定位则标记失效；
 *             - 网络定位超过自身 ttl_ms 则标记失效。
 *             这保证了调用者获得的数据既是最新的，又准确反映了时效性。
 */
void iot_state_get(iot_snapshot_t *snapshot)
{
    uint32_t now;

    take();
    *snapshot = state;
    give();

    now = (uint32_t)xTaskGetTickCount();

    /* 传感器数据老化失效校验 */
    if (now - snapshot->sensor_tick > IOT_SENSOR_STALE_MS)
        snapshot->sensor_valid = 0;

    /* GNSS 定位数据老化失效校验 */
    if (now - snapshot->gnss_tick > IOT_GNSS_STALE_MS)
        snapshot->gnss_valid = 0;

    /* 多源融合定位对象生存期计算与老化失效判定 */
    if (snapshot->location.source)
    {
        snapshot->location.age_s = (now - snapshot->location.tick) / 1000U;
        if (now - snapshot->location.tick > snapshot->location.ttl_ms)
            snapshot->location.valid = 0;
    }
}

/**
 * @brief   更新温湿度传感器采集结果
 * @param   temperature: 毫摄氏度 (m°C)
 * @param   humidity: 毫相对湿度 (m%RH)
 * @param   valid: 数据是否有效 (1: 有效, 0: 采集失败)
 */
void iot_state_sensor(int32_t temperature, int32_t humidity, int valid)
{
    take();
    state.sensor_valid = (uint8_t) !!valid;
    if (valid)
    {
        state.temperature_milli = temperature;
        state.humidity_milli = humidity;
        state.sensor_tick = (uint32_t)xTaskGetTickCount();
    }
    give();

    /* 广播事件标志 */
    if (valid)
        xEventGroupSetBits(events, IOT_EVENT_SENSOR);
    else
        xEventGroupClearBits(events, IOT_EVENT_SENSOR);
}

/**
 * @brief   更新具有新 UTC 的 GNSS 原始定位解算数据，缓存重复不能刷新有效期
 * @param   fix: GNSS 定位信息指针
 * @param   valid: 定位是否有效 (1: 有效, 0: 无定位)
 */
void iot_state_fix(const eg_gnss_fix_t *fix, int valid)
{
    take();
    if (!valid || !fix)
        state.gnss_valid = 0;
    else if (!state.utc_time[0] || strcmp(fix->utc_time, state.utc_time) > 0)
    {
        state.gnss_valid = 1;
        state.latitude_e7 = fix->latitude_e7;
        state.longitude_e7 = fix->longitude_e7;
        state.altitude_cm = fix->altitude_cm;
        state.speed_cms = fix->speed_cms;
        memcpy(state.utc_time, fix->utc_time, sizeof(state.utc_time));
        state.gnss_tick = (uint32_t)xTaskGetTickCount();
    }
    valid = state.gnss_valid && (uint32_t)xTaskGetTickCount() - state.gnss_tick <= IOT_GNSS_STALE_MS;
    give();

    /* 广播 GNSS 事件标志 */
    if (valid)
        xEventGroupSetBits(events, IOT_EVENT_GNSS);
    else
        xEventGroupClearBits(events, IOT_EVENT_GNSS);
}

/**
 * @brief   更新 4G 蜂窝网络及 MQTT 连接状态
 * @param   sim: SIM 卡识别状态 (1/0)
 * @param   registered: 4G LTE 网络附着状态 (1/0)
 * @param   mqtt: OneNET 平台连接状态 (1/0)
 * @param   csq: 信号强度 (0~31, 99 表示无效)
 */
void iot_state_network(int sim, int registered, int mqtt, unsigned csq)
{
    uint32_t bits = (sim ? IOT_EVENT_SIM : 0U) | (registered ? IOT_EVENT_NETWORK : 0U) |
                    (mqtt ? IOT_EVENT_MQTT : 0U);

    take();
    state.sim_ready = (uint8_t) !!sim;
    state.network_registered = (uint8_t) !!registered;
    state.mqtt_connected = (uint8_t) !!mqtt;
    state.csq = (uint8_t)(csq <= 31 ? csq : 99);
    give();

    /* 清除失效标志并设置有效标志 */
    xEventGroupClearBits(events, (IOT_EVENT_SIM | IOT_EVENT_NETWORK | IOT_EVENT_MQTT) & ~bits);
    xEventGroupSetBits(events, bits);
}

/**
 * @brief   更新多源融合仲裁后的最终定位对象与卫星诊断信息
 * @param   fix: 仲裁定位对象
 * @param   status: 卫星详细搜星状态
 */
void iot_state_location(const location_fix_t *fix, const location_status_t *status)
{
    take();
    state.location = *fix;
    state.gnss_status = *status;
    give();
}

/**
 * @brief   设置定位详情显示模式 (展开/收起)
 * @param   details: 1: 展开详细信息, 0: 紧凑模式
 */
void iot_state_location_details(int details)
{
    take();
    state.location_details = (uint8_t) !!details;
    give();
}

/**
 * @brief   更新 4G 模组固件及硬件型号信息
 * @param   model: 模组型号字符串
 */
void iot_state_model(const char *model)
{
    take();
    strncpy(state.module_model, model, sizeof(state.module_model) - 1);
    state.module_model[sizeof(state.module_model) - 1] = 0;
    give();
}

/**
 * @brief   累加指定的系统运行诊断计数器
 * @param   counter: 计数器类型
 */
void iot_state_count(iot_counter_t counter)
{
    take();
    switch (counter)
    {
    case IOT_COUNT_REPORT_OK:
        state.reports_ok++;
        state.last_report_tick = (uint32_t)xTaskGetTickCount();
        break;
    case IOT_COUNT_REPORT_FAIL:
        state.reports_failed++;
        break;
    case IOT_COUNT_AT_ERROR:
        state.at_errors++;
        break;
    case IOT_COUNT_RECONNECT:
        state.reconnects++;
        break;
    case IOT_COUNT_RX_LOSS:
        state.rx_losses++;
        break;
    default:
        break;
    }
    give();
}

/**
 * @brief   更新 LCD 屏幕交互状态 (页面与编辑参数)
 * @param   page: 当前页面索引 (0~3)
 * @param   editing: 是否正处于参数编辑状态
 * @param   edit: 当前编辑中的临时周期数值
 */
void iot_state_ui(unsigned page, int editing, unsigned edit)
{
    take();
    state.page = (uint8_t)page;
    state.editing = (uint8_t) !!editing;
    state.edit_interval = (uint16_t)edit;
    give();
}

/**
 * @brief   统一修改并持久化保存数据上报周期
 * @param   interval: 目标周期 (秒，允许 1~3600 秒)
 * @retval  1: 保存成功且已更新运行态; 0: 失败
 */
int iot_state_configure(uint32_t interval)
{
    uint32_t sequence;
    int ok = config_store_save(interval, &sequence);

    take();
    state.config_save_ok = (uint8_t)ok;
    if (ok)
    {
        state.report_interval = interval;
        state.config_sequence = sequence;
    }
    give();

    return ok;
}

/**
 * @brief   更新本地保存提示状态 (供 UI 显示"正在保存"/"保存成功"/"保存失败")
 * @param   pending: 1: 正在写入 Flash, 0: 空闲
 * @param   ok: 1: 写入成功, 0: 写入失败
 */
void iot_state_local_save(int pending, int ok)
{
    take();
    state.config_pending = (uint8_t) !!pending;
    state.config_save_ok = state.local_save_ok = (uint8_t) !!ok;
    give();
}

/**
 * @brief   提交异步业务请求至后台请求队列 (支持智能合并去重)
 * @param   request: 请求结构体指针
 * @retval  1: 提交成功或已合并处理; 0: 队列满丢弃
 * @note    【请求去重合并机制】：
 *          1. 对于 IOT_REQ_GNSS 与 IOT_REQ_REPORT，如果上一次提交的同类请求还在队列中等待处理，
 *             无需重复添加相同的请求，直接复用现有的排队请求并返回成功；
 *          2. 该逻辑在 RTOS 临界区 (taskENTER_CRITICAL) 中执行，避免多任务并发竞争。
 */
int iot_request_submit(const iot_request_t *request)
{
    int ok;
    uint8_t bit = request->kind == IOT_REQ_GNSS ? 1U : (request->kind == IOT_REQ_REPORT ? 2U : 0U);

    taskENTER_CRITICAL();
    if (bit && (queued_events & bit))
    {
        /* 已有相同类型的未处理请求正在排队，智能合并去重 */
        ok = 1;
    }
    else
    {
        /* 尝试向队列发送请求 */
        ok = xQueueSend(requests, request, 0) == pdTRUE;
        if (ok)
            queued_events |= bit;
    }
    taskEXIT_CRITICAL();

    return ok;
}

/**
 * @brief   从异步业务队列中提取一条待处理请求 (非阻塞)
 * @param[out] request: 提取出的请求数据缓存
 * @retval  1: 成功提取到一条请求; 0: 队列为空
 */
int iot_request_take(iot_request_t *request)
{
    int ok;

    taskENTER_CRITICAL();
    ok = xQueueReceive(requests, request, 0) == pdTRUE;
    if (ok)
    {
        /* 提取成功，清除排队位图中对应的标志位，允许后续再次排队 */
        if (request->kind == IOT_REQ_GNSS)
            queued_events &= (uint8_t)~1U;
        else if (request->kind == IOT_REQ_REPORT)
            queued_events &= (uint8_t)~2U;
    }
    taskEXIT_CRITICAL();

    return ok;
}
