/**
 ******************************************************************************
 * @file    stm32f4xx_it.c
 * @brief   系统异常中断服务与硬件故障捕获实现
 *          - Cortex-M4 内核异常处理 (NMI, HardFault, MemManage, BusFault, UsageFault)
 *          - FreeRTOS 系统级安全钩子 (断言失败、栈溢出、堆内存分配失败)
 *          - 系统滴答定时器中断 SysTick_Handler (兼顾 DWT 周期采样与内核调度)
 *          - USB OTG FS 全速外设全局中断转发
 ******************************************************************************
 */

#include "stm32f4xx_it.h"
#include "fault/fault.h"
#include "stm32f4xx_hal.h"
#include "FreeRTOS.h"
#include "task.h"
#include "SYSTEM/delay/delay.h"
#include "console/console_port.h"
#include "BSP/Modem/bsp_modem.h"
#include "BSP/LCD/bsp_lcd.h"

/* FreeRTOS 内核移植层汇编节拍处理函数声明 */
extern void xPortSysTickHandler(void);

/**
 * @brief       硬件故障异常处理入口 (HardFault_Handler)
 * @note        【纯裸汇编跳转与现场零污染设计原则】：
 *              1. 采用 __asm 裸汇编实现，禁止编译器在函数入口插入常规 C 函数的压栈序言代码 (Prologue)；
 *              2. 严禁使用带返回链接的 BL 指令，必须使用无条件直接分支跳转 B fault_stop；
 *              3. 如此设计的核心目的：完整保留发生异常瞬间的寄存器状态、SP 堆栈指针以及 LR 中携带的
 *                 关键 EXC_RETURN 异常返回魔数 (如 0xFFFFFFFD / 0xFFFFFFED)，确保 fault_stop 能够
 *                 精准还原崩溃瞬间的普通/浮点栈帧；
 *              4. 传递参数规范：R0 = 故障类型码 (1: FAULT_EXCEPTION), R1 = 0, R2 = 0。
 */
__asm void HardFault_Handler(void)
{
    IMPORT fault_stop
    MOV R0, #1
    MOV R1, #0
    MOV R2, #0
    B fault_stop
}

/**
 * @brief 不可屏蔽中断处理入口 (NMI)，统一汇聚至 HardFault 处理通道
 */
__asm void NMI_Handler(void) { B HardFault_Handler }

/**
 * @brief 内存管理故障中断处理入口 (MemManage)，统一汇聚至 HardFault 处理通道
 */
__asm void MemManage_Handler(void) { B HardFault_Handler }

/**
 * @brief 总线故障中断处理入口 (BusFault)，统一汇聚至 HardFault 处理通道
 */
__asm void BusFault_Handler(void) { B HardFault_Handler }

/**
 * @brief 用法故障中断处理入口 (UsageFault，如未对齐访问、除零、未定义指令)，统一汇聚至 HardFault 处理通道
 */
__asm void UsageFault_Handler(void) { B HardFault_Handler }

/**
 * @brief       FreeRTOS 断言失败捕获入口 (configASSERT 触发)
 * @param[in]   file: 触发断言的源码文件路径字符串指针 (传入 R0)
 * @param[in]   line: 触发断言的源码行号 (传入 R1)
 * @note        【汇编参数重排】：
 *              MOV R2, R1 (将行号存入 R2 作为 extra 参数)
 *              MOV R1, R0 (将文件名指针存入 R1 作为 detail 参数)
 *              MOV R0, #2 (设置故障码为 FAULT_ASSERT)
 *              B fault_stop (直接跳转至故障处理停机)
 */
__asm void vAssertCalled(const char *file, uint32_t line)
{
    IMPORT fault_stop
    MOV R2, R1
    MOV R1, R0
    MOV R0, #2
    B fault_stop
}

