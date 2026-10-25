/**
 ******************************************************************************
 * @file    console.c
 * @brief   USB CDC 虚拟串口全功能通信子系统实现
 *          - 基于静态记录槽 (Record Slots) 与索引队列的无动态内存并发发送引擎
 *          - 独立后台发送守护任务 (usb_tx) 独占端点硬件收发控制
 *          - 会话生命周期状态机 (Session State Machine) 与防跨重连串线机制
 *          - 硬件超时自动中止 (EP Abort) 与未停机槽位防野写钉住锁死保护
 *          - FreeRTOS StreamBuffer (面向 CLI 任务) 与无锁环形缓冲区双重接收通道
 *          - CDC 控制传输行编码 (Line Coding) 与 DTR 终端握手信号追踪
 ******************************************************************************
 */

#include "console/console.h"
#include "console/console_port.h"
#include "SYSTEM/delay/delay.h"
#include "BSP/USB/bsp_usb.h"
#include "app_config.h"
#include "FreeRTOS.h"
#include "stream_buffer.h"
#include "usbd_core.h"
#include "usbd_cdc.h"
#include "usbd_desc.h"
#include "task.h"
#include "queue.h"
#include "semphr.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* 环形缓冲区快速位与取模掩码 (SIZE 必须为 2 的幂) */
#define RX_MASK                 (USB_CDC_RX_RING_SIZE - 1U)

/* 后台 USB 发送专用任务堆栈深度 (以 32 位字为单位) */
#define TX_TASK_STACK_WORDS     512U

/* 中断紧急事件记录队列深度 */
#define ISR_EVENT_DEPTH         8U

/**
 * @brief 静态发送记录槽位结构体 (对齐 4 字节以满足 USB FIFO 32 位字搬运)
 */
typedef struct
{
    uint32_t session;                       /*!< 提交该记录时的会话代次 (用于丢弃跨重连的陈旧输出) */
    uint32_t sequence;                      /*!< 全局递增的提交序号 (供 usb_cdc_drain 追踪发送进度) */
    uint16_t length;                        /*!< 本记录实际承载的数据有效字节数 */
    uint16_t reserved;                      /*!< 4 字节对齐保留填充字段 */
    uint8_t data[USB_CDC_TX_RECORD_SIZE];   /*!< 数据缓冲区 (深拷贝所有权归本槽位独占) */
} tx_record_t;

/**
 * @brief 中断服务函数事件记录结构体
 */
typedef struct
{
    uint32_t code;      /*!< 事件类型码 */
    uint32_t value;     /*!< 事件附加参数值 */
    uint32_t session;   /*!< 发生事件时的会话代次 */
} isr_event_t;

/* ST 官方 USB 设备核心全局控制句柄 */
static USBD_HandleTypeDef hUsbDeviceFS;

/* 供 CLI 消费的 FreeRTOS 接收流缓冲区句柄 */
static StreamBufferHandle_t s_rx_stream;

/* 预分配的 8 个静态发送记录槽位数组 */
static __align(4) tx_record_t s_records[USB_CDC_TX_QUEUE_DEPTH];

/* 静态队列与信号量控制块及底层存储数组 */
static StaticQueue_t s_pending_control, s_free_control, s_event_control;
static uint8_t s_pending_storage[USB_CDC_TX_QUEUE_DEPTH];
static uint8_t s_free_storage[USB_CDC_TX_QUEUE_DEPTH];
static uint8_t s_event_storage[ISR_EVENT_DEPTH * sizeof(isr_event_t)];
static QueueHandle_t s_pending, s_free, s_events;

/* 互斥信号量：提交锁、格式化递归锁、排空同步锁 */
static StaticSemaphore_t s_submit_control, s_console_control, s_drain_control;
static SemaphoreHandle_t s_submit_mutex, s_console_mutex, s_drain_mutex;

/* 静态后台发送任务控制块与堆栈 */
static StaticTask_t s_tx_task_control;
static StackType_t s_tx_stack[TX_TASK_STACK_WORDS];
static TaskHandle_t s_tx_task;

/* 静态 StreamBuffer 控制块与底层存储 */
static StaticStreamBuffer_t s_stream_control;
static uint8_t s_stream_storage[USB_CDC_RX_STREAM_SIZE + 1U];

/* USB 物理端点直接收取的单包硬件接收缓冲区 (4 字节对齐) */
static __align(4) uint8_t s_usb_rx[USB_CDC_TX_RECORD_SIZE];

/* 通用无锁环形接收缓冲区及其头尾索引 */
static uint8_t s_ring[USB_CDC_RX_RING_SIZE];
static volatile uint16_t s_rx_head, s_rx_tail;
static volatile uint16_t s_ring_session_head;

/* 格式化打印临时静态中转缓冲区 (受 s_console_mutex 严格互斥保护) */
static char s_format_buffer[USB_CDC_TX_RECORD_SIZE];

/* 全局会话代次与类对象生命周期代次 */
static volatile uint32_t s_session = 1U, s_class_epoch;

/* 接收端丢字代次追踪计数器 */
static volatile uint32_t s_rx_loss_epoch, s_ring_loss_epoch;

/* 提交与完成序号计数器 (供 drain 同步追踪) */
static volatile uint32_t s_submitted, s_finished, s_failed_transfers;
static uint32_t s_drained_failures;
static volatile console_status_t s_last_failure = CONSOLE_IO_ERROR;

/* 核心状态标志位 */
static volatile uint8_t s_class_active;     /*!< CDC 类是否处于就绪激活状态 */
static volatile uint8_t s_dtr;              /*!< 上位机终端 DTR 握手控制线电平状态 */
static volatile uint8_t s_transfer_done;    /*!< 当前物理端点是否发送完成 */
static volatile uint8_t s_fault;            /*!< 系统是否已崩溃进入致命故障模式 */
static volatile uint8_t s_rtos_started;     /*!< FreeRTOS 调度器是否已成功运行 */
static volatile uint8_t s_transport_error;  /*!< 硬件端点传输错误标志 */
static volatile uint8_t s_initialized;      /*!< USB CDC 子系统是否已初始化 */
static uint8_t s_session_opened;

