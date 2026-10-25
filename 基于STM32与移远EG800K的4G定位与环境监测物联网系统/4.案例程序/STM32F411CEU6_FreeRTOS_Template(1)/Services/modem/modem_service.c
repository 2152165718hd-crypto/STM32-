/**
 * ******************************************************************************
 * @file    modem_service.c
 * @brief   4G 通信与云平台连接后台服务实现文件
 *          - 实现有限状态机 (FSM)：串口输入恢复 -> 模组自检 -> SIM卡识别 -> 4G驻网 -> PDP激活 -> MQTT建连 -> 主题订阅 -> 运行就绪
 *          - 实现 OneNET Studio 物模型长连接通信 (属性周期上报、期望设置应答、下行指令解析)
 *          - 实现指数退避重连算法 (Exponential Backoff with Jitter: 1s ~ 60s)
 *          - 实现多源定位状态机 (location_modem) 协同调度 (NTP授时、基站查询、WiFi探针扫描、HTTPS LBS解析)
 *          - 实现只读诊断 AT 指令队列异步执行
 * ******************************************************************************
 */

#include "modem/modem_service.h"
#include "Hardware/EG800K/eg800k.h"
#include "Hardware/EG800K/gnss.h"
#include "location/location_modem.h"
#include "BSP/Modem/bsp_modem.h"
#include "iot/iot_state.h"
#include "iot_support/iot_util.h"
#include "onenet/onenet.h"
#include "config/config_store.h"
#include "console/console.h"
#include "cloud_credentials.h"
#include "FreeRTOS.h"
#include "task.h"
#include <stdio.h>
#include <string.h>

/**
 * @brief   4G 模组主状态机运行阶段枚举 (33 个有限状态)
 */
typedef enum
{
    M_SYNC,             /*!< 阶段 01: 波特率同步 ("AT") */
    M_ECHO,             /*!< 阶段 02: 关闭串口回显 ("ATE0") */
    M_ERRORS,           /*!< 阶段 03: 开启详细错误格式 ("AT+CMEE=2") */
    M_URC_PORT,         /*!< 阶段 04: 配置 URC 路由至物理主串口 ("AT+QURCCFG=\"urcport\",\"uart1\"") */
    M_INFO,             /*!< 阶段 05: 读取模组固件及硬件信息 ("ATI") */
    M_GPS_STATUS,       /*!< 阶段 06: 查询 GNSS 卫星接收机运行状态 ("AT+QGPS?") */
    M_GPS_ON,           /*!< 阶段 07: 开启 GNSS 接收机射频 ("AT+QGPS=1") */
    M_SIM,              /*!< 阶段 08: 查询 SIM 卡在位与就绪状态 ("AT+CPIN?") */
    M_REG_URC,          /*!< 阶段 09: 配置启用附着状态变化及基站小区 URC ("AT+CEREG=2") */
    M_REG,              /*!< 阶段 10: 查询 4G LTE 蜂窝网络注册状态 ("AT+CEREG?") */
    M_CSQ,              /*!< 阶段 11: 查询 LTE 信号质量强度 ("AT+CSQ") */
    M_PDP_CONFIG,       /*!< 阶段 12: 配置数据网络 APN 接入点 ("AT+CGDCONT=1,\"IP\",\"CMIOT\"") */
    M_PDP_QUERY,        /*!< 阶段 13: 查询 PDP 上下文激活状态 ("AT+QIACT?") */
    M_PDP_ON,           /*!< 阶段 14: 激活 PDP 移动数据场景 ("AT+QIACT=1") */
    M_CLOSE,            /*!< 阶段 15: 关闭旧 MQTT 客户端残留链路 ("AT+QMTCLOSE=0") */
    M_VERSION,          /*!< 阶段 16: 配置 MQTT 协议版本为 v3.1.1 ("AT+QMTCFG=\"version\",0,4") */
    M_KEEPALIVE,        /*!< 阶段 17: 配置 MQTT 心跳保活时间为 60s ("AT+QMTCFG=\"keepalive\",0,60") */
    M_SESSION,          /*!< 阶段 18: 配置 Clean Session 标志 ("AT+QMTCFG=\"session\",0,1") */
    M_RECV_MODE,        /*!< 阶段 19: 配置 MQTT 消息接收模式为 URC ("AT+QMTCFG=\"recv/mode\",0,0,1") */
    M_PUB_CAP,          /*!< 阶段 20: 探测模组是否支持 QMTPUBEX 扩展发布 ("AT+QMTPUBEX=?") */
    M_OPEN,             /*!< 阶段 21: 打开至 OneNET Studio 的 TCP 套接字通道 ("AT+QMTOPEN=0,...") */
    M_CONNECT,          /*!< 阶段 22: 发送 MQTT CONNECT 报文执行 Token 鉴权 ("AT+QMTCONN=0,...") */
    M_SUB_SET,          /*!< 阶段 23: 订阅物模型属性设置下行主题 ("$sys/.../thing/property/set") */
    M_SUB_REPLY,        /*!< 阶段 24: 订阅物模型属性上报云端回执主题 ("$sys/.../thing/property/post/reply") */
    M_READY,            /*!< 阶段 25: 业务运行就绪空闲态 (周期上报、下行处理、多源定位协调) */
    M_WAIT,             /*!< 阶段 26: 故障异常退避等待状态 (Exponential Backoff Delay) */
    M_GPS_QUERY,        /*!< 阶段 27: 轮询读取当前卫星解算坐标 ("AT+QGPSLOC=2") */
    M_GPS_RETRY,        /*!< 阶段 28: 重新尝试拉起卫星接收机 ("AT+QGPS=1") */
    M_SIGNAL_QUERY,     /*!< 阶段 29: 周期性信号质量查询 ("AT+CSQ") */
    M_NETWORK_QUERY,    /*!< 阶段 30: 周期性网络注册状态查询 ("AT+CEREG?") */
    M_DEBUG,            /*!< 阶段 31: 调试控制台直发只读 AT 指令执行态 */
    M_PUB_PROMPT,       /*!< 阶段 32: 发送发布指令并等待模组返回透传提示符 '>' */
    M_PUB_ACK,          /*!< 阶段 33: 写入 JSON 负载数据并等待 OneNET 平台 ACK 回执 */
    M_LOCATION,         /*!< 委托执行多源定位子状态机指令 (NTP, Cell, WiFi, HTTPS LBS) */
    M_STARTUP,          /*!< MCU 重启后取消模组残留数据输入并排空取消响应 */
    M_EDIT_TIMEOUT      /*!< 设置 MQTT 数据输入超时，避免中断的发布永久占用串口 */
} modem_phase_t;

