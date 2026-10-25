#ifndef __ONENET_H
#define __ONENET_H

/*
 * 文件作用:
 *   裸机 OneNet MQTT 通用中间件公开接口。
 *
 * 模板定位:
 *   本模块只负责 OneNet MQTT 连接、订阅、发布、接收、心跳和断线重连。
 *   不在中间件中写死任何业务属性，也不解析固定业务字段。用户需要根据
 *   自己的产品物模型在应用层组织 JSON 或解析下行 payload。
 *
 * 推荐调用流程:
 *   1. 初始化系统时钟、串口、OLED、按键等外设。
 *   2. 调用 OneNet_Init() 初始化网络适配层和 MQTT 状态机。
 *   3. 在 while(1) 中高频调用 OneNet_Process()，不要在主循环中长时间阻塞。
 *   4. 需要上报属性时，应用层组织完整 JSON 后调用 OneNet_PublishProperty()。
 *   5. 需要处理平台下发时，调用 OneNet_RegisterMessageCallback() 注册回调。
 *
 * 属性上报示例:
 *   OneNet_PublishProperty(
 *       "{\"id\":\"1\",\"version\":\"1.0\",\"params\":{\"led\":{\"value\":true}}}");
 *
 * 下行处理示例:
 *   static void App_OnCloudMessage(const char *topic, uint16_t topic_len,
 *                                  const uint8_t *payload, uint16_t payload_len)
 *   {
 *       // topic/payload 不是长期有效内存，也不保证以 '\0' 结尾。
 *       // 如果需要延后处理，请在回调中复制到用户自己的缓冲区。
 *   }
 */

#include <stdint.h>

#include "onenet_config.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum
{
    ONENET_STATE_UNINIT = 0,        /* 未初始化 */
    ONENET_STATE_NET_WAIT,          /* 等待底层 TCP 连接 */
    ONENET_STATE_MQTT_CONNECTING,   /* 已发送或准备发送 MQTT CONNECT */
    ONENET_STATE_MQTT_SUBSCRIBING,  /* 已发送或准备发送 SUBSCRIBE */
    ONENET_STATE_READY              /* MQTT 已连接且默认 topic 已订阅 */
} OneNetState_t;

typedef enum
{
    ONENET_ERR_NONE = 0,
    ONENET_ERR_PARAM,
    ONENET_ERR_PORT_INIT,
    ONENET_ERR_NET_DOWN,
    ONENET_ERR_SEND_BUSY,
    ONENET_ERR_SEND_FAIL,
    ONENET_ERR_PACKET_BUILD,
    ONENET_ERR_PACKET_PARSE,
    ONENET_ERR_CONNACK,
    ONENET_ERR_CONNACK_TIMEOUT,
    ONENET_ERR_SUBACK,
    ONENET_ERR_SUBACK_TIMEOUT,
    ONENET_ERR_PING_TIMEOUT,
    ONENET_ERR_RX_QUEUE_FULL,
    ONENET_ERR_RX_TOO_LONG,
    ONENET_ERR_UNSUPPORTED_QOS,
    ONENET_ERR_NOT_READY,
    ONENET_ERR_JSON_PARSE,
    ONENET_ERR_TOPIC_PARSE,
    ONENET_ERR_BUF_TOO_SMALL,
    ONENET_ERR_SERVICE_NOT_FOUND,
    ONENET_ERR_SERVICE_TABLE_FULL
} OneNetError_t;

typedef void (*OneNet_MessageCallback_t)(const char *topic,
                                         uint16_t topic_len,
                                         const uint8_t *payload,
                                         uint16_t payload_len);

typedef struct
{
    const char *data;     /* 指向原始 JSON 片段，不保证以 '\0' 结尾。 */
    uint16_t len;
} OneNetJsonView_t;

typedef enum
{
    ONENET_REPORT_REPLY_PROPERTY = 0,
    ONENET_REPORT_REPLY_EVENT
} OneNetReportReplyType_t;

typedef struct
{
    OneNetReportReplyType_t type;
    char id[ONENET_MAX_MESSAGE_ID_LEN + 1U];
    int32_t code;
    char msg[ONENET_MAX_REPLY_MSG_LEN + 1U];
} OneNetReportReply_t;

typedef struct
{
    char identifier[ONENET_MAX_IDENTIFIER_LEN + 1U];
    char id[ONENET_MAX_MESSAGE_ID_LEN + 1U];
    OneNetJsonView_t params;
    const uint8_t *payload;  /* 完整服务调用 payload，仅回调期间有效。 */
    uint16_t payload_len;
} OneNetServiceRequest_t;

