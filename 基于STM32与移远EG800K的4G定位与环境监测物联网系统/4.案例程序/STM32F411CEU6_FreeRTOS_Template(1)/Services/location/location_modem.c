/**
 * ******************************************************************************
 * @file    location_modem.c
 * @brief   4G 模组 (EG800K) 定位状态机与网络协议适配器实现文件
 *          - 实现模组 NMEA 卫星数据输出控制与 GSV 载噪比查询
 *          - 实现周边 Wi-Fi AP 探针扫描与 Top 6 强信号排序维护
 *          - 实现 4G LTE 服务基站信息提取与越区切换检测
 *          - 实现 TLS/HTTPS 协议栈配置、证书烧写与 OneNET LBS REST API 客户端
 *          - 实现 NTP 阿里服务器高精度授时与模组硬件时钟漂移补偿
 * ******************************************************************************
 */

#include "location/location_modem.h"
#include "iot/iot_state.h"
#include "iot_support/iot_util.h"
#include "cloud_credentials.h"
#include "location/onenet_ca.h"
#include "console/console.h"
#include <string.h>
#include <stdio.h>

/**
 * @brief   定位模组异步 AT 指令子动作枚举 (State Machine Action IDs)
 */
enum
{
    A_NONE,             /*!< 空闲状态 */
    A_CAP_NMEA,         /*!< 探测模组是否支持 NMEA 配置 (AT+QGPSCFG=?) */
    A_CAP_AGPS,         /*!< 探测模组是否支持 AGNSS (AT+QAGPS=?) */
    A_CAP_WIFI,         /*!< 探测模组是否支持 Wi-Fi 扫描 (AT+QWIFISCAN=?) */
    A_CAP_HTTP,         /*!< 探测模组是否支持 HTTP GET (AT+QHTTPGET=?) */
    A_NMEA_ENABLE,      /*!< 使能模组串口输出 NMEA 语句 */
    A_CLOCK,            /*!< 查询模组本地实时时钟 (AT+CCLK?) */
    A_CELL,             /*!< 查询 4G LTE 当前服务小区基站信息 (AT+QENG="servingcell") */
    A_GGA,              /*!< 查询卫星定位 GGA 报文 */
    A_GSV,              /*!< 查询卫星信噪比/载噪比 GSV 报文 */
    A_AGPS,             /*!< 触发 AGNSS 辅助星历注入 */
    A_SCAN,             /*!< 触发周边 Wi-Fi 热点物理扫描 (AT+QWIFISCAN) */
    A_CONSTELLATIONS,   /*!< 查询/配置多卫星系统联合定位 */
    A_AGPS_STATUS,      /*!< 查询 AGNSS 运行状态 */
    A_HTTP_CONTEXT,     /*!< 配置 HTTP PDP 场景 ID */
    A_HTTP_HEADER,      /*!< 配置 HTTP 请求头自定义 */
    A_HTTP_RESPONSE,    /*!< 配置 HTTP 响应头屏蔽 */
    A_HTTP_SSL,         /*!< 配置 HTTP 绑定 SSL 上下文 */
    A_CA_DELETE,        /*!< 删除模组内部存储的历史 CA 证书 */
    A_CA_UPLOAD,        /*!< 准备上传 DigiCert 根证书至模组 UFS 文件系统 */
    A_CA_DATA,          /*!< 通过串口数据流写入 CA 证书原始数据 */
    A_SSL_CA,           /*!< 指定 SSL 客户端校验所用的根 CA 路径 */
    A_SSL_VERIFY,       /*!< 设置 SSL 安全等级为双向或单向根证书强校验 */
    A_SSL_HOST,         /*!< 设置 SSL 启用服务器域名匹配检查 */
    A_SSL_VERSION,      /*!< 设置 TLS 协议版本 (TLS 1.2) */
    A_SSL_SNI,          /*!< 设置启用 TLS Server Name Indication (SNI) */
    A_URL,              /*!< 发送目标 OneNET LBS 请求 URL 长度指令 */
    A_URL_DATA,         /*!< 写入目标 OneNET LBS URL 文本 */
    A_GET,              /*!< 发送 OneNET LBS HTTP GET 请求指令 */
    A_GET_DATA,         /*!< 写入 HTTP 自定义请求头 (含 OneNET Token 鉴权) */
    A_READ,             /*!< 读取 OneNET LBS 返回的 JSON 响应体 */
    A_NTP,              /*!< 发起 NTP 网络校准授时 (阿里云 NTP) */
    A_CAP_SSL           /*!< 探测模组 SSL 指令集支持情况 */
};

