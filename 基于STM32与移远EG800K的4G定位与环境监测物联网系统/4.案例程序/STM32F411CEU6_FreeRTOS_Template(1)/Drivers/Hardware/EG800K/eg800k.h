/**
 * ******************************************************************************
 * @file    eg800k.h
 * @brief   移远 EG800K LTE Cat.1 / GNSS 模组底层驱动头文件
 *          - AT 指令行流式解析与状态机调度引擎
 *          - 异步 URC (主动上报码) 匹配与生命周期管理
 *          - 流式嵌套 JSON 括号追踪算法 (防 MQTT 负载跨行被截断)
 *          - OneNET MQTT 客户端指令构建与数据回执解析
 *          - 只读诊断 AT 指令安全白名单控制
 * ******************************************************************************
 */

#ifndef EG800K_H
#define EG800K_H

#include <stddef.h>
#include <stdint.h>
#include "app_config.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief   AT 指令期望等待的模组响应类型枚举
 */
typedef enum
{
    EG_EXPECT_OK,           /*!< 期望标准 "OK" 响应 */
    EG_EXPECT_OPEN,         /*!< 期望 "+QMTOPEN" 网络套接字打开结果 URC */
    EG_EXPECT_CONN,         /*!< 期望 "+QMTCONN" MQTT 客户端鉴权连接结果 URC */
    EG_EXPECT_SUB,          /*!< 期望 "+QMTSUB" MQTT 主题订阅结果 URC */
    EG_EXPECT_PUBLISH,      /*!< 期望 "+QMTPUBEX" / "+QMTPUB" 发布确认 URC */
    EG_EXPECT_PROMPT,       /*!< 期望透传输入提示符 '>' */
    EG_EXPECT_CONNECT,      /*!< 期望透传或数据输入响应 "CONNECT" */
    EG_EXPECT_SCAN,         /*!< 期望 "+QWIFISCAN" 扫描完成及 "OK" 响应 */
    EG_EXPECT_HTTP_GET,     /*!< 期望 "+QHTTPGET" HTTP 状态码回执 URC */
    EG_EXPECT_HTTP_READ,    /*!< 期望 "+QHTTPREAD" HTTP 数据读取回执 URC */
    EG_EXPECT_NTP           /*!< 期望 "+QNTP" 网络校时完成 URC */
} eg_expect_t;

/**
 * @brief   当前 AT 指令事务执行状态枚举
 */
typedef enum
{
    EG_IDLE,                /*!< 引擎空闲，可发起新指令 */
    EG_BUSY,                /*!< 正在等待模组响应中 */
    EG_SUCCESS,             /*!< 指令已圆满收到预期成功响应 */
    EG_ERROR,               /*!< 模组返回 "ERROR" / "+CME ERROR" 或通信异常 */
    EG_TIMEOUT,             /*!< 超过指定时限仍未收到预期响应 */
    EG_PROMPT               /*!< 已捕获到 '>' 数据透传输入提示符 */
} eg_result_t;

/**
 * @brief   底层硬件数据流发送函数指针类型
 */
typedef int (*eg_send_fn)(const void *data, size_t length);

/**
 * @brief   单行文本解析完成回调函数指针类型 (接收过滤后的完整一行 AT 响应)
 */
typedef void (*eg_line_fn)(const char *line, size_t length, void *user);

/**
 * @brief   EG800K AT 驱动引擎核心控制结构体
 */
typedef struct
{
    char line[IOT_AT_LINE_SIZE];    /*!< 单行文本接收组装缓冲区 */
    size_t length;                  /*!< 缓冲区当前有效字符数 */
    uint32_t deadline;              /*!< 当前事务超时截止系统时间戳 (Tick) */
    uint16_t message_id;            /*!< 当前期望比对的 MQTT 消息 ID */
    eg_expect_t expect;             /*!< 当前等待匹配的响应模式 */
    eg_result_t result;             /*!< 当前事务执行结果 */
    uint8_t discard;                /*!< 异常超长行抛弃标志 */
    uint8_t json_depth;             /*!< +QMTRECV 嵌套 JSON 大括号深度计数器 */
    uint8_t json_string;            /*!< 是否处于 JSON 引号字符串内部 */
    uint8_t json_escape;            /*!< 是否遇到 JSON 反斜杠转义符 '\\' */
    uint8_t accepted;               /*!< 指令是否已被模组接收 (已收到 OK) */
    uint8_t scan_seen;              /*!< 扫描过程中是否已观测到扫描结果行 */
    uint32_t malformed_lines;       /*!< 畸形格式或溢出错误行累计计数 */
    eg_send_fn send;                /*!< 串口发送回调函数 */
    eg_line_fn on_line;             /*!< 单行解析回调函数 */
    void *user;                     /*!< 用户上下文指针 */
} eg800k_t;