typedef struct
{
    int32_t code;           /* OneNET 服务执行结果码，通常 200 表示成功。 */
    const char *msg;        /* 结果说明，可为 NULL，内部默认使用 success/fail。 */
    const char *data_json;  /* 服务输出参数 JSON object，可为 NULL，内部使用 {}。 */
} OneNetServiceReply_t;

typedef enum
{
    ONENET_SERVICE_HANDLE_OK = 0,          /* 立即按 reply 返回。 */
    ONENET_SERVICE_HANDLE_ASYNC,           /* 应用层后续自行调用 OneNet_PublishServiceReply()。 */
    ONENET_SERVICE_HANDLE_PARAM_ERROR,     /* 参数错误，默认返回 400。 */
    ONENET_SERVICE_HANDLE_FAIL             /* 执行失败，默认返回 500。 */
} OneNetServiceHandleResult_t;

typedef void (*OneNet_PropertySetCallback_t)(const char *id,
                                             const OneNetJsonView_t *params);

typedef void (*OneNet_ReportReplyCallback_t)(const OneNetReportReply_t *reply);

typedef OneNetServiceHandleResult_t (*OneNet_ServiceHandler_t)(const OneNetServiceRequest_t *request,
                                                               OneNetServiceReply_t *reply);

uint8_t OneNet_Init(void);
void OneNet_Process(void);
uint8_t OneNet_IsConnected(void);
void OneNet_RequestReconnect(void);

/*
 * 发布 OneNet 物模型属性 JSON。
 *
 * 参数:
 *   json_payload: 用户组织好的完整 JSON 字符串，例如:
 *                 {"id":"1","version":"1.0","params":{"led":{"value":true}}}
 *
 * 返回:
 *   1 表示报文已交给底层发送队列，0 表示失败，可通过 OneNet_GetLastError()
 *   查看原因。
 */
uint8_t OneNet_PublishProperty(const char *json_payload);

/*
 * 发布属性设置处理结果。
 * id 必须使用平台属性设置下发 payload 中的 id；code 通常 200 表示成功，其他值表示失败。
 */
uint8_t OneNet_PublishPropertySetReply(const char *id, int32_t code, const char *msg);

/*
 * 发布事件上报，内部自动生成 OneJSON id。
 * identifier 为物模型事件标识符；value_json 为事件输出参数 JSON object，NULL 或空字符串表示 {}。
 * time_ms 为十进制毫秒时间戳字符串，传 NULL 时不携带 time 字段。
 */
uint8_t OneNet_PublishEvent(const char *identifier, const char *value_json, const char *time_ms);

/*
 * 发布事件上报，使用应用层指定的 OneJSON id。
 */
uint8_t OneNet_PublishEventWithId(const char *id,
                                  const char *identifier,
                                  const char *value_json,
                                  const char *time_ms);

/*
 * 发布服务调用响应。应用层可在服务回调中立即调用，也可在异步处理完成后调用。
 * data_json 必须是 JSON object，传 NULL 或空字符串时内部使用 {}。
 */
uint8_t OneNet_PublishServiceReply(const char *identifier,
                                   const char *id,
                                   int32_t code,
                                   const char *msg,
                                   const char *data_json);

/*
 * 发布自定义 topic。
 *
 * 参数:
 *   topic:   MQTT topic，必须以 '\0' 结尾，不能包含 +/# 通配符。
 *   payload: 可为文本或二进制数据。len 为 0 时 payload 可传 NULL。
 *   len:     payload 长度。
 *   qos:     0 或 1。模板不建议在小 MCU 裸机项目中使用 QoS2。
 */
uint8_t OneNet_PublishRaw(const char *topic, const uint8_t *payload, uint16_t len, uint8_t qos);

void OneNet_RegisterMessageCallback(OneNet_MessageCallback_t callback);
void OneNet_RegisterPropertySetCallback(OneNet_PropertySetCallback_t callback);
void OneNet_RegisterReportReplyCallback(OneNet_ReportReplyCallback_t callback);
uint8_t OneNet_RegisterServiceHandler(const char *identifier, OneNet_ServiceHandler_t handler);
OneNetState_t OneNet_GetState(void);
OneNetError_t OneNet_GetLastError(void);
void OneNet_ClearLastError(void);

#ifdef __cplusplus
}
#endif

#endif /* __ONENET_H */
