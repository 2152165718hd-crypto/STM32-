#ifndef __ONENET_CONFIG_H
#define __ONENET_CONFIG_H

/*
 * 文件作用:
 *   OneNet MQTT 模板参数集中配置文件。
 *
 * 使用步骤:
 *   1. 在 OneNet 平台创建设备。
 *   2. 将平台生成/计算得到的产品 ID、设备名和 Token 填入下方宏。
 *   3. WiFi SSID、WiFi 密码、服务器地址和端口请在
 *      Drivers/Hardware/ESP_01S/ESP_01S.h 中填写。
 *
 * 注意:
 *   - 这里的字符串默认使用 ASCII 占位值，避免 Keil 的
 *     --no-multibyte-chars 选项影响字符串常量。
 *   - 不要在中间件里写死你的业务属性名。用户新增 led、motor、sensor
 *     等属性时，应在应用层组织 JSON 后调用 OneNet_PublishProperty()。
 */

/* ==================== 用户必须填写的 OneNet 设备参数 ==================== */

/* 产品 ID: OneNet 产品详情页中的 ProductID。 */
#ifndef ONENET_CONFIG_REQUIRE_REAL_CREDENTIALS
#define ONENET_CONFIG_REQUIRE_REAL_CREDENTIALS 0U
#endif

/* Set to 0 after replacing the default YOUR_* credential placeholders. */
#ifndef ONENET_CONFIG_HAS_PLACEHOLDER_CREDENTIALS
#define ONENET_CONFIG_HAS_PLACEHOLDER_CREDENTIALS 0U
#endif

#ifndef ONENET_PRODUCT_ID
#define ONENET_PRODUCT_ID "n3v6c9v918"
#endif

/* 设备名: OneNet 产品下创建的 DeviceName。 */
#ifndef ONENET_DEVICE_NAME
#define ONENET_DEVICE_NAME "don1ng"
#endif

/*
 * Token: OneNet MQTT 鉴权字符串。
 * 示例格式通常类似:
 *   version=2018-10-31&res=products%2Fxxx%2Fdevices%2Fyyy&et=...&method=md5&sign=...
 * 请使用你自己的产品 ID、设备名和密钥生成，不要保留示例值。
 */
#ifndef ONENET_TOKEN
#define ONENET_TOKEN "version=2018-10-31&res=products%2Fn3v6c9v918%2Fdevices%2Fdon1ng&et=1861891200&method=md5&sign=Yhd4OZZ%2FU3JelgBU%2FHR5xA%3D%3D"
#endif

#if (ONENET_CONFIG_REQUIRE_REAL_CREDENTIALS != 0U) && (ONENET_CONFIG_HAS_PLACEHOLDER_CREDENTIALS != 0U)
#error "Replace ONENET_PRODUCT_ID/ONENET_DEVICE_NAME/ONENET_TOKEN and set ONENET_CONFIG_HAS_PLACEHOLDER_CREDENTIALS to 0."
#endif

/* ==================== MQTT 主题模板 ==================== */

/*
 * 默认属性上报 topic。
 * 用户通常不需要修改，产品 ID 和设备名会由上方宏自动拼接。
 */
#define ONENET_PROPERTY_POST_TOPIC "$sys/" ONENET_PRODUCT_ID "/" ONENET_DEVICE_NAME "/thing/property/post"

/*
 * 默认属性设置下发 topic。
 * 下发内容不会在中间件内解析，会通过 OneNet_RegisterMessageCallback()
 * 注册的回调交给用户应用层处理。
 */
#define ONENET_PROPERTY_SET_TOPIC "$sys/" ONENET_PRODUCT_ID "/" ONENET_DEVICE_NAME "/thing/property/set"

/* 属性上报结果回复 topic。平台返回 {"id":"...","code":200,"msg":"..."}。 */
#define ONENET_PROPERTY_POST_REPLY_TOPIC "$sys/" ONENET_PRODUCT_ID "/" ONENET_DEVICE_NAME "/thing/property/post/reply"

/* 属性设置处理结果回复 topic。设备处理属性设置后按需发布到该 topic。 */
#define ONENET_PROPERTY_SET_REPLY_TOPIC "$sys/" ONENET_PRODUCT_ID "/" ONENET_DEVICE_NAME "/thing/property/set_reply"

/* 事件上报 topic 和事件上报结果回复 topic。 */
#define ONENET_EVENT_POST_TOPIC "$sys/" ONENET_PRODUCT_ID "/" ONENET_DEVICE_NAME "/thing/event/post"
#define ONENET_EVENT_POST_REPLY_TOPIC "$sys/" ONENET_PRODUCT_ID "/" ONENET_DEVICE_NAME "/thing/event/post/reply"

