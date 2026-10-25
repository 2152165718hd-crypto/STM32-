/*
 * 文件作用:
 *   OneNet MQTT 裸机通用中间件实现。
 *
 * 模块职责:
 *   - 通过 onenet_port 适配层驱动底层网络模组。
 *   - 管理 MQTT CONNECT、SUBSCRIBE、PUBLISH、PING 和断线重连状态。
 *   - 将平台下发 topic/payload 原样回调给用户应用层。
 *
 * 重要约束:
 *   - 不解析固定业务属性，不保留社区源码中的阈值字段。
 *   - 不使用动态内存。
 *   - OneNet_Process() 必须被主循环周期调用，否则连接和接收状态机无法推进。
 */

#include "onenet.h"

#include "MqttKit.h"
#include "onenet_config.h"
#include "onenet_port.h"
#include "stm32f1xx_hal.h"

#include <stdio.h>
#include <string.h>

#define ONENET_SEND_FAIL 0U
#define ONENET_SEND_OK   1U
#define ONENET_SEND_BUSY 2U

#define ONENET_SERVICE_CODE_OK          200L
#define ONENET_SERVICE_CODE_PARAM_ERROR 400L
#define ONENET_SERVICE_CODE_NOT_FOUND   404L
#define ONENET_SERVICE_CODE_FAIL        500L

#define ONENET_MSG_SUCCESS       "success"
#define ONENET_MSG_PARAM_ERROR   "param error"
#define ONENET_MSG_UNKNOWN       "unknown service"
#define ONENET_MSG_FAIL          "fail"

typedef struct
{
    uint8_t data[ONENET_RX_FRAME_SIZE];
    uint16_t len;
} OneNetRxFrame_t;

typedef struct
{
    char identifier[ONENET_MAX_IDENTIFIER_LEN + 1U];
    OneNet_ServiceHandler_t handler;
} OneNetServiceHandlerEntry_t;

static uint8_t s_tx_buffer[ONENET_TX_BUF_SIZE];
static MQTT_PACKET_STRUCTURE s_tx_packet;
static char s_topic_buffer[ONENET_TOPIC_BUF_SIZE];
static char s_payload_buffer[ONENET_JSON_PAYLOAD_BUF_SIZE];

static OneNetState_t s_state = ONENET_STATE_UNINIT;
static OneNetError_t s_last_error = ONENET_ERR_NONE;
static OneNet_MessageCallback_t s_message_callback = 0;
static OneNet_PropertySetCallback_t s_property_set_callback = 0;
static OneNet_ReportReplyCallback_t s_report_reply_callback = 0;

static uint8_t s_mqtt_connected = 0U;
static uint8_t s_subscribed = 0U;
static uint8_t s_ping_outstanding = 0U;

static uint16_t s_packet_id = 1U;
static uint16_t s_subscribe_packet_id = 0U;
static uint32_t s_message_id = 1U;

static uint32_t s_last_connect_attempt = 0U;
static uint32_t s_connect_wait_tick = 0U;
static uint32_t s_last_subscribe_attempt = 0U;
static uint32_t s_subscribe_wait_tick = 0U;
static uint32_t s_last_tx_tick = 0U;
static uint32_t s_ping_tick = 0U;

static OneNetRxFrame_t s_rx_queue[ONENET_RX_QUEUE_DEPTH];
static uint8_t s_rx_head = 0U;
static uint8_t s_rx_tail = 0U;
static uint8_t s_rx_count = 0U;
static uint8_t s_mqtt_rx_stream[ONENET_RX_FRAME_SIZE];
static uint16_t s_mqtt_rx_stream_len = 0U;
static OneNetServiceHandlerEntry_t s_service_handlers[ONENET_MAX_SERVICE_HANDLERS];

static uint16_t OneNet_NextPacketId(void);
static uint8_t OneNet_NextMessageId(char *buffer, uint16_t size);
static void OneNet_SetError(OneNetError_t error);
static void OneNet_ResetMqttState(OneNetState_t next_state);
static uint8_t OneNet_SendPacket(MQTT_PACKET_STRUCTURE *packet);
static uint8_t OneNet_SendConnect(void);
static uint8_t OneNet_SendSubscribe(void);
static uint8_t OneNet_SendPing(void);
static uint8_t OneNet_SendPubAck(uint16_t packet_id);
static uint8_t OneNet_GetMqttFrameLength(const uint8_t *data, uint16_t len, uint16_t *frame_len);
static void OneNet_HandleSingleMqttFrame(const uint8_t *data, uint16_t len);
static void OneNet_HandleMqttFrame(const uint8_t *data, uint16_t len);
static void OneNet_HandlePublish(const uint8_t *data, uint16_t len);
static void OneNet_QueueRxFrame(const uint8_t *data, uint16_t len);
static void OneNet_ProcessRxQueue(void);
static void OneNet_RxCallback(const uint8_t *data, uint16_t len);
static uint16_t OneNet_StrLen16(const char *text);
static uint8_t OneNet_CopyText(char *dst, uint16_t dst_size, const char *src);
static uint8_t OneNet_IsValidId(const char *id);
static uint8_t OneNet_IsValidIdentifierText(const char *identifier);
static uint8_t OneNet_TopicEquals(const uint8_t *topic, uint16_t topic_len, const char *expect);
static uint8_t OneNet_ExtractServiceIdentifier(const uint8_t *topic,
                                               uint16_t topic_len,
                                               char *identifier,
                                               uint16_t identifier_size);
static void OneNet_DispatchCloudMessage(const uint8_t *topic,
                                        uint16_t topic_len,
                                        const uint8_t *payload,
                                        uint16_t payload_len);
static void OneNet_HandlePropertySetMessage(const uint8_t *payload, uint16_t payload_len);
static void OneNet_HandleReportReplyMessage(OneNetReportReplyType_t type,
                                            const uint8_t *payload,
                                            uint16_t payload_len);
static void OneNet_HandleServiceInvokeMessage(const char *identifier,
                                              const uint8_t *payload,
                                              uint16_t payload_len);
static OneNet_ServiceHandler_t OneNet_FindServiceHandler(const char *identifier);
static uint8_t OneNet_IsJsonObjectText(const char *json);
static uint8_t OneNet_FindJsonTopValue(const uint8_t *json,
                                       uint16_t json_len,
                                       const char *key,
                                       const char **value,
                                       uint16_t *value_len,
                                       char *value_type);
static uint8_t OneNet_CopyJsonStringField(const uint8_t *json,
                                          uint16_t json_len,
                                          const char *key,
                                          char *out,
                                          uint16_t out_size,
                                          uint8_t allow_truncate);
static uint8_t OneNet_ParseJsonIntField(const uint8_t *json,
                                        uint16_t json_len,
                                        const char *key,
                                        int32_t *out);
static uint8_t OneNet_ExtractJsonObjectField(const uint8_t *json,
                                             uint16_t json_len,
                                             const char *key,
                                             OneNetJsonView_t *view);
static uint8_t OneNet_JsonAppend(char *buffer, uint16_t size, uint16_t *pos, const char *text);
static uint8_t OneNet_JsonAppendLen(char *buffer,
                                    uint16_t size,
                                    uint16_t *pos,
                                    const char *text,
                                    uint16_t len);
static uint8_t OneNet_JsonAppendEscapedString(char *buffer,
                                              uint16_t size,
                                              uint16_t *pos,
                                              const char *text);
static uint8_t OneNet_JsonAppendInt(char *buffer, uint16_t size, uint16_t *pos, int32_t value);

static uint16_t OneNet_NextPacketId(void)
{
    uint16_t current = s_packet_id;

    s_packet_id++;
    if (s_packet_id == 0U)
    {
        s_packet_id = 1U;
    }

    return current;
}

