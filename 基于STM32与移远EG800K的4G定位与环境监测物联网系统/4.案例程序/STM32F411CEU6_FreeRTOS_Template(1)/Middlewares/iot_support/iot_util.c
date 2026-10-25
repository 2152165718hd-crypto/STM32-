/**
 * ******************************************************************************
 * @file    iot_util.c
 * @brief   物联网通用实用工具库实现文件
 *          - 标准 CRC32 校验实现
 *          - 安全定点数/整型字符串解析与格式化
 *          - Tick 环形时间超时判断
 *          - UTC 至北京时间历法转换
 * ******************************************************************************
 */

#include "iot_support/iot_util.h"
#include <stdio.h>
#include <string.h>
#include <limits.h>

/**
 * @brief   计算指定数据缓冲区的 IEEE 802.3 标准 CRC32 校验和
 * @param   data: 指向待校验数据的内存指针
 * @param   size: 数据字节长度
 * @retval  计算得到的 32 位 CRC 校验值
 * @note    【算法思路】：
 *          1. 采用反向多项式 0xEDB88320 (对应正向多项式 0x04C11DB7，低位优先输入)。
 *          2. 初始寄存器值置为 0xFFFFFFFFUL。
 *          3. 对每个字节逐 bit 右移处理：如果最低位为 1，则右移后异或多项式，否则仅右移。
 *          4. 处理完成后结果按位取反 (~crc)，符合 IEEE 802.3/Ethernet/ZIP/PNG 标准标准校验规范。
 */
uint32_t iot_crc32(const void *data, size_t size)
{
    const uint8_t *p = data;
    uint32_t crc = 0xFFFFFFFFUL;
    while (size--)
    {
        crc ^= *p++;
        for (unsigned i = 0; i < 8; i++)
        {
            crc = (crc >> 1) ^ ((crc & 1U) ? 0xEDB88320UL : 0U);
        }
    }
    return ~crc;
}

/**
 * @brief   安全解析无符号 10 进制整数字符串
 * @param   s: 待解析的字符串首地址
 * @param   n: 字符长度
 * @param[out] value: 解析成功输出的 32 位无符号整数
 * @retval  1: 解析成功; 0: 非法格式或溢出
 * @note    【安全性防护】：
 *          - 限制最大长度不超过 10 位 (UINT32_MAX = 4294967295 为 10 位)。
 *          - 严格禁止多位数字出现前导 0 (如 "05" 为非法，防止进制歧义或非法格式输入)。
 *          - 在进行 `x = x * 10 + d` 前执行边界检查 `x > (UINT32_MAX - d) / 10U`，避免整型溢出未定义行为。
 */
int iot_parse_uint(const char *s, size_t n, uint32_t *value)
{
    uint32_t x = 0;
    if (!s || !value || !n || n > 10 || (n > 1 && s[0] == '0'))
        return 0;

    for (size_t i = 0; i < n; i++)
    {
        unsigned d = (unsigned)(s[i] - '0');
        if (d > 9 || x > (UINT32_MAX - d) / 10U)
            return 0;
        x = x * 10U + d;
    }
    *value = x;
    return 1;
}

/**
 * @brief   解析定点数字符串为放大固定倍数的 32 位有符号整数
 * @param   s: 待解析的字符串首地址
 * @param   n: 字符长度
 * @param   decimals: 放大倍数对应的小数位数 (例如 2 对应 100 倍, 7 对应 10^7 倍, 最大支持 7)
 * @param[out] value: 解析成功输出的定点整数值 (单位: 10^(-decimals))
 * @retval  1: 解析成功; 0: 格式错误或超出 int32 边界
 * @note    【高精度定点数解析算法细节】：
 *          1. 解析可选符号位 ('+' / '-')，记录正负标志。
 *          2. 逐字符扫描，遇到第一个小数点时切换为小数模式；如有多余小数位则按 decimals 截断忽略。
 *          3. 累加数值使用 64 位整型暂存，并持续校验是否超出有符号 32 位整型极限 (2147483647 / 2147483648)。
 *          4. 若输入的小数位数不足指定的 decimals，则在末尾自动补零乘以 10 补齐精度。
 *          5. 杜绝了浮点库带来的代码体积膨胀与舍入误差。
 */
int iot_parse_fixed(const char *s, size_t n, unsigned decimals, int32_t *value)
{
    uint64_t x = 0, scale = 1, limit;
    unsigned fractional = 0;
    int neg = 0, dot = 0, digits = 0;

    if (!s || !n || !value || decimals > 7)
        return 0;

    /* 符号位处理 */
    if (*s == '-' || *s == '+')
    {
        neg = *s == '-';
        s++;
        n--;
    }

    /* 计算基准放大比例因子 scale = 10^decimals */
    for (unsigned i = 0; i < decimals; i++)
        scale *= 10;

    /* 有符号 32 位整型最大绝对值极限 */
    limit = neg ? 2147483648ULL : 2147483647ULL;

    for (size_t i = 0; i < n; i++)
    {
        if (s[i] == '.' && !dot && digits)
        {
            dot = 1;
            continue;
        }
        if (s[i] < '0' || s[i] > '9')
            return 0;

        digits++;
        /* 超过目标小数位数的后续多余低位数字直接忽略 (向零截断) */
        if (dot && fractional >= decimals)
            continue;

        x = x * 10 + (unsigned)(s[i] - '0');
        if (x > limit)
            return 0;

        if (dot)
            fractional++;
    }

    if (!digits || (dot && !fractional && decimals))
        return 0;

    /* 若无小数点，整体乘以 10^decimals 补齐为定点数表示 */
    if (!dot)
    {
        if (x > limit / scale)
            return 0;
        x *= scale;
    }
    else
    {
        /* 若小数位数不足指定位数，末尾补 0 对齐 */
        while (fractional++ < decimals)
        {
            x *= 10;
            if (x > limit)
                return 0;
        }
    }

    *value = neg ? (int32_t)(0U - (uint32_t)x) : (int32_t)x;
    return 1;
}

