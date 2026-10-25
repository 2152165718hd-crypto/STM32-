/**
 ******************************************************************************
 * @file    app_config.h
 * @brief   系统与应用层全局集约配置文件
 *          集中管理应用层任务、CLI 交互终端、Console/USB CDC 通信服务及系统保护阈值
 ******************************************************************************
 */

#ifndef APP_CONFIG_H
#define APP_CONFIG_H

#ifdef __cplusplus
extern "C" {
#endif

/* ========================================================================== */
/*                      第一分区：Application 业务与 CLI 终端配置              */
/* ========================================================================== */

/**
 * @brief 心跳任务周期性日志输出开关
 *        0: 关闭心跳日志 (仅保持 LED 物理闪烁，避免占用控制台输出)
 *        1: 开启心跳日志 (每隔 5 秒向控制台打印一次当前系统 Tick 计数值)
 */
#ifndef HEARTBEAT_LOG_ENABLED
#define HEARTBEAT_LOG_ENABLED           0
#endif

/**
 * @brief CLI 命令行单行输入缓冲区最大字节容量 (含末尾 '\0')
 *        限制单条命令长度不超过 127 个有效字符，防止恶意超长输入或缓冲区溢出
 */
#define CLI_BUFFER_SIZE                 128U

/**
 * @brief CLI 命令行支持的最大分词参数数量 (包含命令本身，即 argc 最大值)
 *        例如 "led auto" 为 2 个参数；超过此限制将拒绝执行整行命令
 */
#define CLI_MAX_ARGS                    8U

/**
 * @brief CLI 任务诊断快照最大容量 (最大允许快照的任务数量)
 *        静态预分配 32 个 TaskStatus_t 空间，避免在诊断命令中动态分配内存 (pvPortMalloc)
 */
#define CLI_TASK_SNAPSHOT_CAPACITY       32U

/**
 * @brief CLI 回显字符单次向发送队列提交的最大超时时间 (单位: ms)
 *        控制终端输入回显的延迟上限，防止终端字符卡顿
 */
#define CLI_ECHO_TIMEOUT_MS             100U

/* ========================================================================== */
/*                      第二分区：IoT 物联网业务与系统服务参数配置            */
/* ========================================================================== */

/**
 * @brief 固件发布版本号字符串 (遵循语义化版本规范 Semantic Versioning)
 */
#define IOT_FIRMWARE_VERSION            "1.1.3"

/**
 * @brief 默认数据上报周期 (单位: 秒，出厂预设值 2s)
 */
#define IOT_REPORT_DEFAULT_S            2U

/**
 * @brief 用户允许设定的最小上报周期 (单位: 秒)
 */
#define IOT_REPORT_MIN_S                1U

/**
 * @brief 用户允许设定的最大上报周期 (单位: 秒, 3600s = 1小时)
 */
#define IOT_REPORT_MAX_S                3600U

/**
 * @brief GNSS 经纬度位置信息老化失效时限 (单位: ms, 超出该时间位置标记为过期失效)
 */
#define IOT_GNSS_STALE_MS               5000U

/**
 * @brief SHT31 温湿度读数老化失效时限 (单位: ms)
 */
#define IOT_SENSOR_STALE_MS             3000U

/**
 * @brief SHT31 温湿度环境传感器采样工作周期 (单位: ms, 1000ms = 1Hz)
 */
#define IOT_SENSOR_PERIOD_MS            1000U

/**
 * @brief TFT LCD 仪表盘微缓存差分刷新周期 (单位: ms, 200ms = 5Hz)
 */
#define IOT_UI_PERIOD_MS                200U

/**
 * @brief 移远 EG800K 4G 模组 USART1 物理通信波特率
 */
#define IOT_MODEM_BAUD                  115200U

/**
 * @brief USART1 DMA 接收双缓冲/循环缓冲区单次容量 (单位: 字节)
 */
#define IOT_MODEM_RX_DMA_SIZE           2048U

/**
 * @brief 4G 模组无锁 SPSC 环形接收缓冲区容量 (单位: 字节)
 */
#define IOT_MODEM_RX_RING_SIZE          4096U

/**
 * @brief 4G Modem USART1 / DMA 中断抢占优先级 (NVIC Priority)
 */
#define IOT_IRQ_PRIORITY                6U

/**
 * @brief IoT 业务异步请求队列深度 (最大允许堆叠的 IOT_REQ_xxx 请求数量)
 */
#define IOT_REQUEST_DEPTH               12U

/**
 * @brief MQTT 发布/订阅 Topic 主题字符串缓冲区最大容量 (单位: 字节)
 */
#define IOT_TOPIC_SIZE                  192U

/**
 * @brief OneNET 物模型 JSON 负载生成缓冲区最大容量 (单位: 字节)
 */
#define IOT_PAYLOAD_SIZE                2048U

/**
 * @brief EG800K 单行 AT 命令/回复缓冲区最大容量 (单位: 字节)
 */
#define IOT_AT_LINE_SIZE                2048U

/**
 * @brief 单条下发 AT 格式化命令缓冲区最大容量 (单位: 字节)
 */
#define IOT_AT_COMMAND_SIZE             512U

/**
 * @brief Flash 双 Bank 磨损均衡日志存储区 Bank 0 基地址 (STM32F411 Sector 6, 128KB)
 */
#define IOT_CONFIG_BANK0                0x08040000UL

/**
 * @brief Flash 双 Bank 磨损均衡日志存储区 Bank 1 基地址 (STM32F411 Sector 7, 128KB)
 */
#define IOT_CONFIG_BANK1                0x08060000UL

/**
 * @brief 单个 Flash Bank 的物理扇区容量 (128KB = 0x00020000 字节)
 */
#define IOT_CONFIG_BANK_SIZE            0x00020000UL



/* ========================================================================== */
/*                      第二分区：SYSTEM 底层延时与保护阈值配置               */
/* ========================================================================== */

/**
 * @brief 非阻塞上下文中单次忙等待 (Busy-Wait) 的最大允许时延上限 (单位: ms)
 *        在 ISR 中断、临界区或调度器未启动等无法调用 vTaskDelay 的上下文中，
 *        若在此类上下文中传入过大的延时，会导致系统严重卡死或错过中断。
 *        通过配置此硬上限 (默认 1000ms)，并在 delay_ms() 中触发断言，强制规范编码安全。
 */
#define DELAY_MAX_BUSY_MS               1000U


/* ========================================================================== */
/*                      第三分区：Services 控制台与 USB CDC 服务配置          */
/* ========================================================================== */

/**
 * @brief 终端会话是否强制校验主机端 DTR (Data Terminal Ready) 控制信号
 *        1: 严格模式。必须在上位机串口助手打开端口并置高 DTR 后才激活控制台交互；
 *           若主机关闭终端，自动挂起输出并重置交互会话，防止无连接时输出队列被堆满；
 *        0: 宽松模式。只要 USB 枚举成功完成即可直接交互，适用于某些不拉高 DTR 的上位机软件。
 */
#ifndef USB_CDC_REQUIRE_DTR
#define USB_CDC_REQUIRE_DTR             1
#endif

/**
 * @brief 致命故障 (HardFault 等) 发生时是否尝试通过 USB 辅助通道输出故障帧简报
 *        1: 启用应急 USB 轮询发送。仅在硬件状态完好且不在 USB 中断内时发送 59 字节 ASCII 简报；
 *        0: 禁用 (推荐默认)。完全依赖 RAM 快照与调试器，将死机处理耗时压缩到绝对极限。
 *        注意：RAM 快照 g_crash_dump 始终具有最高优先级，无论此宏取值如何均会完整保存。
 */
#ifndef USB_CDC_FAULT_OUTPUT
#define USB_CDC_FAULT_OUTPUT            0
#endif

/**
 * @brief 单条发送记录槽 (TX Record Slot) 的最大数据载荷容量 (单位: 字节)
 *        单条提交的字符串或数据块不得超过此大小；必须是 4 字节整数倍以保证对齐。
 */
#define USB_CDC_TX_RECORD_SIZE          1024U

/**
 * @brief 异步发送队列深度 (TX Record 静态槽位数量)
 *        系统预分配 8 个槽位，支持多个任务并发提交数据，由唯一的后台 usb_tx 任务排队发送。
 */
#define USB_CDC_TX_QUEUE_DEPTH          8U

/**
 * @brief 供 CLI 消费的专用接收流缓冲区容量 (FreeRTOS StreamBuffer 大小，单位: 字节)
 *        设计为 256 字节，支持在调度器挂起或中断上下文中使用 xStreamBufferSendFromISR 投递。
 */
#define USB_CDC_RX_STREAM_SIZE          256U

/**
 * @brief 供非 RTOS 或通用轮询消费的无锁环形接收缓冲区容量 (单位: 字节)
 *        容量必须严格为 2 的幂次方 (如 1024)，以便使用高效的位与运算代替取模除法运算。
 */
#define USB_CDC_RX_RING_SIZE            1024U

/**
 * @brief 单条记录底层物理端点发送硬件最大超时时限 (单位: ms)
 */
#define USB_CDC_TX_TIMEOUT_MS           2000U

/**
 * @brief 控制台格式化输出互斥锁获取与提交超时时限 (单位: ms)
 */
#define USB_CDC_CONSOLE_TIMEOUT_MS      250U

#ifdef __cplusplus
}
#endif

#endif /* APP_CONFIG_H */