/**
 * @brief   物模型属性设置应答缓存结构体
 */
typedef struct
{
    char data[256];     /*!< 预格式化的 set_reply JSON 负载文本 */
} set_reply_t;

/* 模组 AT 指令引擎上下文 */
static eg800k_t at;

/* 当前主运行阶段与挂起恢复阶段 */
static modem_phase_t phase, resume_phase;

/* 时间戳与重试退避变量 */
static uint32_t retry_at, backoff, next_report, next_signal, next_network, next_gps_retry,
    report_sequence, waiting_report, report_ack_deadline, loss_epoch;
static uint32_t debug_session, known_interval, next_publish, recovery_quiet;

/* 定位子状态机参数 */
static eg_expect_t location_expect;
static uint32_t location_timeout;

/* 硬件与网络状态标志 */
static uint8_t sim_ready, registered, mqtt, csq = 99, module_ready, gps_enabled, pdp_active, pub_extended;
static uint8_t gnss_not_fixed;
static uint8_t request_gnss, request_report, first_fix_report, manual_without_fix,
    publish_is_report, disconnected, at_started;

/* MQTT 报文 ID 与缓冲区 */
static uint16_t mqtt_id = 10, publish_id;
static char command[IOT_AT_COMMAND_SIZE], payload[IOT_PAYLOAD_SIZE];

/* OneNET 核心 MQTT 主题 */
static char topic_post[IOT_TOPIC_SIZE], topic_set[IOT_TOPIC_SIZE], topic_set_reply[IOT_TOPIC_SIZE],
    topic_post_reply[IOT_TOPIC_SIZE];
static const char *publish_topic;

/* 属性设置回复优先队列 (容量为 8) */
static set_reply_t replies[8];
static uint8_t reply_head, reply_tail, reply_reserved;

/**
 * @brief   获取当前 FreeRTOS 系统时钟节拍对应的毫秒数
 */
static uint32_t now_ms(void)
{
    return (uint32_t)xTaskGetTickCount();
}

/**
 * @brief   同步当前网络与 SIM 卡状态至全局 IoT 快照
 */
static void network_state(void)
{
    iot_state_network(sim_ready, registered, mqtt, csq);
}

/**
 * @brief   通过底层串口 DMA 发送数据
 */
static int send_wire(const void *data, size_t length)
{
    return bsp_modem_write(data, length);
}

/**
 * @brief   生成单调递增的 16 位 MQTT 报文标识符 Message ID
 */
static uint16_t next_id(void)
{
    if (++mqtt_id == 0)
        mqtt_id = 1;
    return mqtt_id;
}

/**
 * @brief   将属性设置应答报文压入优先回复环形队列
 * @param   id: 对应的下发请求 ID
 * @param   code: 响应代码 (200: 成功, 400: 参数非法, 503: 繁忙)
 */
static void reply_enqueue(const char *id, unsigned code)
{
    if ((unsigned)(uint8_t)(reply_head - reply_tail) + reply_reserved >= 8U)
    {
        iot_state_count(IOT_COUNT_REPORT_FAIL);
        return;
    }
    if (onenet_make_set_reply(replies[reply_head & 7U].data, sizeof(replies[0].data), id, code))
        reply_head++;
}