/**
 * @brief       FreeRTOS 任务堆栈溢出安全钩子 (Stack Overflow Hook)
 * @param[in]   task: 发生溢出的任务句柄 (传入 R0)
 * @param[in]   name: 发生溢出的任务名称字符串指针 (传入 R1)
 * @note        由 FreeRTOS Method 2 深度检测机制在切出任务发现栈末尾 0xa5 被改写时调用。
 *              重排参数后以故障码 3 (FAULT_STACK_OVERFLOW) 转移至应急栈停机，绝不在此解引用该名称。
 */
__asm void vApplicationStackOverflowHook(TaskHandle_t task, char *name)
{
    IMPORT fault_stop
    MOV R2, R1
    MOV R1, R0
    MOV R0, #3
    B fault_stop
}

/**
 * @brief       FreeRTOS 动态内存申请失败安全钩子 (Malloc Failed Hook)
 * @note        当 pvPortMalloc() 遇到堆内存不足返回 NULL 时调用。
 *              以故障码 4 (FAULT_MALLOC_FAILED) 记录崩溃快照并安全停机。
 */
__asm void vApplicationMallocFailedHook(void)
{
    IMPORT fault_stop
    MOV R0, #4
    MOV R1, #0
    MOV R2, #0
    B fault_stop
}

/**
 * @brief 调试监视器中断服务函数 (留空即可)
 */
void DebugMon_Handler(void) { }

/**
 * @brief       SysTick 系统滴答定时器中断服务函数 (1ms 周期触发)
 * @note        【算法思路与高精运行时统计采样】：
 *              1. 32 位 DWT 硬件周期计数器溢出周期推导：
 *                 在 96MHz 主频下，32 位 DWT->CYCCNT 计数上限为 2^32 ≈ 4.295×10^9 周期。
 *                 回绕周期 = 4,294,967,296 / 96,000,000 ≈ 44.739 秒。
 *              2. 为什么在 SysTick 中必须无条件调用 sys_runtime_counter_sample()？
 *                 SysTick 每 1ms 触发一次，远远快于 44.7 秒的回绕周期。
 *                 即使在应用任务由于临界区或 vTaskSuspendAll() 挂起调度器期间，SysTick 中断
 *                 仍然正常响应。在此采样可利用无符号减法 (now - previous) 持续捕捉周期差额并累加至
 *                 64 位扩展变量中，确保 64 位 CPU 运行时间统计绝不丢失任何一次 32 位回绕！
 *              3. 调度器就绪检测：仅当 FreeRTOS 调度器处于运行状态时才调用 xPortSysTickHandler()，
 *                 防止在操作系统启动前的裸机引导阶段产生野调度；
 *              4. 维持 HAL 库内部 1ms 滴答计数器 (HAL_IncTick)。
 */
void SysTick_Handler(void)
{
    /* 1. 采样 DWT 硬件计数器并累加至 64 位运行时间统计扩展器 (不调用任何任务 API，挂起调度期间亦安全) */
    sys_runtime_counter_sample();

    /* 2. 若 FreeRTOS 调度器已启动，推进操作系统内核节拍与时间片轮转 */
    if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED)
    {
        xPortSysTickHandler();
    }

    /* 3. 递增 STM32 HAL 库的基础 1ms 滴答计数 */
    HAL_IncTick();
}

/**
 * @brief       USB OTG 全速物理层全局中断服务函数
 * @note        将硬件中断统一转发至系统级 USB CDC 虚拟串口中断分发中心。
 */
void OTG_FS_IRQHandler(void)
{
    usb_cdc_irq_handler();
}

void USART1_IRQHandler(void) { bsp_modem_uart_irq(); }
void DMA2_Stream2_IRQHandler(void) { bsp_modem_rx_dma_irq(); }
void DMA2_Stream7_IRQHandler(void) { bsp_modem_tx_dma_irq(); }
void DMA2_Stream3_IRQHandler(void) { bsp_lcd_dma_irq(); }
