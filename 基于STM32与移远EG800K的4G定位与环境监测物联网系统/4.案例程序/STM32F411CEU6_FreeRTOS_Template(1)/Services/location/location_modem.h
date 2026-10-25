/**
 * ******************************************************************************
 * @file    location_modem.h
 * @brief   4G 模组 (EG800K) 定位状态机与网络协议适配器头文件
 *          - 驱动模组执行 GNSS NMEA/AGNSS 配置、启动与读取
 *          - 调度执行 Wi-Fi AP 周边热点探针扫描 (AT+QWIFISCAN)
 *          - 调度执行 4G LTE 服务基站信息获取 (AT+QENG="servingcell")
 *          - 调度模组 HTTPS 栈向 OneNET LBS 接口发起位置反查请求
 *          - 维护 NTP / 模组硬件时钟 (CCLK) 同步与时序控制
 * ******************************************************************************
 */

#ifndef LOCATION_MODEM_H
#define LOCATION_MODEM_H

#include "location/location.h"
#include "Hardware/EG800K/eg800k.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief   初始化定位模组适配器状态
 * @param   now: 当前系统时钟 Tick (ms)
 */
void location_modem_init(uint32_t now);

/**
 * @brief   将最新卫星 GNSS 解算注入定位适配器
 * @param   fix: 模组解算的卫星定位对象
 * @param   now: 当前系统 Tick (ms)
 */
void location_modem_gnss(const eg_gnss_fix_t *fix, uint32_t now);

/**
 * @brief   定位适配器周期性心跳更新 (更新多源融合输出与扫描决策)
 * @param   now: 当前系统 Tick (ms)
 * @param   registered: 4G 网络是否已附着
 * @param   mqtt: OneNET 平台是否已建立连接
 * @retval  1: 定位状态发生变动或请求开启扫描窗口; 0: 无变动
 */
int location_modem_update(uint32_t now, int registered, int mqtt);

/**
 * @brief   生成模组在当前定位阶段待发送的 AT 指令
 * @param   now: 当前系统 Tick (ms)
 * @param   online: 设备当前是否处于联网在线状态
 * @param   can_scan: 通信业务当前是否允许执行 Wi-Fi 扫描 (避开 MQTT 关键传输期)
 * @param[out] out: 输出 AT 指令字符串缓冲区
 * @param   capacity: 缓冲区最大容量
 * @param[out] expect: 期望的响应类型 (EG_EXPECT_OK, EG_EXPECT_CONNECT, 等)
 * @param[out] timeout: 本条指令的超时时限 (ms)
 * @retval  1: 成功生成一条待发指令; 0: 当前无待发定位指令
 */
int location_modem_command(uint32_t now, int online, int can_scan, char *out, size_t capacity,
                           eg_expect_t *expect, uint32_t *timeout);

/**
 * @brief   向定位状态机送入模组返回的单行响应文本以供解析
 * @param   line: AT 响应单行文本
 * @param   now: 当前系统 Tick (ms)
 */
void location_modem_line(const char *line, uint32_t now);

/**
 * @brief   通知定位适配器当前执行的 AT 指令事务已结束
 * @param   ok: 1: 模组返回预期成功结果 (如 OK / 收到应答); 0: 指令超时或报错
 * @param   now: 当前系统 Tick (ms)
 */
void location_modem_complete(int ok, uint32_t now);

/**
 * @brief   获取当前待发送给模组的二进制或长文本数据 (如 SSL 证书、HTTP Header/Body)
 * @param[out] length: 数据长度 (字节)
 * @param[out] expect: 发送完毕后期望的模组后续响应类型
 * @retval  指向待发数据的指针; 若无数据待发返回 NULL
 */
const char *location_modem_data(size_t *length, eg_expect_t *expect);

/**
 * @brief   向待上报 OneNET 的 MQTT 物模型 JSON 负载中追加网络定位观测数据 (基站/WiFi)
 * @param[out] payload: 目标 JSON 字符串缓冲区
 * @param   capacity: 缓冲区最大容量
 * @retval  1: 追加成功或无需追加; 0: 缓冲区容量不足
 */
int location_modem_append(char *payload, size_t capacity);

/**
 * @brief   记录物模型定位属性已通过 MQTT 成功发出的事务
 * @param   id: 消息 ID
 * @param   now: 发送时刻 Tick (ms)
 */
void location_modem_posted(uint32_t id, uint32_t now);

/**
 * @brief   通知定位适配器 OneNET 平台对上述属性上报的应答确认 (ACK)
 * @param   id: 消息 ID
 * @param   ok: 1: 平台确认 code=200; 0: 平台拒绝或超时
 * @param   now: 当前系统 Tick (ms)
 */
void location_modem_ack(uint32_t id, int ok, uint32_t now);

/**
 * @brief   查询当前是否正处于高耗时 Wi-Fi 扫描或静默期
 * @retval  1: 正在扫描或窗口等待中; 0: 空闲
 */
int location_modem_scanning(void);

/**
 * @brief   查询是否有待上报至 OneNET 的观测数据 (Cell / WiFi AP)
 * @retval  1: 有观测数据待发; 0: 无
 */
int location_modem_observation_pending(void);

/**
 * @brief   强制重置当前定位有效性为无效 (通常用于外部手动触发重新寻星)
 */
void location_modem_no_fix(void);

/**
 * @brief   取消或打断当前定位网络事务
 * @param   now: 当前系统 Tick (ms)
 */
void location_modem_cancel(uint32_t now);

/**
 * @brief   检查当前正在执行的定位网络请求是否已超时
 * @param   now: 当前系统 Tick (ms)
 * @retval  1: 已超时失效; 0: 未超时
 */
int location_modem_expired(uint32_t now);

/**
 * @brief   处理网络注册上报事件 (+CREG / +CEREG URC)
 * @param   line: URC 文本行
 * @param   now: 当前系统 Tick (ms)
 */
void location_modem_registration(const char *line, uint32_t now);

/**
 * @brief   获取定位子动作编号的可读名称字符串 (用于日志诊断排查)
 * @param   action: 动作枚举 ID
 * @retval  常量字符串指针 (如 "WiFi scan", "HTTP GET", 等)
 */
const char *location_modem_action_name(unsigned action);

#ifdef __cplusplus
}
#endif

#endif /* LOCATION_MODEM_H */
