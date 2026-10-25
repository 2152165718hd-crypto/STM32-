/**
 * ******************************************************************************
 * @file    bsp_modem.c
 * @brief   STM32F411 与 4G 模组 (EG800K) 物理接口驱动实现文件 (USART1 + DMA)
 *          - 实现 USART1 硬件底层初始化与引脚复用配置
 *          - 实现 DMA2 双通道收发与内存屏障 (__DMB) 无锁环形队列
 *          - 解决 UART IDLE 空闲中断与 DMA HT/TC 中断并发重放关键竞态问题
 *          - 实现 DMA 发送卡死检测与接收总线错误自愈恢复机制
 * ******************************************************************************
 */

#include "BSP/Modem/bsp_modem.h"
#include "stm32f4xx_hal.h"
#include "app_config.h"
#include <string.h>

/* USART1 与 DMA 控制句柄 */
static UART_HandleTypeDef uart;
static DMA_HandleTypeDef rx_dma, tx_dma;

/* DMA 物理接收缓冲区、应用层环形缓冲区及发送缓冲区 */
static uint8_t dma_rx[IOT_MODEM_RX_DMA_SIZE];
static uint8_t ring[IOT_MODEM_RX_RING_SIZE];
static uint8_t tx_buffer[2048];

/* 环形缓冲区头尾指针及丢包计数 (volatile 修饰防编译器激进优化) */
static volatile uint32_t head = 0;
static volatile uint32_t tail = 0;
static volatile uint32_t loss = 0;

/* 发送繁忙与接收错误状态标志 */
static volatile uint8_t tx_busy = 0;
static volatile uint8_t rx_error = 0;

/* DMA 接收游标位置跟踪 */
static uint16_t rx_position = 0;
static uint32_t tx_started = 0;

/**
 * @brief   初始化模组串口通信硬件外设 (USART1, GPIO, DMA, 中断向量)
 * @retval  1: 初始化成功且已开启 DMA 空闲接收; 0: 硬件初始化失败
 * @note    【硬件引脚定义】：
 *          - PB6: USART1_TX (AF7, 复用推挽)
 *          - PB7: USART1_RX (AF7, 复用浮空/上拉)
 *          - PB8: EG800K DTR (通用推挽输出，拉低保持唤醒)
 *          - DMA2_Stream2_Channel4: USART1_RX (循环模式 DMA_CIRCULAR)
 *          - DMA2_Stream7_Channel4: USART1_TX (单次模式 DMA_NORMAL)
 */