/**
 * @brief   模组串口接收文本单行解析入口 (处理主动上报 URC 与业务响应)
 * @param   line: 单行文本
 * @param   length: 文本长度
 * @param   user: 用户参数
 * @note    【异步事件处理逻辑】：
 *          1. 派发给 location_modem 处理定位相关的 NMEA、基站、WiFi 探针及 HTTPS 数据；
 *          2. 拦截并处理网络注册变化 (+CEREG)、信号强度 (+CSQ)、PDP场景失效 (+QIURC: "pdpdeact")；
 *          3. 拦截模组异常软复位报文 ("RDY" / "APP RDY")，瞬间触发系统状态清零与快速重连；
 *          4. 处理 OneNET MQTT 下发消息 (+QMTRECV)：
 *             - 若为 property/set 主题：解析出 report_interval，触发本地配置持久化并生成 set_reply；
 *             - 若为 property/post/reply 主题：校验流水号 ID，核对 code=200，确认上报事务圆满完成。
 */
static void incoming(const char *line, size_t length, void *user)
{
    int a, b, n;
    const char *json;
    size_t json_size;
    char topic[IOT_TOPIC_SIZE];

    (void)length;
    (void)user;

    /* 交付多源定位适配器处理定位数据行 */
    location_modem_line(line, now_ms());

    if (phase == M_LOCATION && (location_modem_scanning() || !strncmp(line, "+QHTTPGET:", 10) || !strncmp(line, "+QHTTPREAD:", 11) ||
        !strncmp(line, "+QNTP:", 6) || !strncmp(line, "+CME ERROR:", 11) || !strncmp(line, "+QWIFISCAN:", 11)))
    {
        (void)console_printf("[LOC RX] %s\r\n", line);
    }

    /* 室内测试或无星环境下卫星未定位不列为硬件故障 */
    if (phase == M_GPS_QUERY || (phase == M_DEBUG && !strcmp(command, "AT+QGPSLOC=2")))
    {
        if (!strncmp(line, "+CME ERROR:", 11))
        {
            const char *error = line + 11;
            while (*error == ' ')
                error++;
            gnss_not_fixed = (uint8_t)(!strcmp(error, "516") ||
                                      !strcmp(error, "DSAT_CME_GNSS_NOT_FIXED_NOW"));
        }
    }

    /* SIM 卡状态解析 */
    if (!strncmp(line, "+CPIN:", 6))
    {
        const char *status = line + 6;
        while (*status == ' ')
            status++;
        sim_ready = (uint8_t)!strcmp(status, "READY");
        network_state();
    }

    /* 4G 蜂窝网络注册状态解析 (1: 本地网络注册, 5: 漫游网络注册) */
    if (!strncmp(line, "+CEREG:", 7))
    {
        location_modem_registration(line, now_ms());
        n = sscanf(line, "+CEREG: %d,%d", &a, &b);
        if (n == 1)
            b = a;
        if (n > 0)
        {
            registered = (uint8_t)(b == 1 || b == 5);
            if (!registered && mqtt)
                disconnected = 1;
            network_state();
        }
    }

    /* 信号质量 CSQ 解析 */
    if (sscanf(line, "+CSQ: %d,%d", &a, &b) == 2)
    {
        csq = (uint8_t)(a >= 0 && a <= 31 ? a : 99);
        network_state();
    }

    /* 卫星功能状态 */
    if (sscanf(line, "+QGPS: %d", &a) == 1)
        gps_enabled = (uint8_t)(a == 1);

    /* PDP 激活状态 */
    if (sscanf(line, "+QIACT: %d,%d", &a, &b) == 2 && a == 1)
        pdp_active = (uint8_t)(b == 1);

    /* 模组型号识别 */
    if (strstr(line, "EG800") && phase == M_INFO)
    {
        iot_state_model(line);
        (void)console_printf("[MODEM] %s\r\n", line);
    }

    /* MQTT 链路断开 URC 捕获 */
    if (sscanf(line, "+QMTSTAT: %d,%d", &a, &b) == 2 && a == 0)
        disconnected = 1;

    /* 数据网络去激活 URC */
    if (!strncmp(line, "+QIURC: \"pdpdeact\"", 18))
    {
        pdp_active = 0;
        disconnected = 1;
    }

    /* 模组意外软重启/掉电恢复事件 */
    if (!strcmp(line, "RDY") || !strcmp(line, "APP RDY"))
    {
        module_ready = gps_enabled = pdp_active = sim_ready = registered = mqtt = 0;
        csq = 99;
        next_gps_retry = 0;
        iot_state_fix(NULL, 0);
        location_modem_init(now_ms());
        network_state();
        disconnected = 1;
    }

    if (phase == M_DEBUG && line[0])
        (void)console_printf_session(debug_session, "[AT RX] %s\r\n", line);

    /* 卫星定位解析与首帧优先上报触发 */
    if (!strncmp(line, "+QGPSLOC:", 9) && (phase == M_GPS_QUERY || phase == M_DEBUG))
    {
        eg_gnss_fix_t fix = {0};
        int valid = gnss_parse_qgpsloc(line, &fix);
        iot_state_fix(&fix, valid);
        if (valid)
            location_modem_gnss(&fix, now_ms());
        if (valid && first_fix_report && !manual_without_fix)
        {
            first_fix_report = 0;
            request_report = 1;
        }
    }

    /* 下行 MQTT 报文提取 */
    if (!eg800k_recv(line, topic, sizeof(topic), &json, &json_size))
        return;

    /* 属性期望设置下发主题处理 */
    if (!strcmp(topic, topic_set))
    {
        iot_request_t request = {IOT_REQ_GNSS, 0, 0, {0}};
        unsigned code;
        request.kind = IOT_REQ_CONFIG;
        code = (unsigned)onenet_parse_set(json, json_size, request.command, sizeof(request.command),
                                          &request.value);
        if (code == 200)
        {
            /* 提交全局配置请求并预留回复槽位 */
            if ((unsigned)(uint8_t)(reply_head - reply_tail) + reply_reserved >= 7U ||
                !iot_request_submit(&request))
                reply_enqueue(request.command, 503);
            else
                reply_reserved++;
        }
        else if (request.command[0])
        {
            reply_enqueue(request.command, code);
        }
    }
    /* 属性上报云端确认回执处理 */
    else if (!strcmp(topic, topic_post_reply))
    {
        uint32_t id, code;
        if (onenet_parse_reply(json, json_size, &id, &code) && waiting_report &&
            id == waiting_report)
        {
            location_modem_ack(id, code == 200, now_ms());
            waiting_report = 0;
            iot_state_count(code == 200 ? IOT_COUNT_REPORT_OK : IOT_COUNT_REPORT_FAIL);
            (void)console_printf("[MQTT] OneNET post id=%lu code=%lu\r\n", (unsigned long)id,
                                 (unsigned long)code);
            if (code != 200)
                (void)console_printf("[MQTT] rejection: %.*s\r\n",
                                     (int)(json_size < 256U ? json_size : 256U), json);
        }
    }
}

