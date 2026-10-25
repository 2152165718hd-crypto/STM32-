/**
 ******************************************************************************
 * @file    usbd_conf.c
 * @brief   USB Device 底层 PCD 驱动与协议栈适配层实现
 *          针对 STM32F411CEU6 (WeAct BlackPill, PA11: DM, PA12: DP) 深度优化：
 *          - 中断优先级编译期合规校验 (受控于 FreeRTOS BASEPRI 安全管理)
 *          - 静态单实例 CDC 类控制块分配器 (消除动态 malloc 堆碎片与中断死锁)
 *          - 故障状态短路保护 (发生 HardFault 时屏蔽所有协议栈中断回调)
 *          - Packet RAM FIFO 硬件空间划分与抽象接口映射
 ******************************************************************************
 */

#include "stm32f4xx_hal.h"
#include "usbd_core.h"
#include "usbd_conf.h"
#include "usbd_cdc.h"
#include "console/console_port.h"
#include "BSP/USB/bsp_usb.h"
#include "FreeRTOSConfig.h"

/* 编译期静态校验：确保板级 USB 中断优先级处于 FreeRTOS 系统调用安全管理区间内 */
#if BSP_USB_IRQ_PRIORITY < configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY || BSP_USB_IRQ_PRIORITY > 15U
#error USB IRQ priority is outside the FreeRTOS syscall range
#endif

/* 静态单实例 CDC 类结构体存储 (消除堆内存分配依赖) */
static USBD_CDC_HandleTypeDef s_cdc_object;
static uint8_t s_cdc_allocated;

/**
 * @brief       USB 协议栈静态内存分配器实现
 * @param[in]   size: 申请字节数
 * @return      void*: 成功返回静态结构体指针；已分配或超限返回 NULL
 * @note        【中断安全与零堆碎片设计】：
 *              ST 官方 USB 驱动默认在 USBD_CDC_Init 中调用 malloc 分配控制块。
 *              在 RTOS 环境下，若在中断上下文或调度未起时触发 malloc，会导致堆互斥锁死锁
 *              或内存碎片化。采用静态单实例预分配，关中断原子保护，彻底消除动态堆风险。
 */
void *USBD_StaticAlloc(uint32_t size)
{
    uint32_t mask = __get_PRIMASK();
    void *result = NULL;
    __disable_irq();
    if (!s_cdc_allocated && size != 0U && size <= sizeof(s_cdc_object))
    {
        s_cdc_allocated = 1U;
        result = &s_cdc_object;
    }
    __set_PRIMASK(mask);
    return result;
}

/**
 * @brief       USB 协议栈静态内存释放器实现
 * @param[in]   object: 待释放的对象指针
 */
void USBD_StaticFree(void *object)
{
    uint32_t mask = __get_PRIMASK();
    __disable_irq();
    if (object == &s_cdc_object)
    {
        s_cdc_allocated = 0U;
    }
    __set_PRIMASK(mask);
}

/**
 * @brief       将 STM32 HAL 状态码转换为 USB Device 协议栈状态码
 */
static USBD_StatusTypeDef usb_hal_status(HAL_StatusTypeDef status)
{
    return status == HAL_OK ? USBD_OK : (status == HAL_BUSY ? USBD_BUSY : USBD_FAIL);
}

/* ====================================================================
 * HAL PCD 中断回调函数映射至 USB Device Core 协议栈
 * (所有回调入口均加入 usb_cdc_in_fault() 短路保护，防止死机时重入)
 * ==================================================================== */

/**
 * @brief 控制端点 Setup 握手阶段中断回调
 */
void HAL_PCD_SetupStageCallback(PCD_HandleTypeDef *hpcd)
{
    if (usb_cdc_in_fault()) return;
    USBD_LL_SetupStage((USBD_HandleTypeDef *)hpcd->pData, (uint8_t *)hpcd->Setup);
}

/**
 * @brief 数据输出阶段中断回调 (主机向设备发送数据到达)
 */