static uint8_t OneNet_NextMessageId(char *buffer, uint16_t size)
{
    int write_len = 0;
    uint32_t current = s_message_id;

    if ((buffer == 0) || (size == 0U))
    {
        return 0U;
    }

    s_message_id++;
    if (s_message_id == 0U)
    {
        s_message_id = 1U;
    }

    write_len = snprintf(buffer, size, "%lu", (unsigned long)current);
    if ((write_len <= 0) || ((uint32_t)write_len >= size))
    {
        buffer[0] = '\0';
        return 0U;
    }

    return 1U;
}

static uint16_t OneNet_StrLen16(const char *text)
{
    uint32_t len = 0U;

    if (text == 0)
    {
        return 0U;
    }

    while (text[len] != '\0')
    {
        len++;
        if (len >= 0xFFFFU)
        {
            return 0xFFFFU;
        }
    }

    return (uint16_t)len;
}

static uint8_t OneNet_CopyText(char *dst, uint16_t dst_size, const char *src)
{
    uint16_t len = OneNet_StrLen16(src);

    if ((dst == 0) || (dst_size == 0U) || (src == 0) || (len >= dst_size))
    {
        return 0U;
    }

    if (len > 0U)
    {
        memcpy(dst, src, len);
    }
    dst[len] = '\0';
    return 1U;
}

static uint8_t OneNet_IsValidId(const char *id)
{
    uint16_t i = 0U;
    uint16_t len = OneNet_StrLen16(id);

    if ((len == 0U) || (len > ONENET_MAX_MESSAGE_ID_LEN))
    {
        return 0U;
    }

    for (i = 0U; i < len; i++)
    {
        uint8_t ch = (uint8_t)id[i];
        if ((ch < 0x20U) || (id[i] == '"') || (id[i] == '\\'))
        {
            return 0U;
        }
    }

    return 1U;
}

static uint8_t OneNet_IsValidIdentifierText(const char *identifier)
{
    uint16_t i = 0U;
    uint16_t len = OneNet_StrLen16(identifier);

    if ((len == 0U) || (len > ONENET_MAX_IDENTIFIER_LEN))
    {
        return 0U;
    }

    for (i = 0U; i < len; i++)
    {
        uint8_t ch = (uint8_t)identifier[i];
        if ((ch < 0x20U) ||
            (identifier[i] == '/') ||
            (identifier[i] == '+') ||
            (identifier[i] == '#') ||
            (identifier[i] == '"') ||
            (identifier[i] == '\\'))
        {
            return 0U;
        }
    }

    return 1U;
}

static const char *OneNet_SkipJsonSpaces(const char *pos, const char *end)
{
    while ((pos < end) &&
           ((*pos == ' ') || (*pos == '\r') || (*pos == '\n') || (*pos == '\t')))
    {
        pos++;
    }

    return pos;
}

static const char *OneNet_ParseJsonStringToken(const char *pos,
                                               const char *end,
                                               const char **string_start,
                                               uint16_t *string_len)
{
    const char *start = 0;

    if ((pos == 0) || (end == 0) || (string_start == 0) || (string_len == 0) ||
        (pos >= end) || (*pos != '"'))
    {
        return 0;
    }

    pos++;
    start = pos;
    while (pos < end)
    {
        if (*pos == '\\')
        {
            pos++;
            if (pos >= end)
            {
                return 0;
            }
            pos++;
            continue;
        }

        if (*pos == '"')
        {
            if ((uint32_t)(pos - start) > 0xFFFFU)
            {
                return 0;
            }
            *string_start = start;
            *string_len = (uint16_t)(pos - start);
            return pos + 1;
        }

        pos++;
    }

    return 0;
}

static const char *OneNet_SkipJsonValue(const char *pos, const char *end)
{
    const char *string_start = 0;
    uint16_t string_len = 0U;
    uint16_t depth = 0U;
    uint8_t in_string = 0U;
    uint8_t escape = 0U;

    pos = OneNet_SkipJsonSpaces(pos, end);
    if (pos >= end)
    {
        return 0;
    }

    if (*pos == '"')
    {
        return OneNet_ParseJsonStringToken(pos, end, &string_start, &string_len);
    }

    if ((*pos == '{') || (*pos == '['))
    {
        while (pos < end)
        {
            char ch = *pos;

            if (in_string != 0U)
            {
                if (escape != 0U)
                {
                    escape = 0U;
                }
                else if (ch == '\\')
                {
                    escape = 1U;
                }
                else if (ch == '"')
                {
                    in_string = 0U;
                }
            }
            else
            {
                if (ch == '"')
                {
                    in_string = 1U;
                }
                else if ((ch == '{') || (ch == '['))
                {
                    depth++;
                }
                else if ((ch == '}') || (ch == ']'))
                {
                    if (depth == 0U)
                    {
                        return 0;
                    }
                    depth--;
                    if (depth == 0U)
                    {
                        return pos + 1;
                    }
                }
            }

            pos++;
        }

        return 0;
    }

    while ((pos < end) &&
           (*pos != ',') &&
           (*pos != '}') &&
           (*pos != ']') &&
           (*pos != ' ') &&
           (*pos != '\r') &&
           (*pos != '\n') &&
           (*pos != '\t'))
    {
        pos++;
    }

    return pos;
}

static uint8_t OneNet_FindJsonTopValue(const uint8_t *json,
                                       uint16_t json_len,
                                       const char *key,
                                       const char **value,
                                       uint16_t *value_len,
                                       char *value_type)
{
    const char *pos = (const char *)json;
    const char *end = (const char *)json + json_len;
    const char *key_start = 0;
    const char *value_start = 0;
    const char *value_end = 0;
    uint16_t key_len = 0U;
    uint16_t expect_key_len = OneNet_StrLen16(key);

    if ((json == 0) || (json_len == 0U) || (key == 0) ||
        (value == 0) || (value_len == 0) || (value_type == 0) ||
        (expect_key_len == 0U))
    {
        return 0U;
    }

    pos = OneNet_SkipJsonSpaces(pos, end);
    if ((pos >= end) || (*pos != '{'))
    {
        return 0U;
    }
    pos++;

    while (pos < end)
    {
        pos = OneNet_SkipJsonSpaces(pos, end);
        if ((pos < end) && (*pos == '}'))
        {
            return 0U;
        }

        pos = OneNet_ParseJsonStringToken(pos, end, &key_start, &key_len);
        if (pos == 0)
        {
            return 0U;
        }

        pos = OneNet_SkipJsonSpaces(pos, end);
        if ((pos >= end) || (*pos != ':'))
        {
            return 0U;
        }
        pos++;
        pos = OneNet_SkipJsonSpaces(pos, end);
        if (pos >= end)
        {
            return 0U;
        }

        value_start = pos;
        value_end = OneNet_SkipJsonValue(pos, end);
        if ((value_end == 0) || (value_end <= value_start) ||
            ((uint32_t)(value_end - value_start) > 0xFFFFU))
        {
            return 0U;
        }

        if ((key_len == expect_key_len) &&
            (memcmp(key_start, key, key_len) == 0))
        {
            *value = value_start;
            *value_len = (uint16_t)(value_end - value_start);
            *value_type = *value_start;
            return 1U;
        }

        pos = OneNet_SkipJsonSpaces(value_end, end);
        if ((pos < end) && (*pos == ','))
        {
            pos++;
            continue;
        }
        if ((pos < end) && (*pos == '}'))
        {
            return 0U;
        }
        return 0U;
    }

    return 0U;
}

