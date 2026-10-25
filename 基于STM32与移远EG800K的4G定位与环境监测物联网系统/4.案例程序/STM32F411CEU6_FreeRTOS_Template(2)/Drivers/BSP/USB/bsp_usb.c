/**
 ******************************************************************************
 * @file    bsp_usb.c
 * @brief   板级支持包 - USB OTG FS 全速底层控制器硬件驱动实现
 *          - STM32F411 专用 1.25KB Packet RAM 科学切分与 FIFO 初始化
 *          - GPIO 引脚复用 (PA11: DM, PA12: DP, AF10)
 *          - IN 端点硬件传输安全中止与 FIFO 清刷
 *          - 故障停机状态下的有界硬件轮询应急发送
 ******************************************************************************
 */

#include "BSP/USB/bsp_usb.h"

/* USB OTG FS 底层控制器 PCD 句柄 */
PCD_HandleTypeDef hpcd_USB_OTG_FS;

/**
 * @brief       初始化板载 USB OTG FS 硬件外设与端点 FIFO
 * @param[in]   context: 关联的上层协议栈句柄指针
 * @return      HAL_StatusTypeDef: HAL_OK 表示初始化成功
 * @note        【Packet RAM FIFO 硬件容量科学推导与切分算法】：
 *              1. STM32F411 片上集成的全速 USB OTG FS 拥有 1.25 KB 专用双端口数据包 RAM (Packet RAM)；
 *              2. 按 32 位无符号字 (Word) 计算，硬件总物理容量严格等于 320 个字 (1280 字节)；
 *              3. 本驱动按如下算法对 320 字空间进行科学切分：
 *                 - RX FIFO: 分配 0x80 = 128 words (512 字节)，供所有 OUT 端点共享接收控制包与数据包；
 *                 - TX FIFO 0 (EP0 IN 控制传输): 分配 0x40 = 64 words (256 字节)；
 *                 - TX FIFO 1 (EP1 IN CDC 数据传输): 分配 0x40 = 64 words (256 字节)；
 *                 - TX FIFO 2 (EP2 IN CDC 中断通知): 分配 0x20 = 32 words (128 字节)；
 *                 - 总消耗: 128 + 64 + 64 + 32 = 288 words <= 320 words，严格不超标且留有安全裕量；
 *              4. 禁用 VBUS 硬件引脚检测 (vbus_sensing_enable = 0)，释放 PA9 引脚供串口自由复用。
 */
HAL_StatusTypeDef bsp_usb_init(void *context)
{
    HAL_StatusTypeDef result;

    hpcd_USB_OTG_FS.Instance = USB_OTG_FS;
    hpcd_USB_OTG_FS.Init.dev_endpoints = 4U;
    hpcd_USB_OTG_FS.Init.use_dedicated_ep1 = 0U;
    hpcd_USB_OTG_FS.Init.dma_enable = 0U;
    hpcd_USB_OTG_FS.Init.low_power_enable = 0U;
    hpcd_USB_OTG_FS.Init.phy_itface = PCD_PHY_EMBEDDED;
    hpcd_USB_OTG_FS.Init.Sof_enable = 0U;
    hpcd_USB_OTG_FS.Init.speed = PCD_SPEED_FULL;
    hpcd_USB_OTG_FS.Init.vbus_sensing_enable = 0U;
    hpcd_USB_OTG_FS.Init.lpm_enable = 0U;
    hpcd_USB_OTG_FS.pData = context;

    result = HAL_PCD_Init(&hpcd_USB_OTG_FS);
    if (result != HAL_OK) return result;

    /* 划分专用 Packet RAM FIFO (合计 288 words <= 320 words) */
    result = HAL_PCDEx_SetRxFiFo(&hpcd_USB_OTG_FS, 0x80U);
    if (result == HAL_OK) result = HAL_PCDEx_SetTxFiFo(&hpcd_USB_OTG_FS, 0U, 0x40U);
    if (result == HAL_OK) result = HAL_PCDEx_SetTxFiFo(&hpcd_USB_OTG_FS, 1U, 0x40U);
    if (result == HAL_OK) result = HAL_PCDEx_SetTxFiFo(&hpcd_USB_OTG_FS, 2U, 0x20U);

    if (result != HAL_OK) (void)HAL_PCD_DeInit(&hpcd_USB_OTG_FS);
    return result;
}

