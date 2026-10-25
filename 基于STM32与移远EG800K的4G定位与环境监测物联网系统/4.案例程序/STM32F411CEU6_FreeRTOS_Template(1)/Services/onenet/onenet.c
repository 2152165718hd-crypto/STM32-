/**
 * ******************************************************************************
 * @file    onenet.c
 * @brief   中移物联网 OneNET Studio 物模型协议与 JSON 报文编解码实现文件
 *          - 实现 OneNET 17 项物模型属性上报 JSON 组包
 *          - 实现毫摄氏度/毫湿度至平台 0.01 精度步长的防溢出四舍五入算法
 *          - 实现纯 C 递归下降轻量级 JSON 语法校验器 (零动态内存开销)
 *          - 实现 jsmn 单根对象 Token 解析与字段快速安全提取
 *          - 实现属性设置请求解析 (thing/property/set) 与应答组包 (set_reply)
 * ******************************************************************************
 */

#include "onenet/onenet.h"
#include "iot_support/iot_util.h"
#include "app_config.h"
#include <stdio.h>
#include <string.h>
#include <stdarg.h>

#define JSMN_STATIC
#define JSMN_STRICT
#define JSMN_PARENT_LINKS
#include "jsmn.h"

/**
 * @brief   向输出缓冲区安全追加格式化字符串
 * @param[out] out: 目标字符串缓冲区
 * @param   capacity: 缓冲区总容量
 * @param[in,out] used: 当前已使用字节数偏移指针
 * @param   fmt: 格式化模板字符串
 * @retval  1: 追加成功且未截断; 0: 缓冲区容量不足溢出
 */
static int append(char *out, size_t capacity, size_t *used, const char *fmt, ...)
{
    int n;
    va_list args;

    if (*used >= capacity)
        return 0;

    va_start(args, fmt);
    n = vsnprintf(out + *used, capacity - *used, fmt, args);
    va_end(args);

    if (n < 0 || (size_t)n >= capacity - *used)
        return 0;

    *used += (size_t)n;
    return 1;
}

/**
 * @brief   将 1/1000 精度 (milli) 的定点整数四舍五入为 1/100 精度 (centi) 的定点整数
 * @param   value: 毫级定点数 (例如 25486 代表 25.486°C, -12578 代表 -12.578°C)
 * @retval  厘级定点数 (例如 2549 代表 25.49°C, -1258 代表 -12.58°C)
 * @note    【OneNET 平台 0.01 步长规则适配与防溢出舍入算法】：
 *          1. OneNET Studio 物模型规范定义温度与湿度的步长 (Step) 为 0.01。若上报如 "25.123" 的三位小数，
 *             平台数据校验引擎将直接拒绝并返回 code=400 错误。
 *          2. 传统舍入 `(value + 5) / 10` 在处理负数时会产生方向性偏置 (例如 -5 / 10 = 0，变成向零舍入)，
 *             且在 value 接近 INT32_MAX 时执行 `+ 5` 会发生整型有符号溢出未定义行为。
 *          3. 算法先取余数 `remainder = value % 10`，除以 10 后仅依据余数绝对值是否 >= 5 补偿 +/-1，
 *             严格保证正负对称的四舍五入 (Half-up / Half-down)，且无任何整型溢出风险。
 */
static int32_t centi_from_milli(int32_t value)
{
    int32_t remainder = value % 10;
    return value / 10 + (remainder >= 5 ? 1 : (remainder <= -5 ? -1 : 0));
}

/**
 * @brief   生成 OneNET Studio 物模型属性上报 JSON 报文
 * @param[out] out: 目标输出缓冲区首地址
 * @param   capacity: 缓冲区最大容量
 * @param   id: 消息事务流水号 ID
 * @param   s: 系统当前全局状态快照
 * @retval  1: 生成成功且未溢出; 0: 容量不足或定点数转换失败
 * @note    【物模型报文结构 ($sys/{pid}/{device}/thing/property/post)】：
 *          {
 *            "id": "1",
 *            "version": "1.0",
 *            "params": {
 *              "sensor_valid": {"value": true},
 *              "temperature": {"value": 25.49},
 *              "humidity": {"value": 60.12},
 *              "location": {"value": {...}},
 *              "gnss_status": {"value": {...}}
 *            }
 *          }
 */