static uint8_t OneNet_CopyJsonStringField(const uint8_t *json,
                                          uint16_t json_len,
                                          const char *key,
                                          char *out,
                                          uint16_t out_size,
                                          uint8_t allow_truncate)
{
    const char *value = 0;
    const char *string_start = 0;
    const char *string_end = 0;
    uint16_t value_len = 0U;
    uint16_t string_len = 0U;
    uint16_t copy_len = 0U;
    char value_type = '\0';

    if ((out == 0) || (out_size == 0U))
    {
        return 0U;
    }
    out[0] = '\0';

    if ((OneNet_FindJsonTopValue(json, json_len, key, &value, &value_len, &value_type) == 0U) ||
        (value_type != '"'))
    {
        return 0U;
    }

    string_end = OneNet_ParseJsonStringToken(value,
                                             value + value_len,
                                             &string_start,
                                             &string_len);
    if ((string_end == 0) || (string_end != (value + value_len)))
    {
        return 0U;
    }

    if (string_len >= out_size)
    {
        if (allow_truncate == 0U)
        {
            return 0U;
        }
        copy_len = (uint16_t)(out_size - 1U);
    }
    else
    {
        copy_len = string_len;
    }

    if (copy_len > 0U)
    {
        memcpy(out, string_start, copy_len);
    }
    out[copy_len] = '\0';
    return 1U;
}

static uint8_t OneNet_ParseJsonIntField(const uint8_t *json,
                                        uint16_t json_len,
                                        const char *key,
                                        int32_t *out)
{
    const char *value = 0;
    const char *pos = 0;
    const char *end = 0;
    int32_t sign = 1;
    int32_t result = 0;
    uint16_t value_len = 0U;
    uint8_t has_digit = 0U;
    char value_type = '\0';

    if (out == 0)
    {
        return 0U;
    }

    if (OneNet_FindJsonTopValue(json, json_len, key, &value, &value_len, &value_type) == 0U)
    {
        return 0U;
    }

    pos = OneNet_SkipJsonSpaces(value, value + value_len);
    end = value + value_len;
    if ((pos < end) && (*pos == '-'))
    {
        sign = -1;
        pos++;
    }

    while ((pos < end) && (*pos >= '0') && (*pos <= '9'))
    {
        int32_t digit = (int32_t)(*pos - '0');

        if (result > ((2147483647L - digit) / 10L))
        {
            return 0U;
        }

        result = (int32_t)(result * 10L + digit);
        has_digit = 1U;
        pos++;
    }

    pos = OneNet_SkipJsonSpaces(pos, end);
    if ((has_digit == 0U) || (pos != end))
    {
        return 0U;
    }

    *out = (sign < 0) ? (int32_t)(0L - result) : result;
    return 1U;
}

static uint8_t OneNet_ExtractJsonObjectField(const uint8_t *json,
                                             uint16_t json_len,
                                             const char *key,
                                             OneNetJsonView_t *view)
{
    const char *value = 0;
    uint16_t value_len = 0U;
    char value_type = '\0';

    if (view == 0)
    {
        return 0U;
    }

    view->data = 0;
    view->len = 0U;

    if ((OneNet_FindJsonTopValue(json, json_len, key, &value, &value_len, &value_type) == 0U) ||
        (value_type != '{'))
    {
        return 0U;
    }

    view->data = value;
    view->len = value_len;
    return 1U;
}

static uint8_t OneNet_IsJsonObjectText(const char *json)
{
    const char *pos = 0;
    const char *end = 0;
    const char *value_end = 0;
    uint16_t len = OneNet_StrLen16(json);

    if ((json == 0) || (len == 0U))
    {
        return 0U;
    }

    pos = OneNet_SkipJsonSpaces(json, json + len);
    end = json + len;
    if ((pos >= end) || (*pos != '{'))
    {
        return 0U;
    }

    value_end = OneNet_SkipJsonValue(pos, end);
    if (value_end == 0)
    {
        return 0U;
    }

    pos = OneNet_SkipJsonSpaces(value_end, end);
    return (pos == end) ? 1U : 0U;
}

static uint8_t OneNet_IsDecimalText(const char *text)
{
    uint16_t i = 0U;
    uint16_t len = OneNet_StrLen16(text);

    if (len == 0U)
    {
        return 0U;
    }

    for (i = 0U; i < len; i++)
    {
        if ((text[i] < '0') || (text[i] > '9'))
        {
            return 0U;
        }
    }

    return 1U;
}

static uint8_t OneNet_JsonAppendLen(char *buffer,
                                    uint16_t size,
                                    uint16_t *pos,
                                    const char *text,
                                    uint16_t len)
{
    if ((buffer == 0) || (pos == 0) || (text == 0) || (*pos >= size))
    {
        return 0U;
    }

    if ((uint32_t)(*pos) + len >= size)
    {
        return 0U;
    }

    if (len > 0U)
    {
        memcpy(&buffer[*pos], text, len);
        *pos = (uint16_t)(*pos + len);
    }
    buffer[*pos] = '\0';
    return 1U;
}

static uint8_t OneNet_JsonAppend(char *buffer, uint16_t size, uint16_t *pos, const char *text)
{
    if (text == 0)
    {
        text = "";
    }

    return OneNet_JsonAppendLen(buffer, size, pos, text, OneNet_StrLen16(text));
}

static uint8_t OneNet_JsonAppendEscapedString(char *buffer,
                                              uint16_t size,
                                              uint16_t *pos,
                                              const char *text)
{
    uint16_t i = 0U;
    uint16_t len = 0U;

    if (text == 0)
    {
        text = "";
    }

    len = OneNet_StrLen16(text);
    if (OneNet_JsonAppend(buffer, size, pos, "\"") == 0U)
    {
        return 0U;
    }

    for (i = 0U; i < len; i++)
    {
        uint8_t ch = (uint8_t)text[i];

        if (ch < 0x20U)
        {
            return 0U;
        }

        if ((text[i] == '"') || (text[i] == '\\'))
        {
            if (OneNet_JsonAppend(buffer, size, pos, "\\") == 0U)
            {
                return 0U;
            }
        }

        if (OneNet_JsonAppendLen(buffer, size, pos, &text[i], 1U) == 0U)
        {
            return 0U;
        }
    }

    return OneNet_JsonAppend(buffer, size, pos, "\"");
}

static uint8_t OneNet_JsonAppendInt(char *buffer, uint16_t size, uint16_t *pos, int32_t value)
{
    char temp[16];
    int write_len = 0;

    write_len = snprintf(temp, sizeof(temp), "%ld", (long)value);
    if ((write_len <= 0) || ((uint32_t)write_len >= sizeof(temp)))
    {
        return 0U;
    }

    return OneNet_JsonAppend(buffer, size, pos, temp);
}

static uint8_t OneNet_TopicEquals(const uint8_t *topic, uint16_t topic_len, const char *expect)
{
    uint16_t expect_len = OneNet_StrLen16(expect);

    if ((topic == 0) || (expect == 0) || (topic_len != expect_len))
    {
        return 0U;
    }

    return (memcmp(topic, expect, topic_len) == 0) ? 1U : 0U;
}

static uint8_t OneNet_ExtractServiceIdentifier(const uint8_t *topic,
                                               uint16_t topic_len,
                                               char *identifier,
                                               uint16_t identifier_size)
{
    const char *prefix = ONENET_SERVICE_TOPIC_PREFIX;
    const char *suffix = ONENET_SERVICE_INVOKE_SUFFIX;
    uint16_t prefix_len = OneNet_StrLen16(prefix);
    uint16_t suffix_len = OneNet_StrLen16(suffix);
    uint16_t identifier_len = 0U;

    if ((topic == 0) || (identifier == 0) || (identifier_size == 0U) ||
        (topic_len <= (uint16_t)(prefix_len + suffix_len)) ||
        (identifier_size <= ONENET_MAX_IDENTIFIER_LEN))
    {
        return 0U;
    }

    if ((memcmp(topic, prefix, prefix_len) != 0) ||
        (memcmp(&topic[topic_len - suffix_len], suffix, suffix_len) != 0))
    {
        return 0U;
    }

    identifier_len = (uint16_t)(topic_len - prefix_len - suffix_len);
    if ((identifier_len == 0U) ||
        (identifier_len > ONENET_MAX_IDENTIFIER_LEN) ||
        (identifier_len >= identifier_size))
    {
        return 0U;
    }

    memcpy(identifier, &topic[prefix_len], identifier_len);
    identifier[identifier_len] = '\0';

    return OneNet_IsValidIdentifierText(identifier);
}

