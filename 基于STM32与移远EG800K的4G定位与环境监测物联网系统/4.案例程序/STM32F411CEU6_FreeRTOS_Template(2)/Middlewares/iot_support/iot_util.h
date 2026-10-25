/**
 * ******************************************************************************
 * @file    iot_util.h
 * @brief   物联网通用实用工具库头文件
 *          - 标准 CRC32 校验码计算 (IEEE 802.3 标准多项式)
 *          - 安全定点数与无符号整数解析 (杜绝浮点精度丢失与数值溢出)
 *          - 定点数格式化字符串输出
 *          - 环形时间戳超时比较判断 (防 32 位 Tick 溢出翻转)
 *          - UTC ISO8601 时间戳转换北京时间 (UTC+8)，含跨日/跨月/跨年及闰年处理
 * ******************************************************************************
 */

#ifndef IOT_UTIL_H
#define IOT_UTIL_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief   计算指定数据缓冲区的 IEEE 802.3 标准 CRC32 校验和
 * @param   data: 指向待校验数据的内存指针
 * @param   size: 数据字节长度
 * @retval  计算得到的 32 位 CRC 校验值
 * @note    多项式 0xEDB88320 (反转多项式)，初始值 0xFFFFFFFF，结果取反。
 */
uint32_t iot_crc32(const void *data, size_t size);

/**
 * @brief   安全解析无符号 10 进制整数字符串
 * @param   s: 待解析的字符串首地址
 * @param   n: 字符长度
 * @param[out] value: 解析成功输出的 32 位无符号整数
 * @retval  1: 解析成功; 0: 格式非法、包含前导 0 或数值溢出
 */
int iot_parse_uint(const char *s, size_t n, uint32_t *value);

/**
 * @brief   解析定点数字符串为放大固定倍数的 32 位有符号整数
 * @param   s: 待解析的字符串首地址
 * @param   n: 字符长度
 * @param   decimals: 放大倍数对应的小数位数 (例如 2 对应 100 倍, 7 对应 10^7 倍, 最大支持 7)
 * @param[out] value: 解析成功输出的定点整数值 (单位: 10^(-decimals))
 * @retval  1: 解析成功; 0: 格式错误或超出 int32 边界
 * @note    【定点数解析优势】：
 *          在嵌入式系统中完全避开 float/double 的软浮点或精度漂移，杜绝诸如 0.1 累加失真的问题。
 */
int iot_parse_fixed(const char *s, size_t n, unsigned decimals, int32_t *value);

/**
 * @brief   将放大固定倍数的定点整数格式化为标准小数字符串
 * @param[out] out: 目标字符串缓冲区
 * @param   size: 缓冲区最大容量
 * @param   value: 定点整数值
 * @param   decimals: 小数位数 (0~7)
 * @retval  1: 格式化成功且完全放入缓冲区; 0: 参数错误或缓冲区不足截断
 */
int iot_format_fixed(char *out, size_t size, int32_t value, unsigned decimals);

/**
 * @brief   判断系统当前时钟节拍是否已到达或超过截止期限
 * @param   now: 当前系统时钟节拍 (如 xTaskGetTickCount() 或 HAL_GetTick())
 * @param   deadline: 目标截止时钟节拍
 * @retval  1: 已到期或超时; 0: 尚未到期
 * @note    【防止无符号溢出环绕算法】：
 *          通过有符号整型强制转换 `(int32_t)(now - deadline) >= 0`，
 *          利用补码减法特性，在 32 位 Tick 计数器翻转 (约 49.7 天) 前后仍能保持正确的时间先后次序。
 */
int iot_due(uint32_t now, uint32_t deadline);

/**
 * @brief   将 UTC ISO8601 标准时间字符串转换为北京时间 (UTC+8) 格式
 * @param   utc: 输入 UTC 字符串，格式必须严格为 "YYYY-MM-DDTHH:MM:SSZ" (20字节)
 * @param[out] out: 输出北京时间缓冲区，格式为 "YYYY-MM-DD HH:MM:SS" (至少 20 字节)
 * @param   size: 输出缓冲区大小
 * @retval  1: 转换成功; 0: 输入时间格式非法、超出年份范围或缓冲区不足
 * @note    内置完整日历逻辑，自动处理 24 小时进位、大小月天数及公历闰年判断。
 */
int iot_utc_to_beijing(const char *utc, char *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif /* IOT_UTIL_H */
