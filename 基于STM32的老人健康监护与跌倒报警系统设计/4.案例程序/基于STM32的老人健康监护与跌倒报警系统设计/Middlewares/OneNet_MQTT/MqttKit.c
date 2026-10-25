/*
 * 文件作用:
 *   MQTT 3.1.1 基础报文编解码。该文件从社区版 MqttKit 精简而来，删除了
 *   OneNet 旧数据点、命令通道、二进制上传等与当前模板无关的接口。
 *
 * 设计说明:
 *   - 所有组包函数写入调用者提供的静态缓冲区，不申请堆内存。
 *   - 所有解包函数必须接收数据长度，先校验固定头、remaining length 和
 *     可变头边界，再返回 topic/payload 指针，避免越界访问。
 *   - 本文件只负责 MQTT 协议，不直接访问网络模组。
 */

#include "MqttKit.h"

#include <string.h>

#define MQTT_CONNECT_FLAG_CLEAN_SESSION 0x02U
#define MQTT_CONNECT_FLAG_WILL          0x04U
#define MQTT_CONNECT_FLAG_WILL_QOS1     0x08U
#define MQTT_CONNECT_FLAG_WILL_QOS2     0x10U
#define MQTT_CONNECT_FLAG_WILL_RETAIN   0x20U
#define MQTT_CONNECT_FLAG_PASSWORD      0x40U
#define MQTT_CONNECT_FLAG_USERNAME      0x80U

static uint8 MQTT_ResetPacket(MQTT_PACKET_STRUCTURE *packet);
static uint8 MQTT_WriteU8(MQTT_PACKET_STRUCTURE *packet, uint8 value);
static uint8 MQTT_WriteU16(MQTT_PACKET_STRUCTURE *packet, uint16 value);
static uint8 MQTT_WriteBytes(MQTT_PACKET_STRUCTURE *packet, const uint8 *data, uint32 len);
static uint8 MQTT_WriteString(MQTT_PACKET_STRUCTURE *packet, const int8 *text);
static uint8 MQTT_TopicIsPublishable(const int8 *topic, uint32 *topic_len);
static uint8 MQTT_CheckPacketLength(const uint8 *data, uint16 len, uint32 *remain_len, uint8 *header_len);

static uint8 MQTT_ResetPacket(MQTT_PACKET_STRUCTURE *packet)
{
    if ((packet == NULL) || (packet->_data == NULL) || (packet->_size == 0U))
    {
        return 1U;
    }

    packet->_len = 0U;
    return 0U;
}

static uint8 MQTT_WriteU8(MQTT_PACKET_STRUCTURE *packet, uint8 value)
{
    if ((packet == NULL) || (packet->_data == NULL) || (packet->_len >= packet->_size))
    {
        return 1U;
    }

    packet->_data[packet->_len] = value;
    packet->_len++;
    return 0U;
}

static uint8 MQTT_WriteU16(MQTT_PACKET_STRUCTURE *packet, uint16 value)
{
    if ((packet == NULL) || (packet->_data == NULL) || ((packet->_len + 2U) > packet->_size))
    {
        return 1U;
    }

    packet->_data[packet->_len] = MOSQ_MSB(value);
    packet->_len++;
    packet->_data[packet->_len] = MOSQ_LSB(value);
    packet->_len++;
    return 0U;
}

static uint8 MQTT_WriteBytes(MQTT_PACKET_STRUCTURE *packet, const uint8 *data, uint32 len)
{
    if ((packet == NULL) || (packet->_data == NULL))
    {
        return 1U;
    }

    if (len == 0U)
    {
        return 0U;
    }

    if ((data == NULL) || ((packet->_len + len) > packet->_size))
    {
        return 1U;
    }

    memcpy(&packet->_data[packet->_len], data, len);
    packet->_len += len;
    return 0U;
}

static uint8 MQTT_WriteString(MQTT_PACKET_STRUCTURE *packet, const int8 *text)
{
    uint32 len = 0U;

    if (text == NULL)
    {
        return 1U;
    }

    len = (uint32)strlen((const char *)text);
    if (len > 0xFFFFU)
    {
        return 1U;
    }

    if (MQTT_WriteU16(packet, (uint16)len) != 0U)
    {
        return 1U;
    }

    return MQTT_WriteBytes(packet, (const uint8 *)text, len);
}

