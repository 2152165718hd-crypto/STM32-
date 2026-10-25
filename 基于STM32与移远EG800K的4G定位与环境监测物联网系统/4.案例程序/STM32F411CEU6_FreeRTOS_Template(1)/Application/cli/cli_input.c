/**
 ******************************************************************************
 * @file    cli_input.c
 * @brief   CLI 命令行输入流字符解析器与 ANSI 转义序列状态机实现
 *          - ANSI / VT100 终端转义序列 (方向键、功能键、光标控制) 有限状态机 (FSM)
 *          - 退格 (Backspace / DEL) 物理擦除序列回显 ("\b \b")
 *          - CRLF 跨平台换行智能对齐与空行过滤机制
 *          - 原地 (In-Place) 零动态内存参数分词算法
 ******************************************************************************
 */

#include "cli_input.h"
#include <string.h>

/**
 * @brief ANSI / VT100 转义控制序列有限状态机 (FSM) 状态枚举
 */
enum
{
    ESC_NONE = 0,       /*!< 初始状态：接收常规文本或命令 */
    ESC_START,          /*!< 已接收到转义前缀 ESC (0x1B / 27) */
    ESC_CSI,            /*!< 已接收到 CSI (Control Sequence Introducer, "\033[") */
    ESC_SS3,            /*!< 已接收到 SS3 (Single Shift 3, "\033O") */
    ESC_STRING,         /*!< 已接收到 OSC/DCS 字符串序列 (如 "\033]" 设置窗口标题) */
    ESC_STRING_END,     /*!< 在字符串序列中遇到 ESC，等待终止符 '\\' */
    ESC_INTERMEDIATE    /*!< 中间控制字节过渡状态 (0x20 ~ 0x2F) */
};

/**
 * @brief 完全重置输入解析器
 */
void cli_input_reset(cli_input_t *input)
{
    memset(input, 0, sizeof(*input));
}

/**
 * @brief 完成一行命令解析与执行后的行缓冲区复位
 */
void cli_input_finish(cli_input_t *input)
{
    input->length = 0U;
    input->line[0] = '\0';
    input->reject = CLI_REJECT_NONE;
    input->escape = input->escape_length = 0U;
}

/**
 * @brief 标记底层流发生丢字，当前组装中的行整体作废
 */
void cli_input_mark_loss(cli_input_t *input)
{
    cli_input_reset(input);
    input->reject = CLI_REJECT_RX_LOSS;
}

/**
 * @brief       单字节输入解析主算法 (ANSI 转义状态机 + 格式清洗)
 * @param[in,out] input: 解析器上下文指针
 * @param[in]   byte: 当前输入的字节数据
 * @return      cli_input_event_t: 解析事件
 * @note        【算法思路与状态机核心逻辑】：
 *              1. CRLF 换行自适应对齐：
 *                 Windows 串口助手发送 "\r\n"，Linux 发送 "\n"，某些终端发送 "\r"。
 *                 若前一字节为 '\r'，设置 skip_lf=1；若当前字节紧跟 '\n'，直接忽略并返回 NONE，
 *                 彻底解决回车后多产生一个多余空行的行业顽疾；
 *              2. 换行终结与整行校验：
 *                 遇到 '\r' 或 '\n' 时结束本行组装。在行末添加 '\0'。
 *                 若前序发生过丢字、超长或控制序列未完成，返回 CLI_INPUT_REJECT 明确拒绝执行；
 *                 若一切正常则返回 CLI_INPUT_LINE 提交给执行器；
 *              3. ANSI / VT100 转义控制序列平滑过滤 (FSM)：
 *                 当用户在串口终端中按下上下左右方向键 (例如 Up 方向键发送 "\033[A")、Home/End、
 *                 PageUp/PageDown 时，终端会发送多字节的转义序列。
 *                 - 若直接存入行缓冲，命令行中会出现乱码并被误判为非法命令；
 *                 - 状态机在 ESC_START -> ESC_CSI/SS3 之间流转，当遇到 0x40~0x7E 结束码时
 *                   自动完成序列闭环重置为 ESC_NONE，静默吸收全部控制码，保持命令输入框极其干净；
 *                 - 防死锁机制：限制转义序列最大长度不超过 32 字节，超时强制判定为控制错误；
 *              4. 退格与删除 (Backspace / DEL)：
 *                 捕获 '\b' (0x08) 或 0x7F (127, DEL 键)，若当前长度大于 0 则回退 1 字符，
 *                 并返回 CLI_INPUT_ERASE 事件，由外层输出 "\b \b" 擦除屏幕光标字符；
 *              5. 可打印字符接纳与超长拦截：
 *                 允许 '\t' 以及 32 ~ 126 (ASCII 可见字符)。
 *                 若长度达到 `CLI_BUFFER_SIZE - 1` (127)，标记 CLI_REJECT_LENGTH，拦截缓冲区溢出。
 */