static location_service_t service;
static location_cell_t cell;
static location_ap_t aps[6];
static unsigned active, next_action, probe, ap_count, query_source, attempt, wifi_fail, agps_fail;
static uint32_t next_diag, next_cell, next_clock, next_wifi, next_agps, online_since, quiet_until;
static uint32_t clock_epoch, clock_tick, minimum_epoch, query_tick, last_result[4];
static uint32_t posted_id, posted_source, posted_minimum, window_id;
static uint32_t serving_cid, serving_tac;
static uint8_t online_before, window_requested, window_ready, https_ready, data_pending, has_clock, body_discard;
static uint8_t cell_changed;
static uint8_t agps_read_supported;
static uint8_t ntp_received, ssl_caps_read, hostname_supported;
static uint32_t next_ntp;
static int agps_enabled;
static uint32_t next_agps_check;
static char observation[384], url[256], header[768], body[1024];
static unsigned observation_source;

static void wifi_failed(uint32_t now);

/**
 * @brief   推算当前系统对应的 UTC Epoch 秒级时间戳 (由硬件时钟与 Tick 联合递推)
 */
static uint32_t epoch_now(uint32_t now)
{
    return has_clock ? clock_epoch + (now - clock_tick) / 1000U : 0;
}

/**
 * @brief   获取定位子动作的可读描述字符串 (用于调试排查)
 */
const char *location_modem_action_name(unsigned action)
{
    static const char *names[] = {
        "none", "NMEA probe", "AGNSS probe", "WiFi probe", "HTTP probe",
        "NMEA enable", "CCLK", "QENG", "GGA", "GSV", "AGNSS enable", "WiFi scan", "GNSS config", "AGNSS status",
        "HTTP context", "HTTP requestheader", "HTTP responseheader", "HTTP sslctxid", "CA delete", "CA upload", "CA data",
        "SSL cacert", "SSL seclevel", "SSL checkhost", "SSL version", "SSL SNI", "HTTP URL", "HTTP URL data", "HTTP GET", "HTTP GET data", "HTTP READ", "NTP", "SSL capabilities"
    };
    return action < sizeof(names) / sizeof(names[0]) ? names[action] : "unknown";
}

/**
 * @brief   初始化定位模组适配器状态
 * @param   now: 当前系统时钟 Tick (ms)
 */
void location_modem_init(uint32_t now)
{
    location_fix_t old = service.result;
    if (!old.source)
        old.accuracy_m = -1;
    location_init(&service, now);
    old.valid = 0;
    service.result = old;

    memset(&cell, 0, sizeof(cell));
    active = next_action = probe = ap_count = query_source = attempt = 0;
    wifi_fail = agps_fail = observation_source = 0;
    observation[0] = body[0] = 0;
    next_diag = next_cell = next_clock = next_wifi = next_agps = now;
    online_before = window_requested = window_ready = https_ready = data_pending = has_clock = 0;
    body_discard = 0;
    serving_cid = serving_tac = 0;
    cell_changed = 0;
    agps_read_supported = 1;
    agps_enabled = -1;
    next_agps_check = now + 120000U;
    ntp_received = ssl_caps_read = hostname_supported = 0;
    next_ntp = now;
    posted_id = posted_source = window_id = 0;
    quiet_until = now;
    memset(last_result, 0, sizeof(last_result));
}

/**
 * @brief   将最新卫星 GNSS 解算注入定位适配器
 * @param   fix: 模组解算的卫星定位对象
 * @param   now: 当前系统 Tick (ms)
 */
void location_modem_gnss(const eg_gnss_fix_t *fix, uint32_t now)
{
    uint32_t before = service.last_gnss_epoch;
    location_gnss(&service, fix, now);
    /* 卫星定位包含极其精准的原子钟时间戳，用于校准系统时间 */
    if (service.last_gnss_epoch != before)
    {
        clock_epoch = service.last_gnss_epoch;
        clock_tick = now;
        has_clock = 3;  /* 3 级最高时间精度源 (GNSS PPS / UTC) */
    }
}