static uint8 MQTT_TopicIsPublishable(const int8 *topic, uint32 *topic_len)
{
    uint32 len = 0U;

    if ((topic == NULL) || (topic_len == NULL))
    {
        return 0U;
    }

    while (topic[len] != '\0')
    {
        if ((topic[len] == '+') || (topic[len] == '#'))
        {
            return 0U;
        }
        len++;
        if (len > 0xFFFFU)
        {
            return 0U;
        }
    }

    if (len == 0U)
    {
        return 0U;
    }

    *topic_len = len;
    return 1U;
}

static uint8 MQTT_CheckPacketLength(const uint8 *data, uint16 len, uint32 *remain_len, uint8 *header_len)
{
    int32 encoded_len = 0;
    uint32 total_len = 0U;

    if ((data == NULL) || (len < 2U) || (remain_len == NULL) || (header_len == NULL))
    {
        return 0U;
    }

    encoded_len = MQTT_ReadLength(&data[1], (uint16)(len - 1U), remain_len);
    if ((encoded_len <= 0) || (encoded_len > 4))
    {
        return 0U;
    }

    total_len = 1U + (uint32)encoded_len + *remain_len;
    if (total_len > (uint32)len)
    {
        return 0U;
    }

    *header_len = (uint8)(1U + (uint8)encoded_len);
    return 1U;
}

uint8 MQTT_InitPacket(MQTT_PACKET_STRUCTURE *mqttPacket, uint8 *buffer, uint16 size)
{
    if ((mqttPacket == NULL) || (buffer == NULL) || (size == 0U))
    {
        return 1U;
    }

    mqttPacket->_data = buffer;
    mqttPacket->_len = 0U;
    mqttPacket->_size = size;
    return 0U;
}

void MQTT_DeleteBuffer(MQTT_PACKET_STRUCTURE *mqttPacket)
{
    if (mqttPacket == NULL)
    {
        return;
    }

    mqttPacket->_len = 0U;
}

int32 MQTT_DumpLength(uint32 len, uint8 *buf, uint8 buf_size)
{
    int32 i = 0;

    if ((buf == NULL) || (buf_size == 0U) || (len > 268435455UL))
    {
        return -1;
    }

    do
    {
        uint8 encoded = (uint8)(len % 128U);
        len /= 128U;
        if (len > 0U)
        {
            encoded |= 0x80U;
        }
        buf[i] = encoded;
        i++;
    } while ((len > 0U) && ((uint8)i < buf_size) && (i < 4));

    if (len > 0U)
    {
        return -1;
    }

    return i;
}

int32 MQTT_ReadLength(const uint8 *stream, uint16 size, uint32 *len)
{
    uint32 multiplier = 1U;
    uint16 i = 0U;

    if ((stream == NULL) || (len == NULL) || (size == 0U))
    {
        return -1;
    }

    *len = 0U;
    for (i = 0U; (i < size) && (i < 4U); i++)
    {
        *len += (uint32)(stream[i] & 0x7FU) * multiplier;

        if ((stream[i] & 0x80U) == 0U)
        {
            return (int32)(i + 1U);
        }

        multiplier *= 128U;
    }

    return (i >= 4U) ? -2 : -1;
}

uint8 MQTT_UnPacketRecv(const uint8 *dataPtr, uint16 dataLen)
{
    uint8 type = MQTT_PKT_NONE;
    uint32 remain_len = 0U;
    uint8 header_len = 0U;

    if (MQTT_CheckPacketLength(dataPtr, dataLen, &remain_len, &header_len) == 0U)
    {
        return MQTT_PKT_NONE;
    }

    (void)remain_len;
    (void)header_len;

    type = (uint8)(dataPtr[0] >> 4);
    if ((type < MQTT_PKT_CONNECT) || (type > MQTT_PKT_DISCONNECT))
    {
        return MQTT_PKT_NONE;
    }

    return type;
}

