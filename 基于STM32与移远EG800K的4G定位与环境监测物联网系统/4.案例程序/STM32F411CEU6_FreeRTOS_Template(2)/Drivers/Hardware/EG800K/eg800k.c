/**
 * ******************************************************************************
 * @file    eg800k.c
 * @brief   移远 EG800K LTE Cat.1 / GNSS 模组底层驱动实现文件
 *          - 实现流式字节接收、断行与跨行 JSON 括号深度追踪
 *          - 实现非阻塞 AT 指令事务状态机 (EG_EXPECT_xxx 与 EG_RESULT_xxx)
 *          - 实现 MQTT 客户端控制指令 (打开、鉴权、订阅、发布)
 *          - 实现 +QMTRECV URC 报文快速提取主题与 JSON 负载
 *          - 实现安全只读诊断 AT 指令白名单过滤
 * ******************************************************************************
 */

#include "Hardware/EG800K/eg800k.h"
#include "iot_support/iot_util.h"
#include <stdio.h>
#include <string.h>

/**
 * @brief   初始化 EG800K 驱动引擎实例
 * @param   m: 驱动结构体指针
 * @param   send: 底层硬件数据发送函数
 * @param   line: 单行响应解析通知函数
 * @param   user: 用户自定义上下文数据指针
 */
void eg800k_init(eg800k_t *m, eg_send_fn send, eg_line_fn line, void *user)
{
    memset(m, 0, sizeof(*m));
    m->send = send;
    m->on_line = line;
    m->user = user;
}

/**
 * @brief   设置等待状态与超时门限 (不主动发送新指令)
 */
void eg800k_wait(eg800k_t *m, eg_expect_t expect, uint16_t id, uint32_t now, uint32_t timeout)
{
    m->expect = expect;
    m->message_id = id;
    m->deadline = now + timeout;
    m->result = EG_BUSY;
    m->accepted = m->scan_seen = 0;
}

/**
 * @brief   启动并发送一条新的 AT 指令事务
 * @param   m: 模组实例指针
 * @param   command: AT 指令文本
 * @param   expect: 期望等待的响应类型
 * @param   id: 关联的消息流水号 ID
 * @param   now: 当前系统时钟 Tick (ms)
 * @param   timeout: 超时等待时间 (ms)
 * @retval  1: 发送成功并进入忙等待; 0: 当前正忙或指令为空
 */
int eg800k_begin(eg800k_t *m, const char *command, eg_expect_t expect, uint16_t id, uint32_t now,
                 uint32_t timeout)
{
    char wire[IOT_AT_COMMAND_SIZE];
    int n;

    if (m->result == EG_BUSY || !command)
        return 0;

    /* 追加换行符 \\r\\n 发送至物理串口 */
    n = snprintf(wire, sizeof(wire), "%s\r\n", command);
    if (n < 0 || (size_t)n >= sizeof(wire) || !m->send(wire, (size_t)n))
    {
        m->result = EG_ERROR;
        return 1;
    }

    eg800k_wait(m, expect, id, now, timeout);
    return 1;
}

/**
 * @brief   周期性心跳检查 (检测当前事务是否超时)
 * @param   m: 模组实例指针
 * @param   now: 当前系统 Tick (ms)
 */
void eg800k_tick(eg800k_t *m, uint32_t now)
{
    if (m->result == EG_BUSY && iot_due(now, m->deadline))
        m->result = EG_TIMEOUT;
}

/**
 * @brief   强行取消当前正在执行的 AT 指令事务并复位接收缓冲
 * @param   m: 模组实例指针
 */
void eg800k_cancel(eg800k_t *m)
{
    m->result = EG_IDLE;
    m->length = 0;
    m->discard = 0;
    m->json_depth = 0;
    m->json_string = 0;
    m->json_escape = 0;
}

/**
 * @brief   单行文本响应结果处理核心匹配函数
 * @param   m: 模组实例指针
 * @note    【URC 与响应码匹配逻辑】：
 *          1. 去除首尾空白符及 \\r\\n；
 *          2. 若出现 "ERROR"、"+CME ERROR" 或 "+CMS ERROR"，直接标记为 EG_ERROR；
 *          3. 针对不同 expect 模式匹配对应的 URC 报文与结果码：
 *             - EG_EXPECT_OPEN: "+QMTOPEN: 0,result"
 *             - EG_EXPECT_CONN: "+QMTCONN: 0,result,code"
 *             - EG_EXPECT_SUB:  "+QMTSUB: 0,msgid,result"
 *             - EG_EXPECT_PUBLISH: "+QMTPUBEX: 0,msgid,result"
 *             - EG_EXPECT_HTTP_GET: "+QHTTPGET: err,code"
 *             - EG_EXPECT_HTTP_READ: "+QHTTPREAD: err"
 *             - EG_EXPECT_NTP: "+QNTP: err"
 *          4. 调用 on_line 回调函数，通知上层业务（如 location_modem）处理特定行数据。
 */