/**
 * @brief   定位适配器周期性心跳更新 (仲裁输出、超时检测与 Wi-Fi 扫描调度)
 * @param   now: 当前系统 Tick (ms)
 * @param   registered: 4G 网络是否已附着
 * @param   mqtt: OneNET 平台是否已建立连接
 * @retval  1: 定位状态发生变动或请求开启扫描窗口; 0: 无变动
 * @note    【Wi-Fi 扫描安全调度机制】：
 *          由于 4G 模组在执行 Wi-Fi 探针扫描 (AT+QWIFISCAN) 时需要切换射频通道，
 *          耗时约 2~4 秒且期间无法收发 LTE 数据。因此，必须在 GNSS 超过 45 秒未定位、
 *          网络稳定在线超过 20 秒且满足冷却间隔 (默认 3 分钟) 的前提下，
 *          先向通信任务申请传输窗口 (window_requested)，待通信任务确认避开 MQTT 上报期后再执行扫描。
 */
int location_modem_update(uint32_t now, int registered, int mqtt)
{
    int online = registered && mqtt;
    int changed = location_update(&service, now);
    int request = 0;

    if (online && !online_before)
        online_since = now;
    online_before = (uint8_t)online;

    if (!online)
        window_ready = 0;

    /* HTTP LBS 查询超时判定 (20 秒或重试 3 次后宣告失败) */
    if (query_source && !active && (now - query_tick >= 20000U || (attempt >= 3 && !next_action)))
    {
        if (query_source == LOC_WIFI)
            wifi_failed(now);
        else
            service.status.cell = LOC_FAILED;
        query_source = 0;
        next_action = 0;
    }

    /* 观测数据生存期超时淘汰 (超过 25 秒未发送成功则作废) */
    if (observation_source && epoch_now(now) > minimum_epoch + 25U)
    {
        if (observation_source == LOC_WIFI)
            wifi_failed(now);
        else
            service.status.cell = LOC_FAILED;
        observation_source = 0;
        observation[0] = 0;
    }

    /* 判断是否需要且允许触发 Wi-Fi 探针扫描以辅助室内定位 */
    if (online && https_ready && has_clock && !observation_source && !query_source &&
        service.status.wifi >= LOC_READY && service.status.wifi != LOC_UNSUPPORTED &&
        now - service.last_good >= 45000U && now - online_since >= 20000U &&
        iot_due(now, next_wifi) && !window_requested && !active)
    {
        window_requested = 1;
        window_ready = 0;
        service.status.wifi = LOC_BUSY;
        request = 1;
    }

    service.status.wifi_wait_s = iot_due(now, next_wifi) ? 0 : (next_wifi - now + 999) / 1000;
    service.status.clock_utc = epoch_now(now);

    /* 同步全局快照状态 */
    iot_state_location(&service.result, &service.status);

    return changed || request;
}

static int form(int n, size_t size)
{
    return n > 0 && (size_t)n < size;
}

/**
 * @brief   生成模组在当前定位阶段待发送的 AT 指令
 * @param   now: 当前系统 Tick (ms)
 * @param   online: 设备当前是否联网在线
 * @param   can_scan: 通信业务当前是否允许执行 Wi-Fi 扫描
 * @param[out] out: 输出 AT 指令字符串缓冲区
 * @param   size: 缓冲区最大容量
 * @param[out] expect: 期望的响应类型
 * @param[out] timeout: 超时时限 (ms)
 * @retval  1: 成功生成一条待发指令; 0: 当前无待发指令
 */