static void OneNet_SetError(OneNetError_t error)
{
    if (error != ONENET_ERR_NONE)
    {
        s_last_error = error;
    }
}

static void OneNet_ResetMqttState(OneNetState_t next_state)
{
    s_mqtt_connected = 0U;
    s_subscribed = 0U;
    s_ping_outstanding = 0U;
    s_subscribe_packet_id = 0U;
    s_connect_wait_tick = 0U;
    s_subscribe_wait_tick = 0U;
    s_ping_tick = 0U;
    s_state = next_state;
}

static uint8_t OneNet_SendPacket(MQTT_PACKET_STRUCTURE *packet)
{
    OneNetPortResult_t result = ONENET_PORT_FAIL;

    if ((packet == 0) || (packet->_data == 0) || (packet->_len == 0U) || (packet->_len > 0xFFFFU))
    {
        OneNet_SetError(ONENET_ERR_PARAM);
        return ONENET_SEND_FAIL;
    }

    result = OneNetPort_SendAsync(packet->_data, (uint16_t)packet->_len);
    if (result == ONENET_PORT_OK)
    {
        s_last_tx_tick = HAL_GetTick();
        return ONENET_SEND_OK;
    }

    if (result == ONENET_PORT_BUSY)
    {
        OneNet_SetError(ONENET_ERR_SEND_BUSY);
        return ONENET_SEND_BUSY;
    }

    OneNet_SetError(ONENET_ERR_SEND_FAIL);
    OneNet_ResetMqttState(ONENET_STATE_NET_WAIT);
    return ONENET_SEND_FAIL;
}

static uint8_t OneNet_SendConnect(void)
{
    uint8_t build_result = 0U;

    s_last_connect_attempt = HAL_GetTick();

    (void)MQTT_InitPacket(&s_tx_packet, s_tx_buffer, sizeof(s_tx_buffer));
    build_result = MQTT_PacketConnect((const int8 *)ONENET_PRODUCT_ID,
                                      (const int8 *)ONENET_TOKEN,
                                      (const int8 *)ONENET_DEVICE_NAME,
                                      ONENET_MQTT_KEEPALIVE_SECONDS,
                                      1U,
                                      MQTT_QOS_LEVEL0,
                                      0,
                                      0,
                                      0,
                                      &s_tx_packet);
    if (build_result != 0U)
    {
        OneNet_SetError(ONENET_ERR_PACKET_BUILD);
        return ONENET_SEND_FAIL;
    }

    return OneNet_SendPacket(&s_tx_packet);
}

static uint8_t OneNet_SendSubscribe(void)
{
    uint8_t build_result = 0U;
    static const int8 * const topics[] = {
        (const int8 *)ONENET_DEFAULT_SUBSCRIBE_TOPIC,
        (const int8 *)ONENET_PROPERTY_POST_REPLY_TOPIC,
        (const int8 *)ONENET_EVENT_POST_REPLY_TOPIC,
        (const int8 *)ONENET_SERVICE_INVOKE_SUBSCRIBE_TOPIC};

    if ((uint8_t)(sizeof(topics) / sizeof(topics[0])) != ONENET_DEFAULT_SUBSCRIBE_TOPIC_COUNT)
    {
        OneNet_SetError(ONENET_ERR_PARAM);
        return ONENET_SEND_FAIL;
    }

    s_last_subscribe_attempt = HAL_GetTick();
    s_subscribe_packet_id = OneNet_NextPacketId();

    (void)MQTT_InitPacket(&s_tx_packet, s_tx_buffer, sizeof(s_tx_buffer));
    build_result = MQTT_PacketSubscribe(s_subscribe_packet_id,
                                        MQTT_QOS_LEVEL0,
                                        topics,
                                        (uint8_t)(sizeof(topics) / sizeof(topics[0])),
                                        &s_tx_packet);
    if (build_result != 0U)
    {
        s_subscribe_packet_id = 0U;
        OneNet_SetError(ONENET_ERR_PACKET_BUILD);
        return ONENET_SEND_FAIL;
    }

    return OneNet_SendPacket(&s_tx_packet);
}

static uint8_t OneNet_SendPing(void)
{
    uint8_t build_result = 0U;

    (void)MQTT_InitPacket(&s_tx_packet, s_tx_buffer, sizeof(s_tx_buffer));
    build_result = MQTT_PacketPing(&s_tx_packet);
    if (build_result != 0U)
    {
        OneNet_SetError(ONENET_ERR_PACKET_BUILD);
        return ONENET_SEND_FAIL;
    }

    return OneNet_SendPacket(&s_tx_packet);
}

static uint8_t OneNet_SendPubAck(uint16_t packet_id)
{
    uint8_t build_result = 0U;

    (void)MQTT_InitPacket(&s_tx_packet, s_tx_buffer, sizeof(s_tx_buffer));
    build_result = MQTT_PacketPublishAck(packet_id, &s_tx_packet);
    if (build_result != 0U)
    {
        OneNet_SetError(ONENET_ERR_PACKET_BUILD);
        return ONENET_SEND_FAIL;
    }

    return OneNet_SendPacket(&s_tx_packet);
}

static void OneNet_HandlePublish(const uint8_t *data, uint16_t len)
{
    MQTT_PublishInfo_t publish;

    if (MQTT_ParsePublish(data, len, &publish) != 0U)
    {
        OneNet_SetError(ONENET_ERR_PACKET_PARSE);
        return;
    }

    if (publish.qos == MQTT_QOS_LEVEL1)
    {
        (void)OneNet_SendPubAck(publish.packet_id);
    }
    else if (publish.qos == MQTT_QOS_LEVEL2)
    {
        /* 模板默认订阅 QoS0。若平台下发 QoS2，用户应按项目需要扩展 QoS2 流程。 */
        OneNet_SetError(ONENET_ERR_UNSUPPORTED_QOS);
        return;
    }

    OneNet_DispatchCloudMessage(publish.topic,
                                publish.topic_len,
                                publish.payload,
                                publish.payload_len);

    if (s_message_callback != 0)
    {
        s_message_callback((const char *)publish.topic,
                           publish.topic_len,
                           publish.payload,
                           publish.payload_len);
    }
}

static uint8_t OneNet_GetMqttFrameLength(const uint8_t *data, uint16_t len, uint16_t *frame_len)
{
    int32 encoded_len = 0;
    uint32_t remain_len = 0U;
    uint32_t total_len = 0U;

    if ((data == 0) || (frame_len == 0) || (len < 2U))
    {
        return 0U;
    }

    encoded_len = MQTT_ReadLength(&data[1], (uint16_t)(len - 1U), &remain_len);
    if (encoded_len == -1)
    {
        return 2U; /* remaining length 还没收完整 */
    }
    if ((encoded_len <= 0) || (encoded_len > 4))
    {
        return 0U;
    }

    total_len = 1U + (uint32_t)encoded_len + remain_len;
    if ((total_len == 0U) || (total_len > ONENET_RX_FRAME_SIZE))
    {
        return 0U;
    }
    if (total_len > len)
    {
        *frame_len = (uint16_t)total_len;
        return 2U; /* MQTT 报文还没收完整 */
    }

    *frame_len = (uint16_t)total_len;
    return 1U;
}

