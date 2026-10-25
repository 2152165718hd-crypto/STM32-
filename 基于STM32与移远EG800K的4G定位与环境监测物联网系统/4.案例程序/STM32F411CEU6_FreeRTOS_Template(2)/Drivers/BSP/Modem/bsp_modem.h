/**
 * ******************************************************************************
 * @file    bsp_modem.h
 * @brief   STM32F411 与 4G 模组 (EG800K) 物理接口驱动头文件 (USART1 + DMA)
 *          - USART1 硬件引脚初始化 (PB6: TX, PB7: RX, PB8: DTR 保持唤醒)
 *          - DMA2 环形接收 (DMA_CIRCULAR) 与单次发送 (DMA_NORMAL)
 *          - 无锁单生产者单消费者 (SPSC) 环形缓冲区接收接口
 *          - 串口空闲中断 (IDLE) 与 DMA 半传输/传输完成并发防重读竞争恢复机制
 * ******************************************************************************
 */

#ifndef BSP_MODEM_H
#define BSP_MODEM_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief   初始化模组串口通信硬件外设 (USART1, GPIO, DMA, 中断向量)
 * @retval  1: 初始化成功且已开启 DMA 空闲接收; 0: 硬件初始化失败
 */
int bsp_modem_init(void);

/**
 * @brief   通过 DMA 异步向模组发送数据流
 * @param   data: 待发送数据首地址
 * @param   size: 字节长度
 * @retval  1: 成功启动 DMA 发送; 0: 发送通道正忙或参数非法
 */
int bsp_modem_write(const void *data, size_t size);

/**
 * @brief   查询当前模组串口 DMA 发送通道是否空闲
 * @retval  1: 空闲; 0: 正在发送中
 */
int bsp_modem_tx_idle(void);

/**
 * @brief   从模组环形接收缓冲区读取数据 (非阻塞无锁读取)
 * @param[out] data: 目标数据缓冲区指针
 * @param   capacity: 最大可接收容量
 * @retval  实际提取出的字节数
 */
size_t bsp_modem_read(void *data, size_t capacity);

/**
 * @brief   清空模组接收环形缓冲区中的未读数据
 */
void bsp_modem_discard(void);

/**
 * @brief   获取串口数据丢弃/溢出错误累计计数
 * @retval  丢包计数值
 */
uint32_t bsp_modem_loss_epoch(void);

/**
 * @brief   轮询模组串口硬件异常并执行自愈恢复 (Watchdog Recovery)
 * @note    监测 DMA 发送卡死 (超时 3 秒) 及接收帧错误/溢出，自动复位 DMA 通道。
 */
void bsp_modem_poll_recover(void);

/**
 * @brief   USART1 全局中断服务处理函数
 */
void bsp_modem_uart_irq(void);

/**
 * @brief   DMA2 Stream2 (USART1 RX) 中断服务处理函数
 */
void bsp_modem_rx_dma_irq(void);

/**
 * @brief   DMA2 Stream7 (USART1 TX) 中断服务处理函数
 */
void bsp_modem_tx_dma_irq(void);

#ifdef __cplusplus
}
#endif

#endif /* BSP_MODEM_H */