/* 诊断统计结构体实例 */
static usb_cdc_stats_t s_stats;

/* 环形缓冲区读端状态上下文 */
static uint32_t s_ring_reader_session, s_ring_reader_loss;
static uint8_t s_ring_discard, s_ring_skip_lf;

/* 虚拟串口波特率配置 (默认 115200 8N1) */
static USBD_CDC_LineCodingTypeDef s_line_coding = {115200U, 0U, 0U, 8U};

/**
 * @brief       短时屏蔽中断原子保护 (保存并恢复原中断状态)
 */
static uint32_t irq_lock(void)
{
    uint32_t mask = __get_PRIMASK();
    __disable_irq();
    __DMB();
    return mask;
}

/**
 * @brief       恢复原中断状态
 */
static void irq_unlock(uint32_t mask)
{
    __DMB();
    __set_PRIMASK(mask);
}

/**
 * @brief       32 位防溢出无损饱和累加计数器算法
 */
static void add_count(uint32_t *counter, uint32_t amount)
{
    *counter = (amount > UINT32_MAX - *counter) ? UINT32_MAX : *counter + amount;
}

/**
 * @brief       记录发送数据丢弃与错误统计
 */
static void record_drop(size_t bytes, console_status_t result)
{
    uint32_t mask = irq_lock();
    add_count(&s_stats.tx_dropped, 1U);
    add_count(&s_stats.tx_dropped_bytes, bytes > UINT32_MAX ? UINT32_MAX : (uint32_t)bytes);
    if (result == CONSOLE_TIMEOUT) add_count(&s_stats.tx_timeouts, 1U);
    if (result == CONSOLE_CANCELLED) add_count(&s_stats.tx_cancelled, 1U);
    if (result == CONSOLE_IO_ERROR) add_count(&s_stats.tx_io_errors, 1U);
    irq_unlock(mask);
}

/**
 * @brief       将毫秒转换为 FreeRTOS 任务超时 Tick
 */
static TickType_t timeout_ticks(uint32_t ms)
{
    uint64_t ticks = ((uint64_t)ms * configTICK_RATE_HZ + 999U) / 1000U;
    return (ticks >= portMAX_DELAY) ? portMAX_DELAY - 1U : (TickType_t)ticks;
}

/**
 * @brief       计算剩余超时预算 Tick
 */
static TickType_t remaining_ticks(TickType_t start, TickType_t budget)
{
    TickType_t elapsed = xTaskGetTickCount() - start;
    return elapsed >= budget ? 0U : budget - elapsed;
}

/**
 * @brief       检查 USB CDC 发送通路是否处于完全就绪状态 (无锁快速检查)
 */
static uint8_t ready_unlocked(void)
{
    return (uint8_t)(s_initialized && s_class_active && !s_fault &&
        hUsbDeviceFS.dev_state == USBD_STATE_CONFIGURED &&
        (!USB_CDC_REQUIRE_DTR || s_dtr));
}

/**
 * @brief       通知后台 usb_tx 发送任务开始处理新事件或排队记录
 */
static void notify_tx(void)
{
    if (!s_rtos_started || s_fault || s_tx_task == NULL) return;
    if (__get_IPSR() != 0U)
    {
        BaseType_t wake = pdFALSE;
        vTaskNotifyGiveFromISR(s_tx_task, &wake);
        portYIELD_FROM_ISR(wake);
    }
    else
    {
        xTaskNotifyGive(s_tx_task);
    }
}

/**
 * @brief       推进会话代次编号 (当发生 USB 复位、断开或 DTR 重连时调用)
 * @note        【会话隔离防串线核心设计】：
 *              1. 记录当前环形缓冲区的写头位置，重连后的新读者从当前位置重新开始，丢弃旧半条命令；
 *              2. 递增全局 s_session 代次编号；
 *              3. 唤醒发送任务快速清理旧会话的待发送残留数据。
 */
static void change_session(void)
{
    s_ring_session_head = s_rx_head;
    ++s_session;
    notify_tx();
}

/**
 * @brief       处理底层上报的 USB 总线事件
 */
void usb_cdc_bus_event(usb_cdc_bus_event_t event)
{
    if (s_fault) return;
    if (event == USB_CDC_BUS_RESET || event == USB_CDC_BUS_DISCONNECT)
    {
        s_class_active = 0U;
        s_dtr = 0U;
        ++s_class_epoch;
        s_transport_error = 0U;
        if (event == USB_CDC_BUS_RESET) add_count(&s_stats.resets, 1U);
    }
    change_session();
}

/**
 * @brief       USB CDC 类协议栈初始化回调函数 (配置端点与接收缓冲)
 */
static int8_t cdc_init(void)
{
    if (s_fault) return USBD_FAIL;
    s_class_active = 1U;
    s_dtr = 0U;
    s_transport_error = 0U;
    ++s_class_epoch;
    change_session();
    if (!USB_CDC_REQUIRE_DTR)
    {
        if (s_session_opened) add_count(&s_stats.reconnects, 1U);
        s_session_opened = 1U;
    }
    return (int8_t)USBD_CDC_SetRxBuffer(&hUsbDeviceFS, s_usb_rx);
}

/**
 * @brief       USB CDC 类协议栈反初始化回调函数 (端点关闭与状态重置)
 */
static int8_t cdc_deinit(void)
{
    if (s_fault) return USBD_FAIL;
    s_class_active = 0U;
    s_dtr = 0U;
    ++s_class_epoch;
    change_session();
    return USBD_OK;
}