static void OneNet_HandleSingleMqttFrame(const uint8_t *data, uint16_t len)
{
    uint8_t packet_type = MQTT_PKT_NONE;
    uint8_t return_code = 0U;

    packet_type = MQTT_UnPacketRecv(data, len);
    if (packet_type == MQTT_PKT_NONE)
    {
        OneNet_SetError(ONENET_ERR_PACKET_PARSE);
        return;
    }

    switch (packet_type)
    {
    case MQTT_PKT_CONNACK:
        if ((MQTT_UnPacketConnectAck(data, len, &return_code) == 0U) && (return_code == 0U))
        {
            s_mqtt_connected = 1U;
            s_subscribed = 0U;
            s_ping_outstanding = 0U;
            s_last_subscribe_attempt = HAL_GetTick() - ONENET_SUBSCRIBE_RETRY_MS;
            s_subscribe_wait_tick = 0U;
            s_state = ONENET_STATE_MQTT_SUBSCRIBING;
        }
        else
        {
            OneNet_SetError(ONENET_ERR_CONNACK);
            OneNet_ResetMqttState(ONENET_STATE_NET_WAIT);
        }
        break;

    case MQTT_PKT_SUBACK:
        if ((s_subscribe_packet_id != 0U) &&
            (MQTT_UnPacketSubscribe(data, len, s_subscribe_packet_id, &return_code) == 0U))
        {
            s_subscribed = 1U;
            s_subscribe_packet_id = 0U;
            s_state = ONENET_STATE_READY;
        }
        else
        {
            OneNet_SetError(ONENET_ERR_SUBACK);
            s_subscribed = 0U;
            s_subscribe_packet_id = 0U;
            s_state = ONENET_STATE_MQTT_SUBSCRIBING;
        }
        break;

    case MQTT_PKT_PUBLISH:
        OneNet_HandlePublish(data, len);
        break;

    case MQTT_PKT_PINGRESP:
        s_ping_outstanding = 0U;
        break;

    case MQTT_PKT_PUBACK:
        /* 当前模板不跟踪 QoS1 上行确认。用户需要可靠上报时可在此扩展 packet_id 跟踪。 */
        break;

    default:
        break;
    }
}

static void OneNet_HandleMqttFrame(const uint8_t *data, uint16_t len)
{
    uint16_t frame_len = 0U;
    uint8_t length_status = 0U;

    if ((data == 0) || (len == 0U))
    {
        return;
    }

    if ((uint32_t)s_mqtt_rx_stream_len + len > ONENET_RX_FRAME_SIZE)
    {
        /*
         * 收到的 MQTT 报文超过模板接收缓冲区，继续拼接只会造成越界。
         * 这里清空流缓冲并上报错误，用户如需更大 payload 请增大
         * ONENET_RX_FRAME_SIZE 和底层 ESP_DATA_BUF_SIZE。
         */
        s_mqtt_rx_stream_len = 0U;
        OneNet_SetError(ONENET_ERR_RX_TOO_LONG);
        return;
    }

    memcpy(&s_mqtt_rx_stream[s_mqtt_rx_stream_len], data, len);
    s_mqtt_rx_stream_len = (uint16_t)(s_mqtt_rx_stream_len + len);

    while (s_mqtt_rx_stream_len > 0U)
    {
        length_status = OneNet_GetMqttFrameLength(s_mqtt_rx_stream, s_mqtt_rx_stream_len, &frame_len);
        if (length_status == 2U)
        {
            return; /* 等下一次 +IPD 数据继续补齐 */
        }
        if ((length_status == 0U) || (frame_len == 0U) || (frame_len > s_mqtt_rx_stream_len))
        {
            if (s_mqtt_rx_stream_len > 1U)
            {
                memmove(s_mqtt_rx_stream, &s_mqtt_rx_stream[1], (uint16_t)(s_mqtt_rx_stream_len - 1U));
                s_mqtt_rx_stream_len = (uint16_t)(s_mqtt_rx_stream_len - 1U);
                OneNet_SetError(ONENET_ERR_PACKET_PARSE);
                continue;
            }
            s_mqtt_rx_stream_len = 0U;
            OneNet_SetError(ONENET_ERR_PACKET_PARSE);
            return;
        }

        OneNet_HandleSingleMqttFrame(s_mqtt_rx_stream, frame_len);
        if (frame_len == s_mqtt_rx_stream_len)
        {
            s_mqtt_rx_stream_len = 0U;
        }
        else
        {
            memmove(s_mqtt_rx_stream,
                    &s_mqtt_rx_stream[frame_len],
                    (uint16_t)(s_mqtt_rx_stream_len - frame_len));
            s_mqtt_rx_stream_len = (uint16_t)(s_mqtt_rx_stream_len - frame_len);
        }
    }
}

static void OneNet_QueueRxFrame(const uint8_t *data, uint16_t len)
{
    OneNetRxFrame_t *slot = 0;

    if ((data == 0) || (len == 0U))
    {
        return;
    }

    if (len > ONENET_RX_FRAME_SIZE)
    {
        OneNet_SetError(ONENET_ERR_RX_TOO_LONG);
        return;
    }

    if (s_rx_count >= ONENET_RX_QUEUE_DEPTH)
    {
        OneNet_SetError(ONENET_ERR_RX_QUEUE_FULL);
        return;
    }

    slot = &s_rx_queue[s_rx_head];
    memcpy(slot->data, data, len);
    slot->len = len;
    s_rx_head = (uint8_t)((s_rx_head + 1U) % ONENET_RX_QUEUE_DEPTH);
    s_rx_count++;
}

static void OneNet_ProcessRxQueue(void)
{
    OneNetRxFrame_t *slot = 0;
    uint8_t processed = 0U;

    while ((s_rx_count > 0U) && (processed < ONENET_RX_FRAMES_PER_PROCESS))
    {
        slot = &s_rx_queue[s_rx_tail];
        OneNet_HandleMqttFrame(slot->data, slot->len);
        slot->len = 0U;
        s_rx_tail = (uint8_t)((s_rx_tail + 1U) % ONENET_RX_QUEUE_DEPTH);
        s_rx_count--;
        processed++;
    }
}

static void OneNet_RxCallback(const uint8_t *data, uint16_t len)
{
    OneNet_QueueRxFrame(data, len);
}

static OneNet_ServiceHandler_t OneNet_FindServiceHandler(const char *identifier)
{
    uint8_t i = 0U;

    if (identifier == 0)
    {
        return 0;
    }

    for (i = 0U; i < ONENET_MAX_SERVICE_HANDLERS; i++)
    {
        if ((s_service_handlers[i].handler != 0) &&
            (strcmp(s_service_handlers[i].identifier, identifier) == 0))
        {
            return s_service_handlers[i].handler;
        }
    }

    return 0;
}

static void OneNet_HandlePropertySetMessage(const uint8_t *payload, uint16_t payload_len)
{
    char id[ONENET_MAX_MESSAGE_ID_LEN + 1U];
    OneNetJsonView_t params;

    if ((OneNet_CopyJsonStringField(payload,
                                    payload_len,
                                    "id",
                                    id,
                                    sizeof(id),
                                    0U) == 0U) ||
        (OneNet_IsValidId(id) == 0U) ||
        (OneNet_ExtractJsonObjectField(payload, payload_len, "params", &params) == 0U))
    {
        OneNet_SetError(ONENET_ERR_JSON_PARSE);
        return;
    }

    if (s_property_set_callback != 0)
    {
        s_property_set_callback(id, &params);
    }
}

static void OneNet_HandleReportReplyMessage(OneNetReportReplyType_t type,
                                            const uint8_t *payload,
                                            uint16_t payload_len)
{
    OneNetReportReply_t reply;

    memset(&reply, 0, sizeof(reply));
    reply.type = type;

    if ((OneNet_CopyJsonStringField(payload,
                                    payload_len,
                                    "id",
                                    reply.id,
                                    sizeof(reply.id),
                                    0U) == 0U) ||
        (OneNet_IsValidId(reply.id) == 0U) ||
        (OneNet_ParseJsonIntField(payload, payload_len, "code", &reply.code) == 0U))
    {
        OneNet_SetError(ONENET_ERR_JSON_PARSE);
        return;
    }

    if (OneNet_CopyJsonStringField(payload,
                                   payload_len,
                                   "msg",
                                   reply.msg,
                                   sizeof(reply.msg),
                                   1U) == 0U)
    {
        reply.msg[0] = '\0';
    }

    if (s_report_reply_callback != 0)
    {
        s_report_reply_callback(&reply);
    }

}