/**
 * @brief   主状态机切换目标运行阶段
 */
static void move(modem_phase_t next)
{
    phase = next;
    at_started = 0;
    gnss_not_fixed = 0;
    at.result = EG_IDLE;
}

/**
 * @brief   通信异常退避恢复调度算法 (Exponential Backoff with Jitter)
 * @param   now: 当前系统 Tick (ms)
 * @note    【指数退避策略】：
 *          1. 清除当前未决的上报应答事务，将 MQTT 连接标志置 0 并累加重连计数器；
 *          2. 取消正在执行的 AT 指令和定位子任务，给硬件 2000ms 的静默恢复期；
 *          3. 重试延时按 1s -> 2s -> 4s -> 8s -> 16s -> 32s -> 60s 指数翻倍递增，
 *             上限限制为 60 秒，有效防止模组与基站发生高频无效重连风暴。
 */
static void retry(uint32_t now)
{
    if (waiting_report)
    {
        location_modem_ack(waiting_report, 0, now);
        waiting_report = 0;
        iot_state_count(IOT_COUNT_REPORT_FAIL);
    }
    mqtt = 0;
    network_state();
    iot_state_count(IOT_COUNT_RECONNECT);
    eg800k_cancel(&at);
    location_modem_cancel(now);
    recovery_quiet = now + 2000U;
    bsp_modem_discard();
    move(M_WAIT);
    retry_at = now + backoff;
    if (backoff < 60000U)
    {
        backoff *= 2;
        if (backoff > 60000U)
            backoff = 60000U;
    }
    request_report = 1;
}

/**
 * @brief   初始化 4G 模组与通信服务状态机
 */
void modem_service_init(void)
{
    eg800k_init(&at, send_wire, incoming, NULL);
    location_modem_init(now_ms());
    next_publish = now_ms();
    recovery_quiet = now_ms();
    phase = M_STARTUP;
    backoff = 1000;
    module_ready = gps_enabled = pdp_active = sim_ready = registered = mqtt = pub_extended = 0;
    csq = 99;
    request_gnss = request_report = first_fix_report = manual_without_fix = publish_is_report =
        disconnected = at_started = 0;
    gnss_not_fixed = 0;
    reply_head = reply_tail = reply_reserved = 0;
    waiting_report = report_sequence = 0;
    mqtt_id = 10;
    next_signal = next_network = next_gps_retry = 0;
    network_state();
    loss_epoch = bsp_modem_loss_epoch();
    next_report = now_ms() + IOT_REPORT_DEFAULT_S * 1000U;
    known_interval = 0;

    /* 构建标准 OneNET Studio 物模型 MQTT 主题字符串 */
    (void)snprintf(topic_post, sizeof(topic_post), "$sys/%s/%s/thing/property/post",
                   CLOUD_PRODUCT_ID, CLOUD_DEVICE_NAME);
    (void)snprintf(topic_set, sizeof(topic_set), "$sys/%s/%s/thing/property/set", CLOUD_PRODUCT_ID,
                   CLOUD_DEVICE_NAME);
    (void)snprintf(topic_set_reply, sizeof(topic_set_reply), "$sys/%s/%s/thing/property/set_reply",
                   CLOUD_PRODUCT_ID, CLOUD_DEVICE_NAME);
    (void)snprintf(topic_post_reply, sizeof(topic_post_reply),
                   "$sys/%s/%s/thing/property/post/reply", CLOUD_PRODUCT_ID, CLOUD_DEVICE_NAME);

    (void)console_printf("[MODEM] EG800K UART1 PB6/PB7 115200; cloud=%s\r\n",
                         CLOUD_CONFIGURED ? "configured" : "waiting for cloud_config.json");
}