uint8 MQTT_PacketConnect(const int8 *user,
                         const int8 *password,
                         const int8 *devid,
                         uint16 keepalive_sec,
                         uint1 clean_session,
                         uint8 will_qos,
                         const int8 *will_topic,
                         const int8 *will_msg,
                         int32 will_retain,
                         MQTT_PACKET_STRUCTURE *mqttPacket)
{
    uint8 flags = 0U;
    uint8 len_buf[4] = {0};
    int32 len_bytes = 0;
    uint32 remain_len = 10U; /* 协议名、版本、连接标志、keepalive */
    uint32 user_len = 0U;
    uint32 password_len = 0U;
    uint32 devid_len = 0U;
    uint32 will_topic_len = 0U;
    uint32 will_msg_len = 0U;

    if ((user == NULL) || (password == NULL) || (devid == NULL) || (mqttPacket == NULL))
    {
        return 1U;
    }

    user_len = (uint32)strlen((const char *)user);
    password_len = (uint32)strlen((const char *)password);
    devid_len = (uint32)strlen((const char *)devid);
    if ((user_len > 0xFFFFU) || (password_len > 0xFFFFU) || (devid_len == 0U) || (devid_len > 0xFFFFU))
    {
        return 2U;
    }

    if (clean_session != 0U)
    {
        flags |= MQTT_CONNECT_FLAG_CLEAN_SESSION;
    }

    if (will_topic != NULL)
    {
        will_topic_len = (uint32)strlen((const char *)will_topic);
        will_msg_len = (will_msg != NULL) ? (uint32)strlen((const char *)will_msg) : 0U;
        if ((will_topic_len == 0U) || (will_topic_len > 0xFFFFU) || (will_msg_len > 0xFFFFU))
        {
            return 3U;
        }

        flags |= MQTT_CONNECT_FLAG_WILL;
        if (will_qos == MQTT_QOS_LEVEL1)
        {
            flags |= MQTT_CONNECT_FLAG_WILL_QOS1;
        }
        else if (will_qos == MQTT_QOS_LEVEL2)
        {
            flags |= MQTT_CONNECT_FLAG_WILL_QOS2;
        }
        else if (will_qos != MQTT_QOS_LEVEL0)
        {
            return 4U;
        }

        if (will_retain != 0)
        {
            flags |= MQTT_CONNECT_FLAG_WILL_RETAIN;
        }
    }

    flags |= MQTT_CONNECT_FLAG_USERNAME | MQTT_CONNECT_FLAG_PASSWORD;
    remain_len += 2U + devid_len;
    remain_len += 2U + user_len;
    remain_len += 2U + password_len;
    if (will_topic != NULL)
    {
        remain_len += 2U + will_topic_len + 2U + will_msg_len;
    }

    len_bytes = MQTT_DumpLength(remain_len, len_buf, sizeof(len_buf));
    if (len_bytes < 0)
    {
        return 5U;
    }

    if (MQTT_ResetPacket(mqttPacket) != 0U)
    {
        return 6U;
    }

    if ((MQTT_WriteU8(mqttPacket, (uint8)(MQTT_PKT_CONNECT << 4)) != 0U) ||
        (MQTT_WriteBytes(mqttPacket, len_buf, (uint32)len_bytes) != 0U) ||
        (MQTT_WriteU16(mqttPacket, 4U) != 0U) ||
        (MQTT_WriteBytes(mqttPacket, (const uint8 *)"MQTT", 4U) != 0U) ||
        (MQTT_WriteU8(mqttPacket, 4U) != 0U) ||
        (MQTT_WriteU8(mqttPacket, flags) != 0U) ||
        (MQTT_WriteU16(mqttPacket, keepalive_sec) != 0U) ||
        (MQTT_WriteString(mqttPacket, devid) != 0U))
    {
        return 7U;
    }

    if (will_topic != NULL)
    {
        const int8 *safe_will_msg = (will_msg != NULL) ? will_msg : (const int8 *)"";
        if ((MQTT_WriteString(mqttPacket, will_topic) != 0U) ||
            (MQTT_WriteString(mqttPacket, safe_will_msg) != 0U))
        {
            return 8U;
        }
    }

    if ((MQTT_WriteString(mqttPacket, user) != 0U) ||
        (MQTT_WriteString(mqttPacket, password) != 0U))
    {
        return 9U;
    }

    return 0U;
}

uint1 MQTT_PacketDisConnect(MQTT_PACKET_STRUCTURE *mqttPacket)
{
    if (MQTT_ResetPacket(mqttPacket) != 0U)
    {
        return 1U;
    }

    if ((MQTT_WriteU8(mqttPacket, (uint8)(MQTT_PKT_DISCONNECT << 4)) != 0U) ||
        (MQTT_WriteU8(mqttPacket, 0U) != 0U))
    {
        return 1U;
    }

    return 0U;
}

uint8 MQTT_UnPacketConnectAck(const uint8 *rev_data, uint16 rev_len, uint8 *return_code)
{
    uint32 remain_len = 0U;
    uint8 header_len = 0U;

    if ((return_code == NULL) ||
        (MQTT_CheckPacketLength(rev_data, rev_len, &remain_len, &header_len) == 0U) ||
        ((rev_data[0] >> 4) != MQTT_PKT_CONNACK) ||
        (remain_len != 2U))
    {
        return 1U;
    }

    if ((rev_data[header_len] & 0xFEU) != 0U)
    {
        return 2U;
    }

    *return_code = rev_data[header_len + 1U];
    return 0U;
}

