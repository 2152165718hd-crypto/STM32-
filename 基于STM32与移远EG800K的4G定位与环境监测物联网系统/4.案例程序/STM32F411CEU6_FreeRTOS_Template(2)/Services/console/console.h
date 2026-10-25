/**
 ******************************************************************************
 * @file    console.h
 * @brief   系统级控制台与 USB CDC 通信服务公开接口头文件
 *          - 异步无锁/任务化发送队列与并发安全提交接口
 *          - 严格基于会话 (Session) 的终端输入输出隔离与防串线机制
 *          - FreeRTOS StreamBuffer (面向 CLI 任务) 与无锁环形缓冲区双接收通道
 *          - 全方位通信质量诊断统计 (丢字代次、溢出计数、超时与错误追踪)
 ******************************************************************************
 */

#ifndef SERVICES_CONSOLE_H
#define SERVICES_CONSOLE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 控制台数据提交状态码
 */
typedef enum
{
    CONSOLE_ACCEPTED = 0,   /*!< 数据已被安全拷贝入发送槽位并排队 (不代表物理端点已送达主机) */
    CONSOLE_BUSY,           /*!< 发送队列已满或资源暂时繁忙 */
    CONSOLE_TIMEOUT,        /*!< 等待空闲发送槽位超时 */
    CONSOLE_DISCONNECTED,   /*!< USB 处于断开或终端未就绪 (DTR 未拉高) 状态 */
    CONSOLE_INVALID,        /*!< 传入参数非法 (如空指针或长度超限) */
    CONSOLE_CONTEXT,        /*!< 调用上下文非法 (处于中断或调度器未启动时尝试阻塞等待) */
    CONSOLE_IO_ERROR,       /*!< 底层硬件传输发生 I/O 错误 */
    CONSOLE_CANCELLED       /*!< 传输因总线复位、重连或会话更迭被主动取消 */
} console_status_t;

/**
 * @brief 传统兼容状态码 (与 ST USBD 协议栈原生返回值保持兼容)
 */
typedef enum
{
    USB_CDC_OK = 0,         /*!< 操作成功 (已排队) */
    USB_CDC_BUSY = 1,       /*!< 繁忙 */
    USB_CDC_FAIL = 2        /*!< 失败 */
} usb_cdc_status_t;

/**
 * @brief 会话接收接口返回值状态枚举
 */
typedef enum
{
    USB_CDC_RX_DATA = 0,            /*!< 成功接收到有效数据 */
    USB_CDC_RX_TIMEOUT,             /*!< 在指定超时时间内无数据到达 */
    USB_CDC_RX_SESSION_CHANGED,     /*!< 等待期间终端断开或发生重连 (会话已更迭，旧数据作废) */
    USB_CDC_RX_LOSS,                /*!< 接收流缓冲区发生溢出丢字 (整条命令完整性被破坏) */
    USB_CDC_RX_INVALID,             /*!< 接收参数非法 */
    USB_CDC_RX_CONTEXT              /*!< 调用上下文非法 (禁止在中断中执行阻塞接收) */
} usb_cdc_rx_status_t;

/**
 * @brief USB CDC 接收端会话状态快照结构体
 */
typedef struct
{
    uint32_t session;           /*!< 当前会话唯一代次编号 (每次拔插/重连自增) */
    uint32_t rx_loss_epoch;     /*!< StreamBuffer 丢字代次计数 (发生溢出时自增) */
    uint8_t connected;          /*!< USB 枚举状态 (1: 已配置并枚举成功; 0: 未配置) */
    uint8_t terminal_ready;     /*!< 终端交互就绪标志 (枚举完成且 DTR 为 1) */
    uint8_t dtr;                /*!< 上位机 DTR 物理控制线当前状态 (1: 开启; 0: 关闭) */
} usb_cdc_rx_state_t;

/**
 * @brief USB 通信子系统综合诊断统计信息结构体
 */
