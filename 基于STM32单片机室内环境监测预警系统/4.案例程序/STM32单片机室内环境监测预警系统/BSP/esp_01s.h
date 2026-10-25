#ifndef __ESP_01S_H
#define __ESP_01S_H
#include "Core/network_credentials.h"

#include "stm32f1xx_hal.h"

/* Pin, polarity and peripheral configuration for this driver. */
#define ESP_UART_BAUD 115200U
#define ESP_UART USART1
#define ESP_UART_IRQn USART1_IRQn
#define ESP_UART_IRQHandler USART1_IRQHandler
#define ESP_UART_CLK_ENABLE() __HAL_RCC_USART1_CLK_ENABLE()
#define ESP_UART_GPIO_CLK_ENABLE() __HAL_RCC_GPIOA_CLK_ENABLE()
#define ESP_UART_TX_PIN GPIO_PIN_9
#define ESP_UART_TX_GPIO_PORT GPIOA
#define ESP_UART_RX_PIN GPIO_PIN_10
#define ESP_UART_RX_GPIO_PORT GPIOA
#include <stdbool.h>
#include <stdint.h>

/*
 * ==================== 用户必须填写的网络参数 ====================
 *
 * ESP_WIFI_SSID:
 *   路由器 WiFi 名称。
 *
 * ESP_WIFI_PASS:
 *   路由器 WiFi 密码。若路由器无密码，需要结合 ESP-01S 固件能力调整
 *   ESP_01S.c 中的 AT+CWJAP 发送格式。
 *
 * ESP_TCP_HOST / ESP_TCP_PORT:
 *   OneNet MQTT 接入地址和端口，请以 OneNet 平台当前文档为准。
 *   当前 ESP_01S 驱动使用 AT+CIPSTART 建立普通 TCP 连接，适合明文 MQTT。
 *   如果项目需要 TLS/MQTTS，请确认 ESP-01S 固件支持 SSL 连接，并在
 *   ESP_01S.c 中把 TCP 连接流程改为对应的 SSL/证书流程。
 *
 * 注意:
 *   下方默认值均为 ASCII 占位字符串，烧录前必须改成你的实际参数。
 */
#ifndef ESP_CONFIG_REQUIRE_REAL_CREDENTIALS
#define ESP_CONFIG_REQUIRE_REAL_CREDENTIALS 0U
#endif

/* Set to 0 after replacing the default YOUR_* network placeholders. */
#ifndef ESP_CONFIG_HAS_PLACEHOLDER_CREDENTIALS
#define ESP_CONFIG_HAS_PLACEHOLDER_CREDENTIALS 1U
#endif

#ifndef ESP_WIFI_SSID
#define ESP_WIFI_SSID "YOUR_WIFI_SSID"
#endif

#ifndef ESP_WIFI_PASS
#define ESP_WIFI_PASS "YOUR_WIFI_PASSWORD"
#endif

/* OneNet MQTT 接入域名，请按平台文档填写，例如明文 MQTT 接入域名。 */
#ifndef ESP_TCP_HOST
#define ESP_TCP_HOST "YOUR_ONENET_MQTT_HOST"
#endif

#if (ESP_CONFIG_REQUIRE_REAL_CREDENTIALS != 0U) && (ESP_CONFIG_HAS_PLACEHOLDER_CREDENTIALS != 0U)
#error "Replace ESP_WIFI_SSID/ESP_WIFI_PASS/ESP_TCP_HOST and set ESP_CONFIG_HAS_PLACEHOLDER_CREDENTIALS to 0."
#endif

/* OneNet MQTT 接入端口，请按平台文档填写。1883 通常为明文 MQTT 端口。 */
#ifndef ESP_TCP_PORT
#define ESP_TCP_PORT 1883U
#endif


#define ESP_RX_BUF_SIZE 2048
#define ESP_AT_RESP_BUF_SIZE 512
#define ESP_TX_BUF_SIZE 1024
#define ESP_DATA_BUF_SIZE 512
#define ESP_AT_TIMEOUT 3000U
#define ESP_WIFI_JOIN_TIMEOUT 20000U
#define ESP_TCP_TIMEOUT 10000U
#define ESP_RECONNECT_INTERVAL_MS 5000U
#define ESP_SEND_PROMPT_TIMEOUT 500U
#define ESP_SEND_RESULT_TIMEOUT 1000U

typedef struct
{
    uint8_t data[ESP_DATA_BUF_SIZE];
    uint16_t len;
    uint8_t link_id;
} ESP_DataPacket_t;

typedef void (*ESP_RxCallback_t)(ESP_DataPacket_t *packet);

typedef enum
{
    ESP_OK = 0,
    ESP_ERR_TIMEOUT,
    ESP_ERR_AT_FAIL,
    ESP_ERR_SEND_FAIL,
    ESP_ERR_BUSY
} ESP_Status_t;

ESP_Status_t ESP_Init(void);
uint8_t ESP_IsInitialized(void);
void ESP_IRQHandler(void);
void ESP_RegisterCallback(ESP_RxCallback_t cb);
ESP_Status_t ESP_SendData(uint8_t link_id, const uint8_t *data, uint16_t len);
ESP_Status_t ESP_SendDataAsync(uint8_t link_id, const uint8_t *data, uint16_t len);
ESP_Status_t ESP_SendString(uint8_t link_id, const char *str);
void ESP_Process(void);
ESP_Status_t ESP_SendAT(const char *cmd, const char *ack, uint32_t timeout);
uint8_t ESP_IsWifiConnected(void);
uint8_t ESP_IsConnected(void);
uint32_t ESP_DiagnosticState(void);

#endif