static void handle_line(eg800k_t *m)
{
    int cid, result, code, id;
    char *s = m->line;
    size_t n = m->length;

    /* 去除行尾回车与空格 */
    while (n && (s[n - 1] == '\r' || s[n - 1] == ' '))
        s[--n] = 0;
    /* 去除行首空格与制表符 */
    while (n && (*s == ' ' || *s == '\t'))
    {
        s++;
        n--;
    }

    if (!n)
        return;

    if (m->result == EG_BUSY)
    {
        if (m->expect == EG_EXPECT_SCAN && !strncmp(s, "+QWIFISCAN:", 11))
            m->scan_seen = 1;
        if (m->expect == EG_EXPECT_SCAN && !strcmp(s, "OK") && (m->accepted || m->scan_seen))
            m->result = EG_SUCCESS;

        if (!strcmp(s, "OK"))
            m->accepted = 1;

        if (!strcmp(s, "ERROR") || !strncmp(s, "+CME ERROR:", 11) || !strncmp(s, "+CMS ERROR:", 11))
            m->result = EG_ERROR;
        else if (m->expect == EG_EXPECT_CONNECT && !strcmp(s, "CONNECT"))
            m->result = EG_SUCCESS;
        else if (m->expect == EG_EXPECT_HTTP_GET && sscanf(s, "+QHTTPGET: %d,%d", &result, &code) == 2)
            m->result = (result == 0 && code == 200) ? EG_SUCCESS : EG_ERROR;
        else if (m->expect == EG_EXPECT_HTTP_READ && sscanf(s, "+QHTTPREAD: %d", &result) == 1)
            m->result = (result == 0) ? EG_SUCCESS : EG_ERROR;
        else if (m->expect == EG_EXPECT_NTP && sscanf(s, "+QNTP: %d", &result) == 1)
            m->result = (result == 0) ? EG_SUCCESS : EG_ERROR;
        else if (m->expect == EG_EXPECT_OK && !strcmp(s, "OK"))
            m->result = EG_SUCCESS;
        else if (m->accepted && m->expect == EG_EXPECT_OPEN &&
                 sscanf(s, "+QMTOPEN: %d,%d", &cid, &result) == 2 && cid == 0)
            m->result = (result == 0) ? EG_SUCCESS : EG_ERROR;
        else if (m->accepted && m->expect == EG_EXPECT_CONN &&
                 sscanf(s, "+QMTCONN: %d,%d,%d", &cid, &result, &code) == 3 && cid == 0)
            m->result = (!result && !code) ? EG_SUCCESS : EG_ERROR;
        else if (m->accepted && m->expect == EG_EXPECT_SUB &&
                 sscanf(s, "+QMTSUB: %d,%d,%d", &cid, &id, &result) == 3 && cid == 0 &&
                 id == m->message_id)
            m->result = (result == 0) ? EG_SUCCESS : EG_ERROR;
        else if (m->expect == EG_EXPECT_PUBLISH &&
                 (sscanf(s, "+QMTPUBEX: %d,%d,%d", &cid, &id, &result) == 3 ||
                  sscanf(s, "+QMTPUB: %d,%d,%d", &cid, &id, &result) == 3) &&
                 cid == 0 && id == m->message_id)
            m->result = (result == 0) ? EG_SUCCESS : EG_ERROR;
    }

    if (m->on_line)
        m->on_line(s, n, m->user);
}

/**
 * @brief   检查用户通过控制台下发的自定义 AT 指令是否处于安全只读白名单内
 * @param   command: 待测试指令字符串
 * @retval  1: 白名单允许; 0: 拒绝
 * @note    【安全控制原则】：
 *          允许执行所有只读查询类指令 (ATI, AT+CSQ, AT+CEREG?, AT+QGPS?, AT+QWIFISCAN? 等)，
 *          严格拦截所有可能修改模组永久 NV 存储、关闭射频 (AT+CFUN=0) 或强制脱网 (AT+COPS=2) 的写操作指令。
 */