/**
 * @brief       USB 底层硬件引脚与时钟 MSP 初始化
 * @param[in]   pcd: PCD 控制句柄指针
 * @note        配置 PA11 为 OTG_FS_DM、PA12 为 OTG_FS_DP (复用功能 AF10，超高速无上下拉)；
 *              使能 USB_OTG_FS 外设时钟并将 NVIC 中断优先级配置为 6。
 */
void HAL_PCD_MspInit(PCD_HandleTypeDef *pcd)
{
    GPIO_InitTypeDef pins = {0};
    if (pcd->Instance != USB_OTG_FS) return;

    /* 1. 使能 GPIOA 与系统配置时钟 */
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_SYSCFG_CLK_ENABLE();

    /* 2. 配置 PA11 (DM) 与 PA12 (DP) 为复用功能 AF10 */
    pins.Pin = GPIO_PIN_11 | GPIO_PIN_12;
    pins.Mode = GPIO_MODE_AF_PP;
    pins.Pull = GPIO_NOPULL;
    pins.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    pins.Alternate = GPIO_AF10_OTG_FS;
    HAL_GPIO_Init(GPIOA, &pins);

    /* 3. 使能 USB 全速核心时钟 (48MHz) */
    __HAL_RCC_USB_OTG_FS_CLK_ENABLE();

    /* 4. 配置中断优先级为 6 (受控于 FreeRTOS BASEPRI=5 管理) */
    HAL_NVIC_SetPriority(OTG_FS_IRQn, BSP_USB_IRQ_PRIORITY, 0U);
    HAL_NVIC_EnableIRQ(OTG_FS_IRQn);
}

/**
 * @brief       USB 底层硬件引脚与时钟反初始化 (释放资源)
 */
void HAL_PCD_MspDeInit(PCD_HandleTypeDef *pcd)
{
    if (pcd->Instance != USB_OTG_FS) return;

    __HAL_RCC_USB_OTG_FS_CLK_DISABLE();
    HAL_GPIO_DeInit(GPIOA, GPIO_PIN_11 | GPIO_PIN_12);
    HAL_NVIC_DisableIRQ(OTG_FS_IRQn);
}

/**
 * @brief USB 全局中断分发入口
 */
void bsp_usb_irq_handler(void) { HAL_PCD_IRQHandler(&hpcd_USB_OTG_FS); }

/**
 * @brief 关闭 USB 硬件中断并执行数据/指令屏障
 */
void bsp_usb_irq_disable(void)
{
    HAL_NVIC_DisableIRQ(OTG_FS_IRQn);
    __DSB(); __ISB();
}

/**
 * @brief 开启 USB 硬件中断
 */
void bsp_usb_irq_enable(void) { HAL_NVIC_EnableIRQ(OTG_FS_IRQn); }

/**
 * @brief       安全中止指定 IN 端点的当前硬件传输并清刷对应 FIFO
 * @param[in]   endpoint: IN 端点逻辑地址
 * @retval      1: 中止成功; 0: 参数错误或硬件清刷超时
 * @note        【硬件中止操作时序】：
 *              1. 屏蔽端点发送为空中断 (DIEPEMPMSK)，防止产生野中断；
 *              2. 调用 HAL_PCD_EP_Abort 中止端点传输并调用 USB_FlushTxFifo 清刷硬件 FIFO；
 *              3. 清除 IN 端点中断标志位 (DIEPINT = 0xFFFFFFFF)；
 *              4. 清空 PCD 句柄中的发送缓冲区指针与计数，使端点完全复位为空闲状态。
 */
uint8_t bsp_usb_abort_transmit(uint8_t endpoint)
{
    uint32_t index = endpoint & 0x0FU;
    USB_OTG_INEndpointTypeDef *ep;

    if ((endpoint & 0x80U) == 0U || index >= hpcd_USB_OTG_FS.Init.dev_endpoints) return 0U;

    /* 1. 屏蔽该端点的 FIFO 空中断 */
    ((USB_OTG_DeviceTypeDef *)((uint32_t)USB_OTG_FS + USB_OTG_DEVICE_BASE))->DIEPEMPMSK
        &= ~(1UL << index);

    /* 2. 调用底层接口中止传输并清刷该端点的 TX FIFO */
    if (HAL_PCD_EP_Abort(&hpcd_USB_OTG_FS, endpoint) != HAL_OK ||
        USB_FlushTxFifo(USB_OTG_FS, index) != HAL_OK) return 0U;

    /* 3. 清除该端点所有的挂起中断标志 */
    ep = (USB_OTG_INEndpointTypeDef *)((uint32_t)USB_OTG_FS + USB_OTG_IN_ENDPOINT_BASE +
                                      index * USB_OTG_EP_REG_SIZE);
    ep->DIEPINT = 0xFFFFFFFFU;

    /* 4. 清空上层 PCD 结构体中关于该端点的传输描述 */
    hpcd_USB_OTG_FS.IN_ep[index].xfer_buff = NULL;
    hpcd_USB_OTG_FS.IN_ep[index].xfer_len = 0U;
    hpcd_USB_OTG_FS.IN_ep[index].xfer_count = 0U;

    return 1U;
}