uint8 MQTT_PacketSubscribe(uint16 pkt_id,
                           MqttQosLevel_t qos,
                           const int8 * const topics[],
                           uint8 topics_cnt,
                           MQTT_PACKET_STRUCTURE *mqttPacket)
{
    uint8 len_buf[4] = {0};
    int32 len_bytes = 0;
    uint8 i = 0U;
    uint32 topic_len = 0U;
    uint32 remain_len = 2U; /* packet id */

    if ((pkt_id == 0U) || (topics == NULL) || (topics_cnt == 0U) || (mqttPacket == NULL) ||
        (qos > MQTT_QOS_LEVEL2))
    {
        return 1U;
    }

    for (i = 0U; i < topics_cnt; i++)
    {
        if (topics[i] == NULL)
        {
            return 2U;
        }
        topic_len = (uint32)strlen((const char *)topics[i]);
        if ((topic_len == 0U) || (topic_len > 0xFFFFU))
        {
            return 3U;
        }
        remain_len += 2U + topic_len + 1U;
    }

    len_bytes = MQTT_DumpLength(remain_len, len_buf, sizeof(len_buf));
    if (len_bytes < 0)
    {
        return 4U;
    }

    if (MQTT_ResetPacket(mqttPacket) != 0U)
    {
        return 5U;
    }

    if ((MQTT_WriteU8(mqttPacket, (uint8)((MQTT_PKT_SUBSCRIBE << 4) | 0x02U)) != 0U) ||
        (MQTT_WriteBytes(mqttPacket, len_buf, (uint32)len_bytes) != 0U) ||
        (MQTT_WriteU16(mqttPacket, pkt_id) != 0U))
    {
        return 6U;
    }

    for (i = 0U; i < topics_cnt; i++)
    {
        topic_len = (uint32)strlen((const char *)topics[i]);
        if ((MQTT_WriteU16(mqttPacket, (uint16)topic_len) != 0U) ||
            (MQTT_WriteBytes(mqttPacket, (const uint8 *)topics[i], topic_len) != 0U) ||
            (MQTT_WriteU8(mqttPacket, (uint8)qos) != 0U))
        {
            return 7U;
        }
    }

    return 0U;
}

uint8 MQTT_UnPacketSubscribe(const uint8 *rev_data,
                             uint16 rev_len,
                             uint16 expect_pkt_id,
                             uint8 *return_code)
{
    uint32 remain_len = 0U;
    uint8 header_len = 0U;
    uint16 packet_id = 0U;
    uint32 cursor = 0U;

    if ((return_code == NULL) ||
        (MQTT_CheckPacketLength(rev_data, rev_len, &remain_len, &header_len) == 0U) ||
        ((rev_data[0] >> 4) != MQTT_PKT_SUBACK) ||
        (remain_len < 3U))
    {
        return 1U;
    }

    packet_id = (uint16)(((uint16)rev_data[header_len] << 8) | rev_data[header_len + 1U]);
    if (packet_id != expect_pkt_id)
    {
        return 2U;
    }

    *return_code = rev_data[header_len + 2U];
    cursor = (uint32)header_len + 2U;
    while (cursor < ((uint32)header_len + remain_len))
    {
        if ((rev_data[cursor] == 0x80U) || (rev_data[cursor] > MQTT_QOS_LEVEL2))
        {
            return 3U;
        }
        cursor++;
    }

    return 0U;
}