int eg800k_debug_allowed(const char *command)
{
    static const char *queries[] = {
        "AT", "ATI", "AT+CGMR", "AT+CPIN?", "AT+CEREG?",
        "AT+CSQ", "AT+QGPS?", "AT+QGPSLOC=2", "AT+QIACT?",
        "AT+CFUN?", "AT+COPS?", "AT+CGATT?", "AT+CCLK?",
        "AT+QGPSCFG=?", "AT+QGPSCFG=\"gnssconfig\"", "AT+QAGPS=?",
        "AT+QAGPS?", "AT+QWIFISCAN=?", "AT+QHTTPGET=?",
        "AT+QENG=\"servingcell\"", "AT+QSSLCFG=?", "AT+QHTTPCFG=?",
        "AT+QNTP=?",
        "AT+QURCCFG=?", "AT+QURCCFG=\"urcport\"", "AT+QWIFISCAN?",
        "AT+QGPSGNMEA=\"GGA\"", "AT+QGPSGNMEA=\"GSV\""
    };

    for (unsigned i = 0; i < sizeof(queries) / sizeof(queries[0]); i++)
    {
        if (!strcmp(command, queries[i]))
            return 1;
    }
    return 0;
}

/**
 * @brief   向驱动引擎注入串口接收到的原始字节流数据 (流式解包核心算法)
 * @param   m: 模组实例指针
 * @param   data: 接收到的原始字节数组
 * @param   length: 字节数
 * @note    【流式多行解包与跨行 JSON 括号追踪核心机制】：
 *          1. 常规 AT 指令以 '\\n' 作为行的完结分界。
 *          2. 但是，OneNET 平台下发的 MQTT 消息 (+QMTRECV) 其负载为嵌套 JSON 对象，
 *             JSON 字符串内可能合法包含格式化换行符 '\\n'。若盲目以 '\\n' 分割，会导致
 *             整条下发物模型 JSON 报文被截断撕裂。
 *          3. 因此，当检测到行首匹配 "+QMTRECV:" 时，激活动态括号追踪器：
 *             - 检测到 '{' 时，json_depth 深度递增；
 *             - 检测到 '}' 时，json_depth 深度递减；
 *             - 跟踪双引号 '"' 状态，在字符串内部忽略大括号；
 *             - 跟踪反斜杠 '\\' 转义，正确处理嵌套转义引号；
 *             - 仅在 json_depth 归零时，遇到的 '\\n' 才被认可为行结束符！
 *          4. 处理透传提示符 '>'：当期望 EG_EXPECT_PROMPT 且行首出现 '>' 时，立即触发 EG_PROMPT。
 */
void eg800k_feed(eg800k_t *m, const uint8_t *data, size_t length)
{
    while (length--)
    {
        uint8_t c = *data++;

        /* 超长行异常恢复模式：持续抛弃直到遇到换行符 */
        if (m->discard)
        {
            if (c == '\n')
            {
                m->discard = 0;
                m->length = 0;
                m->json_depth = 0;
                m->json_string = 0;
                m->json_escape = 0;
            }
            continue;
        }

        /* 捕获 AT+QMTPUBEX 数据输入提示符 '>' */
        if (c == '>' && m->expect == EG_EXPECT_PROMPT && m->result == EG_BUSY && m->length <= 1)
        {
            m->result = EG_PROMPT;
            m->length = 0;
            continue;
        }

        /* 遇到换行且不在 JSON 嵌套内部：完成单行提取并交付处理 */
        if (c == '\n' && !m->json_depth)
        {
            m->line[m->length] = 0;
            handle_line(m);
            m->length = 0;
            m->json_string = 0;
            m->json_escape = 0;
            continue;
        }

        /* 缓冲区防溢出保护 */
        if (c == 0 || m->length >= sizeof(m->line) - 1)
        {
            m->discard = 1;
            m->malformed_lines++;
            if (m->result == EG_BUSY)
                m->result = EG_ERROR;
            continue;
        }

        /* 针对 +QMTRECV 下发消息进行 JSON 括号嵌套深度与引号转义追踪 */
        if (m->length >= 9 && !strncmp(m->line, "+QMTRECV:", 9))
        {
            if (!m->json_depth && c == '{')
            {
                m->json_depth = 1;
                m->json_string = 0;
            }
            else if (m->json_depth)
            {
                if (m->json_escape)
                    m->json_escape = 0;
                else if (m->json_string && c == '\\')
                    m->json_escape = 1;
                else if (c == '"')
                    m->json_string = !m->json_string;
                else if (!m->json_string && c == '{')
                {
                    if (m->json_depth < 32)
                        m->json_depth++;
                    else
                    {
                        m->discard = 1;
                        m->malformed_lines++;
                    }
                }
                else if (!m->json_string && c == '}')
                {
                    m->json_depth--;
                }
            }
        }

        m->line[m->length++] = (char)c;
    }
}