static void OneNet_HandleServiceInvokeMessage(const char *identifier,
                                              const uint8_t *payload,
                                              uint16_t payload_len)
{
    OneNet_ServiceHandler_t handler = 0;
    OneNetServiceRequest_t request;
    OneNetServiceReply_t reply;
    OneNetServiceHandleResult_t result = ONENET_SERVICE_HANDLE_FAIL;

    memset(&request, 0, sizeof(request));
    memset(&reply, 0, sizeof(reply));

    if ((identifier == 0) || (OneNet_IsValidIdentifierText(identifier) == 0U))
    {
        OneNet_SetError(ONENET_ERR_TOPIC_PARSE);
        return;
    }

    if (OneNet_CopyText(request.identifier, sizeof(request.identifier), identifier) == 0U)
    {
        OneNet_SetError(ONENET_ERR_TOPIC_PARSE);
        return;
    }

    request.payload = payload;
    request.payload_len = payload_len;

    if ((OneNet_CopyJsonStringField(payload,
                                    payload_len,
                                    "id",
                                    request.id,
                                    sizeof(request.id),
                                    0U) == 0U) ||
        (OneNet_IsValidId(request.id) == 0U))
    {
        OneNet_SetError(ONENET_ERR_JSON_PARSE);
        return;
    }

    if (OneNet_ExtractJsonObjectField(payload, payload_len, "params", &request.params) == 0U)
    {
        OneNet_SetError(ONENET_ERR_JSON_PARSE);
        (void)OneNet_PublishServiceReply(identifier,
                                         request.id,
                                         ONENET_SERVICE_CODE_PARAM_ERROR,
                                         ONENET_MSG_PARAM_ERROR,
                                         0);
        return;
    }

    handler = OneNet_FindServiceHandler(identifier);
    if (handler == 0)
    {
        OneNet_SetError(ONENET_ERR_SERVICE_NOT_FOUND);
        (void)OneNet_PublishServiceReply(identifier,
                                         request.id,
                                         ONENET_SERVICE_CODE_NOT_FOUND,
                                         ONENET_MSG_UNKNOWN,
                                         0);
        return;
    }

    reply.code = ONENET_SERVICE_CODE_OK;
    reply.msg = 0;
    reply.data_json = 0;

    result = handler(&request, &reply);
    if (result == ONENET_SERVICE_HANDLE_ASYNC)
    {
        return;
    }

    if (result == ONENET_SERVICE_HANDLE_PARAM_ERROR)
    {
        if (reply.code == ONENET_SERVICE_CODE_OK)
        {
            reply.code = ONENET_SERVICE_CODE_PARAM_ERROR;
        }
        if (reply.msg == 0)
        {
            reply.msg = ONENET_MSG_PARAM_ERROR;
        }
    }
    else if (result == ONENET_SERVICE_HANDLE_FAIL)
    {
        if (reply.code == ONENET_SERVICE_CODE_OK)
        {
            reply.code = ONENET_SERVICE_CODE_FAIL;
        }
        if (reply.msg == 0)
        {
            reply.msg = ONENET_MSG_FAIL;
        }
    }
    else if (result != ONENET_SERVICE_HANDLE_OK)
    {
        reply.code = ONENET_SERVICE_CODE_FAIL;
        reply.msg = ONENET_MSG_FAIL;
    }

    (void)OneNet_PublishServiceReply(identifier,
                                     request.id,
                                     reply.code,
                                     reply.msg,
                                     reply.data_json);
}

static void OneNet_DispatchCloudMessage(const uint8_t *topic,
                                        uint16_t topic_len,
                                        const uint8_t *payload,
                                        uint16_t payload_len)
{
    char identifier[ONENET_MAX_IDENTIFIER_LEN + 1U];

    if ((topic == 0) || ((payload == 0) && (payload_len != 0U)))
    {
        OneNet_SetError(ONENET_ERR_PARAM);
        return;
    }

    if (OneNet_TopicEquals(topic, topic_len, ONENET_PROPERTY_SET_TOPIC) != 0U)
    {
        OneNet_HandlePropertySetMessage(payload, payload_len);
        return;
    }

    if (OneNet_TopicEquals(topic, topic_len, ONENET_PROPERTY_POST_REPLY_TOPIC) != 0U)
    {
        OneNet_HandleReportReplyMessage(ONENET_REPORT_REPLY_PROPERTY, payload, payload_len);
        return;
    }

    if (OneNet_TopicEquals(topic, topic_len, ONENET_EVENT_POST_REPLY_TOPIC) != 0U)
    {
        OneNet_HandleReportReplyMessage(ONENET_REPORT_REPLY_EVENT, payload, payload_len);
        return;
    }

    if (OneNet_ExtractServiceIdentifier(topic, topic_len, identifier, sizeof(identifier)) != 0U)
    {
        OneNet_HandleServiceInvokeMessage(identifier, payload, payload_len);
    }
}

uint8_t OneNet_Init(void)
{
    uint32_t now = HAL_GetTick();

    s_topic_buffer[0] = '\0';
    s_payload_buffer[0] = '\0';
    (void)MQTT_InitPacket(&s_tx_packet, s_tx_buffer, sizeof(s_tx_buffer));

    s_state = ONENET_STATE_NET_WAIT;
    s_last_error = ONENET_ERR_NONE;
    s_mqtt_connected = 0U;
    s_subscribed = 0U;
    s_ping_outstanding = 0U;
    s_packet_id = 1U;
    s_message_id = 1U;
    s_subscribe_packet_id = 0U;
    s_last_connect_attempt = now - ONENET_CONNECT_RETRY_MS;
    s_connect_wait_tick = 0U;
    s_last_subscribe_attempt = now - ONENET_SUBSCRIBE_RETRY_MS;
    s_subscribe_wait_tick = 0U;
    s_last_tx_tick = now;
    s_ping_tick = 0U;

    s_rx_head = 0U;
    s_rx_tail = 0U;
    s_rx_count = 0U;
    s_mqtt_rx_stream_len = 0U;

    OneNetPort_RegisterRxCallback(OneNet_RxCallback);
    if (OneNetPort_Init() == 0U)
    {
        s_state = ONENET_STATE_UNINIT;
        OneNet_SetError(ONENET_ERR_PORT_INIT);
        return 0U;
    }

    return 1U;
}

void OneNet_RegisterMessageCallback(OneNet_MessageCallback_t callback)
{
    s_message_callback = callback;
}

void OneNet_RegisterPropertySetCallback(OneNet_PropertySetCallback_t callback)
{
    s_property_set_callback = callback;
}

void OneNet_RegisterReportReplyCallback(OneNet_ReportReplyCallback_t callback)
{
    s_report_reply_callback = callback;
}

uint8_t OneNet_RegisterServiceHandler(const char *identifier, OneNet_ServiceHandler_t handler)
{
    uint8_t i = 0U;
    uint8_t empty_index = ONENET_MAX_SERVICE_HANDLERS;

    if (OneNet_IsValidIdentifierText(identifier) == 0U)
    {
        OneNet_SetError(ONENET_ERR_PARAM);
        return 0U;
    }

    for (i = 0U; i < ONENET_MAX_SERVICE_HANDLERS; i++)
    {
        if (s_service_handlers[i].handler == 0)
        {
            if (empty_index == ONENET_MAX_SERVICE_HANDLERS)
            {
                empty_index = i;
            }
            continue;
        }

        if (strcmp(s_service_handlers[i].identifier, identifier) == 0)
        {
            if (handler == 0)
            {
                memset(&s_service_handlers[i], 0, sizeof(s_service_handlers[i]));
            }
            else
            {
                s_service_handlers[i].handler = handler;
            }
            return 1U;
        }
    }

    if (handler == 0)
    {
        return 1U;
    }

    if (empty_index >= ONENET_MAX_SERVICE_HANDLERS)
    {
        OneNet_SetError(ONENET_ERR_SERVICE_TABLE_FULL);
        return 0U;
    }

    if (OneNet_CopyText(s_service_handlers[empty_index].identifier,
                        sizeof(s_service_handlers[empty_index].identifier),
                        identifier) == 0U)
    {
        OneNet_SetError(ONENET_ERR_PARAM);
        return 0U;
    }
    s_service_handlers[empty_index].handler = handler;
    return 1U;
}