/**
 * @brief   初始化 EG800K 驱动引擎实例
 * @param   modem: 驱动结构体指针
 * @param   send: 底层硬件数据发送函数
 * @param   line: 单行响应解析通知函数
 * @param   user: 用户自定义上下文数据指针
 */
void eg800k_init(eg800k_t *modem, eg_send_fn send, eg_line_fn line, void *user);

/**
 * @brief   启动并发送一条新的 AT 指令事务
 * @param   modem: 模组实例指针
 * @param   command: AT 指令文本 (内部自动追加 \\r\\n)
 * @param   expect: 期望等待的响应类型
 * @param   id: 关联的 MQTT 报文 ID (若无关则填 0)
 * @param   now: 当前系统时钟 Tick (ms)
 * @param   timeout: 超时等待时间 (ms)
 * @retval  1: 指令已成功发出并进入等待状态 (或立即发送出错); 0: 当前正忙或指令非法
 */
int eg800k_begin(eg800k_t *modem, const char *command, eg_expect_t expect, uint16_t id,
                 uint32_t now, uint32_t timeout);

/**
 * @brief   仅设置等待状态而不发送新指令 (用于等待异步 URC 或外部数据推送后的响应)
 */
void eg800k_wait(eg800k_t *modem, eg_expect_t expect, uint16_t id, uint32_t now, uint32_t timeout);

/**
 * @brief   向驱动引擎注入串口接收到的原始字节流数据 (流式解包核心入口)
 * @param   modem: 模组实例指针
 * @param   data: 接收到的原始字节数组
 * @param   length: 字节数
 * @note    【流式解析与嵌套 JSON 保护】：
 *          逐字节分析换行符 '\\n'。当接收到 MQTT 下发报文 (+QMTRECV) 时，
 *          自动跟踪内部 JSON 的 '{' 与 '}' 括号嵌套深度以及字符串转义状态，
 *          确保包含换行符的复杂 JSON 物模型数据不会被提前截断断行。
 */
void eg800k_feed(eg800k_t *modem, const uint8_t *data, size_t length);

/**
 * @brief   周期性心跳检查 (检测当前事务是否超时)
 * @param   modem: 模组实例指针
 * @param   now: 当前系统 Tick (ms)
 */
void eg800k_tick(eg800k_t *modem, uint32_t now);

/**
 * @brief   强行取消当前正在执行的 AT 指令事务并复位接收缓冲
 * @param   modem: 模组实例指针
 */
void eg800k_cancel(eg800k_t *modem);

/**
 * @brief   检查用户通过控制台下发的自定义 AT 指令是否处于安全只读白名单内
 * @param   command: 待测试指令字符串
 * @retval  1: 白名单允许 (如只读查询); 0: 拒绝执行 (禁止关机、注网、写配置等破坏性指令)
 */
int eg800k_debug_allowed(const char *command);

/**
 * @brief   组装 MQTT 打开网络通道指令 (AT+QMTOPEN=0,"host",port)
 */
int eg800k_mqtt_open(char *cmd, size_t size, const char *host, uint16_t port);

/**
 * @brief   组装 MQTT 鉴权连接指令 (AT+QMTCONN=0,"client","user","pass")
 */
int eg800k_mqtt_connect(char *cmd, size_t size, const char *client, const char *user,
                        const char *password);

/**
 * @brief   组装 MQTT 主题订阅指令 (AT+QMTSUB=0,id,"topic",qos)
 */
int eg800k_mqtt_subscribe(char *cmd, size_t size, const char *topic, uint16_t id);

/**
 * @brief   组装 MQTT 属性发布指令头 (AT+QMTPUBEX=0,id,0,0,"topic",length)
 * @param   extended: 1 使用扩展发布 QMTPUBEX (支持透传长数据), 0 使用普通 QMTPUB
 */
int eg800k_mqtt_publish(char *cmd, size_t size, const char *topic, uint16_t id, size_t length,
                        int extended);

/**
 * @brief   从 +QMTRECV URC 响应行中快速分离出主题 (Topic) 与负载内容 (Payload)
 * @param   line: +QMTRECV 原始行
 * @param[out] topic: 提取出的主题缓冲区
 * @param   capacity: 主题缓冲区大小
 * @param[out] payload: 输出指向行内 JSON 负载起始地址的指针
 * @param[out] length: 输出负载字节长度
 * @retval  1: 解析提取成功; 0: 格式不匹配
 */
int eg800k_recv(const char *line, char *topic, size_t capacity, const char **payload,
                size_t *length);

#ifdef __cplusplus
}
#endif

#endif /* EG800K_H */