int onenet_make_post(char *out, size_t capacity, uint32_t id, const iot_snapshot_t *s)
{
    size_t n = 0;
    char a[24], b[24];

    /* 组装基础网络状态与上报周期属性 */
    if (!append(
            out, capacity, &n,
            "{\"id\":\"%lu\",\"version\":\"1.0\",\"params\":{\"sensor_valid\":{\"value\":%s},"
            "\"gnss_valid\":{\"value\":%s},\"csq\":{\"value\":%u},\"network_registered\":{"
            "\"value\":%s},\"mqtt_connected\":{\"value\":%s},\"report_interval\":{\"value\":%lu}",
            (unsigned long)id, s->sensor_valid ? "true" : "false", s->gnss_valid ? "true" : "false",
            (unsigned)s->csq, s->network_registered ? "true" : "false",
            s->mqtt_connected ? "true" : "false", (unsigned long)s->report_interval))
        return 0;

    /* 温湿度传感器属性 (仅在有效且新鲜时上报) */
    if (s->sensor_valid)
    {
        if (!iot_format_fixed(a, sizeof(a), centi_from_milli(s->temperature_milli), 2) ||
            !iot_format_fixed(b, sizeof(b), centi_from_milli(s->humidity_milli), 2) ||
            !append(out, capacity, &n,
                    ",\"temperature\":{\"value\":%s},\"humidity\":{\"value\":%s}", a, b))
            return 0;
    }

    /* GNSS 原始卫星解算属性 (仅在有效时上报) */
    if (s->gnss_valid)
    {
        if (!iot_format_fixed(a, sizeof(a), s->latitude_e7, 7) ||
            !iot_format_fixed(b, sizeof(b), s->longitude_e7, 7) ||
            !append(out, capacity, &n, ",\"latitude\":{\"value\":%s},\"longitude\":{\"value\":%s}",
                    a, b))
            return 0;

        if (!iot_format_fixed(a, sizeof(a), s->altitude_cm, 2) ||
            !iot_format_fixed(b, sizeof(b), s->speed_cms, 2) ||
            !append(out, capacity, &n,
                    ",\"altitude\":{\"value\":%s},\"speed\":{\"value\":%s},\"utc_time\":{\"value\":"
                    "\"%s\"}",
                    a, b, s->utc_time))
            return 0;
    }

    /* 多源融合定位结构体属性 (包含经纬度、来源标识、精度估计、时间戳及有效性) */
    if (!iot_format_fixed(a, sizeof(a), s->location.latitude_e7, 7) ||
        !iot_format_fixed(b, sizeof(b), s->location.longitude_e7, 7) ||
        !append(out, capacity, &n,
                ",\"location\":{\"value\":{\"latitude\":%s,\"longitude\":%s,\"valid\":%s,"
                "\"source\":%u,\"accuracy_m\":%ld,\"accuracy_estimated\":%s,\"sampled_at\":\"%s\","
                "\"age_s\":%lu,\"max_age_s\":%lu,\"sequence\":%lu,\"coordinate_system\":\"WGS84\"}}",
                a, b, s->location.valid ? "true" : "false", s->location.source,
                (long)(s->location.source ? s->location.accuracy_m : -1), s->location.accuracy_estimated ? "true" : "false",
                s->location.sampled_at, (unsigned long)s->location.age_s,
                (unsigned long)(s->location.ttl_ms / 1000), (unsigned long)(s->location.sequence & 0x7FFFFFFFU)))
        return 0;

    /* 卫星搜星与定位系统运行诊断结构体属性 */
    if (s->gnss_status.hdop_centi < 0)
        strcpy(a, "-1");
    else
        iot_format_fixed(a, sizeof(a), s->gnss_status.hdop_centi, 2);

    return append(out, capacity, &n,
                  ",\"gnss_status\":{\"value\":{\"phase\":%u,\"satellites_used\":%d,\"satellites_visible\":%d,"
                  "\"hdop\":%s,\"cn0\":%d,\"search_s\":%lu,\"wifi_wait_s\":%lu,\"nmea\":%u,"
                  "\"constellations\":%u,\"agnss\":%u,\"wifi\":%u,\"cell\":%u,\"https\":%u}}}}",
                  s->gnss_status.phase, s->gnss_status.used, s->gnss_status.visible, a, s->gnss_status.cn0,
                  (unsigned long)s->gnss_status.search_s, (unsigned long)s->gnss_status.wifi_wait_s,
                  s->gnss_status.nmea, s->gnss_status.constellations, s->gnss_status.agnss,
                  s->gnss_status.wifi, s->gnss_status.cell, s->gnss_status.https);
}