void OneNet_Process(void)
{
    uint32_t now = HAL_GetTick();
    uint8_t send_result = ONENET_SEND_FAIL;

    if (s_state == ONENET_STATE_UNINIT)
    {
        return;
    }

    OneNetPort_Process();
    OneNet_ProcessRxQueue();

    if (OneNetPort_IsConnected() == 0U)
    {
        if (s_state != ONENET_STATE_NET_WAIT)
        {
            OneNet_SetError(ONENET_ERR_NET_DOWN);
        }
        OneNet_ResetMqttState(ONENET_STATE_NET_WAIT);
        return;
    }

    if (s_mqtt_connected == 0U)
    {
        if ((s_state == ONENET_STATE_MQTT_CONNECTING) &&
            (s_connect_wait_tick != 0U) &&
            ((now - s_connect_wait_tick) < ONENET_CONNECT_ACK_TIMEOUT_MS))
        {
            return;
        }

        if ((s_state == ONENET_STATE_MQTT_CONNECTING) && (s_connect_wait_tick != 0U))
        {
            OneNet_SetError(ONENET_ERR_CONNACK_TIMEOUT);
            s_connect_wait_tick = 0U;
        }

        if ((now - s_last_connect_attempt) >= ONENET_CONNECT_RETRY_MS)
        {
            s_state = ONENET_STATE_MQTT_CONNECTING;
            send_result = OneNet_SendConnect();
            if (send_result == ONENET_SEND_OK)
            {
                s_connect_wait_tick = now;
            }
        }
        return;
    }

    if (s_subscribed == 0U)
    {
        if ((s_state == ONENET_STATE_MQTT_SUBSCRIBING) &&
            (s_subscribe_wait_tick != 0U) &&
            ((now - s_subscribe_wait_tick) < ONENET_SUBSCRIBE_ACK_TIMEOUT_MS))
        {
            return;
        }

        if ((s_state == ONENET_STATE_MQTT_SUBSCRIBING) && (s_subscribe_wait_tick != 0U))
        {
            OneNet_SetError(ONENET_ERR_SUBACK_TIMEOUT);
            s_subscribe_wait_tick = 0U;
            s_subscribe_packet_id = 0U;
        }

        if ((now - s_last_subscribe_attempt) >= ONENET_SUBSCRIBE_RETRY_MS)
        {
            s_state = ONENET_STATE_MQTT_SUBSCRIBING;
            send_result = OneNet_SendSubscribe();
            if (send_result == ONENET_SEND_OK)
            {
                s_subscribe_wait_tick = now;
            }
        }
        return;
    }

    s_state = ONENET_STATE_READY;

    if ((s_ping_outstanding != 0U) && ((now - s_ping_tick) >= ONENET_PING_TIMEOUT_MS))
    {
        OneNet_SetError(ONENET_ERR_PING_TIMEOUT);
        OneNet_RequestReconnect();
        return;
    }

    if ((s_ping_outstanding == 0U) && ((now - s_last_tx_tick) >= ONENET_PING_INTERVAL_MS))
    {
        send_result = OneNet_SendPing();
        if (send_result == ONENET_SEND_OK)
        {
            s_ping_outstanding = 1U;
            s_ping_tick = now;
        }
    }
}

uint8_t OneNet_IsConnected(void)
{
    return ((s_state == ONENET_STATE_READY) &&
            (s_mqtt_connected != 0U) &&
            (s_subscribed != 0U) &&
            (OneNetPort_IsConnected() != 0U)) ? 1U : 0U;
}

void OneNet_RequestReconnect(void)
{
    uint32_t now = HAL_GetTick();

    OneNetPort_RequestReconnect();
    OneNet_ResetMqttState(ONENET_STATE_NET_WAIT);
    s_last_connect_attempt = now - ONENET_CONNECT_RETRY_MS;
    s_last_subscribe_attempt = now - ONENET_SUBSCRIBE_RETRY_MS;
    s_mqtt_rx_stream_len = 0U;
    s_rx_head = 0U;
    s_rx_tail = 0U;
    s_rx_count = 0U;
}

uint8_t OneNet_PublishProperty(const char *json_payload)
{
    uint32_t payload_len = 0U;

    if (json_payload == 0)
    {
        OneNet_SetError(ONENET_ERR_PARAM);
        return 0U;
    }

    payload_len = (uint32_t)strlen(json_payload);
    if (payload_len > 0xFFFFU)
    {
        OneNet_SetError(ONENET_ERR_PARAM);
        return 0U;
    }

    return OneNet_PublishRaw(ONENET_PROPERTY_POST_TOPIC,
                             (const uint8_t *)json_payload,
                             (uint16_t)payload_len,
                              MQTT_QOS_LEVEL0);
}

uint8_t OneNet_PublishPropertySetReply(const char *id, int32_t code, const char *msg)
{
    uint16_t pos = 0U;
    uint16_t payload_len = 0U;
    const char *safe_msg = msg;

    if (OneNet_IsValidId(id) == 0U)
    {
        OneNet_SetError(ONENET_ERR_PARAM);
        return 0U;
    }

    if (safe_msg == 0)
    {
        safe_msg = (code == ONENET_SERVICE_CODE_OK) ? ONENET_MSG_SUCCESS : ONENET_MSG_FAIL;
    }

    s_payload_buffer[0] = '\0';
    if ((OneNet_JsonAppend(s_payload_buffer, sizeof(s_payload_buffer), &pos, "{\"id\":") == 0U) ||
        (OneNet_JsonAppendEscapedString(s_payload_buffer, sizeof(s_payload_buffer), &pos, id) == 0U) ||
        (OneNet_JsonAppend(s_payload_buffer, sizeof(s_payload_buffer), &pos, ",\"code\":") == 0U) ||
        (OneNet_JsonAppendInt(s_payload_buffer, sizeof(s_payload_buffer), &pos, code) == 0U) ||
        (OneNet_JsonAppend(s_payload_buffer, sizeof(s_payload_buffer), &pos, ",\"msg\":") == 0U) ||
        (OneNet_JsonAppendEscapedString(s_payload_buffer, sizeof(s_payload_buffer), &pos, safe_msg) == 0U) ||
        (OneNet_JsonAppend(s_payload_buffer, sizeof(s_payload_buffer), &pos, "}") == 0U))
    {
        OneNet_SetError(ONENET_ERR_BUF_TOO_SMALL);
        return 0U;
    }

    payload_len = pos;
    return OneNet_PublishRaw(ONENET_PROPERTY_SET_REPLY_TOPIC,
                             (const uint8_t *)s_payload_buffer,
                             payload_len,
                             MQTT_QOS_LEVEL0);
}

uint8_t OneNet_PublishEvent(const char *identifier, const char *value_json, const char *time_ms)
{
    char id[ONENET_MAX_MESSAGE_ID_LEN + 1U];

    if (OneNet_NextMessageId(id, sizeof(id)) == 0U)
    {
        OneNet_SetError(ONENET_ERR_BUF_TOO_SMALL);
        return 0U;
    }

    return OneNet_PublishEventWithId(id, identifier, value_json, time_ms);
}