void HAL_PCD_DataOutStageCallback(PCD_HandleTypeDef *hpcd, uint8_t epnum)
{
    if (usb_cdc_in_fault()) return;
    USBD_LL_DataOutStage((USBD_HandleTypeDef *)hpcd->pData, epnum, hpcd->OUT_ep[epnum].xfer_buff);
}

/**
 * @brief 数据输入阶段中断回调 (设备向主机发送数据完毕)
 */
void HAL_PCD_DataInStageCallback(PCD_HandleTypeDef *hpcd, uint8_t epnum)
{
    if (usb_cdc_in_fault()) return;
    USBD_LL_DataInStage((USBD_HandleTypeDef *)hpcd->pData, epnum, hpcd->IN_ep[epnum].xfer_buff);
}

/**
 * @brief SOF (Start Of Frame) 帧起始中断回调
 */
void HAL_PCD_SOFCallback(PCD_HandleTypeDef *hpcd)
{
    if (usb_cdc_in_fault()) return;
    USBD_LL_SOF((USBD_HandleTypeDef *)hpcd->pData);
}

/**
 * @brief USB 总线复位中断回调
 */
void HAL_PCD_ResetCallback(PCD_HandleTypeDef *hpcd)
{
    USBD_SpeedTypeDef speed = USBD_SPEED_FULL;
    if (usb_cdc_in_fault()) return;
    usb_cdc_bus_event(USB_CDC_BUS_RESET);

    switch (hpcd->Init.speed)
    {
    case PCD_SPEED_FULL:
        speed = USBD_SPEED_FULL;
        break;
    default:
        speed = USBD_SPEED_FULL;
        break;
    }
    USBD_LL_SetSpeed((USBD_HandleTypeDef *)hpcd->pData, speed);
    USBD_LL_Reset((USBD_HandleTypeDef *)hpcd->pData);
}

/**
 * @brief USB 总线挂起休眠中断回调
 */
void HAL_PCD_SuspendCallback(PCD_HandleTypeDef *hpcd)
{
    if (usb_cdc_in_fault()) return;
    usb_cdc_bus_event(USB_CDC_BUS_SUSPEND);
    USBD_LL_Suspend((USBD_HandleTypeDef *)hpcd->pData);
}

/**
 * @brief USB 总线唤醒中断回调
 */
void HAL_PCD_ResumeCallback(PCD_HandleTypeDef *hpcd)
{
    if (usb_cdc_in_fault()) return;
    usb_cdc_bus_event(USB_CDC_BUS_RESUME);
    USBD_LL_Resume((USBD_HandleTypeDef *)hpcd->pData);
}

void HAL_PCD_ISOOUTIncompleteCallback(PCD_HandleTypeDef *hpcd, uint8_t epnum)
{
    if (usb_cdc_in_fault()) return;
    USBD_LL_IsoOUTIncomplete((USBD_HandleTypeDef *)hpcd->pData, epnum);
}

void HAL_PCD_ISOINIncompleteCallback(PCD_HandleTypeDef *hpcd, uint8_t epnum)
{
    if (usb_cdc_in_fault()) return;
    USBD_LL_IsoINIncomplete((USBD_HandleTypeDef *)hpcd->pData, epnum);
}

void HAL_PCD_ConnectCallback(PCD_HandleTypeDef *hpcd)
{
    if (usb_cdc_in_fault()) return;
    USBD_LL_DevConnected((USBD_HandleTypeDef *)hpcd->pData);
}

void HAL_PCD_DisconnectCallback(PCD_HandleTypeDef *hpcd)
{
    if (usb_cdc_in_fault()) return;
    usb_cdc_bus_event(USB_CDC_BUS_DISCONNECT);
    USBD_LL_DevDisconnected((USBD_HandleTypeDef *)hpcd->pData);
}

/* ====================================================================
 * USB Device Core 驱动抽象层底层控制接口 (Low-Level Driver APIs)
 * ==================================================================== */

/**
 * @brief  底层驱动初始化，转发至 BSP/USB 模块配置物理控制器与 FIFO
 */
USBD_StatusTypeDef USBD_LL_Init(USBD_HandleTypeDef *pdev)
{
    pdev->pData = &hpcd_USB_OTG_FS;
    return usb_hal_status(bsp_usb_init(pdev));
}

