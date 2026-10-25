/**
 * ******************************************************************************
 * @file    iot_types.h
 * @brief   物联网系统核心数据类型与消息结构体定义头文件
 *          - 定义系统全局状态快照结构体 (iot_snapshot_t)
 *          - 定义各任务间异步请求类型与结构体 (iot_request_t)
 * ******************************************************************************
 */

#ifndef IOT_TYPES_H
#define IOT_TYPES_H

#include <stdint.h>
#include <stddef.h>
#include "location/location.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief   物联网系统全局状态快照结构体 (Thread-Safe Snapshot)
 * @note    此结构体封装了传感器、定位、4G网络、云平台连接、屏幕UI及统计诊断等所有运行态数据。
 *          通过复制快照模式 (Copy-on-Read)，各任务在读取时互不阻塞、无数据竞争撕裂风险。
 */
typedef struct
{
    /* ---------------- 环境传感器数据 (SHT31) ---------------- */
    int32_t temperature_milli;  /*!< 温度值 (单位: 毫摄氏度 m°C, 即真实温度 * 1000) */
    int32_t humidity_milli;     /*!< 相对湿度值 (单位: 毫百分比 m%RH, 即真实湿度 * 1000) */

    /* ---------------- GNSS / 多源融合定位数据 ---------------- */
    int32_t latitude_e7;        /*!< 纬度 (单位: 10^(-7) 度, WGS-84 坐标系, 正数代表北纬 N, 负数代表南纬 S) */
    int32_t longitude_e7;       /*!< 经度 (单位: 10^(-7) 度, WGS-84 坐标系, 正数代表东经 E, 负数代表西经 W) */
    int32_t altitude_cm;        /*!< 海拔高度 (单位: 厘米 cm) */
    int32_t speed_cms;          /*!< 地面运动速度 (单位: 厘米/秒 cm/s) */

    /* ---------------- 时间戳与周期管理 ---------------- */
    uint32_t sensor_tick;       /*!< 最近一次温湿度数据成功采集时的系统 Tick (ms) */
    uint32_t gnss_tick;         /*!< 最近一次卫星定位数据更新时的系统 Tick (ms) */
    uint32_t report_interval;   /*!< 当前生效的云平台数据上报周期 (秒，默认 2s，范围 1~3600s) */
    uint32_t config_sequence;   /*!< 当前配置存储版本序号 (Flash 磨损均衡日志递增版本号) */

    /* ---------------- 系统运行统计与网络诊断计数 ---------------- */
    uint32_t reports_ok;        /*!< 成功上报至 OneNET 物模型平台的累计次数 (收到平台 code=200 应答) */
    uint32_t reports_failed;    /*!< 上报失败或超时的累计次数 */
    uint32_t at_errors;         /*!< 模组底层 AT 指令交互报错累计次数 */
    uint32_t reconnects;        /*!< 网络或 MQTT 链路断开重连累计触发次数 */
    uint32_t rx_losses;         /*!< 串口接收溢出或丢包累计次数 */
    uint32_t last_report_tick;  /*!< 最近一次成功上报的系统 Tick (ms) */

    /* ---------------- 时间与模组硬件信息 ---------------- */
    char utc_time[21];          /*!< 定位或网络同步的 UTC 时间字符串 ("YYYY-MM-DDTHH:MM:SSZ") */
    char module_model[64];      /*!< EG800K 模组型号及固件版本字符串 (如 "EG800KCNGC...") */

    /* ---------------- 状态标志位 ---------------- */
    uint8_t sensor_valid;       /*!< 温湿度数据有效性标志 (1: 新鲜且有效, 0: 未就绪或已过期老化) */
    uint8_t gnss_valid;         /*!< 卫星直接定位有效标志 (1: 有效定位, 0: 卫星搜星中或无解) */
    uint8_t csq;                /*!< 4G LTE 信号质量强度 CSQ (0~31, 99 表示未知或未检测到信号) */
    uint8_t sim_ready;          /*!< SIM 卡就绪标志 (1: 识别成功, 0: 未插卡或锁卡) */
    uint8_t network_registered; /*!< 4G LTE 蜂窝网络注册状态 (1: 已附着网络 EPS Registered, 0: 搜网中) */
    uint8_t mqtt_connected;     /*!< OneNET MQTT 云平台连接状态 (1: 已建立连接, 0: 断开) */
    uint8_t cloud_configured;   /*!< 平台三元组参数是否已配置 (1: 已配置, 0: 未配置) */

    /* ---------------- 屏幕 UI 与本地参数编辑状态 ---------------- */
    uint8_t page;               /*!< 当前 LCD 屏幕显示的页面索引 (0: 环境监测, 1: 定位信息, 2: 网络诊断, 3: 周期设置) */
    uint8_t editing;            /*!< 本地设置页编辑中标志 (1: 正在通过按键修改周期, 0: 普通浏览状态) */
    uint8_t config_save_ok;     /*!< 最近一次配置保存结果 (1: 保存成功, 0: 保存失败) */
    uint8_t config_pending;     /*!< 配置保存进行中状态 (1: Flash 写入中, 0: 闲置) */
    uint8_t local_save_ok;      /*!< 本地按键确认保存结果指示 */
    uint16_t edit_interval;     /*!< 设置页临时编辑中的周期数值 (秒，待按键确认后写入生效) */
    uint8_t location_details;   /*!< 定位详情视图切换开关 (1: 扩展详情, 0: 默认精简) */

    /* ---------------- 高级多源融合定位与卫星状态 ---------------- */
    location_fix_t location;        /*!< 经多源仲裁与滤波融合后的最终有效位置对象 */
    location_status_t gnss_status;  /*!< GNSS 卫星解算详细状态 (可见星数、使用星数、HDOP、载噪比 CN0) */
} iot_snapshot_t;

/**
 * @brief   系统跨任务异步请求类型枚举
 */
typedef enum
{
    IOT_REQ_GNSS,       /*!< 触发一次即时 GNSS 卫星定位刷新请求 */
    IOT_REQ_REPORT,     /*!< 触发一次即时上报请求 (长按 SW3 或调试命令触发，优先打包上传当前状态) */
    IOT_REQ_CONFIG,     /*!< 修改并保存数据上报周期的请求 */
    IOT_REQ_AT,         /*!< 调试终端发送自定义只读 AT 诊断指令请求 */
    IOT_REQ_RECONNECT   /*!< 强制要求 4G 模组断开重连网络与云平台的请求 */
} iot_request_kind_t;

/**
 * @brief   系统跨任务异步请求结构体
 */
typedef struct
{
    iot_request_kind_t kind;    /*!< 请求操作类型 */
    uint32_t value;             /*!< 请求携带的数值参数 (如设置周期请求中的目标秒数) */
    uint32_t session;           /*!< 请求所属会话 ID (用于 CLI 命令回传区分) */
    char command[128];          /*!< 请求携带的命令字符串 (如诊断 AT 指令内容) */
} iot_request_t;

#ifdef __cplusplus
}
#endif

#endif /* IOT_TYPES_H */