int location_modem_command(uint32_t now, int online, int can_scan, char *out, size_t size,
                           eg_expect_t *expect, uint32_t *timeout)
{
    unsigned action = next_action;
    int formed = 1;

    if (active || !iot_due(now, quiet_until))
        return 0;

    /* 状态机决策链：根据当前就绪状态决策下一步子动作 */
    if (!action)
    {
        if (probe < 4)
            action = A_CAP_NMEA + probe++;
        else if (!ssl_caps_read)
        {
            action = A_CAP_SSL;
            ssl_caps_read = 1;
        }
        else if (service.status.nmea == LOC_READY)
            action = A_NMEA_ENABLE;
        else if (online && service.status.https == LOC_READY && !https_ready)
            action = A_HTTP_CONTEXT;
        else if (online && has_clock < 2 && iot_due(now, next_ntp))
        {
            action = A_NTP;
            next_ntp = now + 300000U;
        }
        else if (online && iot_due(now, next_clock))
        {
            action = A_CLOCK;
            next_clock = now + 60000;
        }
        else if (online && query_source && now - query_tick < 20000 && attempt < 3 &&
                 now - query_tick >= (attempt == 0 ? 1000U : attempt == 1 ? 3000U : 7000U))
        {
            action = A_URL;
            attempt++;
        }
        else if (online && window_requested && window_ready && can_scan && !observation_source && !query_source)
            action = A_SCAN;
        else if (online && service.status.agnss >= LOC_READY && iot_due(now, next_agps) &&
                 (service.status.agnss == LOC_READY || now - service.last_good >= 120000))
            action = A_AGPS;
        else if (online && agps_read_supported && service.status.agnss >= LOC_READY &&
                 now - service.last_good >= 120000U && iot_due(now, next_agps_check))
            action = A_AGPS_STATUS;
        else if (online && !observation_source && !query_source && service.status.cell != LOC_UNSUPPORTED &&
                 iot_due(now, next_cell) && (cell_changed || service.status.cell == LOC_UNKNOWN || service.gnss_hdop > 300 || service.result.source != LOC_GNSS || !service.result.valid))
        {
            action = A_CELL;
            next_cell = now + 30000;
            cell_changed = 0;
        }
        else if (service.status.nmea == LOC_OK && iot_due(now, next_diag))
        {
            action = A_GGA;
            next_diag = now + 5000;
        }
        else
            return 0;
    }

    next_action = 0;
    *expect = EG_EXPECT_OK;
    *timeout = 2000;

    switch (action)
    {
    case A_CAP_NMEA:
        strcpy(out, "AT+QGPSCFG=?");
        break;
    case A_CAP_AGPS:
        strcpy(out, "AT+QAGPS=?");
        break;
    case A_CAP_WIFI:
        strcpy(out, "AT+QWIFISCAN=?");
        break;
    case A_CAP_HTTP:
        strcpy(out, "AT+QHTTPGET=?");
        break;
    case A_CAP_SSL:
        strcpy(out, "AT+QSSLCFG=?");
        break;
    case A_NMEA_ENABLE:
        strcpy(out, "AT+QGPSCFG=\"nmeasrc\",1");
        break;
    case A_CONSTELLATIONS:
        strcpy(out, "AT+QGPSCFG=\"gnssconfig\"");
        break;
    case A_CLOCK:
        strcpy(out, "AT+CCLK?");
        break;
    case A_NTP:
        strcpy(out, "AT+QNTP=1,\"ntp.aliyun.com\",123,1");
        ntp_received = 0;
        *expect = EG_EXPECT_NTP;
        *timeout = 10000;
        break;
    case A_CELL:
        memset(&cell, 0, sizeof(cell));
        strcpy(out, "AT+QENG=\"servingcell\"");
        break;
    case A_GGA:
        strcpy(out, "AT+QGPSGNMEA=\"GGA\"");
        break;
    case A_GSV:
        strcpy(out, "AT+QGPSGNMEA=\"GSV\"");
        location_diagnostics_reset(&service.status);
        break;
    case A_AGPS:
        strcpy(out, "AT+QAGPS=1");
        service.status.agnss = LOC_BUSY;
        *timeout = 5000;
        break;
    case A_AGPS_STATUS:
        strcpy(out, "AT+QAGPS?");
        agps_enabled = -1;
        next_agps_check = now + 120000U;
        break;
    case A_SCAN:
        ap_count = 0;
        window_requested = window_ready = 0;
        service.status.wifi = LOC_BUSY;
        /* 发起 Wi-Fi 扫描，最大超时 12s，全信道，每信道最多探测 5 个 AP */
        strcpy(out, "AT+QWIFISCAN=12000,1,6,5,1");
        *expect = EG_EXPECT_SCAN;
        *timeout = 15000;
        next_wifi = now + 180000;
        minimum_epoch = epoch_now(now);
        break;
    case A_HTTP_CONTEXT:
        strcpy(out, "AT+QHTTPCFG=\"contextid\",1");
        break;
    case A_HTTP_HEADER:
        strcpy(out, "AT+QHTTPCFG=\"requestheader\",1");
        break;
    case A_HTTP_RESPONSE:
        strcpy(out, "AT+QHTTPCFG=\"responseheader\",0");
        break;
    case A_HTTP_SSL:
        strcpy(out, "AT+QHTTPCFG=\"sslctxid\",1");
        break;
    case A_CA_DELETE:
        strcpy(out, "AT+QFDEL=\"UFS:fieldlink-ca.pem\"");
        break;
    case A_CA_UPLOAD:
        formed = form(snprintf(out, size, "AT+QFUPL=\"UFS:fieldlink-ca.pem\",%u,5", (unsigned)(sizeof(location_ca) - 1)), size);
        *expect = EG_EXPECT_CONNECT;
        *timeout = 7000;
        break;
    case A_SSL_CA:
        strcpy(out, "AT+QSSLCFG=\"cacert\",1,\"UFS:fieldlink-ca.pem\"");
        break;
    case A_SSL_VERIFY:
        strcpy(out, "AT+QSSLCFG=\"seclevel\",1,1");
        break;
    case A_SSL_HOST:
        strcpy(out, "AT+QSSLCFG=\"checkhost\",1,1");
        break;
    case A_SSL_VERSION:
        strcpy(out, "AT+QSSLCFG=\"sslversion\",1,3");
        break;
    case A_SSL_SNI:
        strcpy(out, "AT+QSSLCFG=\"sni\",1,1");
        break;
    case A_URL:
        formed = form(snprintf(url, sizeof(url), "https://iot-api.heclouds.com/fuse-lbs/%s?product_id=%s&device_name=%s",
                               query_source == LOC_WIFI ? "latest-wifi-location" : "latest-location", CLOUD_PRODUCT_ID, CLOUD_DEVICE_NAME), sizeof(url));
        formed = formed && form(snprintf(header, sizeof(header), "GET /fuse-lbs/%s?product_id=%s&device_name=%s HTTP/1.1\r\nHost: iot-api.heclouds.com\r\nAuthorization: %s\r\nConnection: close\r\n\r\n",
                                         query_source == LOC_WIFI ? "latest-wifi-location" : "latest-location", CLOUD_PRODUCT_ID, CLOUD_DEVICE_NAME, CLOUD_TOKEN), sizeof(header));
        formed = formed && form(snprintf(out, size, "AT+QHTTPURL=%u,5", (unsigned)strlen(url)), size);
        *expect = EG_EXPECT_CONNECT;
        *timeout = 6000;
        break;
    case A_GET:
        formed = form(snprintf(out, size, "AT+QHTTPGET=5,%u,5", (unsigned)strlen(header)), size);
        *expect = EG_EXPECT_CONNECT;
        *timeout = 6000;
        break;
    case A_READ:
        body[0] = 0;
        body_discard = 0;
        strcpy(out, "AT+QHTTPREAD=5");
        *expect = EG_EXPECT_HTTP_READ;
        *timeout = 6000;
        break;
    default:
        return 0;
    }

    if (!formed)
    {
        service.status.https = LOC_FAILED;
        query_source = 0;
        return 0;
    }

    active = action;
    return 1;
}

