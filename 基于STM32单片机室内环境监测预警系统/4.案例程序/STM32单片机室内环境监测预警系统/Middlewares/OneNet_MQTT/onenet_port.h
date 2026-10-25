#ifndef __ONENET_PORT_H
#define __ONENET_PORT_H

/*
 * 文件作用:
 *   OneNet MQTT 中间件的网络/模组适配层接口。
 *
 * 移植说明:
 *   当前实现文件 onenet_port.c 适配 ESP-01S AT 固件驱动。后续如果改用
 *   4G 模组、以太网芯片或其他 WiFi 模块，只需要保持本头文件接口不变，
 *   由应用层调用新驱动的初始化函数，替换 onenet_port.c 内部的就绪检查、
 *   回调注册、轮询、发送和连接状态读取逻辑即可。
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum
{
    ONENET_PORT_OK = 0,
    ONENET_PORT_BUSY,
    ONENET_PORT_FAIL
} OneNetPortResult_t;

typedef void (*OneNetPort_RxCallback_t)(const uint8_t *data, uint16_t len);

/* Application initializes the transport driver before calling OneNet_Init. */
uint8_t OneNetPort_Init(void);
void OneNetPort_Process(void);
uint8_t OneNetPort_IsConnected(void);
OneNetPortResult_t OneNetPort_SendAsync(const uint8_t *data, uint16_t len);
void OneNetPort_RegisterRxCallback(OneNetPort_RxCallback_t callback);

#ifdef __cplusplus
}
#endif

#endif /* __ONENET_PORT_H */