/**
 * @brief   消费并处理外部任务提交的异步控制请求
 * @param   now: 当前系统 Tick (ms)
 */
static void service_request(uint32_t now)
{
    iot_request_t r;

    if (phase == M_DEBUG)
        return;
    if (!iot_request_take(&r))
        return;

    if (r.kind == IOT_REQ_GNSS)
    {
        request_gnss = 1;
    }
    else if (r.kind == IOT_REQ_REPORT)
    {
        iot_snapshot_t s;
        iot_state_get(&s);
        request_report = request_gnss = 1;
        if (!s.gnss_valid)
            manual_without_fix = first_fix_report = 1;
        if (r.session)
            (void)console_printf_session(r.session, "[REPORT] queued; fix=%u, MQTT=%u\r\n",
                                         s.gnss_valid, mqtt);
    }
    else if (r.kind == IOT_REQ_CONFIG)
    {
        uint32_t before = config_store_maintenance_epoch();
        int ok = iot_state_configure(r.value);
        if (ok && known_interval != r.value)
        {
            known_interval = r.value;
            next_report = now + r.value * 1000U;
        }
        if (r.session)
            (void)console_printf_session(r.session, "[CONFIG] %s interval=%lu s\r\n",
                                         ok ? "saved" : "failed", (unsigned long)r.value);
        else if (r.command[0])
        {
            if (reply_reserved)
                reply_reserved--;
            reply_enqueue(r.command, ok ? 200 : 500);
        }
        else
            iot_state_local_save(0, ok);

        /* 若保存触发了全扇区擦除维护，导致 CPU 暂停短暂丢字节，执行串口重新同步 */
        if (config_store_maintenance_epoch() != before)
        {
            iot_state_count(IOT_COUNT_RX_LOSS);
            retry(now_ms());
        }
    }
    else if (r.kind == IOT_REQ_RECONNECT)
    {
        retry(now);
        retry_at = now;
    }
    else if (r.kind == IOT_REQ_AT)
    {
        if (!eg800k_debug_allowed(r.command))
        {
            (void)console_printf_session(r.session, "[AT] unsupported diagnostic query\r\n");
            return;
        }
        resume_phase = phase;
        debug_session = r.session;
        memcpy(command, r.command, sizeof(r.command));
        command[sizeof(r.command) - 1] = 0;
        move(M_DEBUG);
    }
}

/**
 * @brief   根据当前主状态机阶段组装并触发对应的 AT 指令
 */
