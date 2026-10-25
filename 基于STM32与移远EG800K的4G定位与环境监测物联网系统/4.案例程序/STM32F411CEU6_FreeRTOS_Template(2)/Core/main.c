/**
 ******************************************************************************
 * @file    main.c
 * @brief   系统主程序入口 (Core 启动与组装中枢)
 *          负责 STM32F411 芯片底层硬件与核心系统服务的有序初始化：
 *          - HAL 基础库初始化 (Flash 接口、SysTick、NVIC 分组)
 *          - 板载指示灯早期初始化 (保证时钟故障时具备可视诊断能力)
 *          - 96MHz 高速系统时钟配置与 HSI 降级容错
 *          - DWT 硬件高精度延时与运行统计引擎初始化
 *          - 板载按键硬件初始化
 *          - USB CDC 虚拟串口协议栈初始化
 *          - 移交控制权至应用层 app_main() 启动 FreeRTOS 任务调度器
 ******************************************************************************
 */

#include "stm32f4xx_hal.h"
#include "SYSTEM/sys/sys.h"
#include "SYSTEM/delay/delay.h"
#include "console/console.h"
#include "BSP/LED/bsp_led.h"
#include "BSP/KEY/bsp_key.h"
#include "BSP/Modem/bsp_modem.h"
#include "app_main.h"
#include "fault/fault.h"

/**
 * @brief  C 程序主入口函数
 * @retval int (正常运行不会返回)
 * @note   【启动时序与系统容错架构设计】：
 *         1. HAL 初始化：调用 HAL_Init() 复位所有外设、初始化 Flash 预取与系统滴答定时器；
 *         2. LED 提前初始化：在配置高频时钟前先初始化板载 LED (PC13)。若外部晶振损坏或 PLL 锁定
 *            失败，系统能立即通过硬件 LED 双闪向外界发出故障指示；
 *         3. 时钟树配置与降级策略：
 *            - 正常模式：25MHz 外部晶振 (HSE) -> 倍频至 96MHz 系统主频，并分出精确 48MHz USB 专用时钟；
 *            - 降级模式：若 HSE 无法起振或 PLL 超时，sys_stm32_clock_init() 自动平滑降级至 16MHz
 *              内部高速 RC 振荡器 (HSI)，保证 CPU 基本运算与指示灯诊断逻辑正常运行；
 *            - 致命故障：若 HSI 降级依然失败，触发 fault_stop 停机并保存崩溃快照；
 *         4. USB 启动安全约束：USB 全速控制器对 48MHz 时钟精度要求极其严苛 (±0.25%)，内部 HSI RC
 *            温漂较大无法满足 USB 规范。因此只有在 HSE 正常锁定 (SYS_CLOCK_HSE_OK) 时才启动 USB CDC；
 *         5. 调度器启动：调用 app_main() 创建用户任务并启动内核；若调度器因内存耗尽等原因意外退出，
 *            调用 fault_stop 记录 FAULT_SCHEDULER_FAILED 现场。
 */
int main(void)
{
    sys_clock_status_t clock;

    /* 1. 初始化 HAL 基础库，配置 NVIC 优先级分组与系统时基 */
    if (HAL_Init() != HAL_OK)
    {
        fault_stop(FAULT_HAL_INIT_FAILED, 0U, 0U);
    }

    /* 2. 提前初始化板载 LED，为后续时钟故障与硬件诊断提供最小可见通路 */
    bsp_led_init();

    /* 3. 配置系统主频 (96MHz HSE / 48MHz USB)，支持 16MHz HSI 自动降级 */
    clock = sys_stm32_clock_init();
    if (clock == SYS_CLOCK_FAILED)
    {
        fault_stop(FAULT_CLOCK_FAILED, g_sys_clock_error, 0U);
    }

    /* 4. 初始化基于 Cortex-M4 DWT 硬件周期计数器的高精微秒延时引擎 */
    delay_init((uint16_t)(SystemCoreClock / 1000000U));

    /* 5. 初始化四按键 (PB14/PA8/PB15/PA9，内部上拉，低有效) */
    bsp_key_init();

    if (clock == SYS_CLOCK_HSE_OK && !bsp_modem_init())
    {
        fault_stop(FAULT_HAL_INIT_FAILED, 1U, 0U);
    }

    /* 6. 外部晶振正常起振时初始化 USB CDC 虚拟串口；若时钟降级则禁用 USB 以免总线异常 */
    if (clock == SYS_CLOCK_HSE_OK && usb_cdc_init() != USB_CDC_OK)
    {
        g_sys_boot_error = SYS_BOOT_USB_FAILED;
    }

    /* 7. 进入应用层业务主干，创建任务并启动 FreeRTOS 调度器 */
    app_main();

    /* 8. 正常情况下 FreeRTOS 调度器接管后不会运行至此；若退出则记录调度器故障现场 */
    fault_stop(FAULT_SCHEDULER_FAILED, 0U, 0U);

    return 0;
}