/**
 * @brief   判断 Token 键名是否与指定字符串相符
 */
static int equals(const char *s, const jsmntok_t *t, const char *key)
{
    return t->type == JSMN_STRING && (size_t)(t->end - t->start) == strlen(key) &&
           !memcmp(s + t->start, key, strlen(key));
}

/**
 * @brief   安全解析 Token 中的无符号整型标量 (支持带引号字符串或纯数字字面量)
 */
static int scalar_uint(const char *s, const jsmntok_t *t, uint32_t *value)
{
    return (t->type == JSMN_STRING || t->type == JSMN_PRIMITIVE) &&
           iot_parse_uint(s + t->start, (size_t)(t->end - t->start), value);
}

/**
 * @brief   跳过空白字符 (空格、制表符、回车换行)
 */
static void whitespace(const char *s, size_t n, size_t *p)
{
    while (*p < n && (s[*p] == ' ' || s[*p] == '\t' || s[*p] == '\r' || s[*p] == '\n'))
        (*p)++;
}

/**
 * @brief   递归下降检查合法 JSON 字符串 (处理转义字符与 \\uXXXX Unicode 编码)
 */
static int json_string(const char *s, size_t n, size_t *p)
{
    if (*p >= n || s[(*p)++] != '"')
        return 0;

    while (*p < n)
    {
        unsigned char c = (unsigned char)s[(*p)++];
        if (c == '"')
            return 1;
        if (c < 32)
            return 0;   /* 严禁字符串中出现未转义的原始控制字符 */

        if (c == '\\')
        {
            if (*p >= n)
                return 0;
            c = (unsigned char)s[(*p)++];
            if (c == 'u')
            {
                /* 检查连续 4 位十六进制数 */
                for (unsigned i = 0; i < 4; i++)
                {
                    if (*p >= n)
                        return 0;
                    c = (unsigned char)s[(*p)++];
                    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
                          (c >= 'A' && c <= 'F')))
                        return 0;
                }
            }
            else if (c != '"' && c != '\\' && c != '/' && c != 'b' && c != 'f' && c != 'n' &&
                     c != 'r' && c != 't')
            {
                return 0;   /* 非法转义符 */
            }
        }
    }
    return 0;
}

/**
 * @brief   递归下降语法分析器：检查任意 JSON 值 (对象、数组、数字、布尔、null、字符串)
 * @param   s: 文本指针
 * @param   n: 总长度
 * @param[in,out] p: 扫描游标偏移
 * @param   depth: 当前递归嵌套深度 (防止恶意构造深度递归爆栈，最大限制 16 层)
 * @retval  1: 语法严格合法; 0: 语法错误
 * @note    【严格语法防御】：
 *          - 严禁结尾出现悬挂逗号 (Trailing Comma, 如 `{"a": 1,}`);
 *          - 严禁键名缺少引号；
 *          - 严禁数字前导 0 (除单独的 0 以外)。
 */