/**
 * @brief       CDC 控制类请求回调函数 (Line Coding 配置与 DTR 信号解析)
 * @note        【控制请求协议与 DTR 检测】：
 *              1. CDC_SET_LINE_CODING：解析上位机下发的 7 字节波特率与数据格式；
 *              2. CDC_SET_CONTROL_LINE_STATE：上位机打开/关闭串口调试助手时触发。
 *                 通过判断 request->wValue 的 Bit 0 是否为 1 来实时更新 s_dtr 状态；
 *                 当检测到 DTR 由 0 变 1 时判定为终端上线，递增会话并激活通信。
 */
static int8_t cdc_control(uint8_t command, uint8_t *buffer, uint16_t length)
{
    if (s_fault || buffer == NULL) return USBD_FAIL;
    switch (command)
    {
    case CDC_SET_LINE_CODING:
        if (length != 7U) return USBD_FAIL;
        s_line_coding.bitrate = (uint32_t)buffer[0] | ((uint32_t)buffer[1] << 8) |
                               ((uint32_t)buffer[2] << 16) | ((uint32_t)buffer[3] << 24);
        s_line_coding.format = buffer[4];
        s_line_coding.paritytype = buffer[5];
        s_line_coding.datatype = buffer[6];
        break;
    case CDC_GET_LINE_CODING:
        if (length != 7U) return USBD_FAIL;
        buffer[0] = (uint8_t)s_line_coding.bitrate;
        buffer[1] = (uint8_t)(s_line_coding.bitrate >> 8);
        buffer[2] = (uint8_t)(s_line_coding.bitrate >> 16);
        buffer[3] = (uint8_t)(s_line_coding.bitrate >> 24);
        buffer[4] = s_line_coding.format;
        buffer[5] = s_line_coding.paritytype;
        buffer[6] = s_line_coding.datatype;
        break;
    case CDC_SET_CONTROL_LINE_STATE:
    {
        USBD_SetupReqTypedef *request = (USBD_SetupReqTypedef *)buffer;
        uint8_t dtr;
        if (length != 0U || request->wLength != 0U) return USBD_FAIL;
        dtr = (uint8_t)(request->wValue & 1U);
        if (dtr != s_dtr)
        {
            s_dtr = dtr;
            if (dtr && USB_CDC_REQUIRE_DTR)
            {
                if (s_session_opened) add_count(&s_stats.reconnects, 1U);
                s_session_opened = 1U;
            }
            change_session();
        }
        break;
    }
    default:
        break;
    }
    return USBD_OK;
}

/**
 * @brief 弱定义 USB 接收完成回调，供应用层选择性扩展覆盖
 */
__weak void usb_cdc_rx_callback(uint16_t length) { (void)length; }

/**
 * @brief       USB 数据到达中断服务函数 (OUT 端点收到数据包)
 * @note        【双通道并行分发与溢出代次追踪】：
 *              1. 通道 1 (无锁环形缓冲区 s_ring)：
 *                 逐字节存入环形缓冲区，遇满则直接递增溢出丢弃计数，绝不反向污染尾指针；
 *              2. 通道 2 (FreeRTOS 流缓冲区 s_rx_stream)：
 *                 调用 xStreamBufferSendFromISR 将整包写入流缓冲区供 CLI 任务阻塞读取。
 *                 即使在调度器暂停期间，FreeRTOS StreamBuffer 依然支持中断写入！
 *                 若写入字节数小于接收长度，说明流缓冲区已满，递增 s_rx_loss_epoch 标记发生丢字；
 *              3. 准备下一次接收：重新提交 s_usb_rx 地址并调用 USBD_CDC_ReceivePacket 开启硬件接收。
 */
static int8_t cdc_receive(uint8_t *buffer, uint32_t *length)
{
    BaseType_t wake = pdFALSE;
    uint32_t ring_lost = 0U;
    size_t written;

    if (s_fault || buffer == NULL || length == NULL || *length > sizeof(s_usb_rx)) return USBD_FAIL;

    if (ready_unlocked())
    {
        /* 1. 向无锁环形缓冲区逐字节写入 */
        for (uint32_t i = 0U; i < *length; ++i)
        {
            uint16_t next = (uint16_t)((s_rx_head + 1U) & RX_MASK);
            if (next == s_rx_tail) { ++ring_lost; continue; }
            s_ring[s_rx_head] = buffer[i];
            __DMB();
            s_rx_head = next;
        }
        if (ring_lost != 0U)
        {
            ++s_ring_loss_epoch;
            add_count(&s_stats.rx_ring_overflows, 1U);
            add_count(&s_stats.rx_ring_dropped_bytes, ring_lost);
        }

        /* 2. 向 FreeRTOS StreamBuffer 写入 (中断安全) */
        written = xStreamBufferSendFromISR(s_rx_stream, buffer, *length, &wake);
        if (written != *length)
        {
            ++s_rx_loss_epoch;
            add_count(&s_stats.rx_stream_overflows, 1U);
            add_count(&s_stats.rx_stream_dropped_bytes, (uint32_t)(*length - written));
        }

        usb_cdc_rx_callback((uint16_t)*length);
    }

    /* 3. 重新布设接收端点 */
    if (USBD_CDC_SetRxBuffer(&hUsbDeviceFS, s_usb_rx) != USBD_OK ||
        USBD_CDC_ReceivePacket(&hUsbDeviceFS) != USBD_OK) return USBD_FAIL;

    if (s_rtos_started) portYIELD_FROM_ISR(wake);
    return USBD_OK;
}

/**
 * @brief       USB 发送完成中断回调 (IN 端点成功完成物理传输)
 */
static int8_t cdc_complete(uint8_t *buffer, uint32_t *length, uint8_t endpoint)
{
    (void)buffer; (void)length; (void)endpoint;
    if (!s_fault)
    {
        s_transfer_done = 1U;
        notify_tx();
    }
    return USBD_OK;
}

/* CDC 接口标准操作函数表导出结构体 */
static USBD_CDC_ItfTypeDef USBD_Interface_fops_FS =
    {cdc_init, cdc_deinit, cdc_control, cdc_receive, cdc_complete};