static int start_phase(uint32_t now)
{
    eg_expect_t expect = EG_EXPECT_OK;
    uint32_t timeout = 3000;
    uint16_t id = 0;
    int formed = 1;

    switch (phase)
    {
    case M_STARTUP:
        /* The EG800K stays powered during an MCU reset and may still await data.
           Send ESC separately so its ERROR/OK cannot complete the following AT. */
        if (!bsp_modem_write("\x1B\r\n", 3))
            return 0;
        eg800k_cancel(&at);
        recovery_quiet = now + 500U;
        move(M_SYNC);
        return 1;
    case M_SYNC:
        strcpy(command, "AT");
        timeout = 1000;
        break;
    case M_ECHO:
        strcpy(command, "ATE0");
        break;
    case M_ERRORS:
        strcpy(command, "AT+CMEE=2");
        break;
    case M_URC_PORT:
        strcpy(command, "AT+QURCCFG=\"urcport\",\"uart1\"");
        break;
    case M_INFO:
        strcpy(command, "ATI");
        break;
    case M_GPS_STATUS:
        strcpy(command, "AT+QGPS?");
        break;
    case M_GPS_ON:
        strcpy(command, "AT+QGPS=1");
        timeout = 5000;
        break;
    case M_SIM:
        sim_ready = 0;
        strcpy(command, "AT+CPIN?");
        break;
    case M_REG:
        registered = 0;
        strcpy(command, "AT+CEREG?");
        break;
    case M_REG_URC:
        strcpy(command, "AT+CEREG=2");
        break;
    case M_CSQ:
        strcpy(command, "AT+CSQ");
        break;
    case M_PDP_CONFIG:
        formed = snprintf(command, sizeof(command), "AT+CGDCONT=1,\"IP\",\"%s\"", CLOUD_APN) > 0;
        break;
    case M_PDP_QUERY:
        pdp_active = 0;
        strcpy(command, "AT+QIACT?");
        break;
    case M_PDP_ON:
        strcpy(command, "AT+QIACT=1");
        timeout = 60000;
        break;
    case M_CLOSE:
        strcpy(command, "AT+QMTCLOSE=0");
        timeout = 10000;
        break;
    case M_VERSION:
        strcpy(command, "AT+QMTCFG=\"version\",0,4");
        break;
    case M_KEEPALIVE:
        strcpy(command, "AT+QMTCFG=\"keepalive\",0,60");
        break;
    case M_SESSION:
        strcpy(command, "AT+QMTCFG=\"session\",0,1");
        break;
    case M_RECV_MODE:
        strcpy(command, "AT+QMTCFG=\"recv/mode\",0,0,1");
        break;
    case M_PUB_CAP:
        strcpy(command, "AT+QMTPUBEX=?");
        break;
    case M_EDIT_TIMEOUT:
        strcpy(command, "AT+QMTCFG=\"edit/timeout\",0,1,5");
        break;
    case M_OPEN:
        formed = eg800k_mqtt_open(command, sizeof(command), CLOUD_MQTT_HOST, CLOUD_MQTT_PORT);
        expect = EG_EXPECT_OPEN;
        timeout = 60000;
        break;
    case M_CONNECT:
        formed = eg800k_mqtt_connect(command, sizeof(command), CLOUD_DEVICE_NAME, CLOUD_PRODUCT_ID,
                                     CLOUD_TOKEN);
        expect = EG_EXPECT_CONN;
        timeout = 15000;
        break;
    case M_SUB_SET:
        id = next_id();
        formed = eg800k_mqtt_subscribe(command, sizeof(command), topic_set, id);
        expect = EG_EXPECT_SUB;
        timeout = 15000;
        break;
    case M_SUB_REPLY:
        id = next_id();
        formed = eg800k_mqtt_subscribe(command, sizeof(command), topic_post_reply, id);
        expect = EG_EXPECT_SUB;
        timeout = 15000;
        break;
    case M_GPS_QUERY:
        strcpy(command, "AT+QGPSLOC=2");
        timeout = 2000;
        break;
    case M_GPS_RETRY:
        strcpy(command, "AT+QGPS=1");
        timeout = 5000;
        break;
    case M_SIGNAL_QUERY:
        strcpy(command, "AT+CSQ");
        break;
    case M_NETWORK_QUERY:
        strcpy(command, "AT+CEREG?");
        break;
    case M_DEBUG:
        break;
    case M_LOCATION:
        expect = location_expect;
        timeout = location_timeout;
        break;
    case M_PUB_PROMPT:
        formed = eg800k_mqtt_publish(command, sizeof(command), publish_topic, publish_id,
                                     strlen(payload), pub_extended);
        expect = EG_EXPECT_PROMPT;
        timeout = 10000;
        break;
    default:
        return 0;
    }

    if (!formed)
    {
        at.result = EG_ERROR;
        at_started = 1;
        return 1;
    }

    if (eg800k_begin(&at, command, expect, id, now, timeout))
    {
        if (phase == M_LOCATION)
        {
            if (location_modem_scanning())
                (void)console_printf("[SCAN] begin tick=%lu\r\n", (unsigned long)now);
            if (strcmp(command, "AT+QGPSGNMEA=\"GGA\"") && strcmp(command, "AT+QGPSGNMEA=\"GSV\""))
                (void)console_printf("[LOC TX] %s\r\n", command);
        }
        at_started = 1;
        return 1;
    }
    return 0;
}

/**
 * @brief   处理当前阶段 AT 指令事务完成事件并执行状态流转
 * @param   now: 当前系统 Tick (ms)
 */