USBD_StatusTypeDef USBD_LL_DeInit(USBD_HandleTypeDef *pdev)
{
    return usb_hal_status(HAL_PCD_DeInit((PCD_HandleTypeDef *)pdev->pData));
}

USBD_StatusTypeDef USBD_LL_Start(USBD_HandleTypeDef *pdev)
{
    return usb_hal_status(HAL_PCD_Start((PCD_HandleTypeDef *)pdev->pData));
}

USBD_StatusTypeDef USBD_LL_Stop(USBD_HandleTypeDef *pdev)
{
    return usb_hal_status(HAL_PCD_Stop((PCD_HandleTypeDef *)pdev->pData));
}

USBD_StatusTypeDef USBD_LL_OpenEP(USBD_HandleTypeDef *pdev, uint8_t ep_addr, uint8_t ep_type, uint16_t ep_mps)
{
    return usb_hal_status(HAL_PCD_EP_Open((PCD_HandleTypeDef *)pdev->pData, ep_addr, ep_mps, ep_type));
}

USBD_StatusTypeDef USBD_LL_CloseEP(USBD_HandleTypeDef *pdev, uint8_t ep_addr)
{
    return usb_hal_status(HAL_PCD_EP_Close((PCD_HandleTypeDef *)pdev->pData, ep_addr));
}

USBD_StatusTypeDef USBD_LL_FlushEP(USBD_HandleTypeDef *pdev, uint8_t ep_addr)
{
    return usb_hal_status(HAL_PCD_EP_Flush((PCD_HandleTypeDef *)pdev->pData, ep_addr));
}

USBD_StatusTypeDef USBD_LL_StallEP(USBD_HandleTypeDef *pdev, uint8_t ep_addr)
{
    return usb_hal_status(HAL_PCD_EP_SetStall((PCD_HandleTypeDef *)pdev->pData, ep_addr));
}

USBD_StatusTypeDef USBD_LL_ClearStallEP(USBD_HandleTypeDef *pdev, uint8_t ep_addr)
{
    return usb_hal_status(HAL_PCD_EP_ClrStall((PCD_HandleTypeDef *)pdev->pData, ep_addr));
}

uint8_t USBD_LL_IsStallEP(USBD_HandleTypeDef *pdev, uint8_t ep_addr)
{
    PCD_HandleTypeDef *hpcd = (PCD_HandleTypeDef *)pdev->pData;

    if ((ep_addr & 0x80) == 0x80)
    {
        return hpcd->IN_ep[ep_addr & 0x7F].is_stall;
    }
    else
    {
        return hpcd->OUT_ep[ep_addr & 0x7F].is_stall;
    }
}

USBD_StatusTypeDef USBD_LL_SetUSBAddress(USBD_HandleTypeDef *pdev, uint8_t dev_addr)
{
    return usb_hal_status(HAL_PCD_SetAddress((PCD_HandleTypeDef *)pdev->pData, dev_addr));
}

USBD_StatusTypeDef USBD_LL_Transmit(USBD_HandleTypeDef *pdev, uint8_t ep_addr, uint8_t *pbuf, uint32_t size)
{
    return usb_hal_status(HAL_PCD_EP_Transmit((PCD_HandleTypeDef *)pdev->pData, ep_addr, pbuf, size));
}

USBD_StatusTypeDef USBD_LL_PrepareReceive(USBD_HandleTypeDef *pdev, uint8_t ep_addr, uint8_t *pbuf, uint32_t size)
{
    return usb_hal_status(HAL_PCD_EP_Receive((PCD_HandleTypeDef *)pdev->pData, ep_addr, pbuf, size));
}

uint32_t USBD_LL_GetRxDataSize(USBD_HandleTypeDef *pdev, uint8_t epnum)
{
    return HAL_PCD_EP_GetRxCount((PCD_HandleTypeDef *)pdev->pData, epnum);
}

void USBD_LL_Delay(uint32_t Delay)
{
    HAL_Delay(Delay);
}