/**
 * @brief       安全中止正在执行中的 IN 端点传输
 * @note        仅屏蔽 USB 中断，独占端点硬件操作，绝对不占用全局操作系统调度锁。
 */
static uint8_t abort_transfer(uint32_t epoch)
{
    USBD_CDC_HandleTypeDef *cdc;
    uint8_t stopped = 1U;
    bsp_usb_irq_disable();
    cdc = (USBD_CDC_HandleTypeDef *)hUsbDeviceFS.pClassData;
    if (s_class_epoch == epoch && cdc != NULL && cdc->TxState != 0U)
    {
        if (!bsp_usb_abort_transmit(CDC_IN_EP))
        {
            stopped = 0U;
            s_transport_error = 1U;
        }
        else
        {
            hUsbDeviceFS.ep_in[CDC_IN_EP & 0x0FU].total_length = 0U;
            cdc->TxState = 0U;
        }
    }
    bsp_usb_irq_enable();
    return stopped;
}

/**
 * @brief       单条记录物理发送主状态机 (运行于后台 usb_tx 独占任务中)
 * @note        【算法思路与内存槽位安全钉住机制】：
 *              1. 严格重获类指针：每次重试必须重新从 hUsbDeviceFS 获取 pClassData，
 *                 绝不在跨等待期间缓存该裸指针，防止因 USB 断开重连导致野指针解引用；
 *              2. 会话有效性判断：若该记录所属的 session 不等于当前 s_session，说明在等待发送期间
 *                 上位机发生了重新插拔或重连，直接取消本次传输并快速回收槽位；
 *              3. 超时中止与槽位钉住 (Pinning)：
 *                 - 若硬件发送超出 100ms 超时限制，调用 abort_transfer() 尝试停止端点；
 *                 - 【关键防内存踩踏保护】：若由于硬件控制器原因无法确认端点已经彻底停止，
 *                   绝对不能直接将该槽位释放回空闲队列！否则其他任务复用此槽位写入新数据时，
 *                   底层未停止的 DMA 或 FIFO 仍可能读取这块内存造成灾难性的内存篡改！
 *                   此时进入锁定循环将槽位死死钉住，直到后续总线复位 (Reset) 强制关闭端点后方可安全回收。
 */
static console_status_t transmit_record(tx_record_t *record)
{
    uint32_t epoch = 0U;
    uint8_t started = 0U;
    TickType_t start = xTaskGetTickCount();
    TickType_t budget = timeout_ticks(USB_CDC_TX_TIMEOUT_MS);
    console_status_t result;

    for (;;)
    {
        uint32_t mask = irq_lock();
        USBD_CDC_HandleTypeDef *cdc = (USBD_CDC_HandleTypeDef *)hUsbDeviceFS.pClassData;

        if (record->session != s_session || !ready_unlocked())
            result = CONSOLE_CANCELLED;
        else if (s_transport_error)
            result = CONSOLE_IO_ERROR;
        else if (cdc == NULL)
            result = CONSOLE_DISCONNECTED;
        else if (!started && cdc->TxState == 0U)
        {
            epoch = s_class_epoch;
            s_transfer_done = 0U;
            if (USBD_CDC_SetTxBuffer(&hUsbDeviceFS, record->data, record->length) != USBD_OK ||
                USBD_CDC_TransmitPacket(&hUsbDeviceFS) != USBD_OK)
                result = CONSOLE_IO_ERROR;
            else { started = 1U; result = CONSOLE_BUSY; }
        }
        else if (started && s_transfer_done)
            result = CONSOLE_ACCEPTED;
        else
            result = CONSOLE_BUSY;

        irq_unlock(mask);

        if (result != CONSOLE_BUSY) break;
        if (remaining_ticks(start, budget) == 0U) { result = CONSOLE_TIMEOUT; break; }

        /* 阻塞等待端点发送完成中断唤醒通知 */
        (void)ulTaskNotifyTake(pdTRUE, remaining_ticks(start, budget));
    }

    /* 若超时但硬件未能证明完全停机，锁定钉住槽位 */
    if (started && result != CONSOLE_ACCEPTED && !abort_transfer(epoch))
    {
        while (s_class_epoch == epoch)
        {
            (void)ulTaskNotifyTake(pdTRUE, timeout_ticks(20U));
        }
    }
    return result;
}

/**
 * @brief       后台 USB 发送专用任务入口函数 (usb_tx 守护任务)
 * @note        优先级为 4，独占 IN 端点，循环排空待发送队列与中断日志队列。
 */
static void tx_task_entry(void *argument)
{
    (void)argument;
    s_rtos_started = 1U;

    for (;;)
    {
        uint8_t index;
        isr_event_t event;

        /* 1. 优先处理常规应用任务排队提交的数据槽位 */
        if (xQueueReceive(s_pending, &index, 0U) == pdPASS)
        {
            console_status_t result = transmit_record(&s_records[index]);
            uint32_t mask = irq_lock();
            if (result == CONSOLE_ACCEPTED)
            {
                add_count(&s_stats.tx_completed, 1U);
            }
            else
            {
                ++s_failed_transfers;
                s_last_failure = result;
            }
            s_finished = s_records[index].sequence;
            irq_unlock(mask);

            if (result != CONSOLE_ACCEPTED) record_drop(s_records[index].length, result);

            /* 将处理完的槽位索引归还至空闲队列 s_free */
            configASSERT(xQueueSend(s_free, &index, 0U) == pdPASS);
            continue;
        }

        /* 2. 处理来自中断的高危事件日志打印 */
        if (xQueueReceive(s_events, &event, 0U) == pdPASS)
        {
            (void)console_printf_session(event.session, "[ISR] code=%lu value=%lu\r\n",
                                         (unsigned long)event.code, (unsigned long)event.value);
            continue;
        }

        /* 3. 无任务时休眠等待任务通知唤醒 (带 20ms 保底轮询时限) */
        (void)ulTaskNotifyTake(pdTRUE, timeout_ticks(20U));
    }
}