static void completion(uint32_t now)
{
    int ok = at.result == EG_SUCCESS;

    /* 捕获到 '>' 透传提示符：开始写入 MQTT 实际 JSON 负载 */
    if (phase == M_PUB_PROMPT && at.result == EG_PROMPT)
    {
        size_t size = strlen(payload);
        if (!bsp_modem_tx_idle())
            return;
        if (!pub_extended)
        {
            payload[size++] = 0x1A; /* 普通发布模式以 Ctrl+Z (0x1A) 终止 */
            payload[size] = 0;
        }
        if (!bsp_modem_write(payload, size))
        {
            retry(now);
            return;
        }
        phase = M_PUB_ACK;
        next_publish = now + 1000U;
        eg800k_wait(&at, EG_EXPECT_PUBLISH, publish_id, now, 15000);
        return;
    }

    /* 卫星未搜到星属于正常运行态，不计入 AT 指令硬件错误 */
    if (!ok && !gnss_not_fixed && phase != M_LOCATION)
    {
        (void)console_printf("[MODEM] AT failed phase=%u result=%u tick=%lu\r\n",
                             (unsigned)phase, (unsigned)at.result, (unsigned long)now);
        iot_state_count(IOT_COUNT_AT_ERROR);
    }

    switch (phase)
    {
    case M_SYNC:
        if (ok)
        {
            module_ready = 1;
            move(M_ECHO);
        }
        else
            retry(now);
        break;
    case M_ECHO:
        if (ok)
            move(M_ERRORS);
        else
            retry(now);
        break;
    case M_ERRORS:
        move(M_URC_PORT);
        break;
    case M_URC_PORT:
        move(M_INFO);
        break;
    case M_INFO:
        move(M_GPS_STATUS);
        break;
    case M_GPS_STATUS:
        move(gps_enabled ? M_SIM : M_GPS_ON);
        break;
    case M_GPS_ON:
        gps_enabled = (uint8_t)ok;
        move(M_SIM);
        break;
    case M_SIM:
        if (ok && sim_ready)
            move(M_REG_URC);
        else
            retry(now);
        break;
    case M_REG:
        if (ok && registered)
            move(M_CSQ);
        else
            retry(now);
        break;
    case M_REG_URC:
        move(M_REG);
        break;
    case M_CSQ:
        network_state();
        if (CLOUD_CONFIGURED)
            move(CLOUD_APN[0] ? M_PDP_CONFIG : M_PDP_QUERY);
        else
        {
            backoff = 1000;
            move(M_READY);
        }
        break;
    case M_PDP_CONFIG:
        if (ok)
            move(M_PDP_QUERY);
        else
            retry(now);
        break;
    case M_PDP_QUERY:
        move(pdp_active ? M_CLOSE : M_PDP_ON);
        break;
    case M_PDP_ON:
        if (ok)
            move(M_CLOSE);
        else
            retry(now);
        break;
    case M_CLOSE:
        move(M_VERSION);
        break;
    case M_VERSION:
        if (ok)
            move(M_KEEPALIVE);
        else
            retry(now);
        break;
    case M_KEEPALIVE:
        if (ok)
            move(M_SESSION);
        else
            retry(now);
        break;
    case M_SESSION:
        if (ok)
            move(M_RECV_MODE);
        else
            retry(now);
        break;
    case M_RECV_MODE:
        if (ok)
            move(M_PUB_CAP);
        else
            retry(now);
        break;
    case M_PUB_CAP:
        pub_extended = (uint8_t)ok;
        move(M_EDIT_TIMEOUT);
        break;
    case M_EDIT_TIMEOUT:
        if (ok)
            move(M_OPEN);
        else
            retry(now);
        break;
    case M_OPEN:
        if (ok)
            move(M_CONNECT);
        else
            retry(now);
        break;
    case M_CONNECT:
        if (ok)
            move(M_SUB_SET);
        else
            retry(now);
        break;
    case M_SUB_SET:
        if (ok)
            move(M_SUB_REPLY);
        else
            retry(now);
        break;
    case M_SUB_REPLY:
        if (ok)
        {
            mqtt = 1;
            network_state();
            backoff = 1000;
            request_report = 1;
            move(M_READY);
            (void)console_printf("[MQTT] connected and subscribed\r\n");
        }
        else
            retry(now);
        break;
    case M_GPS_QUERY:
        if (!ok)
        {
            iot_state_fix(NULL, 0);
            location_modem_no_fix();
        }
        move(resume_phase);
        break;
    case M_GPS_RETRY:
        gps_enabled = (uint8_t)ok;
        move(resume_phase);
        break;
    case M_SIGNAL_QUERY:
        move(M_READY);
        break;
    case M_NETWORK_QUERY:
        if (ok && registered)
            move(M_READY);
        else
            retry(now);
        break;
    case M_LOCATION:
    {
        size_t length;
        eg_expect_t expect;
        const char *data;
        int was_scan = location_modem_scanning();

        if (was_scan)
            (void)console_printf("[SCAN] end tick=%lu result=%u\r\n", (unsigned long)now, (unsigned)at.result);
        if (!ok)
            (void)console_printf("[LOC] failed result=%u command=%s\r\n", (unsigned)at.result, command);
        if (at.result == EG_TIMEOUT || was_scan)
            recovery_quiet = now + 2000U;

        location_modem_complete(ok, now);
        data = location_modem_data(&length, &expect);
        if (data)
        {
            if (!bsp_modem_write(data, length))
            {
                location_modem_complete(0, now);
                move(M_READY);
                return;
            }
            eg800k_wait(&at, expect, 0, now, 8000);
            at_started = 1;
            return;
        }
        if (location_modem_observation_pending())
            request_report = 1;
        move(M_READY);
        break;
    }
    case M_DEBUG:
        (void)console_printf_session(debug_session, "[AT] result=%u\r\n", (unsigned)at.result);
        move(resume_phase);
        break;
    case M_PUB_ACK:
        if (ok)
        {
            if (!publish_is_report)
                reply_tail++;
            move(M_READY);
        }
        else
            retry(now);
        break;
    case M_PUB_PROMPT:
        retry(now);
        break;
    default:
        move(M_SYNC);
        break;
    }
}

/**
 * @brief   4G 通信后台任务主轮询处理函数 (非阻塞状态机引擎)
 * @note    【轮询调度架构】：
 *          1. 轮询串口 DMA 硬件自愈看门狗 (bsp_modem_poll_recover)；
 *          2. 从无锁环形队列批量提取接收字节并喂入 AT 流式解包器 (eg800k_feed)；
 *          3. 驱动超时定时器 (eg800k_tick)；
 *          4. 处理重连退避、定位子状态机调度、设置应答队列、上报周期与手工上报事件。
 */