/**
 * @brief   将放大固定倍数的定点整数格式化为标准小数字符串
 * @param[out] out: 目标字符串缓冲区
 * @param   size: 缓冲区最大容量
 * @param   value: 定点整数值
 * @param   decimals: 小数位数 (0~7)
 * @retval  1: 格式化成功且完全放入缓冲区; 0: 参数错误或缓冲区不足截断
 */
int iot_format_fixed(char *out, size_t size, int32_t value, unsigned decimals)
{
    uint32_t scale = 1, x = value < 0 ? 0U - (uint32_t)value : (uint32_t)value;
    int n;

    if (!out || !size || decimals > 7)
        return 0;

    for (unsigned i = 0; i < decimals; i++)
        scale *= 10;

    if (decimals)
    {
        /* 输出为带符号的 整数部分.小数部分 (不足补前导0) */
        n = snprintf(out, size, "%s%lu.%0*lu", value < 0 ? "-" : "", (unsigned long)(x / scale),
                     (int)decimals, (unsigned long)(x % scale));
    }
    else
    {
        n = snprintf(out, size, "%s%lu", value < 0 ? "-" : "", (unsigned long)x);
    }

    return n >= 0 && (size_t)n < size;
}

/**
 * @brief   判断系统当前时钟节拍是否已到达或超过截止期限
 * @param   now: 当前系统时钟节拍 (毫秒 Tick)
 * @param   deadline: 目标截止时钟节拍
 * @retval  1: 已到期或超时; 0: 尚未到期
 * @note    【防止 32 位整型溢出环绕的核心原理】：
 *          由于 32 位 Tick 计数器在 2^32 ms (约 49.7 天) 后会回绕到 0，
 *          利用补码减法计算 `(int32_t)(now - deadline)`：
 *          当 now 未达到 deadline 时，结果为负数；当到达或超过时，结果 >= 0。
 *          只要超时差值不超过 2^31 ms (约 24.8 天)，此比较逻辑绝对成立且不受回绕影响。
 */
int iot_due(uint32_t now, uint32_t deadline)
{
    return (int32_t)(now - deadline) >= 0;
}

/**
 * @brief   获取公历指定年份指定月份的实际天数
 * @param   y: 年份 (公元纪年，例如 2026)
 * @param   m: 月份 (1~12)
 * @retval  该月实际天数 (28~31); 若月份非法则返回 0
 * @note    【公历闰年计算规则】：
 *          四年一闰，百年不闰，四百年再闰：`(y % 4 == 0 && (y % 100 != 0 || y % 400 == 0))`
 */
static unsigned month_days(unsigned y, unsigned m)
{
    static const uint8_t days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m < 1 || m > 12)
        return 0;
    return days[m - 1] + (m == 2 && y % 4 == 0 && (y % 100 != 0 || y % 400 == 0));
}

/**
 * @brief   将 UTC ISO8601 标准时间字符串转换为北京时间 (UTC+8) 格式
 * @param   utc: 输入 UTC 字符串，格式严格为 "YYYY-MM-DDTHH:MM:SSZ" (20字节)
 * @param[out] out: 输出北京时间缓冲区，格式为 "YYYY-MM-DD HH:MM:SS"
 * @param   size: 输出缓冲区大小
 * @retval  1: 转换成功; 0: 输入时间格式非法、超出年份范围或缓冲区不足
 * @note    【时区转换进位算法思路】：
 *          1. 严格校验 ISO8601 格式分界符 ('-', 'T', ':', 'Z') 及数字合法性。
 *          2. 将小时数增加 8 小时 (`h += 8`)。
 *          3. 若跨越午夜 (`h >= 24`)，则小时减 24，日期加 1。
 *          4. 若日期超过当前月份最大天数，则日期归 1，月份加 1。
 *          5. 若月份超过 12 月，则月份归 1，年份加 1 (跨年)。
 */
int iot_utc_to_beijing(const char *utc, char *out, size_t size)
{
    unsigned y, m, d, h, mi, s;
    int n;

    if (!utc || strlen(utc) != 20 || utc[4] != '-' || utc[7] != '-' || utc[10] != 'T' ||
        utc[13] != ':' || utc[16] != ':' || utc[19] != 'Z')
        return 0;

    for (unsigned i = 0; i < 19; i++)
    {
        if (i != 4 && i != 7 && i != 10 && i != 13 && i != 16 && (utc[i] < '0' || utc[i] > '9'))
            return 0;
    }

    if (sscanf(utc, "%4u-%2u-%2uT%2u:%2u:%2uZ", &y, &m, &d, &h, &mi, &s) != 6 || y < 2000 ||
        y > 2099 || !d || d > month_days(y, m) || h > 23 || mi > 59 || s > 60)
        return 0;

    /* 东八区偏移：+8 小时并处理级联进位 */
    h += 8;
    if (h >= 24)
    {
        h -= 24;
        if (++d > month_days(y, m))
        {
            d = 1;
            if (++m > 12)
            {
                m = 1;
                y++;
            }
        }
    }

    n = snprintf(out, size, "%04u-%02u-%02u %02u:%02u:%02u", y, m, d, h, mi, s);
    return n >= 0 && (size_t)n < size;
}