/**
 * @brief       初始化 USB CDC 全套协议栈与静态 RTOS 资源
 */
uint8_t usb_cdc_init(void)
{
    if (s_initialized) return USBD_OK;

    /* 1. 创建静态队列与同步信号量 (完全脱离 FreeRTOS heap_4 堆分配) */
    s_pending = xQueueCreateStatic(USB_CDC_TX_QUEUE_DEPTH, sizeof(uint8_t),
                                   s_pending_storage, &s_pending_control);
    s_free = xQueueCreateStatic(USB_CDC_TX_QUEUE_DEPTH, sizeof(uint8_t),
                                s_free_storage, &s_free_control);
    s_events = xQueueCreateStatic(ISR_EVENT_DEPTH, sizeof(isr_event_t),
                                  s_event_storage, &s_event_control);
    s_submit_mutex = xSemaphoreCreateMutexStatic(&s_submit_control);
    s_console_mutex = xSemaphoreCreateRecursiveMutexStatic(&s_console_control);
    s_drain_mutex = xSemaphoreCreateMutexStatic(&s_drain_control);
    s_rx_stream = xStreamBufferCreateStatic(USB_CDC_RX_STREAM_SIZE + 1U, 1U,
                                            s_stream_storage, &s_stream_control);

    configASSERT(s_pending && s_free && s_events && s_submit_mutex &&
                 s_console_mutex && s_drain_mutex && s_rx_stream);

    /* 2. 将 8 个空闲槽位索引推入 s_free 队列 */
    for (uint8_t i = 0U; i < USB_CDC_TX_QUEUE_DEPTH; ++i)
    {
        configASSERT(xQueueSend(s_free, &i, 0U) == pdPASS);
    }

    /* 3. 注册 ST USB 核心库、类驱动与接口回调 */
    if (USBD_Init(&hUsbDeviceFS, &VCP_Desc, 0U) != USBD_OK ||
        USBD_RegisterClass(&hUsbDeviceFS, &USBD_CDC) != USBD_OK ||
        USBD_CDC_RegisterInterface(&hUsbDeviceFS, &USBD_Interface_fops_FS) != USBD_OK ||
        USBD_Start(&hUsbDeviceFS) != USBD_OK)
    {
        (void)USBD_DeInit(&hUsbDeviceFS);
        return USBD_FAIL;
    }

    /* 4. 创建后台唯一的 USB 发送专属任务 (静态分配 512 字栈) */
    s_tx_task = xTaskCreateStatic(tx_task_entry, "usb_tx", TX_TASK_STACK_WORDS,
                                  NULL, 4U, s_tx_stack, &s_tx_task_control);
    configASSERT(s_tx_task != NULL);

    s_initialized = 1U;
    return USBD_OK;
}

uint8_t usb_cdc_is_connected(void)
{
    return (uint8_t)(s_initialized && hUsbDeviceFS.dev_state == USBD_STATE_CONFIGURED);
}

uint8_t usb_cdc_is_initialized(void) { return s_initialized; }

uint8_t usb_cdc_terminal_ready(void)
{
    uint32_t mask = irq_lock();
    uint8_t ready = ready_unlocked();
    irq_unlock(mask);
    return ready;
}

void usb_cdc_get_rx_state(usb_cdc_rx_state_t *state)
{
    uint32_t mask;
    if (state == NULL) return;
    mask = irq_lock();
    state->session = s_session;
    state->rx_loss_epoch = s_rx_loss_epoch;
    state->connected = usb_cdc_is_connected();
    state->terminal_ready = ready_unlocked();
    state->dtr = s_dtr;
    irq_unlock(mask);
}

void usb_cdc_get_stats(usb_cdc_stats_t *stats)
{
    uint32_t mask;
    if (stats == NULL) return;
    mask = irq_lock();
    *stats = s_stats;
    irq_unlock(mask);
}

/**
 * @brief       多任务安全的数据提交底层实现
 * @note        【三步安全提交算法】：
 *              1. 前置检查：验证长度、缓冲区有效性、当前上下文是否允许阻塞休眠；
 *              2. 槽位申请与深拷贝：
 *                 - 竞争获取 s_submit_mutex 排他锁；
 *                 - 从 s_free 空闲队列中弹出一个空闲槽位索引 index；
 *                 - 将调用者内存数据完整深拷贝 (memcpy) 至 s_records[index].data 中，
 *                   从此本层独占所有权，调用者返回后覆盖原数组绝不会影响已排队的内容；
 *              3. 入队与唤醒：将 index 推入 s_pending 队列，递增提交序号并唤醒 usb_tx 任务。
 */