/**
 * @brief   向定位状态机送入模组返回的单行响应文本以供解析
 * @param   line: AT 响应单行文本
 * @param   now: 当前系统 Tick (ms)
 * @note    【Wi-Fi 强信号维护排序算法】：
 *          在 A_SCAN 阶段，对返回的每一个有效热点，检查是否在当前列表内；
 *          若已存在则更新为更大 RSSI；若不存在且不满 6 个直接加入；
 *          若已满 6 个，找出信号最差 (RSSI 最小) 的热点，若新热点更强则替换淘汰，
 *          最终确保送入 OneNET LBS 的 6 个热点代表周边定位信噪比最高的基准点。
 */
void location_modem_line(const char *line, uint32_t now)
{
    if (!active)
        return;

    if (active == A_CAP_SSL && !strncmp(line, "+QSSLCFG:", 9) && strstr(line, "\"checkhost\""))
        hostname_supported = 1;

    if (active == A_GGA || active == A_GSV)
        (void)location_nmea(&service.status, line);
    else if (active == A_CELL)
        (void)location_cell_parse(line, &cell);
    else if (active == A_AGPS_STATUS)
    {
        int enabled;
        if (sscanf(line, "+QAGPS: %d", &enabled) == 1 && (enabled == 0 || enabled == 1))
            agps_enabled = enabled;
    }
    else if (active == A_CLOCK || active == A_NTP)
    {
        unsigned y, m, d, h, mi, se;
        int zone;
        char utc[21];
        int n = active == A_CLOCK ? sscanf(line, "+CCLK: \"%u/%u/%u,%u:%u:%u%d", &y, &m, &d, &h, &mi, &se, &zone) :
                                    sscanf(line, "+QNTP: 0, \"%u/%u/%u,%u:%u:%u%d", &y, &m, &d, &h, &mi, &se, &zone);

        if (n == 7 && y < 100)
            y += 2000;

        if (n == 7 && y >= 2000 && y <= 2099 && zone >= -48 && zone <= 56)
        {
            uint32_t e;
            snprintf(utc, sizeof(utc), "%04u-%02u-%02uT%02u:%02u:%02uZ", y, m, d, h, mi, se);
            e = location_utc_epoch(utc);
            if (e && has_clock < (active == A_NTP ? 3 : 2))
            {
                /* QNTP 返回的是 UTC 日历字段 + 本地时区后缀；CCLK 返回的是本地时间字段 */
                clock_epoch = active == A_NTP ? e : (uint32_t)((int64_t)e - zone * 900);
                clock_tick = now;
                has_clock = active == A_NTP ? 2 : 1;
                if (active == A_NTP)
                    ntp_received = 1;
            }
        }
    }
    else if (active == A_SCAN)
    {
        location_ap_t ap;
        if (location_wifi_parse(line, &ap))
        {
            unsigned i;
            for (i = 0; i < ap_count; i++)
            {
                if (!strcmp(aps[i].mac, ap.mac))
                    break;
            }
            if (i < ap_count)
            {
                if (ap.rssi > aps[i].rssi)
                    aps[i] = ap;
            }
            else if (ap_count < 6)
            {
                aps[ap_count++] = ap;
            }
            else
            {
                /* 查找当前 6 个中最差的热点进行淘汰替换 */
                unsigned worst = 0;
                for (i = 1; i < 6; i++)
                {
                    if (aps[i].rssi < aps[worst].rssi)
                        worst = i;
                }
                if (ap.rssi > aps[worst].rssi)
                    aps[worst] = ap;
            }
        }
    }
    else if (active == A_READ && !body_discard && (line[0] == '{' || body[0]) &&
             strcmp(line, "OK") && strcmp(line, "CONNECT") && strncmp(line, "+QHTTPREAD:", 11) && strncmp(line, "+QMT", 4))
    {
        /* 组装 OneNET 返回的 JSON 响应体内容 */
        size_t len = strlen(body), n = strlen(line);
        if (len + n < sizeof(body))
            memcpy(body + len, line, n + 1);
        else
        {
            body[0] = 0;
            body_discard = 1;
        }
    }
}

