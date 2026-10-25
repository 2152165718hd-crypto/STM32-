/**
 * ******************************************************************************
 * @file    bsp_lcd.c
 * @brief   STM32F411 与 ST7735 1.8寸 TFT 彩屏物理接口驱动实现文件 (SPI1 + DMA)
 *          - 实现 GPIO 控制线 (CS, DC, RES, BLK) 初始化与电平切换
 *          - 实现 SPI1 硬件高速单线主机模式驱动 (12MHz / 6MHz)
 *          - 实现 DMA2 Stream3 内存至外设硬件搬运与传输完成中断同步
 *          - 消除 DMA 启动开销与小包指令延迟的分流设计
 * ******************************************************************************
 */

#include "BSP/LCD/bsp_lcd.h"
#include "stm32f4xx_hal.h"
#include "SYSTEM/delay/delay.h"
#include "app_config.h"

/* SPI1 与 DMA 控制句柄 */
static SPI_HandleTypeDef spi;
static DMA_HandleTypeDef dma;

/* DMA 传输完成与出错标志 */
static volatile uint8_t done = 0;
static volatile uint8_t failed = 0;
static uint32_t errors = 0;

/**
 * @brief   初始化 LCD 硬件接口
 * @note    引脚分配:
 *          - PA1: LCD_BLK (通用推挽输出)
 *          - PA2: LCD_CS  (通用推挽输出)
 *          - PA3: LCD_DC  (通用推挽输出)
 *          - PA4: LCD_RES (通用推挽输出)
 *          - PA5: SPI1_SCK (AF5 复用功能)
 *          - PA7: SPI1_MOSI (AF5 复用功能)
 *          - DMA2_Stream3_Channel3: SPI1_TX
 */
int bsp_lcd_init(void)
{
    GPIO_InitTypeDef g = {0};

    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_SPI1_CLK_ENABLE();
    __HAL_RCC_DMA2_CLK_ENABLE();

    /* 默认电平状态：CS=1(未选中), DC=1(数据), RES=1(释放), BLK=0(熄灭) */
    GPIOA->BSRR = GPIO_PIN_2 | GPIO_PIN_3 | GPIO_PIN_4 | ((uint32_t)GPIO_PIN_1 << 16);

    g.Pin = GPIO_PIN_1 | GPIO_PIN_2 | GPIO_PIN_3 | GPIO_PIN_4;
    g.Mode = GPIO_MODE_OUTPUT_PP;
    g.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOA, &g);

    g.Pin = GPIO_PIN_5 | GPIO_PIN_7;
    g.Mode = GPIO_MODE_AF_PP;
    g.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    g.Alternate = GPIO_AF5_SPI1;
    HAL_GPIO_Init(GPIOA, &g);

    /* SPI1 主机模式配置: 单线仅发送、8位数据、模式0 (CPOL=0, CPHA=0) */
    spi.Instance = SPI1;
    spi.Init.Mode = SPI_MODE_MASTER;
    spi.Init.Direction = SPI_DIRECTION_1LINE;
    spi.Init.DataSize = SPI_DATASIZE_8BIT;
    spi.Init.CLKPolarity = SPI_POLARITY_LOW;
    spi.Init.CLKPhase = SPI_PHASE_1EDGE;
    spi.Init.NSS = SPI_NSS_SOFT;
    spi.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_8;
    spi.Init.FirstBit = SPI_FIRSTBIT_MSB;
    spi.Init.TIMode = SPI_TIMODE_DISABLE;
    spi.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
    spi.Init.CRCPolynomial = 7;

    /* DMA2 Stream3 Channel3 配置: 内存到外设 */
    dma.Instance = DMA2_Stream3;
    dma.Init.Channel = DMA_CHANNEL_3;
    dma.Init.Direction = DMA_MEMORY_TO_PERIPH;
    dma.Init.PeriphInc = DMA_PINC_DISABLE;
    dma.Init.MemInc = DMA_MINC_ENABLE;
    dma.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
    dma.Init.MemDataAlignment = DMA_MDATAALIGN_BYTE;
    dma.Init.Mode = DMA_NORMAL;
    dma.Init.Priority = DMA_PRIORITY_MEDIUM;
    dma.Init.FIFOMode = DMA_FIFOMODE_DISABLE;

    if (HAL_DMA_Init(&dma) != HAL_OK || HAL_SPI_Init(&spi) != HAL_OK)
    {
        errors++;
        return 0;
    }

    __HAL_LINKDMA(&spi, hdmatx, dma);

    HAL_NVIC_SetPriority(DMA2_Stream3_IRQn, IOT_IRQ_PRIORITY, 0);
    HAL_NVIC_EnableIRQ(DMA2_Stream3_IRQn);

    return 1;
}