uint8 MQTT_PacketPublish(uint16 pkt_id,
                         const int8 *topic,
                         const uint8 *payload,
                         uint32 payload_len,
                         MqttQosLevel_t qos,
                         int32 retain,
                         int32 dup,
                         MQTT_PACKET_STRUCTURE *mqttPacket)
{
    uint8 len_buf[4] = {0};
    int32 len_bytes = 0;
    uint8 flags = 0U;
    uint32 topic_len = 0U;
    uint32 remain_len = 0U;

    if ((mqttPacket == NULL) || (qos > MQTT_QOS_LEVEL2) ||
        ((payload == NULL) && (payload_len > 0U)) ||
        ((qos != MQTT_QOS_LEVEL0) && (pkt_id == 0U)) ||
        (MQTT_TopicIsPublishable(topic, &topic_len) == 0U))
    {
        return 1U;
    }

    remain_len = 2U + topic_len + payload_len;
    if (qos != MQTT_QOS_LEVEL0)
    {
        remain_len += 2U;
    }

    len_bytes = MQTT_DumpLength(remain_len, len_buf, sizeof(len_buf));
    if (len_bytes < 0)
    {
        return 2U;
    }

    flags = (uint8)(MQTT_PKT_PUBLISH << 4);
    if (dup != 0)
    {
        flags |= 0x08U;
    }
    if (qos == MQTT_QOS_LEVEL1)
    {
        flags |= 0x02U;
    }
    else if (qos == MQTT_QOS_LEVEL2)
    {
        flags |= 0x04U;
    }
    if (retain != 0)
    {
        flags |= 0x01U;
    }

    if (MQTT_ResetPacket(mqttPacket) != 0U)
    {
        return 3U;
    }

    if ((MQTT_WriteU8(mqttPacket, flags) != 0U) ||
        (MQTT_WriteBytes(mqttPacket, len_buf, (uint32)len_bytes) != 0U) ||
        (MQTT_WriteU16(mqttPacket, (uint16)topic_len) != 0U) ||
        (MQTT_WriteBytes(mqttPacket, (const uint8 *)topic, topic_len) != 0U))
    {
        return 4U;
    }

    if ((qos != MQTT_QOS_LEVEL0) && (MQTT_WriteU16(mqttPacket, pkt_id) != 0U))
    {
        return 5U;
    }

    if (MQTT_WriteBytes(mqttPacket, payload, payload_len) != 0U)
    {
        return 6U;
    }

    return 0U;
}

uint8 MQTT_ParsePublish(const uint8 *rev_data,
                        uint16 rev_len,
                        MQTT_PublishInfo_t *publish)
{
    uint32 remain_len = 0U;
    uint8 header_len = 0U;
    const uint8 *msg = NULL;
    uint32 cursor = 0U;
    uint16 topic_len = 0U;
    uint8 flags = 0U;

    if ((publish == NULL) ||
        (MQTT_CheckPacketLength(rev_data, rev_len, &remain_len, &header_len) == 0U) ||
        ((rev_data[0] >> 4) != MQTT_PKT_PUBLISH) ||
        (remain_len < 2U))
    {
        return 1U;
    }

    memset(publish, 0, sizeof(*publish));

    flags = (uint8)(rev_data[0] & 0x0FU);
    publish->dup = (flags & 0x08U) ? 1U : 0U;
    publish->qos = (uint8)((flags & 0x06U) >> 1);
    publish->retain = (flags & 0x01U) ? 1U : 0U;

    if ((publish->qos > MQTT_QOS_LEVEL2) || ((publish->qos == MQTT_QOS_LEVEL0) && (publish->dup != 0U)))
    {
        return 2U;
    }

    msg = &rev_data[header_len];
    topic_len = (uint16)(((uint16)msg[0] << 8) | msg[1]);
    cursor = 2U;

    if ((topic_len == 0U) || ((cursor + topic_len) > remain_len))
    {
        return 3U;
    }

    publish->topic = &msg[cursor];
    publish->topic_len = topic_len;
    cursor += topic_len;

    if (publish->qos != MQTT_QOS_LEVEL0)
    {
        if ((cursor + 2U) > remain_len)
        {
            return 4U;
        }
        publish->packet_id = (uint16)(((uint16)msg[cursor] << 8) | msg[cursor + 1U]);
        if (publish->packet_id == 0U)
        {
            return 5U;
        }
        cursor += 2U;
    }

    publish->payload = &msg[cursor];
    publish->payload_len = (uint16)(remain_len - cursor);
    return 0U;
}

uint1 MQTT_PacketPublishAck(uint16 pkt_id, MQTT_PACKET_STRUCTURE *mqttPacket)
{
    if ((pkt_id == 0U) || (MQTT_ResetPacket(mqttPacket) != 0U))
    {
        return 1U;
    }

    if ((MQTT_WriteU8(mqttPacket, (uint8)(MQTT_PKT_PUBACK << 4)) != 0U) ||
        (MQTT_WriteU8(mqttPacket, 2U) != 0U) ||
        (MQTT_WriteU16(mqttPacket, pkt_id) != 0U))
    {
        return 1U;
    }

    return 0U;
}

uint1 MQTT_PacketPing(MQTT_PACKET_STRUCTURE *mqttPacket)
{
    if (MQTT_ResetPacket(mqttPacket) != 0U)
    {
        return 1U;
    }

    if ((MQTT_WriteU8(mqttPacket, (uint8)(MQTT_PKT_PINGREQ << 4)) != 0U) ||
        (MQTT_WriteU8(mqttPacket, 0U) != 0U))
    {
        return 1U;
    }

    return 0U;
}