/**
 * @brief   标记 Wi-Fi 探针定位失败并执行退避延时
 * @param   now: 当前系统 Tick (ms)
 */
static void wifi_failed(uint32_t now)
{
    static const uint32_t delay[] = {300000, 600000, 1800000};
    service.status.wifi = LOC_FAILED;
    next_wifi = now + delay[wifi_fail < 2 ? wifi_fail++ : 2];
}

/**
 * @brief   通知定位适配器当前执行的 AT 指令事务已结束
 * @param   ok: 1: 模组返回预期成功结果 (如 OK / 收到应答); 0: 指令超时或报错
 * @param   now: 当前系统 Tick (ms)
 */
void location_modem_complete(int ok, uint32_t now)
{
    unsigned action = active;
    active = 0;
    data_pending = 0;

    if (!ok && action != A_CA_DELETE)
        service.status.failed_action = (uint8_t)action;

    if (action >= A_CAP_NMEA && action <= A_CAP_HTTP)
    {
        uint8_t *status = action == A_CAP_NMEA ? &service.status.nmea :
                          action == A_CAP_AGPS ? &service.status.agnss :
                          action == A_CAP_WIFI ? &service.status.wifi : &service.status.https;
        *status = ok ? LOC_READY : LOC_UNSUPPORTED;
        return;
    }

    switch (action)
    {
    case A_CAP_SSL:
        service.status.hostname_check = ok ? (hostname_supported ? LOC_READY : LOC_UNSUPPORTED) : LOC_UNKNOWN;
        break;
    case A_NMEA_ENABLE:
        service.status.nmea = ok ? LOC_OK : LOC_UNSUPPORTED;
        if (ok)
            next_action = A_CONSTELLATIONS;
        break;
    case A_CONSTELLATIONS:
        break;
    case A_GGA:
        if (ok || service.status.nmea == LOC_OK)
            next_action = A_GSV;
        break;
    case A_GSV:
        break;
    case A_AGPS:
    {
        static const uint32_t delay[] = {300000, 1800000, 3600000};
        service.status.agnss = ok ? LOC_OK : LOC_FAILED;
        next_agps = now + (ok ? 21600000U : delay[agps_fail < 2 ? agps_fail++ : 2]);
        if (ok)
            agps_fail = 0;
        break;
    }
    case A_AGPS_STATUS:
        if (!ok)
            agps_read_supported = 0;
        else if (agps_enabled >= 0)
            service.status.agnss = agps_enabled ? LOC_OK : LOC_FAILED;
        break;
    case A_CELL:
        service.status.cell = ok && cell.valid ? LOC_READY : ok ? LOC_FAILED : LOC_UNSUPPORTED;
        if (ok && cell.valid && https_ready && has_clock)
        {
            /* 组装基站观测 JSON 片段 */
            snprintf(observation, sizeof(observation), ",\"$OneNET_LBS\":{\"value\":[{\"mcc\":%lu,\"mnc\":%lu,\"lac\":%lu,\"cid\":%lu,\"networkType\":5,\"ss\":%d,\"flag\":10}]}",
                     (unsigned long)cell.mcc, (unsigned long)cell.mnc, (unsigned long)cell.tac, (unsigned long)cell.cid, cell.rssi);
            observation_source = LOC_CELL;
            minimum_epoch = epoch_now(now);
        }
        break;
    case A_SCAN:
        quiet_until = now + 2000U;
        if (ok && ap_count >= 2 && https_ready && has_clock)
        {
            /* 组装 Wi-Fi 探针热点 MAC 集合 JSON 片段 */
            size_t used = (size_t)snprintf(observation, sizeof(observation), ",\"$OneNET_LBS_WIFI\":{\"value\":{\"macs\":\"");
            for (unsigned i = 0; i < ap_count; i++)
                used += (size_t)snprintf(observation + used, sizeof(observation) - used, "%s%s,%d", i ? "|" : "", aps[i].mac, aps[i].rssi);
            snprintf(observation + used, sizeof(observation) - used, "\"}}");
            observation_source = LOC_WIFI;
            service.status.wifi = LOC_READY;
            wifi_fail = 0;
        }
        else
        {
            wifi_failed(now);
        }
        break;
    case A_CA_DELETE:
        next_action = A_CA_UPLOAD;
        break;
    case A_CA_UPLOAD:
    case A_URL:
    case A_GET:
        if (ok)
        {
            active = action == A_CA_UPLOAD ? A_CA_DATA : action == A_URL ? A_URL_DATA : A_GET_DATA;
            data_pending = 1;
        }
        else if (action == A_CA_UPLOAD)
            service.status.https = LOC_FAILED;
        break;
    case A_CA_DATA:
        if (ok)
            next_action = A_SSL_CA;
        else
            service.status.https = LOC_FAILED;
        break;
    case A_SSL_HOST:
        service.status.hostname_check = ok ? LOC_OK : LOC_UNSUPPORTED;
        next_action = A_SSL_VERSION;
        service.status.failed_action = 0;
        break;
    case A_SSL_VERIFY:
        if (ok)
            next_action = service.status.hostname_check == LOC_UNSUPPORTED ? A_SSL_VERSION : A_SSL_HOST;
        else
            service.status.https = LOC_FAILED;
        break;
    case A_NTP:
        if (ok && ntp_received)
            next_ntp = now + 21600000U;
        break;
    case A_URL_DATA:
        if (ok)
            next_action = A_GET;
        break;
    case A_GET_DATA:
        if (ok)
            next_action = A_READ;
        break;
    case A_READ:
        if (ok && !body_discard && query_source)
        {
            int32_t lat, lon, accuracy;
            char utc[21];
            uint32_t stamp = 0, current = epoch_now(now);
            int parsed = location_lbs_parse(body, query_source, minimum_epoch, current, &lat, &lon, &accuracy, utc, &stamp);
            int accepted = parsed && stamp > last_result[query_source];

            (void)console_printf("[LBS] source=%u accepted=%d parsed=%d stamp=%lu min=%lu now=%lu previous=%lu\r\n",
                                 query_source, accepted, parsed, (unsigned long)stamp, (unsigned long)minimum_epoch,
                                 (unsigned long)current, (unsigned long)last_result[query_source]);

            if (accepted)
            {
                uint32_t age = current > stamp ? current - stamp : 0;
                location_network_fix(&service, query_source, lat, lon, accuracy, utc, now - age * 1000U);
                last_result[query_source] = stamp;
                if (query_source == LOC_WIFI)
                    service.status.wifi = LOC_OK;
                else
                    service.status.cell = LOC_OK;
                query_source = 0;
            }
        }
        break;
    default:
        if (action >= A_HTTP_CONTEXT && action <= A_SSL_SNI)
        {
            if (!ok)
            {
                service.status.https = LOC_FAILED;
                query_source = 0;
                observation_source = 0;
                observation[0] = 0;
            }
            else if (action == A_SSL_SNI)
            {
                https_ready = 1;
                service.status.https = LOC_OK;
            }
            else
                next_action = action + 1;
        }
        break;
    }

    if (query_source && (now - query_tick >= 20000 || (attempt >= 3 && !next_action)))
    {
        if (query_source == LOC_WIFI)
            wifi_failed(now);
        else
            service.status.cell = LOC_FAILED;
        query_source = 0;
    }
}