static console_status_t submit_record(const void *buffer, size_t length, uint32_t timeout_ms,
                                     uint32_t expected_session, uint8_t bound)
{
    TickType_t start, budget;
    uint8_t index;
    uint32_t session, mask;
    console_status_t result;

    if ((buffer == NULL && length != 0U) || length > USB_CDC_TX_RECORD_SIZE)
    { record_drop(length, CONSOLE_INVALID); return CONSOLE_INVALID; }
    if (!delay_can_block() || !s_rtos_started)
    { record_drop(length, CONSOLE_CONTEXT); return CONSOLE_CONTEXT; }

    mask = irq_lock();
    session = bound ? expected_session : s_session;
    result = !ready_unlocked() || session != s_session ? CONSOLE_DISCONNECTED :
             (s_transport_error ? CONSOLE_IO_ERROR : CONSOLE_ACCEPTED);
    irq_unlock(mask);
    if (result != CONSOLE_ACCEPTED) { record_drop(length, result); return result; }
    if (length == 0U) return CONSOLE_ACCEPTED;

    start = xTaskGetTickCount();
    budget = timeout_ticks(timeout_ms);

    /* 获取提交互斥锁 */
    if (xSemaphoreTake(s_submit_mutex, budget) != pdTRUE)
    {
        result = budget == 0U ? CONSOLE_BUSY : CONSOLE_TIMEOUT;
        record_drop(length, result); return result;
    }

    /* 申请空闲记录槽位 */
    if (xQueueReceive(s_free, &index, remaining_ticks(start, budget)) != pdPASS)
    {
        xSemaphoreGive(s_submit_mutex);
        result = budget == 0U ? CONSOLE_BUSY : CONSOLE_TIMEOUT;
        record_drop(length, result); return result;
    }

    /* 开中断进行安全的内存深拷贝 */
    memcpy(s_records[index].data, buffer, length);
    s_records[index].length = (uint16_t)length;
    s_records[index].session = session;

    mask = irq_lock();
    if (session != s_session || !ready_unlocked())
    {
        result = CONSOLE_DISCONNECTED;
    }
    else if (s_transport_error)
    {
        result = CONSOLE_IO_ERROR;
    }
    else
    {
        s_records[index].sequence = s_submitted + 1U;
        /* 将槽位索引投递至待发送队列 */
        if (xQueueSend(s_pending, &index, 0U) == pdPASS)
        {
            ++s_submitted;
            add_count(&s_stats.tx_accepted, 1U);
            result = CONSOLE_ACCEPTED;
        }
        else result = CONSOLE_BUSY;
    }
    irq_unlock(mask);

    if (result != CONSOLE_ACCEPTED)
    {
        configASSERT(xQueueSend(s_free, &index, 0U) == pdPASS);
        record_drop(length, result);
    }
    xSemaphoreGive(s_submit_mutex);

    if (result == CONSOLE_ACCEPTED) notify_tx();
    return result;
}

console_status_t usb_cdc_submit(const void *buffer, size_t length, uint32_t timeout_ms)
{
    return submit_record(buffer, length, timeout_ms, 0U, 0U);
}

console_status_t usb_cdc_submit_session(uint32_t session, const void *buffer,
                                      size_t length, uint32_t timeout_ms)
{
    return submit_record(buffer, length, timeout_ms, session, 1U);
}

/**
 * @brief       格式化输出内核实现 (带递归锁保护与有界格式化缓冲区)
 */
static console_status_t console_vprintf(uint32_t session, uint8_t bound,
                                       const char *format, va_list arguments)
{
    int length;
    console_status_t result;

    if (format == NULL) return CONSOLE_INVALID;
    if (!delay_can_block() || !s_rtos_started)
    { record_drop(0U, CONSOLE_CONTEXT); return CONSOLE_CONTEXT; }

    /* 获取格式化专用递归互斥锁 */
    if (xSemaphoreTakeRecursive(s_console_mutex,
        timeout_ticks(USB_CDC_CONSOLE_TIMEOUT_MS)) != pdTRUE)
    { record_drop(0U, CONSOLE_TIMEOUT); return CONSOLE_TIMEOUT; }

    length = vsnprintf(s_format_buffer, sizeof(s_format_buffer), format, arguments);
    if (length < 0 || (size_t)length >= sizeof(s_format_buffer))
    {
        result = CONSOLE_INVALID;
        record_drop(length > 0 ? (size_t)length : 0U, result);
    }
    else
    {
        result = submit_record(s_format_buffer, (size_t)length,
                              USB_CDC_CONSOLE_TIMEOUT_MS, session, bound);
    }
    xSemaphoreGiveRecursive(s_console_mutex);
    return result;
}

console_status_t console_printf(const char *format, ...)
{
    va_list arguments;
    console_status_t result;
    va_start(arguments, format);
    result = console_vprintf(0U, 0U, format, arguments);
    va_end(arguments);
    return result;
}

console_status_t console_printf_session(uint32_t session, const char *format, ...)
{
    va_list arguments;
    console_status_t result;
    va_start(arguments, format);
    result = console_vprintf(session, 1U, format, arguments);
    va_end(arguments);
    return result;
}

/**
 * @brief       排空并同步等待当前之前所有已提交的发送记录完成物理输出
 * @note        【同步点排空算法】：
 *              1. 抓取进入时刻的全局提交计数 target = s_submitted；
 *              2. 轮询检查 s_finished 是否已超越或等于 target；
 *              3. 每次检查让渡 1 个 Tick (vTaskDelay(1))，直到全部完成或超时，
 *                 保证在调用复位 (reboot) 前所有控制台关键日志都已完整送出。
 */
console_status_t usb_cdc_drain(uint32_t timeout_ms)
{
    uint32_t target, session, failures;
    TickType_t start, budget;
    console_status_t result = CONSOLE_ACCEPTED;

    if (!delay_can_block() || !s_rtos_started || xTaskGetCurrentTaskHandle() == s_tx_task)
        return CONSOLE_CONTEXT;

    start = xTaskGetTickCount();
    budget = timeout_ticks(timeout_ms);
    if (xSemaphoreTake(s_drain_mutex, budget) != pdTRUE) return CONSOLE_TIMEOUT;

    uint32_t mask = irq_lock();
    target = s_submitted; session = s_session;
    irq_unlock(mask);

    for (;;)
    {
        mask = irq_lock();
        failures = s_failed_transfers;
        if (session != s_session || !ready_unlocked())
            result = CONSOLE_DISCONNECTED;
        else if (s_transport_error)
            result = CONSOLE_IO_ERROR;
        else if ((int32_t)(s_finished - target) >= 0)
        {
            if (failures != s_drained_failures) result = s_last_failure;
            s_drained_failures = failures;
            irq_unlock(mask);
            break;
        }
        irq_unlock(mask);

        if (result != CONSOLE_ACCEPTED) break;
        if (remaining_ticks(start, budget) == 0U) { result = CONSOLE_TIMEOUT; break; }
        vTaskDelay(1U);
    }
    xSemaphoreGive(s_drain_mutex);
    return result;
}