/* 服务调用 topic。订阅使用 MQTT 单级通配符，响应 topic 由服务标识符动态拼接。 */
#define ONENET_SERVICE_INVOKE_SUBSCRIBE_TOPIC "$sys/" ONENET_PRODUCT_ID "/" ONENET_DEVICE_NAME "/thing/service/+/invoke"
#define ONENET_SERVICE_TOPIC_PREFIX "$sys/" ONENET_PRODUCT_ID "/" ONENET_DEVICE_NAME "/thing/service/"
#define ONENET_SERVICE_INVOKE_SUFFIX "/invoke"
#define ONENET_SERVICE_INVOKE_REPLY_SUFFIX "/invoke_reply"

/*
 * 用户自定义 topic 示例:
 *   #define ONENET_USER_CMD_TOPIC "$sys/" ONENET_PRODUCT_ID "/" ONENET_DEVICE_NAME "/user/cmd"
 * 然后可在应用层调用:
 *   OneNet_PublishRaw(ONENET_USER_CMD_TOPIC, data, len, 0);
 */

/* ==================== 裸机运行参数 ==================== */

/* MQTT keepalive 时间，单位秒。OneNet 长时间无数据交互时依赖心跳保活。 */
#define ONENET_MQTT_KEEPALIVE_SECONDS 60U

/* MQTT 连接/订阅失败后的重试间隔，单位毫秒。 */
#define ONENET_CONNECT_RETRY_MS 5000U
#define ONENET_SUBSCRIBE_RETRY_MS 5000U

/* CONNECT/SUBSCRIBE 报文发出后等待 ACK 的超时时间，单位毫秒。 */
#define ONENET_CONNECT_ACK_TIMEOUT_MS 10000U
#define ONENET_SUBSCRIBE_ACK_TIMEOUT_MS 10000U

/* 心跳发送间隔和等待 PINGRESP 的超时时间，单位毫秒。 */
#define ONENET_PING_INTERVAL_MS 30000U
#define ONENET_PING_TIMEOUT_MS 15000U

#ifndef ONENET_ENABLE_QOS1_PUBLISH
#define ONENET_ENABLE_QOS1_PUBLISH 0U
#endif

/*
 * 用户可选的周期上报间隔示例，当前中间件不自动生成业务 payload。
 * 应用层可以用该宏控制自己的上报节拍。
 */
#define ONENET_REPORT_INTERVAL_MS 2000U

/*
 * MQTT 发送缓冲区大小。
 * 需要大于 CONNECT/SUBSCRIBE/PUBLISH 报文的最大长度。
 * 如果用户上报 JSON 很长，请同步增大该值和 ESP_TX_BUF_SIZE。
 */
#define ONENET_TX_BUF_SIZE 1024U

/*
 * 接收队列深度和单帧最大长度。
 * 单帧长度需要不小于模组驱动一次 +IPD 数据的最大 MQTT 报文长度。
 */
#define ONENET_RX_QUEUE_DEPTH 3U
#define ONENET_RX_FRAME_SIZE 512U

#ifndef ONENET_RX_FRAMES_PER_PROCESS
#define ONENET_RX_FRAMES_PER_PROCESS ONENET_RX_QUEUE_DEPTH
#endif

#if (ONENET_RX_FRAMES_PER_PROCESS == 0U)
#error "ONENET_RX_FRAMES_PER_PROCESS must be greater than 0."
#endif

/* 物模型通用容量限制。裸机项目可按物模型规模调整这些值。 */
#ifndef ONENET_MAX_SERVICE_HANDLERS
#define ONENET_MAX_SERVICE_HANDLERS 4U
#endif

#ifndef ONENET_MAX_IDENTIFIER_LEN
#define ONENET_MAX_IDENTIFIER_LEN 32U
#endif

#ifndef ONENET_MAX_MESSAGE_ID_LEN
#define ONENET_MAX_MESSAGE_ID_LEN 13U
#endif

#ifndef ONENET_MAX_REPLY_MSG_LEN
#define ONENET_MAX_REPLY_MSG_LEN 64U
#endif

#ifndef ONENET_TOPIC_BUF_SIZE
#define ONENET_TOPIC_BUF_SIZE 192U
#endif

#ifndef ONENET_JSON_PAYLOAD_BUF_SIZE
#define ONENET_JSON_PAYLOAD_BUF_SIZE 512U
#endif

/* 默认订阅 topic。模板只订阅属性设置 topic，用户可按项目修改。 */
#define ONENET_DEFAULT_SUBSCRIBE_TOPIC ONENET_PROPERTY_SET_TOPIC

/* 当前模板默认订阅的物模型 topic 数量。 */
#define ONENET_DEFAULT_SUBSCRIBE_TOPIC_COUNT 4U

#endif /* __ONENET_CONFIG_H */