/**
 * @brief   获取当前待发送给模组的数据流 (证书、URL 或 HTTP 请求头)
 */
const char *location_modem_data(size_t *length, eg_expect_t *expect)
{
    const char *data;
    if (!data_pending)
        return NULL;
    data_pending = 0;
    data = active == A_CA_DATA ? location_ca : active == A_URL_DATA ? url : header;
    *length = strlen(data);
    *expect = active == A_GET_DATA ? EG_EXPECT_HTTP_GET : EG_EXPECT_OK;
    return data;
}

/**
 * @brief   向待上报 OneNET 的 MQTT 物模型 JSON 中追加网络定位观测数据 (基站/WiFi)
 */
int location_modem_append(char *payload, size_t size)
{
    size_t n = strlen(payload), more = strlen(observation);
    if (!observation_source)
        return 1;
    if (n < 2 || n + more >= size)
        return 0;
    memcpy(payload + n - 2, observation, more);
    memcpy(payload + n - 2 + more, "}}", 3);
    return 1;
}

/**
 * @brief   记录物模型定位属性已通过 MQTT 成功发出的事务
 */
void location_modem_posted(uint32_t id, uint32_t now)
{
    (void)now;
    posted_id = id;
    posted_source = observation_source;
    posted_minimum = minimum_epoch;
    if (window_requested)
        window_id = id;
}