typedef struct
{
    uint32_t tx_accepted;               /*!< 发送端成功接纳排队的记录数 */
    uint32_t tx_completed;              /*!< 物理端点成功完成握手发送的记录数 */
    uint32_t tx_dropped;                /*!< 因超时/取消/断开而被丢弃的记录数 */
    uint32_t tx_dropped_bytes;          /*!< 被丢弃的总字节数 */
    uint32_t tx_timeouts;               /*!< 发送硬件等待超时次数 */
    uint32_t tx_cancelled;              /*!< 因会话重置被取消的发送次数 */
    uint32_t tx_io_errors;              /*!< 底层端点 I/O 错误次数 */
    uint32_t isr_events_dropped;        /*!< 中断事件队列满丢弃数 */
    uint32_t rx_stream_overflows;       /*!< StreamBuffer 溢出次数 */
    uint32_t rx_stream_dropped_bytes;   /*!< StreamBuffer 溢出丢弃字节数 */
    uint32_t rx_ring_overflows;         /*!< 环形缓冲区溢出次数 */
    uint32_t rx_ring_dropped_bytes;     /*!< 环形缓冲区丢弃字节数 */
    uint32_t resets;                    /*!< USB 总线复位次数 */
    uint32_t reconnects;                /*!< 终端重新连接激活次数 */
} usb_cdc_stats_t;

/**
 * @brief 环形缓冲区单行读取状态枚举
 */
typedef enum
{
    USB_CDC_LINE_OK,            /*!< 成功读取到一行完整字符串 (遇到 '\r' 或 '\n') */
    USB_CDC_LINE_WAIT,          /*!< 行尚未结束，继续等待后续输入 */
    USB_CDC_LINE_OVERFLOW,      /*!< 单行字符超限或缓冲区发生溢出 */
    USB_CDC_LINE_INVALID        /*!< 传入参数非法 */
} usb_cdc_line_status_t;

/* ====================================================================
 * 系统状态与初始化 API
 * ==================================================================== */

/**
 * @brief       初始化控制台通信服务 (创建任务与静态同步对象)
 * @return      uint8_t: USBD_OK / USBD_FAIL
 */
uint8_t usb_cdc_init(void);

/**
 * @brief 控制台初始化别名
 */
static inline uint8_t console_init(void) { return usb_cdc_init(); }

/**
 * @brief       查询 USB CDC 驱动是否已完成初始化
 */
uint8_t usb_cdc_is_initialized(void);

/**
 * @brief       查询 USB 是否已完成枚举配置 (USBD_STATE_CONFIGURED)
 */
uint8_t usb_cdc_is_connected(void);

/**
 * @brief       查询终端是否已完全就绪 (枚举完成且 DTR 拉高)
 */
uint8_t usb_cdc_terminal_ready(void);

/**
 * @brief       原子获取当前接收端会话状态快照
 * @param[out]  state: 存放状态的结构体指针
 */
void usb_cdc_get_rx_state(usb_cdc_rx_state_t *state);

/**
 * @brief       获取系统通信诊断全量统计数据
 * @param[out]  stats: 存放统计指标的结构体指针
 */
void usb_cdc_get_stats(usb_cdc_stats_t *stats);

/* ====================================================================
 * 发送端核心 API (线程安全，支持多任务并发)
 * ==================================================================== */

/**
 * @brief       向发送队列提交一段数据 (深拷贝进静态槽位，非阻塞/带超时)
 * @param[in]   buf: 待发送数据指针
 * @param[in]   len: 待发送数据长度 (不得超过 USB_CDC_TX_RECORD_SIZE)
 * @param[in]   timeout_ms: 等待空闲发送槽位的最大超时时间 (ms)
 * @return      console_status_t: 提交结果
 */
console_status_t usb_cdc_submit(const void *buf, size_t len, uint32_t timeout_ms);

/**
 * @brief       线程安全的格式化打印 (类似于 printf，内部带互斥锁与深拷贝)
 * @param[in]   format: 格式化控制字符串
 * @return      console_status_t: 提交结果
 */
console_status_t console_printf(const char *format, ...);

/**
 * @brief       绑定特定会话代次提交数据 (防串线机制)
 */