cli_input_event_t cli_input_feed(cli_input_t *input, uint8_t byte)
{
    /* 1. 处理紧随 '\r' 之后的 '\n' (消除 CRLF 带来的多余空行) */
    if (input->skip_lf)
    {
        input->skip_lf = 0U;
        if (byte == '\n') return CLI_INPUT_NONE;
    }

    /* 2. 遇到行结束符 ('\r' 或 '\n') */
    if (byte == '\r' || byte == '\n')
    {
        input->skip_lf = (uint8_t)(byte == '\r');
        if (input->escape != ESC_NONE && input->reject == CLI_REJECT_NONE)
        {
            input->reject = CLI_REJECT_CONTROL;
        }
        input->line[input->length] = '\0';
        return input->reject == CLI_REJECT_NONE ? CLI_INPUT_LINE : CLI_INPUT_REJECT;
    }

    /* 3. 若当前行已被拒绝 (如已超长)，在遇到下一次回车之前静默丢弃所有输入 */
    if (input->reject != CLI_REJECT_NONE) return CLI_INPUT_NONE;

    /* 4. ANSI / VT100 转义控制序列有限状态机 (FSM) 处理分支 */
    if (input->escape != ESC_NONE)
    {
        /* 超长防挂起保护 */
        if (++input->escape_length > 32U)
        {
            input->reject = CLI_REJECT_CONTROL;
            return CLI_INPUT_NONE;
        }

        switch (input->escape)
        {
        case ESC_START:
            if (byte == '[') input->escape = ESC_CSI;
            else if (byte == 'O') input->escape = ESC_SS3;
            else if (byte == ']' || byte == 'P' || byte == '^' || byte == '_') input->escape = ESC_STRING;
            else if (byte >= 0x20U && byte <= 0x2FU) input->escape = ESC_INTERMEDIATE;
            else if (byte >= 0x30U && byte <= 0x7EU) input->escape = ESC_NONE;
            else input->reject = CLI_REJECT_CONTROL;
            break;
        case ESC_CSI: case ESC_SS3:
            if (byte >= 0x40U && byte <= 0x7EU) input->escape = ESC_NONE;
            else if (byte < 0x20U || byte > 0x3FU) input->reject = CLI_REJECT_CONTROL;
            break;
        case ESC_INTERMEDIATE:
            if (byte >= 0x30U && byte <= 0x7EU) input->escape = ESC_NONE;
            else if (byte < 0x20U || byte > 0x2FU) input->reject = CLI_REJECT_CONTROL;
            break;
        case ESC_STRING:
            if (byte == 7U) input->escape = ESC_NONE; /* BEL 结束符 */
            else if (byte == 27U) input->escape = ESC_STRING_END;
            break;
        case ESC_STRING_END:
            input->escape = (byte == '\\') ? ESC_NONE : ESC_STRING;
            break;
        default:
            input->reject = CLI_REJECT_CONTROL;
            break;
        }
        return CLI_INPUT_NONE;
    }

    /* 5. 捕获转义序列起始符 ESC (0x1B = 27) */
    if (byte == 27U)
    {
        input->escape = ESC_START;
        input->escape_length = 0U;
        return CLI_INPUT_NONE;
    }

    /* 6. 捕获退格与删除键 (Backspace: 0x08, DEL: 0x7F) */
    if (byte == '\b' || byte == 127U)
    {
        if (input->length == 0U) return CLI_INPUT_NONE;
        --input->length;
        return CLI_INPUT_ERASE;
    }

    /* 7. 接纳可打印字符与制表符 (Tab 或 ASCII 32~126) */
    if (byte == '\t' || (byte >= 32U && byte <= 126U))
    {
        if (input->length >= CLI_BUFFER_SIZE - 1U)
        {
            input->reject = CLI_REJECT_LENGTH;
            return CLI_INPUT_NONE;
        }
        input->line[input->length++] = (char)byte;
        return CLI_INPUT_ECHO;
    }

    /* 8. 遇到未识别的异常二进制控制字符 (如 '\0' 注入攻击)，拒绝整行命令 */
    input->reject = CLI_REJECT_CONTROL;
    return CLI_INPUT_NONE;
}

/**
 * @brief       原地分词算法实现 (In-Place Tokenizer)
 * @param[in,out] line: 待切分的原始字符串 (就地修改)
 * @param[out]  argv: 参数指针数组
 * @param[in]   capacity: 最大参数容量
 * @return      int: 切分出的参数总个数 (argc)；超出容量限制返回 -1
 * @note        【零内存分配原地切分算法】：
 *              1. 循环跳过单词之间的空格或 '\t'；
 *              2. 记录当前参数的首字符地址至 `argv[count++]`；
 *              3. 扫描至该单词末尾，若遇到空格则用 '\0' 截断该词，成为独立的 C 风格字符串；
 *              4. 严格校验参数总数不超过 capacity (8)，彻底防御因超多参数引起的数组越界。
 */
int cli_tokenize(char *line, char **argv, unsigned int capacity)
{
    unsigned int count = 0U;
    char *cursor = line;

    while (*cursor != '\0')
    {
        /* 1. 跳过前导空白字符 (空格或制表符) */
        while (*cursor == ' ' || *cursor == '\t') ++cursor;
        if (*cursor == '\0') break;

        /* 2. 检查是否超出参数容量上限 */
        if (count == capacity) return -1;

        /* 3. 记录当前参数的起始地址 */
        argv[count++] = cursor;

        /* 4. 寻找当前参数的结尾边界 */
        while (*cursor != '\0' && *cursor != ' ' && *cursor != '\t') ++cursor;

        /* 5. 原地替换为空字符 '\0' 以终结该参数字符串 */
        if (*cursor != '\0') *cursor++ = '\0';
    }
    return (int)count;
}
