/**
 ******************************************************************************
 * @file    cli_input.h
 * @brief   CLI 命令行输入流字符解析器与 ANSI 转义序列状态机头文件
 *          - 终端输入事件与命令拒绝原因枚举
 *          - ANSI / VT100 转义控制序列平滑过滤状态机
 *          - 原地高效分词器 (Tokenizer) 接口定义
 ******************************************************************************
 */

#ifndef CLI_INPUT_H
#define CLI_INPUT_H

#include "app_config.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 命令行输入拒绝原因枚举
 */
typedef enum
{
    CLI_REJECT_NONE = 0,    /*!< 正常，无拒绝 */
    CLI_REJECT_LENGTH,      /*!< 单行字符数量超过 CLI_BUFFER_SIZE 上限 (127 字符) */
    CLI_REJECT_RX_LOSS,     /*!< 底层接收流发生溢出丢字，整行数据完整性受损 */
    CLI_REJECT_CONTROL      /*!< 遇到非法/残缺的控制字符或超长转义序列 */
} cli_reject_t;

/**
 * @brief 输入流字符解析事件枚举
 */
typedef enum
{
    CLI_INPUT_NONE = 0,     /*!< 无需特殊处理 (如已吞入转义序列或多余回车) */
    CLI_INPUT_ECHO,         /*!< 常规可打印字符，需向终端回显该字符 */
    CLI_INPUT_ERASE,        /*!< 退格/删除键触发，需向终端发送擦除序列 "\b \b" */
    CLI_INPUT_LINE,         /*!< 遇到回车换行，整行命令输入完毕，可执行分词与处理 */
    CLI_INPUT_REJECT        /*!< 遇到换行，但当前行因超长或丢字已被标记为拒绝执行 */
} cli_input_event_t;

/**
 * @brief CLI 输入解析器上下文结构体
 */
typedef struct
{
    char line[CLI_BUFFER_SIZE];     /*!< 当前正在组装的单行字符缓冲区 */
    uint16_t length;                /*!< 当前已收集的有效字符数量 */
    uint8_t escape;                 /*!< ANSI 转义序列有限状态机当前状态 */
    uint8_t escape_length;          /*!< 当前转义序列已吞入的字节数 (防死锁超时计数) */
    uint8_t skip_lf;                /*!< 智能忽略紧随 '\r' 之后的 '\n' 标志位 */
    cli_reject_t reject;            /*!< 当前行的拒绝错误标记 */
} cli_input_t;

/**
 * @brief       完全重置输入解析器状态 (清零所有字段)
 * @param[in,out] input: 解析器上下文指针
 */
void cli_input_reset(cli_input_t *input);

/**
 * @brief       完成一行命令处理后的清空复位 (保留解析器内部结构，清空行缓冲)
 * @param[in,out] input: 解析器上下文指针
 */
void cli_input_finish(cli_input_t *input);

/**
 * @brief       标记底层发生数据丢失 (将整行标记为 CLI_REJECT_RX_LOSS)
 * @param[in,out] input: 解析器上下文指针
 */
void cli_input_mark_loss(cli_input_t *input);

/**
 * @brief       向输入状态机输入单个字节进行解析
 * @param[in,out] input: 解析器上下文指针
 * @param[in]   byte: 接收到的原始字节
 * @return      cli_input_event_t: 解析结果事件 (ECHO / ERASE / LINE / REJECT / NONE)
 */
cli_input_event_t cli_input_feed(cli_input_t *input, uint8_t byte);

/**
 * @brief       原地分词算法 (以空格和制表符作为分隔符切分命令行参数)
 * @param[in,out] line: 待分词的原始字符串 (函数会就地修改并填入 '\0')
 * @param[out]  argv: 存放参数起始地址的指针数组
 * @param[in]   capacity: argv 数组最大容量 (即支持的最大参数数量)
 * @return      int: 返回解析出的参数个数 (包含命令名本身，即 argc)；若参数超限返回 -1
 */
int cli_tokenize(char *line, char **argv, unsigned int capacity);

#ifdef __cplusplus
}
#endif

#endif /* CLI_INPUT_H */
