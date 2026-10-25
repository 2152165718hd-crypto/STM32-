/**
 * ******************************************************************************
 * @file    onenet.h
 * @brief   中移物联网 OneNET Studio 物模型协议与 JSON 报文编解码头文件
 *          - 生成 OneNET 17 项物模型属性上报 JSON 负载 ($sys/{pid}/{device}/thing/property/post)
 *          - 解析云端下发的属性期望设置报文 ($sys/{pid}/{device}/thing/property/set)
 *          - 生成属性设置应答确认报文 ($sys/{pid}/{device}/thing/property/set_reply)
 *          - 解析平台属性上报确认应答 ($sys/{pid}/{device}/thing/property/post/reply)
 *          - 严格嵌入式 JSON 语法与结构校验器
 * ******************************************************************************
 */

#ifndef ONENET_H
#define ONENET_H

#include "iot/iot_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief   生成 OneNET Studio 物模型属性上报 JSON 报文
 * @param[out] out: 目标输出缓冲区首地址
 * @param   capacity: 缓冲区最大容量
 * @param   id: 消息事务流水号 ID
 * @param   snapshot: 系统当前全局状态快照
 * @retval  1: 生成成功且未溢出; 0: 缓冲区容量不足或定点数格式化失败
 * @note    【物模型属性规范考量】：
 *          1. 严格遵守 OneNET Studio 物模型 0.01 步长规则：对传感器毫度 (0.001) 数据执行四舍五入
 *             至两位小数 (0.01)，彻底杜绝平台因多出第三位小数而返回 code=400 校验被拒问题。
 *          2. 支持复合结构体属性：包含 location (经纬度、融合来源、精度半径、采样时间戳) 与
 *             gnss_status (卫星搜星阶段、使用星数、可见星数、HDOP、载噪比及外设就绪状态)。
 */
int onenet_make_post(char *out, size_t capacity, uint32_t id, const iot_snapshot_t *snapshot);

/**
 * @brief   解析云端下发的物模型属性设置报文 (thing/property/set)
 * @param   data: JSON 报文字符串
 * @param   length: 报文长度
 * @param[out] id_json: 输出原始请求 ID 标量 (保留原格式引号，例如 "\"123\"" 或 "123")
 * @param   capacity: id_json 缓冲区容量
 * @param[out] interval: 解析出的目标上报周期 (秒)
 * @retval  200: 解析成功且参数在允许范围 [1, 3600] 秒内;
 *          400: JSON 语法错误、缺少字段或数值超出允许范围
 */
int onenet_parse_set(const char *data, size_t length, char *id_json, size_t capacity,
                     uint32_t *interval);

/**
 * @brief   解析 OneNET 平台对属性上报的回执响应 (thing/property/post/reply)
 * @param   data: JSON 报文字符串
 * @param   length: 报文长度
 * @param[out] id: 输出对应的消息事务流水号 ID
 * @param[out] code: 输出平台业务返回码 (200 代表成功)
 * @retval  1: 解析成功; 0: JSON 格式错误或缺失字段
 */
int onenet_parse_reply(const char *data, size_t length, uint32_t *id, uint32_t *code);

/**
 * @brief   生成属性设置应答确认报文 (thing/property/set_reply)
 * @param[out] out: 目标输出缓冲区首地址
 * @param   capacity: 缓冲区最大容量
 * @param   id_json: 对应的下发请求 ID 标量字符串
 * @param   code: 响应状态码 (200: 成功, 400: 参数非法拒绝)
 * @retval  1: 生成成功且未溢出; 0: 缓冲区容量不足
 */
int onenet_make_set_reply(char *out, size_t capacity, const char *id_json, unsigned code);

/**
 * @brief   严格检查 JSON 文本的语法结构合法性
 * @param   data: 待检验文本首地址
 * @param   length: 字节长度
 * @retval  1: 结构严格合法 (无尾部逗号、无非法转义、括号完全对称配对); 0: 非法
 */
int onenet_json_valid(const char *data, size_t length);

#ifdef __cplusplus
}
#endif

#endif /* ONENET_H */