static int formatted(int n, size_t capacity)
{
    return n > 0 && (size_t)n < capacity;
}

/**
 * @brief   组装 MQTT 打开网络通道指令
 */
int eg800k_mqtt_open(char *cmd, size_t size, const char *host, uint16_t port)
{
    return formatted(snprintf(cmd, size, "AT+QMTOPEN=0,\"%s\",%u", host, (unsigned)port), size);
}

/**
 * @brief   组装 MQTT 鉴权连接指令
 */
int eg800k_mqtt_connect(char *cmd, size_t size, const char *client, const char *user,
                        const char *password)
{
    return formatted(
        snprintf(cmd, size, "AT+QMTCONN=0,\"%s\",\"%s\",\"%s\"", client, user, password), size);
}

/**
 * @brief   组装 MQTT 主题订阅指令
 */
int eg800k_mqtt_subscribe(char *cmd, size_t size, const char *topic, uint16_t id)
{
    return formatted(snprintf(cmd, size, "AT+QMTSUB=0,%u,\"%s\",1", (unsigned)id, topic), size);
}

/**
 * @brief   组装 MQTT 属性发布指令头
 */
int eg800k_mqtt_publish(char *cmd, size_t size, const char *topic, uint16_t id, size_t length,
                        int extended)
{
    if (extended)
        return formatted(snprintf(cmd, size, "AT+QMTPUBEX=0,%u,1,0,\"%s\",%u", (unsigned)id, topic,
                                  (unsigned)length),
                         size);
    return formatted(snprintf(cmd, size, "AT+QMTPUB=0,%u,1,0,\"%s\"", (unsigned)id, topic), size);
}

/**
 * @brief   从 +QMTRECV URC 响应行中快速分离出主题 (Topic) 与负载内容 (Payload)
 * @param   line: +QMTRECV 原始行 (格式: +QMTRECV: 0,0,"topic",length,"{payload}")
 * @param[out] topic: 提取出的主题缓冲区
 * @param   capacity: 主题缓冲区大小
 * @param[out] payload: 输出指向行内 JSON 负载起始地址的指针
 * @param[out] length: 输出负载字节长度
 * @retval  1: 解析成功; 0: 格式不匹配
 */
int eg800k_recv(const char *line, char *topic, size_t capacity, const char **payload,
                size_t *length)
{
    const char *start, *end, *p;
    size_t n;
    uint32_t announced = 0;
    int has_length = 0;

    if (strncmp(line, "+QMTRECV:", 9))
        return 0;

    p = line + 9;
    while (*p == ' ')
        p++;

    /* 校验客户端 ID 0 */
    if (*p != '0' || p[1] != ',')
        return 0;

    /* 提取引号包裹的主题名 */
    start = strchr(p, '"');
    if (!start)
        return 0;
    end = strchr(++start, '"');
    if (!end)
        return 0;

    n = (size_t)(end - start);
    if (!n || n >= capacity || end[1] != ',')
        return 0;

    memcpy(topic, start, n);
    topic[n] = 0;

    p = end + 2;
    while (*p == ' ')
        p++;

    /* 解析可选的长度字段 */
    if (*p >= '0' && *p <= '9')
    {
        const char *comma = strchr(p, ',');
        if (!comma || !iot_parse_uint(p, (size_t)(comma - p), &announced))
            return 0;
        p = comma + 1;
        has_length = 1;
    }

    while (*p == ' ')
        p++;
    if (*p == '"')
        p++;

    /* 提取负载起始 '{' 与结束 '}' */
    start = p;
    end = strrchr(start, '}');
    if (*start != '{' || !end)
        return 0;

    n = (size_t)(end - start) + 1;
    if (has_length && announced != n)
        return 0;

    p = end + 1;
    if (*p == '"')
        p++;
    while (*p == ' ' || *p == '\r')
        p++;

    if (*p)
        return 0;

    *payload = start;
    *length = n;
    return 1;
}