static int json_value(const char *s, size_t n, size_t *p, unsigned depth)
{
    size_t start;
    char close;
    int object;

    whitespace(s, n, p);
    if (*p >= n || depth > 16)
        return 0;

    if (s[*p] == '"')
        return json_string(s, n, p);

    /* 解析 JSON 容器 (对象 '{' 或 数组 '[') */
    if (s[*p] == '{' || s[*p] == '[')
    {
        object = s[(*p)++] == '{';
        close = object ? '}' : ']';
        whitespace(s, n, p);
        if (*p < n && s[*p] == close)
        {
            (*p)++;
            return 1;
        }

        for (;;)
        {
            if (object)
            {
                if (!json_string(s, n, p))
                    return 0;
                whitespace(s, n, p);
                if (*p >= n || s[(*p)++] != ':')
                    return 0;
            }

            if (!json_value(s, n, p, depth + 1))
                return 0;

            whitespace(s, n, p);
            if (*p >= n)
                return 0;

            if (s[*p] == close)
            {
                (*p)++;
                return 1;
            }

            if (s[(*p)++] != ',')
                return 0;

            whitespace(s, n, p);
        }
    }

    start = *p;
    /* 解析字面量: true, false, null */
    if (n - start >= 4 && (!memcmp(s + start, "true", 4) || !memcmp(s + start, "null", 4)))
    {
        *p += 4;
        return 1;
    }
    if (n - start >= 5 && !memcmp(s + start, "false", 5))
    {
        *p += 5;
        return 1;
    }

    /* 解析数字 (支持负号、小数与科学计数法) */
    if (s[*p] == '-')
        (*p)++;
    if (*p >= n)
        return 0;

    if (s[*p] == '0')
        (*p)++;
    else
    {
        if (s[*p] < '1' || s[*p] > '9')
            return 0;
        while (*p < n && s[*p] >= '0' && s[*p] <= '9')
            (*p)++;
    }

    if (*p < n && s[*p] == '.')
    {
        (*p)++;
        start = *p;
        while (*p < n && s[*p] >= '0' && s[*p] <= '9')
            (*p)++;
        if (start == *p)
            return 0;
    }

    if (*p < n && (s[*p] == 'e' || s[*p] == 'E'))
    {
        (*p)++;
        if (*p < n && (s[*p] == '+' || s[*p] == '-'))
            (*p)++;
        start = *p;
        while (*p < n && s[*p] >= '0' && s[*p] <= '9')
            (*p)++;
        if (start == *p)
            return 0;
    }

    return 1;
}

/**
 * @brief   严格检查 JSON 文本的语法结构合法性
 * @param   s: 待检验文本首地址
 * @param   n: 字节长度
 * @retval  1: 合法; 0: 非法
 */
int onenet_json_valid(const char *s, size_t n)
{
    size_t position = 0;
    if (!s || !json_value(s, n, &position, 0))
        return 0;
    whitespace(s, n, &position);
    return position == n;
}

/**
 * @brief   对输入的 JSON 执行语法检验并提取 jsmn 词法 Token
 * @param   s: JSON 文本
 * @param   n: 文本长度
 * @param[out] t: Token 数组
 * @param   count: Token 数组容量
 * @retval  Token 数量 (>0 代表成功); 0: 语法错误或非单根对象
 */
static int parse(const char *s, size_t n, jsmntok_t *t, size_t count)
{
    jsmn_parser parser;
    int result;
    size_t position = 0;

    if (!s || !json_value(s, n, &position, 0))
        return 0;

    whitespace(s, n, &position);
    if (position != n)
        return 0;

    jsmn_init(&parser);
    result = jsmn_parse(&parser, s, n, t, (unsigned)count);
    if (result < 1 || t[0].type != JSMN_OBJECT)
        return 0;

    /* 严格保证协议帧中只包含一个顶层根对象，杜绝拼接多根报文攻击 */
    for (int i = 1; i < result; i++)
    {
        if (t[i].parent < 0)
            return 0;
    }

    for (size_t i = (size_t)t[0].end; i < n; i++)
    {
        if (s[i] != ' ' && s[i] != '\r' && s[i] != '\n' && s[i] != '\t')
            return 0;
    }

    return result;
}

/**
 * @brief   解析云端下发的物模型属性设置报文 (thing/property/set)
 * @param   s: JSON 报文字符串
 * @param   n: 报文长度
 * @param[out] id: 输出原始请求 ID 标量 (保留原引号格式)
 * @param   capacity: id 缓冲区容量
 * @param[out] interval: 解析出的目标上报周期 (秒)
 * @retval  200: 解析成功且在合法范围 [1, 3600] 秒内; 400: 格式错误或参数超界
 * @note    【解析流程】：
 *          1. 调用 parse() 进行严格语法检查与词法分词；
 *          2. 提取 "id" 字段原始标量文本 (无论云端发送的是字符串 "123" 还是纯数字 123 均完整保留)；
 *          3. 提取 "params" 对象下的 "report_interval" 属性；
 *          4. 校验周期是否在 [IOT_REPORT_MIN_S, IOT_REPORT_MAX_S] (1~3600 秒) 范围内。
 */