uint8_t usb_cdc_send(uint8_t *buffer, uint16_t length)
{
    console_status_t result = usb_cdc_submit(buffer, length, USB_CDC_CONSOLE_TIMEOUT_MS);
    return result == CONSOLE_ACCEPTED ? USBD_OK :
           (result == CONSOLE_BUSY || result == CONSOLE_TIMEOUT ||
            result == CONSOLE_DISCONNECTED ? USBD_BUSY : USBD_FAIL);
}

uint8_t usb_cdc_lock(void)
{
    return (uint8_t)(delay_can_block() && s_rtos_started &&
        xSemaphoreTakeRecursive(s_console_mutex, timeout_ticks(USB_CDC_CONSOLE_TIMEOUT_MS)) == pdTRUE);
}

void usb_cdc_unlock(void)
{
    if (delay_can_block() && s_rtos_started)
        (void)xSemaphoreGiveRecursive(s_console_mutex);
}

/**
 * @brief       单字符发送辅助实现 (供 fputc 重定向底层桥接)
 */
static console_status_t submit_character(char ch)
{
    console_status_t result;
    if (!delay_can_block() || !s_rtos_started)
        return usb_cdc_submit(&ch, 1U, 0U);

    if (xSemaphoreTakeRecursive(s_console_mutex, 0U) != pdTRUE)
    { record_drop(1U, CONSOLE_BUSY); return CONSOLE_BUSY; }

    result = usb_cdc_submit(&ch, 1U, 0U);
    xSemaphoreGiveRecursive(s_console_mutex);
    return result;
}

void usb_cdc_put_char(char ch) { (void)submit_character(ch); }
void usb_cdc_flush(void) { }

#if defined(__CC_ARM) || defined(__ARMCC_VERSION)
/**
 * @brief       重定向标准 C 库 fputc 至 USB CDC 虚拟串口
 */
int fputc(int ch, FILE *stream)
{
    console_status_t result;
    char byte = (char)ch;
    (void)stream;
    result = submit_character(byte);
    return result == CONSOLE_ACCEPTED ? ch : EOF;
}
#endif

uint8_t usb_cdc_record_event_from_isr(uint32_t code, uint32_t value)
{
    BaseType_t wake = pdFALSE;
    isr_event_t event = {code, value, s_session};

    if (__get_IPSR() == 0U || s_fault || !s_rtos_started || s_events == NULL) return 0U;

    if (xQueueSendFromISR(s_events, &event, &wake) != pdPASS)
    {
        uint32_t mask = irq_lock();
        add_count(&s_stats.isr_events_dropped, 1U);
        irq_unlock(mask);
        return 0U;
    }
    vTaskNotifyGiveFromISR(s_tx_task, &wake);
    portYIELD_FROM_ISR(wake);
    return 1U;
}

/**
 * @brief       以会话感知模式从 StreamBuffer 阻塞接收数据 (专供 CLI 单任务独占)
 * @note        【会话与丢字代次双重前后校验机制】：
 *              在调用 xStreamBufferReceive 前后均校验 session 与 loss_epoch：
 *              若在阻塞等待数据期间发生过 USB 拔插或重连，或者 StreamBuffer 发生过写满丢字，
 *              整个接收过程立刻返回失败并将 received 设为 0，防止把残破的半截命令交给解释器。
 */
usb_cdc_rx_status_t usb_cdc_receive_session(uint32_t session, uint32_t loss_epoch,
    void *dest, size_t capacity, uint32_t timeout_ms, size_t *received)
{
    usb_cdc_rx_state_t state;
    size_t count;

    if (received == NULL) return USB_CDC_RX_INVALID;
    *received = 0U;
    if (dest == NULL || capacity == 0U) return USB_CDC_RX_INVALID;
    if (!delay_can_block()) return USB_CDC_RX_CONTEXT;

    usb_cdc_get_rx_state(&state);
    if (state.session != session || !state.terminal_ready) return USB_CDC_RX_SESSION_CHANGED;
    if (state.rx_loss_epoch != loss_epoch) return USB_CDC_RX_LOSS;

    count = xStreamBufferReceive(s_rx_stream, dest, capacity, timeout_ticks(timeout_ms));

    usb_cdc_get_rx_state(&state);
    if (state.session != session || !state.terminal_ready) return USB_CDC_RX_SESSION_CHANGED;
    if (state.rx_loss_epoch != loss_epoch) return USB_CDC_RX_LOSS;

    *received = count;
    return count != 0U ? USB_CDC_RX_DATA : USB_CDC_RX_TIMEOUT;
}

uint8_t usb_cdc_discard_input(uint32_t session)
{
    uint8_t result = 0U;
    if (!delay_can_block() || s_rx_stream == NULL) return 0U;
    taskENTER_CRITICAL();
    if (session == s_session) result = (uint8_t)(xStreamBufferReset(s_rx_stream) == pdPASS);
    taskEXIT_CRITICAL();
    return result;
}

uint8_t usb_cdc_stream_flush(uint32_t session) { return usb_cdc_discard_input(session); }

/**
 * @brief 环形缓冲区读端会话同步校验
 */
static void ring_session_check(void)
{
    uint32_t mask = irq_lock();
    if (s_ring_reader_session != s_session)
    {
        s_rx_tail = s_ring_session_head;
        s_ring_reader_session = s_session;
        s_ring_reader_loss = s_ring_loss_epoch;
        s_ring_discard = s_ring_skip_lf = 0U;
    }
    irq_unlock(mask);
}

uint16_t usb_cdc_available(void)
{
    ring_session_check();
    return (uint16_t)((s_rx_head - s_rx_tail) & RX_MASK);
}

int16_t usb_cdc_get_char(void)
{
    uint8_t byte;
    uint32_t mask = irq_lock();
    ring_session_check();
    if (s_rx_head == s_rx_tail) { irq_unlock(mask); return -1; }
    byte = s_ring[s_rx_tail];
    __DMB();
    s_rx_tail = (uint16_t)((s_rx_tail + 1U) & RX_MASK);
    irq_unlock(mask);
    return byte;
}

