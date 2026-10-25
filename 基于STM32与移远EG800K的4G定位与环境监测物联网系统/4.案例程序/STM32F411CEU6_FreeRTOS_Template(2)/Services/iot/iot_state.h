/**
 * ******************************************************************************
 * @file    iot_state.h
 * @brief   物联网系统全局状态机与跨任务中枢管理头文件
 *          - 提供线程安全的全局状态读写访问接口 (互斥量保护 + 复制快照)
 *          - 提供全局事件组 (EventGroup) 标志同步与唤醒
 *          - 提供跨任务异步请求队列 (Request Queue)，支持合并去重防溢出
 * ******************************************************************************
 */

#ifndef IOT_STATE_H
#define IOT_STATE_H

#include "iot/iot_types.h"
#include "Hardware/EG800K/gnss.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief   系统核心事件组标志位定义 (32位位图)
 */
enum
{
    IOT_EVENT_SIM       = 1,    /*!< BIT0: SIM 卡已就绪 */
    IOT_EVENT_NETWORK   = 2,    /*!< BIT1: 4G LTE 蜂窝蜂窝网络已注册附着 */
    IOT_EVENT_MQTT      = 4,    /*!< BIT2: OneNET MQTT 链路已建立并成功订阅主题 */
    IOT_EVENT_SENSOR    = 8,    /*!< BIT3: 温湿度传感器完成一次新鲜有效的数据采集 */
    IOT_EVENT_GNSS      = 16    /*!< BIT4: GNSS 卫星定位已更新有效坐标数据 */
};

/**
 * @brief   系统诊断统计计数器类型枚举
 */
typedef enum
{
    IOT_COUNT_REPORT_OK,        /*!< OneNET 平台成功确认接收计数 (code=200) */
    IOT_COUNT_REPORT_FAIL,      /*!< 数据上报超时或平台报错计数 */
    IOT_COUNT_AT_ERROR,         /*!< 模组通信 AT 指令异常返回 ERROR 计数 */
    IOT_COUNT_RECONNECT,        /*!< 网络或 MQTT 链路重连尝试计数 */
    IOT_COUNT_RX_LOSS           /*!< 串口接收溢出或帧丢失计数 */
} iot_counter_t;

/**
 * @brief   初始化 IoT 全局状态管理中枢
 * @note    创建静态互斥信号量、请求队列及事件标志组，开机自动从 Flash 恢复周期配置。
 */
void iot_state_init(void);

/**
 * @brief   获取系统当前状态快照 (线程安全复制)
 * @param[out] snapshot: 输出快照结构体缓存
 * @note    【快照机制与老化检测】：
 *          1. 在互斥锁保护下快速将全局 state 内存完整拷贝至 snapshot。
 *          2. 释放锁后，比对当前系统 Tick 计算传感器、GNSS 及定位数据的生存期 (TTL)；
 *             若超过设定的最大老化时限 (如温湿度 10s、GNSS 5s)，将快照内的有效性标志置 0，
 *             防止向云端或屏幕呈现已严重过期的僵死数据。
 */
void iot_state_get(iot_snapshot_t *snapshot);

/**
 * @brief   更新温湿度传感器采集结果
 * @param   temperature: 毫摄氏度 (m°C)
 * @param   humidity: 毫相对湿度 (m%RH)
 * @param   valid: 数据是否有效 (1: 有效, 0: 采集失败或传感器脱机)
 */
void iot_state_sensor(int32_t temperature, int32_t humidity, int valid);

/**
 * @brief   更新 GNSS 模组原始解算数据
 * @param   fix: 指向 EG800K 解算的原始 GNSS 定位信息指针
 * @param   valid: 定位是否有效 (1: 有效定位, 0: 未锁定)
 * @note    UTC 必须递增才更新采样时刻；模组重复旧缓存不会延长海拔/速度有效期。
 */
void iot_state_fix(const eg_gnss_fix_t *fix, int valid);

/**
 * @brief   更新 4G 网络及 MQTT 平台连接状态
 * @param   sim: SIM 卡状态 (1: 就绪, 0: 未检出)
 * @param   registered: 4G 蜂窝网络注册状态 (1: 已注册, 0: 搜网中)
 * @param   mqtt: OneNET MQTT 链路状态 (1: 已连接, 0: 断开)
 * @param   csq: 信号强度 (0~31, 99 表示未知)
 */
void iot_state_network(int sim, int registered, int mqtt, unsigned csq);

/**
 * @brief   更新 4G 模组固件及硬件型号信息
 * @param   model: 模组型号字符串
 */
void iot_state_model(const char *model);

/**
 * @brief   更新多源融合仲裁后的最终定位对象与卫星诊断信息
 * @param   fix: 仲裁定位对象
 * @param   status: 卫星详细搜星状态
 */
void iot_state_location(const location_fix_t *fix, const location_status_t *status);

/**
 * @brief   设置定位详情显示模式 (展开/收起)
 * @param   details: 1: 展开详细信息, 0: 紧凑模式
 */
void iot_state_location_details(int details);

/**
 * @brief   累加指定的系统运行诊断计数器
 * @param   counter: 计数器类型
 */
void iot_state_count(iot_counter_t counter);

/**
 * @brief   更新 LCD 屏幕交互状态 (页面与编辑参数)
 * @param   page: 当前页面索引 (0~3)
 * @param   editing: 是否正处于参数编辑状态
 * @param   edit: 当前编辑中的临时周期数值
 */
void iot_state_ui(unsigned page, int editing, unsigned edit);

/**
 * @brief   统一修改并持久化保存数据上报周期
 * @param   interval: 目标周期 (秒，允许 1~3600 秒)
 * @retval  1: 保存成功且已更新运行态; 0: 参数非法或 Flash 存储失败
 */
int iot_state_configure(uint32_t interval);

/**
 * @brief   更新本地保存提示状态 (供 UI 显示"正在保存"/"保存成功"/"保存失败")
 * @param   pending: 1: 正在写入 Flash, 0: 空闲
 * @param   ok: 1: 写入成功, 0: 写入失败
 */
void iot_state_local_save(int pending, int ok);

/**
 * @brief   获取当前系统的事件组状态位图
 * @retval  32 位事件组位图 (包含 IOT_EVENT_SIM, IOT_EVENT_NETWORK, IOT_EVENT_MQTT 等)
 */
uint32_t iot_state_events(void);

/**
 * @brief   提交异步业务请求至后台请求队列 (支持智能合并去重)
 * @param   request: 请求结构体指针
 * @retval  1: 提交成功或已合并处理; 0: 队列满丢弃
 * @note    【请求去重防溢出合并算法】：
 *          针对高频触发的 `IOT_REQ_GNSS` 或 `IOT_REQ_REPORT` 请求，
 *          进入临界区后检查已排队位图 `queued_events`；若队列中已有同类请求尚未被消费，
 *          直接复用已排队请求并返回成功，绝不向队列重复塞入冗余请求，彻底杜绝队列爆满与内存溢出风险。
 */
int iot_request_submit(const iot_request_t *request);

/**
 * @brief   从异步业务队列中提取一条待处理请求 (非阻塞)
 * @param[out] request: 提取出的请求数据缓存
 * @retval  1: 成功提取到一条请求; 0: 队列为空
 */
int iot_request_take(iot_request_t *request);

#ifdef __cplusplus
}
#endif

#endif /* IOT_STATE_H */
