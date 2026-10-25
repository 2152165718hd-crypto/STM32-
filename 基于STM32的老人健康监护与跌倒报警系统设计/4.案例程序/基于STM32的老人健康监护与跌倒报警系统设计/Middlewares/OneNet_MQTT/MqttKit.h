#ifndef __MQTT_KIT_H
#define __MQTT_KIT_H

/*
 * 文件作用:
 *   轻量级 MQTT 3.1.1 报文编解码工具。该文件只处理 MQTT 协议层报文，
 *   不关心 OneNet 产品参数、网络模组、WiFi 或用户业务数据。
 *
 * 裸机移植约束:
 *   1. 不使用动态内存，所有报文由调用者提供静态缓冲区。
 *   2. 所有解析接口必须传入接收长度，避免按字符串方式越界读取。
 *   3. topic/payload 指针均指向原始接收缓冲区，仅在当前回调/处理函数内有效。
 *
 * 用户通常不需要直接调用本文件接口。应用层建议使用 onenet.h 中的
 * OneNet_Init / OneNet_Process / OneNet_PublishProperty / OneNet_PublishRaw。
 */

#include "Common.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MOSQ_MSB(A) ((uint8)(((A) & 0xFF00U) >> 8))
#define MOSQ_LSB(A) ((uint8)((A) & 0x00FFU))

typedef struct
{
    uint8  *_data;   /* 调用者提供的报文缓冲区 */
    uint32  _len;    /* 当前已写入长度 */
    uint32  _size;   /* 缓冲区总长度 */
} MQTT_PACKET_STRUCTURE;

typedef enum
{
    MQTT_PKT_NONE = 0,
    MQTT_PKT_CONNECT = 1,
    MQTT_PKT_CONNACK,
    MQTT_PKT_PUBLISH,
    MQTT_PKT_PUBACK,
    MQTT_PKT_PUBREC,
    MQTT_PKT_PUBREL,
    MQTT_PKT_PUBCOMP,
    MQTT_PKT_SUBSCRIBE,
    MQTT_PKT_SUBACK,
    MQTT_PKT_UNSUBSCRIBE,
    MQTT_PKT_UNSUBACK,
    MQTT_PKT_PINGREQ,
    MQTT_PKT_PINGRESP,
    MQTT_PKT_DISCONNECT
} MqttPacketType_t;

typedef enum
{
    MQTT_QOS_LEVEL0 = 0,
    MQTT_QOS_LEVEL1 = 1,
    MQTT_QOS_LEVEL2 = 2
} MqttQosLevel_t;

typedef struct
{
    const uint8 *topic;       /* topic 指向接收缓冲区，不保证以 '\0' 结尾 */
    uint16       topic_len;
    const uint8 *payload;     /* payload 指向接收缓冲区，允许为二进制数据 */
    uint16       payload_len;
    uint8        qos;
    uint8        retain;
    uint8        dup;
    uint16       packet_id;   /* QoS0 时为 0 */
} MQTT_PublishInfo_t;

/*
 * 初始化一个 MQTT_PACKET_STRUCTURE。
 *
 * 参数:
 *   mqttPacket: 报文结构体。
 *   buffer:     调用者提供的静态缓冲区。
 *   size:       buffer 长度。
 *
 * 返回:
 *   0 表示成功，其他表示参数错误。
 */
uint8 MQTT_InitPacket(MQTT_PACKET_STRUCTURE *mqttPacket, uint8 *buffer, uint16 size);

/*
 * 清空报文结构体状态。该函数不释放内存，因为缓冲区由调用者持有。
 */
void MQTT_DeleteBuffer(MQTT_PACKET_STRUCTURE *mqttPacket);

/*
 * MQTT remaining length 编码/解码工具。
 */
int32 MQTT_DumpLength(uint32 len, uint8 *buf, uint8 buf_size);
int32 MQTT_ReadLength(const uint8 *stream, uint16 size, uint32 *len);

/*
 * 根据固定头判断 MQTT 报文类型，并校验 remaining length 是否在接收长度内。
 */
uint8 MQTT_UnPacketRecv(const uint8 *dataPtr, uint16 dataLen);

uint8 MQTT_PacketConnect(const int8 *user,
                         const int8 *password,
                         const int8 *devid,
                         uint16 keepalive_sec,
                         uint1 clean_session,
                         uint8 will_qos,
                         const int8 *will_topic,
                         const int8 *will_msg,
                         int32 will_retain,
                         MQTT_PACKET_STRUCTURE *mqttPacket);

uint1 MQTT_PacketDisConnect(MQTT_PACKET_STRUCTURE *mqttPacket);

uint8 MQTT_UnPacketConnectAck(const uint8 *rev_data, uint16 rev_len, uint8 *return_code);

uint8 MQTT_PacketSubscribe(uint16 pkt_id,
                           MqttQosLevel_t qos,
                           const int8 * const topics[],
                           uint8 topics_cnt,
                           MQTT_PACKET_STRUCTURE *mqttPacket);

uint8 MQTT_UnPacketSubscribe(const uint8 *rev_data,
                             uint16 rev_len,
                             uint16 expect_pkt_id,
                             uint8 *return_code);

uint8 MQTT_PacketPublish(uint16 pkt_id,
                         const int8 *topic,
                         const uint8 *payload,
                         uint32 payload_len,
                         MqttQosLevel_t qos,
                         int32 retain,
                         int32 dup,
                         MQTT_PACKET_STRUCTURE *mqttPacket);

uint8 MQTT_ParsePublish(const uint8 *rev_data,
                        uint16 rev_len,
                        MQTT_PublishInfo_t *publish);

uint1 MQTT_PacketPublishAck(uint16 pkt_id, MQTT_PACKET_STRUCTURE *mqttPacket);

uint1 MQTT_PacketPing(MQTT_PACKET_STRUCTURE *mqttPacket);

#ifdef __cplusplus
}
#endif

#endif /* __MQTT_KIT_H */