/**
 * @brief   设置 LCD 片选信号 (CS, 低电平有效)
 */
void bsp_lcd_cs(int active)
{
    GPIOA->BSRR = active ? ((uint32_t)GPIO_PIN_2 << 16) : GPIO_PIN_2;
}

/**
 * @brief   设置 LCD 数据/命令控制线 (DC: 1=数据, 0=命令)
 */
void bsp_lcd_dc(int data)
{
    GPIOA->BSRR = data ? GPIO_PIN_3 : ((uint32_t)GPIO_PIN_3 << 16);
}

/**
 * @brief   设置 LCD 硬件复位信号 (RES, 低电平有效)
 */
void bsp_lcd_reset(int released)
{
    GPIOA->BSRR = released ? GPIO_PIN_4 : ((uint32_t)GPIO_PIN_4 << 16);
}

/**
 * @brief   设置屏幕背光 (BLK)
 */
void bsp_lcd_backlight(int on)
{
    GPIOA->BSRR = on ? GPIO_PIN_1 : ((uint32_t)GPIO_PIN_1 << 16);
}

void bsp_lcd_delay_ms(uint32_t ms)
{
    delay_ms(ms);
}

/**
 * @brief   向 LCD 屏幕物理发送原始字节数据流
 * @param   data: 待发送数据首地址
 * @param   size: 字节数
 * @retval  1: 发送成功; 0: 超时或失败
 * @note    【吞吐率与开销自适应优化策略】：
 *          1. 对于单字节命令、窗口设置坐标等小数据块 (size < 64 字节)，启动 DMA 控制器与中断通道
 *             的上下文切换开销远大于数据传输本身。此时直接调用 HAL_SPI_Transmit 执行轻量级轮询阻塞发送。
 *          2. 对于大面积图形填充、汉字点阵图及局部刷新 (size >= 64 字节)，启动硬件 DMA 进行线速搬运，
 *             释放 CPU 等待时间，并加入 100ms 硬件防挂死看门狗。
 */
int bsp_lcd_write(const uint8_t *data, size_t size)
{
    while (size)
    {
        uint16_t n = (uint16_t)(size > 65535U ? 65535U : size);
        uint32_t start = HAL_GetTick();

        if (n < 64U)
        {
            if (HAL_SPI_Transmit(&spi, (uint8_t *)data, n, 50) != HAL_OK)
            {
                errors++;
                return 0;
            }
        }
        else
        {
            done = failed = 0;
            if (HAL_SPI_Transmit_DMA(&spi, (uint8_t *)data, n) != HAL_OK)
            {
                errors++;
                return 0;
            }
            while (!done)
            {
                if (failed || HAL_GetTick() - start > 100U)
                {
                    (void)HAL_SPI_Abort(&spi);
                    errors++;
                    return 0;
                }
            }
        }
        data += n;
        size -= n;
    }
    return 1;
}

uint32_t bsp_lcd_errors(void)
{
    return errors;
}

/**
 * @brief   SPI DMA 传输完成回调函数
 */
void HAL_SPI_TxCpltCallback(SPI_HandleTypeDef *hspi)
{
    if (hspi == &spi)
        done = 1;
}

/**
 * @brief   SPI DMA 传输错误回调函数
 */
void HAL_SPI_ErrorCallback(SPI_HandleTypeDef *hspi)
{
    if (hspi == &spi)
    {
        failed = 1;
        done = 1;
    }
}

void bsp_lcd_dma_irq(void)
{
    HAL_DMA_IRQHandler(&dma);
}