int bsp_modem_init(void)
{
    GPIO_InitTypeDef g = {0};

    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_USART1_CLK_ENABLE();
    __HAL_RCC_DMA2_CLK_ENABLE();

    /* PB8: 模组 DTR，保持唤醒；模组供电由开发板处理。 */
    GPIOB->BSRR = (uint32_t)GPIO_PIN_8 << 16;
    g.Pin = GPIO_PIN_8;
    g.Mode = GPIO_MODE_OUTPUT_PP;
    g.Pull = GPIO_NOPULL;
    g.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOB, &g);

    /* PB6 (TX), PB7 (RX) 复用配置为 USART1 */
    g.Pin = GPIO_PIN_6 | GPIO_PIN_7;
    g.Mode = GPIO_MODE_AF_PP;
    g.Pull = GPIO_PULLUP;
    g.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    g.Alternate = GPIO_AF7_USART1;
    HAL_GPIO_Init(GPIOB, &g);

    /* USART1 串口参数配置 (115200 8-N-1) */
    uart.Instance = USART1;
    uart.Init.BaudRate = IOT_MODEM_BAUD;
    uart.Init.WordLength = UART_WORDLENGTH_8B;
    uart.Init.StopBits = UART_STOPBITS_1;
    uart.Init.Parity = UART_PARITY_NONE;
    uart.Init.Mode = UART_MODE_TX_RX;
    uart.Init.HwFlowCtl = UART_HWCONTROL_NONE;
    uart.Init.OverSampling = UART_OVERSAMPLING_16;

    /* DMA2 Stream2 Channel4: 接收通道 (循环模式) */
    rx_dma.Instance = DMA2_Stream2;
    rx_dma.Init.Channel = DMA_CHANNEL_4;
    rx_dma.Init.Direction = DMA_PERIPH_TO_MEMORY;
    rx_dma.Init.PeriphInc = DMA_PINC_DISABLE;
    rx_dma.Init.MemInc = DMA_MINC_ENABLE;
    rx_dma.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
    rx_dma.Init.MemDataAlignment = DMA_MDATAALIGN_BYTE;
    rx_dma.Init.Mode = DMA_CIRCULAR;
    rx_dma.Init.Priority = DMA_PRIORITY_HIGH;
    rx_dma.Init.FIFOMode = DMA_FIFOMODE_DISABLE;

    /* DMA2 Stream7 Channel4: 发送通道 (单次模式) */
    tx_dma.Instance = DMA2_Stream7;
    tx_dma.Init = rx_dma.Init;
    tx_dma.Init.Direction = DMA_MEMORY_TO_PERIPH;
    tx_dma.Init.Mode = DMA_NORMAL;

    if (HAL_DMA_Init(&rx_dma) != HAL_OK || HAL_DMA_Init(&tx_dma) != HAL_OK)
        return 0;

    __HAL_LINKDMA(&uart, hdmarx, rx_dma);
    __HAL_LINKDMA(&uart, hdmatx, tx_dma);

    if (HAL_UART_Init(&uart) != HAL_OK)
        return 0;

    /* 配置中断优先级并使能中断 */
    HAL_NVIC_SetPriority(USART1_IRQn, IOT_IRQ_PRIORITY, 0);
    HAL_NVIC_EnableIRQ(USART1_IRQn);
    HAL_NVIC_SetPriority(DMA2_Stream2_IRQn, IOT_IRQ_PRIORITY, 0);
    HAL_NVIC_EnableIRQ(DMA2_Stream2_IRQn);
    HAL_NVIC_SetPriority(DMA2_Stream7_IRQn, IOT_IRQ_PRIORITY, 0);
    HAL_NVIC_EnableIRQ(DMA2_Stream7_IRQn);

    /* 启动 DMA 空闲行接收模式 (ReceiveToIdle) */
    return HAL_UARTEx_ReceiveToIdle_DMA(&uart, dma_rx, sizeof(dma_rx)) == HAL_OK;
}

/**
 * @brief   通过 DMA 异步向模组发送数据流
 * @param   data: 待发送数据首地址
 * @param   size: 字节长度
 * @retval  1: 成功启动 DMA 发送; 0: 发送通道正忙或参数非法
 */
int bsp_modem_write(const void *data, size_t size)
{
    if (!data || !size || size > sizeof(tx_buffer) || tx_busy)
        return 0;

    memcpy(tx_buffer, data, size);
    tx_busy = 1;
    tx_started = HAL_GetTick();

    if (HAL_UART_Transmit_DMA(&uart, tx_buffer, (uint16_t)size) != HAL_OK)
    {
        (void)HAL_UART_AbortTransmit(&uart);
        tx_busy = 0;
        return 0;
    }
    return 1;
}

/**
 * @brief   查询当前模组串口 DMA 发送通道是否空闲
 * @retval  1: 空闲; 0: 正在发送中
 */
int bsp_modem_tx_idle(void)
{
    return !tx_busy;
}

/**
 * @brief   从模组环形接收缓冲区读取数据 (非阻塞无锁单消费者)
 * @param[out] data: 目标数据缓冲区指针
 * @param   capacity: 最大可接收容量
 * @retval  实际提取出的字节数
 * @note    使用 ARM 数据内存屏障 (__DMB) 确保在多核或乱序执行架构下指针同步安全。
 */
size_t bsp_modem_read(void *data, size_t capacity)
{
    uint8_t *out = data;
    size_t n = 0;

    while (n < capacity && tail != head)
    {
        out[n++] = ring[tail & (IOT_MODEM_RX_RING_SIZE - 1U)];
        __DMB();
        tail++;
    }
    return n;
}

/**
 * @brief   清空模组接收环形缓冲区中的未读数据
 */
