/*
 * 文件作用:
 *   OneNet MQTT 网络适配层的 ESP-01S 实现。
 *
 * 模块职责:
 *   - 屏蔽 OneNet 中间件对具体模组驱动的直接依赖。
 *   - 将 ESP_01S.c 的初始化、轮询、异步发送和接收回调转换为通用接口。
 *
 * 移植提示:
 *   如果后续更换为其他通信模组，请只修改本文件:
 *     1. OneNetPort_Init(): 初始化模组并注册接收回调。
 *     2. OneNetPort_Process(): 轮询模组状态机。
 *     3. OneNetPort_IsConnected(): 返回 TCP/MQTT 底层连接是否可发送。
 *     4. OneNetPort_SendAsync(): 非阻塞发送一段 MQTT 二进制报文。
 */

#include "onenet_port.h"

#include "Hardware/ESP_01S/ESP_01S.h"

static OneNetPort_RxCallback_t s_onenet_port_rx_callback = 0;

static void OneNetPort_EspRxCallback(ESP_DataPacket_t *packet)
{
    if ((packet == 0) || (packet->len == 0U))
    {
        return;
    }

    if (s_onenet_port_rx_callback != 0)
    {
        s_onenet_port_rx_callback(packet->data, packet->len);
    }
}

uint8_t OneNetPort_Init(void)
{
    ESP_RegisterCallback(OneNetPort_EspRxCallback);
    return (ESP_Init() == ESP_OK) ? 1U : 0U;
}

void OneNetPort_Process(void)
{
    ESP_Process();
}

uint8_t OneNetPort_IsConnected(void)
{
    return ESP_IsConnected();
}

OneNetPortResult_t OneNetPort_SendAsync(const uint8_t *data, uint16_t len)
{
    ESP_Status_t status = ESP_ERR_SEND_FAIL;

    status = ESP_SendDataAsync(0U, data, len);
    if (status == ESP_OK)
    {
        return ONENET_PORT_OK;
    }

    if (status == ESP_ERR_BUSY)
    {
        return ONENET_PORT_BUSY;
    }

    return ONENET_PORT_FAIL;
}

void OneNetPort_RegisterRxCallback(OneNetPort_RxCallback_t callback)
{
    s_onenet_port_rx_callback = callback;
}

void OneNetPort_RequestReconnect(void)
{
    ESP_RequestReconnect();
}