uint8_t OneNet_PublishEventWithId(const char *id,
                                  const char *identifier,
                                  const char *value_json,
                                  const char *time_ms)
{
    uint16_t pos = 0U;
    uint16_t payload_len = 0U;
    const char *safe_value = value_json;

    if ((OneNet_IsValidId(id) == 0U) ||
        (OneNet_IsValidIdentifierText(identifier) == 0U))
    {
        OneNet_SetError(ONENET_ERR_PARAM);
        return 0U;
    }

    if ((safe_value == 0) || (safe_value[0] == '\0'))
    {
        safe_value = "{}";
    }
    if (OneNet_IsJsonObjectText(safe_value) == 0U)
    {
        OneNet_SetError(ONENET_ERR_JSON_PARSE);
        return 0U;
    }

    if ((time_ms != 0) && (time_ms[0] != '\0') && (OneNet_IsDecimalText(time_ms) == 0U))
    {
        OneNet_SetError(ONENET_ERR_PARAM);
        return 0U;
    }

    s_payload_buffer[0] = '\0';
    if ((OneNet_JsonAppend(s_payload_buffer, sizeof(s_payload_buffer), &pos, "{\"id\":") == 0U) ||
        (OneNet_JsonAppendEscapedString(s_payload_buffer, sizeof(s_payload_buffer), &pos, id) == 0U) ||
        (OneNet_JsonAppend(s_payload_buffer, sizeof(s_payload_buffer), &pos, ",\"version\":\"1.0\",\"params\":{") == 0U) ||
        (OneNet_JsonAppendEscapedString(s_payload_buffer, sizeof(s_payload_buffer), &pos, identifier) == 0U) ||
        (OneNet_JsonAppend(s_payload_buffer, sizeof(s_payload_buffer), &pos, ":{\"value\":") == 0U) ||
        (OneNet_JsonAppend(s_payload_buffer, sizeof(s_payload_buffer), &pos, safe_value) == 0U))
    {
        OneNet_SetError(ONENET_ERR_BUF_TOO_SMALL);
        return 0U;
    }

    if ((time_ms != 0) && (time_ms[0] != '\0'))
    {
        if ((OneNet_JsonAppend(s_payload_buffer, sizeof(s_payload_buffer), &pos, ",\"time\":") == 0U) ||
            (OneNet_JsonAppend(s_payload_buffer, sizeof(s_payload_buffer), &pos, time_ms) == 0U))
        {
            OneNet_SetError(ONENET_ERR_BUF_TOO_SMALL);
            return 0U;
        }
    }

    if (OneNet_JsonAppend(s_payload_buffer, sizeof(s_payload_buffer), &pos, "}}}") == 0U)
    {
        OneNet_SetError(ONENET_ERR_BUF_TOO_SMALL);
        return 0U;
    }

    payload_len = pos;
    return OneNet_PublishRaw(ONENET_EVENT_POST_TOPIC,
                             (const uint8_t *)s_payload_buffer,
                             payload_len,
                             MQTT_QOS_LEVEL0);
}

uint8_t OneNet_PublishServiceReply(const char *identifier,
                                   const char *id,
                                   int32_t code,
                                   const char *msg,
                                   const char *data_json)
{
    int topic_len = 0;
    uint16_t pos = 0U;
    uint16_t payload_len = 0U;
    const char *safe_msg = msg;
    const char *safe_data = data_json;

    if ((OneNet_IsValidIdentifierText(identifier) == 0U) ||
        (OneNet_IsValidId(id) == 0U))
    {
        OneNet_SetError(ONENET_ERR_PARAM);
        return 0U;
    }

    if (safe_msg == 0)
    {
        safe_msg = (code == ONENET_SERVICE_CODE_OK) ? ONENET_MSG_SUCCESS : ONENET_MSG_FAIL;
    }

    if ((safe_data == 0) || (safe_data[0] == '\0'))
    {
        safe_data = "{}";
    }
    if (OneNet_IsJsonObjectText(safe_data) == 0U)
    {
        OneNet_SetError(ONENET_ERR_JSON_PARSE);
        return 0U;
    }

    topic_len = snprintf(s_topic_buffer,
                         sizeof(s_topic_buffer),
                         "%s%s%s",
                         ONENET_SERVICE_TOPIC_PREFIX,
                         identifier,
                         ONENET_SERVICE_INVOKE_REPLY_SUFFIX);
    if ((topic_len <= 0) || ((uint32_t)topic_len >= sizeof(s_topic_buffer)))
    {
        OneNet_SetError(ONENET_ERR_BUF_TOO_SMALL);
        return 0U;
    }

    s_payload_buffer[0] = '\0';
    if ((OneNet_JsonAppend(s_payload_buffer, sizeof(s_payload_buffer), &pos, "{\"id\":") == 0U) ||
        (OneNet_JsonAppendEscapedString(s_payload_buffer, sizeof(s_payload_buffer), &pos, id) == 0U) ||
        (OneNet_JsonAppend(s_payload_buffer, sizeof(s_payload_buffer), &pos, ",\"code\":") == 0U) ||
        (OneNet_JsonAppendInt(s_payload_buffer, sizeof(s_payload_buffer), &pos, code) == 0U) ||
        (OneNet_JsonAppend(s_payload_buffer, sizeof(s_payload_buffer), &pos, ",\"msg\":") == 0U) ||
        (OneNet_JsonAppendEscapedString(s_payload_buffer, sizeof(s_payload_buffer), &pos, safe_msg) == 0U) ||
        (OneNet_JsonAppend(s_payload_buffer, sizeof(s_payload_buffer), &pos, ",\"data\":") == 0U) ||
        (OneNet_JsonAppend(s_payload_buffer, sizeof(s_payload_buffer), &pos, safe_data) == 0U) ||
        (OneNet_JsonAppend(s_payload_buffer, sizeof(s_payload_buffer), &pos, "}") == 0U))
    {
        OneNet_SetError(ONENET_ERR_BUF_TOO_SMALL);
        return 0U;
    }

    payload_len = pos;
    return OneNet_PublishRaw(s_topic_buffer,
                             (const uint8_t *)s_payload_buffer,
                             payload_len,
                             MQTT_QOS_LEVEL0);
}

uint8_t OneNet_PublishRaw(const char *topic, const uint8_t *payload, uint16_t len, uint8_t qos)
{
    uint8_t build_result = 0U;
    uint8_t send_result = ONENET_SEND_FAIL;
    uint16_t packet_id = 0U;

    if ((topic == 0) || ((payload == 0) && (len != 0U)) || (qos > MQTT_QOS_LEVEL1))
    {
        OneNet_SetError(ONENET_ERR_PARAM);
        return 0U;
    }

#if (ONENET_ENABLE_QOS1_PUBLISH == 0U)
    if (qos != MQTT_QOS_LEVEL0)
    {
        OneNet_SetError(ONENET_ERR_UNSUPPORTED_QOS);
        return 0U;
    }
#endif

    if (OneNet_IsConnected() == 0U)
    {
        OneNet_SetError(ONENET_ERR_NOT_READY);
        return 0U;
    }

    packet_id = (qos == MQTT_QOS_LEVEL0) ? 0U : OneNet_NextPacketId();
    (void)MQTT_InitPacket(&s_tx_packet, s_tx_buffer, sizeof(s_tx_buffer));
    build_result = MQTT_PacketPublish(packet_id,
                                      (const int8 *)topic,
                                      payload,
                                      len,
                                      (MqttQosLevel_t)qos,
                                      0,
                                      0,
                                      &s_tx_packet);
    if (build_result != 0U)
    {
        OneNet_SetError(ONENET_ERR_PACKET_BUILD);
        return 0U;
    }

    send_result = OneNet_SendPacket(&s_tx_packet);
    return (send_result == ONENET_SEND_OK) ? 1U : 0U;
}

OneNetState_t OneNet_GetState(void)
{
    return s_state;
}

OneNetError_t OneNet_GetLastError(void)
{
    return s_last_error;
}

void OneNet_ClearLastError(void)
{
    s_last_error = ONENET_ERR_NONE;
}