void bsp_modem_discard(void)
{
    tail = head;
}

/**
 * @brief   获取串口数据丢弃/溢出错误累计计数
 */
uint32_t bsp_modem_loss_epoch(void)
{
    return loss;
}

/**
 * @brief   轮询模组串口硬件异常并执行自愈恢复 (Watchdog Recovery)
 * @note    监测 DMA 发送卡死 (超时 3 秒) 及接收帧错误/溢出，自动复位 DMA 通道。
 */
void bsp_modem_poll_recover(void)
{
    /* 发送看门狗：超过 3000ms 未触发完成回调则强制中止并释放忙标志 */
    if (tx_busy && HAL_GetTick() - tx_started > 3000U)
    {
        (void)HAL_UART_AbortTransmit(&uart);
        tx_busy = 0;
        loss++;
    }

    /* 接收硬件异常自愈：若触发帧错误或溢出错误，重新初始化接收流 */
    if (rx_error)
    {
        rx_error = 0;
        (void)HAL_UART_AbortReceive(&uart);
        rx_position = 0;
        bsp_modem_discard();
        if (HAL_UARTEx_ReceiveToIdle_DMA(&uart, dma_rx, sizeof(dma_rx)) != HAL_OK)
            rx_error = 1;
    }
}

/**
 * @brief   UART DMA 空闲行接收与半传输/满传输事件中断回调函数
 * @param   handle: 串口句柄
 * @param   position: 当前触发事件在 DMA 缓冲区中的位置偏移
 * @note    【高波特率并发重放消除算法】：
 *          1. 在串口接收大量连续突发数据 (如 Wi-Fi 扫描或基站列表) 时，UART 硬件空闲中断 (IDLE)
 *             与 DMA 半传输 (HT) 或传输完成 (TC) 中断可能同时挂起竞争。
 *          2. 若直接依赖回调传入的 position，较晚响应的中断可能重复拷贝已经被 IDLE 中断提取过的数据。
 *          3. 解决方案：直接实时读取硬件 DMA 当前剩余计数器寄存器：
 *             `position = sizeof(dma_rx) - __HAL_DMA_GET_COUNTER(&rx_dma)`
 *             以硬件物理实时指针为绝对准绳，计算 rx_position 步进量，从物理机制上彻底消除了重复读字节的可能！
 */
void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *handle, uint16_t position)
{
    if (handle != &uart || position > sizeof(dma_rx))
        return;

    /* 实时读取底层硬件 DMA 剩余计数寄存器计算真实游标 */
    position = (uint16_t)(sizeof(dma_rx) - __HAL_DMA_GET_COUNTER(&rx_dma));

    while (rx_position != (position % sizeof(dma_rx)))
    {
        uint8_t byte = dma_rx[rx_position];
        rx_position = (uint16_t)((rx_position + 1U) % sizeof(dma_rx));

        /* 写入环形队列 (长度为 2 的幂，利用位与运算取模) */
        if (head - tail < IOT_MODEM_RX_RING_SIZE)
        {
            ring[head & (IOT_MODEM_RX_RING_SIZE - 1U)] = byte;
            __DMB();
            head++;
        }
        else
        {
            loss++; /* 环形缓冲区溢出丢包 */
        }
    }
}

/**
 * @brief   UART DMA 发送完成回调函数
 */
void HAL_UART_TxCpltCallback(UART_HandleTypeDef *handle)
{
    if (handle == &uart)
        tx_busy = 0;
}

/**
 * @brief   UART 硬件错误回调函数 (过载、噪声、帧格式错误)
 */
void HAL_UART_ErrorCallback(UART_HandleTypeDef *handle)
{
    if (handle == &uart)
    {
        rx_error = 1;
        loss++;
    }
}

void bsp_modem_uart_irq(void)
{
    HAL_UART_IRQHandler(&uart);
}

void bsp_modem_rx_dma_irq(void)
{
    HAL_DMA_IRQHandler(&rx_dma);
}

void bsp_modem_tx_dma_irq(void)
{
    HAL_DMA_IRQHandler(&tx_dma);
}