int onenet_parse_set(const char *s, size_t n, char *id, size_t capacity, uint32_t *interval)
{
    jsmntok_t t[64];
    int count, id_token = -1, params = -1, seen = 0;
    uint32_t result;

    if (!id || !capacity || !interval)
        return 400;

    id[0] = 0;
    count = parse(s, n, t, 64);
    if (!count)
        return 400;

    /* 检索根级 "id" 与 "params" */
    for (int i = 1; i < count; i++)
    {
        if (t[i].parent == 0 && t[i].type == JSMN_STRING)
        {
            if (equals(s, &t[i], "id"))
            {
                if (id_token >= 0)
                    return 400;
                id_token = i + 1;
            }
            if (equals(s, &t[i], "params"))
            {
                if (params >= 0)
                    return 400;
                params = i + 1;
            }
        }
    }

    if (id_token < 0 || id_token >= count)
        return 400;

    /* 保留原样标量引号 */
    jsmntok_t *it = &t[id_token];
    int first = it->start, last = it->end;
    if (it->type == JSMN_STRING)
    {
        first--;
        last++;
    }
    else if (it->type != JSMN_PRIMITIVE || !scalar_uint(s, it, &result))
    {
        return 400;
    }

    if (last <= first || (size_t)(last - first) >= capacity)
        return 400;

    memcpy(id, s + first, (size_t)(last - first));
    id[last - first] = 0;

    /* 检查 "params" 对象中的 report_interval */
    if (params < 0 || params >= count || t[params].type != JSMN_OBJECT || t[params].size != 1)
        return 400;

    for (int i = params + 1; i < count; i++)
    {
        if (t[i].parent == params)
        {
            if (seen || !equals(s, &t[i], "report_interval") || i + 1 >= count ||
                t[i + 1].type != JSMN_PRIMITIVE || !scalar_uint(s, &t[i + 1], &result))
                return 400;
            seen = 1;
        }
    }

    if (!seen || result < IOT_REPORT_MIN_S || result > IOT_REPORT_MAX_S)
        return 400;

    *interval = result;
    return 200;
}

/**
 * @brief   解析 OneNET 平台对属性上报的回执响应 (thing/property/post/reply)
 * @param   s: JSON 报文字符串
 * @param   n: 报文长度
 * @param[out] id: 输出对应的消息流水号 ID
 * @param[out] code: 输出平台业务返回码 (200 代表成功)
 * @retval  1: 解析成功; 0: 格式错误或缺失字段
 */
int onenet_parse_reply(const char *s, size_t n, uint32_t *id, uint32_t *code)
{
    jsmntok_t t[48];
    int count = parse(s, n, t, 48), have = 0;

    if (!count)
        return 0;

    for (int i = 1; i < count; i++)
    {
        if (t[i].parent == 0 && i + 1 < count)
        {
            if (equals(s, &t[i], "id"))
            {
                if (have & 1 || !scalar_uint(s, &t[i + 1], id))
                    return 0;
                have |= 1;
            }
            if (equals(s, &t[i], "code"))
            {
                if (have & 2 || !scalar_uint(s, &t[i + 1], code))
                    return 0;
                have |= 2;
            }
        }
    }

    return have == 3;
}

/**
 * @brief   生成属性设置应答确认报文 (thing/property/set_reply)
 * @param[out] out: 目标输出缓冲区首地址
 * @param   capacity: 缓冲区最大容量
 * @param   id: 对应的下发请求 ID 标量字符串
 * @param   code: 响应状态码 (200: 成功, 400: 参数非法拒绝)
 * @retval  1: 生成成功且未溢出; 0: 缓冲区容量不足
 */
int onenet_make_set_reply(char *out, size_t capacity, const char *id, unsigned code)
{
    int n;

    if (!id || !*id)
        return 0;

    n = snprintf(out, capacity, "{\"id\":%s,\"code\":%u,\"msg\":\"%s\"}", id, code,
                 code == 200 ? "success" : "invalid or unsaved configuration");

    return n > 0 && (size_t)n < capacity;
}