/**
 * @brief   通知定位适配器 OneNET 平台对上述属性上报的应答确认 (ACK)
 */
void location_modem_ack(uint32_t id, int ok, uint32_t now)
{
    if (id == window_id)
    {
        window_ready = (uint8_t)ok;
        window_id = 0;
        if (!ok)
            window_requested = 0;
    }
    if (id != posted_id)
        return;
    posted_id = 0;
    if (ok && posted_source)
    {
        query_source = posted_source;
        query_tick = now;
        minimum_epoch = posted_minimum;
        attempt = 0;
        observation_source = 0;
        observation[0] = 0;
    }
    posted_source = 0;
}

int location_modem_scanning(void)
{
    return active == A_SCAN;
}

int location_modem_observation_pending(void)
{
    return observation_source != 0;
}

void location_modem_no_fix(void)
{
    service.good_count = 0;
    service.status.phase = 1;
    service.candidates[LOC_GNSS].valid = 0;
}

/**
 * @brief   处理网络注册上报事件 (+CREG / +CEREG URC)
 * @note    监测基站 TAC / CID 变更，检测到越区切换时立即触发重新提取服务基站
 */
void location_modem_registration(const char *line, uint32_t now)
{
    const char *p = strchr(line, '"');
    unsigned tac, cid;

    if (!p || sscanf(p, "\"%x\",\"%x\"", &tac, &cid) != 2 || !cid || tac > 65535 || cid > 0xFFFFFFFU)
        return;

    if (serving_cid && (serving_cid != cid || serving_tac != tac))
    {
        next_cell = now;
        cell_changed = 1;
        service.candidates[LOC_CELL].valid = 0;
    }

    serving_cid = cid;
    serving_tac = tac;
}

int location_modem_expired(uint32_t now)
{
    return query_source && active >= A_URL && now - query_tick >= 20000U;
}

/**
 * @brief   取消或打断当前定位网络事务
 * @param   now: 当前系统 Tick (ms)
 */
void location_modem_cancel(uint32_t now)
{
    if (active == A_SCAN || query_source == LOC_WIFI)
        wifi_failed(now);
    else if (query_source == LOC_CELL)
        service.status.cell = LOC_FAILED;

    if (active >= A_CAP_NMEA && active <= A_CAP_HTTP && probe)
        probe--;
    if (active >= A_HTTP_CONTEXT && active <= A_SSL_SNI && !https_ready)
        service.status.https = LOC_READY;
    if (active == A_AGPS)
    {
        service.status.agnss = LOC_FAILED;
        next_agps = now + 300000U;
    }

    active = next_action = data_pending = query_source = attempt = 0;
    window_requested = window_ready = window_id = posted_id = posted_source = 0;
    body[0] = 0;
    quiet_until = now + 2000U;
}