void modem_service_poll(void)
{
    uint8_t bytes[256];
    size_t size;
    uint32_t now = now_ms();
    iot_snapshot_t snapshot;

    bsp_modem_poll_recover();

    if (loss_epoch != bsp_modem_loss_epoch())
    {
        loss_epoch = bsp_modem_loss_epoch();
        iot_state_count(IOT_COUNT_RX_LOSS);
        retry(now);
    }

    while ((size = bsp_modem_read(bytes, sizeof(bytes))) != 0)
        eg800k_feed(&at, bytes, size);

    eg800k_tick(&at, now);

    /* 定位网络请求超时中断处理 */
    if (phase == M_LOCATION && location_modem_expired(now))
    {
        location_modem_cancel(now);
        eg800k_cancel(&at);
        bsp_modem_discard();
        recovery_quiet = now + 2000U;
        move(M_READY);
    }

    /* 链路掉线重连处理 */
    if (disconnected && !(phase == M_LOCATION && location_modem_scanning()))
    {
        disconnected = 0;
        retry(now);
    }

    /* 上报云端 ACK 等待超时判定 (30 秒) */
    if (waiting_report && iot_due(now, report_ack_deadline))
    {
        location_modem_ack(waiting_report, 0, now);
        waiting_report = 0;
        iot_state_count(IOT_COUNT_REPORT_FAIL);
        request_report = 1;
    }

    if (location_modem_update(now, registered, mqtt))
        request_report = 1;

    iot_state_get(&snapshot);

    /* 动态同步上报周期变更 */
    if (snapshot.report_interval != known_interval)
    {
        known_interval = snapshot.report_interval;
        next_report = now + known_interval * 1000U;
    }

    /* 到达周期上报时限 */
    if (iot_due(now, next_report))
    {
        request_report = 1;
        next_report = now + known_interval * 1000U;
    }

    /* 指令事务完成事件处理 */
    if (at_started && at.result != EG_BUSY)
    {
        completion(now);
        return;
    }

    if (at.result == EG_BUSY)
        return;

    /* 响应外部业务控制请求 */
    service_request(now);

    if (!iot_due(now, recovery_quiet))
        return;

    /* 处于退避等待状态 (M_WAIT) */
    if (phase == M_WAIT)
    {
        if (iot_due(now, retry_at))
            move(module_ready ? M_SIM : M_SYNC);
        else if (request_gnss && module_ready)
        {
            request_gnss = 0;
            resume_phase = M_WAIT;
            if (!gps_enabled && iot_due(now, next_gps_retry))
            {
                next_gps_retry = now + 10000U;
                move(M_GPS_RETRY);
            }
            else if (gps_enabled)
                move(M_GPS_QUERY);
            else
                return;
        }
        else
            return;
    }

    /* 处于正常运行就绪状态 (M_READY) */
    if (phase == M_READY)
    {
        uint32_t flags = iot_state_events();

        /* 优先级 1: 优先发送云端属性期望设置的应答确认 (set_reply) */
        if (mqtt && (flags & IOT_EVENT_MQTT) && reply_tail != reply_head && iot_due(now, next_publish))
        {
            strcpy(payload, replies[reply_tail & 7U].data);
            publish_topic = topic_set_reply;
            publish_id = next_id();
            publish_is_report = 0;
            next_publish = now + 1000U;
            move(M_PUB_PROMPT);
        }
        /* 优先级 2: 协调执行多源定位扫描/HTTPS 查询 */
        else if (reply_tail == reply_head && (!request_report || report_sequence) && !request_gnss &&
                 location_modem_command(now, mqtt && registered, !waiting_report && !reply_reserved, command, sizeof(command), &location_expect, &location_timeout))
        {
            move(M_LOCATION);
        }
        /* 优先级 3: 执行物模型周期性或手工触发数据上报 (property/post) */
        else if (mqtt && (flags & IOT_EVENT_MQTT) && request_report && !waiting_report && iot_due(now, next_publish))
        {
            request_report = 0;
            publish_id = next_id();
            publish_topic = topic_post;
            publish_is_report = 1;

            if (manual_without_fix)
            {
                manual_without_fix = 0;
                if (snapshot.gnss_valid)
                {
                    first_fix_report = 0;
                    request_report = 1;
                }
                snapshot.gnss_valid = 0;
            }

            if (++report_sequence == 0)
                report_sequence = 1;

            /* 组装标准物模型 JSON 报文并追加网络定位观测数据 */
            if (!onenet_make_post(payload, sizeof(payload) - 1, report_sequence, &snapshot) ||
                !location_modem_append(payload, sizeof(payload) - 1))
            {
                iot_state_count(IOT_COUNT_REPORT_FAIL);
                return;
            }

            next_publish = now + 1000U;
            location_modem_posted(report_sequence, now);
            waiting_report = report_sequence;
            report_ack_deadline = now + 30000U;
            move(M_PUB_PROMPT);
        }
        /* 优先级 4: 定位请求处理 */
        else if (request_gnss && module_ready)
        {
            request_gnss = 0;
            resume_phase = M_READY;
            if (!gps_enabled && iot_due(now, next_gps_retry))
            {
                next_gps_retry = now + 10000U;
                move(M_GPS_RETRY);
            }
            else if (gps_enabled)
                move(M_GPS_QUERY);
            else
                return;
        }
        /* 优先级 5: 周期性查询信号与网络状态 */
        else if (iot_due(now, next_signal))
        {
            next_signal = now + 10000U;
            move(M_SIGNAL_QUERY);
        }
        else if (iot_due(now, next_network))
        {
            next_network = now + 10000U;
            move(M_NETWORK_QUERY);
        }
        else
            return;
    }

    if (!at_started && bsp_modem_tx_idle())
        (void)start_phase(now);
}