uint16_t usb_cdc_read(uint8_t *dest, uint16_t max_len)
{
    uint16_t count = 0U;
    int16_t byte;
    if (dest == NULL) return 0U;
    while (count < max_len && (byte = usb_cdc_get_char()) >= 0) dest[count++] = (uint8_t)byte;
    return count;
}

/**
 * @brief       从环形缓冲区解析读取一行完整文本 (扩展健壮版)
 * @note        【智能换行与丢字废弃状态机】：
 *              1. 丢字恢复模式 (s_ring_discard)：若前序发生过溢出丢字，状态机自动丢弃后续到达
 *                 的所有字符，直到捕获到换行符 ('\r' 或 '\n') 为止，实现快速重新对齐同步；
 *              2. CRLF 合并 (s_ring_skip_lf)：Windows 换行通常为 "\r\n"，读取 '\r' 后
 *                 自动跳过紧随其后的 '\n'，杜绝终端产生多余空行；
 *              3. 预先扫描 (Lookahead)：先扫描是否存在换行，若行完整且未超长才进行拷贝，
 *                 若整行长度超过 max_len 则标记溢出并跳过该行。
 */
usb_cdc_line_status_t usb_cdc_read_line_ex(char *dest, uint16_t max_len, uint16_t *length)
{
    uint16_t count = 0U, pos;
    uint8_t ended = 0U;
    uint32_t mask;

    if (dest == NULL || length == NULL || max_len < 2U) return USB_CDC_LINE_INVALID;
    dest[0] = '\0'; *length = 0U;

    ring_session_check();

    mask = irq_lock();
    if (s_ring_reader_loss != s_ring_loss_epoch)
    {
        s_ring_reader_loss = s_ring_loss_epoch;
        s_rx_tail = s_rx_head;
        s_ring_discard = 1U;
        irq_unlock(mask);
        return USB_CDC_LINE_OVERFLOW;
    }
    irq_unlock(mask);

    if (s_ring_skip_lf && usb_cdc_available() != 0U)
    {
        if (s_ring[s_rx_tail] == '\n') (void)usb_cdc_get_char();
        s_ring_skip_lf = 0U;
    }

    if (s_ring_discard)
    {
        int16_t byte;
        while ((byte = usb_cdc_get_char()) >= 0)
        {
            if (byte == '\r' || byte == '\n')
            {
                s_ring_discard = 0U;
                s_ring_skip_lf = (uint8_t)(byte == '\r');
                break;
            }
        }
        return USB_CDC_LINE_WAIT;
    }

    /* 预扫描检查行边界 */
    pos = s_rx_tail;
    uint16_t head = s_rx_head;
    while (pos != head)
    {
        if (s_ring[pos] == '\r' || s_ring[pos] == '\n') { ended = 1U; break; }
        ++count; pos = (uint16_t)((pos + 1U) & RX_MASK);
    }

    if (count >= max_len)
    {
        s_rx_tail = ended ? (uint16_t)((pos + 1U) & RX_MASK) : pos;
        s_ring_discard = (uint8_t)!ended;
        s_ring_skip_lf = (uint8_t)(ended && s_ring[pos] == '\r');
        return USB_CDC_LINE_OVERFLOW;
    }

    if (!ended) return USB_CDC_LINE_WAIT;

    /* 拷贝数据至用户缓冲区 */
    for (uint16_t i = 0U; i < count; ++i)
    {
        dest[i] = (char)s_ring[(s_rx_tail + i) & RX_MASK];
    }

    mask = irq_lock();
    if (s_ring_reader_session != s_session || s_ring_reader_loss != s_ring_loss_epoch)
    {
        irq_unlock(mask);
        dest[0] = '\0';
        return USB_CDC_LINE_OVERFLOW;
    }
    s_rx_tail = (uint16_t)((pos + 1U) & RX_MASK);
    s_ring_skip_lf = (uint8_t)(s_ring[pos] == '\r');
    irq_unlock(mask);

    dest[count] = '\0';
    *length = count;
    return USB_CDC_LINE_OK;
}

uint16_t usb_cdc_read_line(char *dest, uint16_t max_len)
{
    uint16_t length = 0U;
    return usb_cdc_read_line_ex(dest, max_len, &length) == USB_CDC_LINE_OK ? length : 0U;
}

void usb_cdc_rx_flush(void)
{
    uint32_t mask = irq_lock();
    s_rx_tail = s_rx_head;
    s_ring_reader_session = s_session;
    s_ring_reader_loss = s_ring_loss_epoch;
    s_ring_discard = s_ring_skip_lf = 0U;
    irq_unlock(mask);
}

void usb_cdc_fault_enter(void) { s_fault = 1U; }
uint8_t usb_cdc_in_fault(void) { return s_fault; }

void usb_cdc_irq_handler(void)
{
    if (!s_fault) bsp_usb_irq_handler();
}

void usb_cdc_poll_send(const uint8_t *buffer, uint16_t length)
{
#if USB_CDC_FAULT_OUTPUT
    if (!s_fault || __get_PRIMASK() == 0U || buffer == NULL || length == 0U || length > 63U ||
        !s_class_active || hUsbDeviceFS.dev_state != USBD_STATE_CONFIGURED ||
        (USB_CDC_REQUIRE_DTR && !s_dtr) || s_transport_error ||
        hUsbDeviceFS.pClassData == NULL ||
        ((USBD_CDC_HandleTypeDef *)hUsbDeviceFS.pClassData)->TxState != 0U) return;
    bsp_usb_fault_send(CDC_IN_EP, buffer, length);
#else
    (void)buffer; (void)length;
#endif
}

void usb_cdc_poll_send_str(const char *str)
{
    uint16_t length = 0U;
    if (str == NULL) return;
    while (length < 63U && str[length] != '\0') ++length;
    if (length < 63U || str[length] == '\0') usb_cdc_poll_send((const uint8_t *)str, length);
}