/**
 * @brief       致命崩溃 (HardFault) 状态下的极简单包有界硬件轮询发送
 * @param[in]   endpoint: IN 端点地址
 * @param[in]   buffer: 待发送数据指针
 * @param[in]   length: 发送字节数 (最大 63 字节，严禁等于 64 字节以避免引入 ZLP 零长包复杂逻辑)
 * @note        【极端安全边界设计】：
 *              1. 运行前置条件强校验：全局中断必须处于关闭状态 (__get_PRIMASK() != 0)，
 *                 长度不得超过 63 字节，端点有效且处于 USB_OTG_FS 实例中；
 *              2. 硬件状态安全检测：若总线存在复位 (USBRST)、挂起 (USBSUSP) 或断开 (DISCINT) 标志，
 *                 或者该端点已处于激活状态，或者 TX FIFO 空余空间不足，立即放弃发送；
 *              3. 双重超时安全兜底：
 *                 - 时钟基准超时：利用 DWT 周期差限制最大等待 20ms；
 *                 - 循环迭代上限：限制最大轮询 200,000 次；
 *                 两者只要有一个触发立即强制跳出，确保无论主机是否在线都绝对不会发生系统死锁。
 */
void bsp_usb_fault_send(uint8_t endpoint, const uint8_t *buffer, uint16_t length)
{
    USB_OTG_INEndpointTypeDef *ep;
    uint32_t index = endpoint & 0x0FU;
    uint32_t start, limit, iterations = 0U;
    const uint32_t abort_flags = USB_OTG_GINTSTS_USBRST | USB_OTG_GINTSTS_USBSUSP |
                                 USB_OTG_GINTSTS_DISCINT;

    /* 1. 安全前置条件检查 */
    if (__get_PRIMASK() == 0U || buffer == NULL || length == 0U || length > 63U ||
        (endpoint & 0x80U) == 0U || index >= hpcd_USB_OTG_FS.Init.dev_endpoints ||
        hpcd_USB_OTG_FS.Instance != USB_OTG_FS) return;

    ep = (USB_OTG_INEndpointTypeDef *)((uint32_t)USB_OTG_FS + USB_OTG_IN_ENDPOINT_BASE +
                                      index * USB_OTG_EP_REG_SIZE);

    /* 2. 硬件寄存器状态检查：若总线异常、端点正忙或 FIFO 空间不足，直接安全放弃 */
    if ((USB_OTG_FS->GINTSTS & abort_flags) != 0U || (ep->DIEPCTL & USB_OTG_DIEPCTL_EPENA) != 0U ||
        (ep->DTXFSTS & 0xFFFFU) < ((length + 3U) / 4U)) return;

    /* 3. 清除中断标志，调用底层接口配置发送长度 */
    ep->DIEPINT = 0xFFFFFFFFU;
    if (HAL_PCD_EP_Transmit(&hpcd_USB_OTG_FS, endpoint, (uint8_t *)buffer, length) != HAL_OK) return;

    /* 4. 屏蔽 FIFO 空中断，直接将数据写入硬件端点 FIFO */
    ((USB_OTG_DeviceTypeDef *)((uint32_t)USB_OTG_FS + USB_OTG_DEVICE_BASE))->DIEPEMPMSK
        &= ~(1UL << index);
    (void)USB_WritePacket(USB_OTG_FS, (uint8_t *)buffer, index, length, 0U);

    /* 5. 启动双重超时轮询等待硬件传输完成 (XFRC 标志) */
    start = DWT->CYCCNT;
    limit = (SystemCoreClock / 1000U) * 20U; /* 20ms 硬件时限 */
    while ((ep->DIEPINT & USB_OTG_DIEPINT_XFRC) == 0U &&
           (USB_OTG_FS->GINTSTS & abort_flags) == 0U &&
           (uint32_t)(DWT->CYCCNT - start) < limit && ++iterations < 200000U) { }

    /* 清除传输完成中断标志 */
    ep->DIEPINT = USB_OTG_DIEPINT_XFRC;
}