console_status_t usb_cdc_submit_session(uint32_t session, const void *buf,
                                      size_t len, uint32_t timeout_ms);

/**
 * @brief       绑定特定会话代次的线程安全格式化打印
 */
console_status_t console_printf_session(uint32_t session, const char *format, ...);

/**
 * @brief       排空并同步等待当前之前所有已提交的发送记录完成物理输出
 * @param[in]   timeout_ms: 最大等待时限 (ms)
 * @return      console_status_t: CONSOLE_ACCEPTED 表示全部发送成功
 */
console_status_t usb_cdc_drain(uint32_t timeout_ms);

/**
 * @brief       传统兼容发送接口 (兼容 ST 官方 CDC 接口原型)
 */
uint8_t usb_cdc_send(uint8_t *buf, uint16_t len);

/**
 * @brief 输出单字符兼容接口 (供 fputc 重定向底层桥接)
 */
void usb_cdc_put_char(char ch);

/**
 * @brief 刷新发送缓冲兼容接口
 */
void usb_cdc_flush(void);

/**
 * @brief 获取格式化输出递归锁 (用于保护多段连续原子打印)
 */
uint8_t usb_cdc_lock(void);

/**
 * @brief 释放格式化输出递归锁
 */
void usb_cdc_unlock(void);

/**
 * @brief       在中断服务函数 (ISR) 中安全记录事件 (两数值参数，由 TX 任务异步格式化打印)
 * @param[in]   code: 事件类型码
 * @param[in]   value: 事件参数值
 * @return      1: 成功入队; 0: 队列满丢弃
 */
uint8_t usb_cdc_record_event_from_isr(uint32_t code, uint32_t value);

/* ====================================================================
 * 接收端核心 API (面向应用层与 CLI 消费)
 * ==================================================================== */

/**
 * @brief       以会话感知模式从 StreamBuffer 阻塞接收数据 (专供 CLI 单任务独占)
 * @param[in]   session: 预期的会话代次
 * @param[in]   loss_epoch: 预期的丢字代次
 * @param[out]  dest: 数据存放目标缓冲区
 * @param[in]   capacity: 缓冲区容量
 * @param[in]   timeout_ms: 阻塞等待超时时间 (ms)
 * @param[out]  received: 实际读出的有效字节数
 * @return      usb_cdc_rx_status_t: 接收状态 (仅当返回 USB_CDC_RX_DATA 时方可消费数据)
 */
usb_cdc_rx_status_t usb_cdc_receive_session(uint32_t session, uint32_t loss_epoch,
    void *dest, size_t capacity, uint32_t timeout_ms, size_t *received);

/**
 * @brief       清空当前会话的接收流缓冲区
 * @param[in]   session: 当前会话代次
 * @retval      1: 成功清空; 0: 会话不匹配拒绝操作
 */
uint8_t usb_cdc_discard_input(uint32_t session);

/**
 * @brief 兼容别名
 */
uint8_t usb_cdc_stream_flush(uint32_t session);

/**
 * @brief 查询环形缓冲区当前未读字节数
 */
uint16_t usb_cdc_available(void);

/**
 * @brief 从环形缓冲区读取单个字符 (非阻塞，无数据返回 -1)
 */
int16_t usb_cdc_get_char(void);

/**
 * @brief 从环形缓冲区读取指定字节数
 */
uint16_t usb_cdc_read(uint8_t *dest, uint16_t max_len);

/**
 * @brief       从环形缓冲区解析读取一行完整文本 (带溢出与代次校验扩展版)
 */
usb_cdc_line_status_t usb_cdc_read_line_ex(char *dest, uint16_t max_len,
                                         uint16_t *length);

/**
 * @brief 从环形缓冲区读取一行文本 (传统简版)
 */
uint16_t usb_cdc_read_line(char *dest, uint16_t max_len);

/**
 * @brief 清空环形缓冲区所有未读数据
 */
void usb_cdc_rx_flush(void);

#ifdef __cplusplus
}
#endif

#endif /* SERVICES_CONSOLE_H */
