/**
 ******************************************************************************
 * @file    fault.c
 * @brief   系统级故障诊断、崩溃现场保护与应急停机服务实现
 *          - 纯裸汇编原子保存原始 CPU 状态 (MSP/PSP/LR/IPSR/CONTROL/BASEPRI/PRIMASK)
 *          - 切换至独立 1024 字节应急堆栈，免疫二次栈溢出
 *          - SCB 故障状态寄存器捕获与 Cortex-M4F 压栈现场校验
 *          - 极简无中断轮询式可选 USB 故障帧简报
 *          - 板载 LED 纯寄存器级停机快闪报警
 ******************************************************************************
 */

#include "fault/fault.h"
#include "app_config.h"
#include "stm32f4xx_hal.h"
#include "BSP/LED/bsp_led.h"
#include "console/console_port.h"

/* 系统崩溃全现场 RAM 快照导出实例 */
volatile CrashDump_t g_crash_dump;

/* 故障处理重入保护原子标志 */
volatile uint32_t g_fault_entered;

/* 汇编阶段捕获的 7 个原始寄存器临时中转数组 */
volatile uint32_t g_fault_raw[7];

/* 独立应急堆栈 (8 字节对齐，1024 字节容量，完全独立于任何任务栈和系统 MSP) */
__align(8) uint8_t g_fault_stack[FAULT_EMERGENCY_STACK_BYTES];

/* ========================================================================== */
/*                      Cortex-M4 栈帧校验私有算法实现                          */
/* ========================================================================== */

/**
 * @brief       计算并校验崩溃瞬间核心寄存器压栈帧的真实内存物理地址
 * @param[in]   sp: 发生故障瞬间对应的堆栈指针 (根据 EXC_RETURN 选取 PSP 或 MSP)
 * @param[in]   exc_return: 异常入口时 LR 中保存的 EXC_RETURN 魔数值
 * @param[in]   cfsr: Cortex-M4 SCB->CFSR 可配置故障状态寄存器当前值
 * @return      uint32_t: 校验通过时返回核心寄存器栈帧首地址；若检测到栈损坏或越界则返回 0
 */
static inline uint32_t fault_core_frame_address(uint32_t sp, uint32_t exc_return,
                                               uint32_t cfsr)
{
    uint32_t offset;

    /* 1. 严格校验 EXC_RETURN 魔数的合法性 */
    switch (exc_return)
    {
    case 0xFFFFFFF1U: case 0xFFFFFFF9U: case 0xFFFFFFFDU:
    case 0xFFFFFFE1U: case 0xFFFFFFE9U: case 0xFFFFFFEDU:
        break;
    default:
        return 0U;
    }

    /* 2. 检查是否有硬件压栈/出栈/惰性求值总线或内存故障，且检查堆栈 4 字节对齐 */
    if ((cfsr & 0x00003838U) != 0U || (sp & 3U) != 0U)
    {
        return 0U;
    }

    /* 3. 根据 EXC_RETURN Bit 4 判断是否包含 18 字的 FPU 扩展浮点寄存器区 */
    offset = ((exc_return & 0x10U) != 0U) ? 0U : (18U * sizeof(uint32_t));

    /* 4. 边界检查：确保待读取的 8 字核心帧完全落在 STM32F411 的 128KB SRAM (0x20000000~0x20020000) 内 */
    if (sp < 0x20000000U || sp > (0x20020000U - offset - 8U * sizeof(uint32_t)))
    {
        return 0U;
    }

    /* 返回 8 个核心通用寄存器栈帧的首地址 */
    return sp + offset;
}

#if USB_CDC_FAULT_OUTPUT
/**
 * @brief 将 32 位数值转换为 8 字节大写十六进制 ASCII 字符串
 */
static void hex8(char *dest, uint32_t value)
{
    static const char digits[] = "0123456789ABCDEF";
    for (uint32_t i = 0U; i < 8U; ++i)
    {
        dest[i] = digits[(value >> ((7U - i) * 4U)) & 15U];
    }
}

/**
 * @brief       应急 USB 故障简报发送
 */
static void fault_report(void)
{
    static __align(4) char packet[64] = "FAULT pc=00000000 cfsr=00000000 reason=00000000 RAM saved\r\n";

    if (g_crash_dump.ipsr == (uint32_t)OTG_FS_IRQn + 16U ||
        (g_crash_dump.psr & 0x1FFU) == (uint32_t)OTG_FS_IRQn + 16U ||
        !g_crash_dump.frame_valid || g_crash_dump.cfsr != 0U)
    {
        return;
    }

    hex8(&packet[9], g_crash_dump.pc);
    hex8(&packet[23], g_crash_dump.cfsr);
    hex8(&packet[39], g_crash_dump.reason);
    usb_cdc_poll_send((const uint8_t *)packet, 59U);
}
#endif

/**
 * @brief       第一阶段：现场快照提取 C 语言处理函数 (运行于独立应急 MSP 栈上)
 */
void fault_capture_c(uint32_t reason, uint32_t detail, uint32_t extra)
{
    uint32_t address = 0U;
    uint32_t *frame;

    /* 清除魔数，开始快照记录 */
    g_crash_dump.magic = 0U;
    g_crash_dump.version = 1U;
    g_crash_dump.reason = reason;
    g_crash_dump.detail = detail;
    g_crash_dump.extra = extra;

    /* 从汇编临时数组中转存原始上下文 */
    g_crash_dump.msp = g_fault_raw[0];
    g_crash_dump.psp = g_fault_raw[1];
    g_crash_dump.exc_return = g_fault_raw[2];
    g_crash_dump.ipsr = g_fault_raw[3];
    g_crash_dump.control = g_fault_raw[4];
    g_crash_dump.basepri = g_fault_raw[5];
    g_crash_dump.primask = g_fault_raw[6];

    /* 抓取 Cortex-M4 内核 SCB 故障诊断控制寄存器 */
    g_crash_dump.hfsr = SCB->HFSR;
    g_crash_dump.cfsr = SCB->CFSR;
    g_crash_dump.bfar = SCB->BFAR;
    g_crash_dump.mmfar = SCB->MMFAR;
    g_crash_dump.shcsr = SCB->SHCSR;
    g_crash_dump.dfsr = SCB->DFSR;
    g_crash_dump.afsr = SCB->AFSR;

    /* 初始化寄存器快照默认值 */
    g_crash_dump.frame_valid = 0U;
    g_crash_dump.r0 = g_crash_dump.r1 = g_crash_dump.r2 = g_crash_dump.r3 = UINT32_MAX;
    g_crash_dump.r12 = g_crash_dump.lr = g_crash_dump.pc = g_crash_dump.psr = UINT32_MAX;

    /* 若为硬件异常，计算真实压栈帧地址 */
    if (reason == FAULT_EXCEPTION)
    {
        uint32_t sp = (g_crash_dump.exc_return & 4U) != 0U ? g_crash_dump.psp : g_crash_dump.msp;
        address = fault_core_frame_address(sp, g_crash_dump.exc_return, g_crash_dump.cfsr);
    }

    if (address != 0U)
    {
        frame = (uint32_t *)address;
        /* 检查压栈的 xPSR 的 T 位 (Bit 24) 是否为 1 (ARM Thumb 状态标志) */
        if ((frame[7] & (1UL << 24)) != 0U)
        {
            g_crash_dump.r0 = frame[0];
            g_crash_dump.r1 = frame[1];
            g_crash_dump.r2 = frame[2];
            g_crash_dump.r3 = frame[3];
            g_crash_dump.r12 = frame[4];
            g_crash_dump.lr = frame[5];
            g_crash_dump.pc = frame[6];
            g_crash_dump.psr = frame[7];
            g_crash_dump.frame_valid = 1U;
        }
    }

    /* 内存数据屏障与指令同步屏障，保证数据完全落盘至 SRAM 后才写入有效魔数 */
    __DMB();
    g_crash_dump.magic = CRASH_DUMP_MAGIC;
    __DSB();

    /* 标记 USB 进入故障保护模式 */
    usb_cdc_fault_enter();

#if USB_CDC_FAULT_OUTPUT
    /* 尝试发送应急简报 */
    fault_report();
#endif

    /* 进入板级纯硬件寄存器死循环报警 */
    bsp_led_fault_halt();
}

/**
 * @brief       纯裸汇编故障处理总入口 (AC5 / armcc 专属实现)
 */
__asm void fault_stop(uint32_t reason, uint32_t detail, uint32_t extra)
{
    IMPORT g_fault_entered
    IMPORT g_fault_raw
    IMPORT g_fault_stack
    IMPORT fault_capture_c

    /* 1. 关全局中断并暂存进入前的原始 PRIMASK */
    MRS R3, PRIMASK
    CPSID I

    /* 2. 重入安全互斥锁：避免二次故障覆盖首发崩溃现场 */
    LDR R12, =g_fault_entered
    LDR R4, [R12]
    CMP R4, #0
    BNE nested_fault
    MOV R4, #1
    STR R4, [R12]

    /* 3. 抓取 CPU 原始关键寄存器与现场堆栈指针 */
    LDR R12, =g_fault_raw
    STR R3, [R12, #24]      /* 保存原始 PRIMASK */
    MRS R3, MSP
    STR R3, [R12, #0]       /* 保存原始 MSP */
    MRS R3, PSP
    STR R3, [R12, #4]       /* 保存原始 PSP */
    STR LR, [R12, #8]       /* 保存异常入口时的 LR (EXC_RETURN) */
    MRS R3, IPSR
    STR R3, [R12, #12]      /* 保存原始 IPSR */
    MRS R3, CONTROL
    STR R3, [R12, #16]      /* 保存原始 CONTROL */
    MRS R4, BASEPRI
    STR R4, [R12, #20]      /* 保存原始 BASEPRI */

    /* 4. 强行将 MSP 切换至独立 1024 字节应急栈顶 */
    LDR R12, =g_fault_stack
    ADD R12, R12, #1024
    MSR MSP, R12

    /* 5. 清除 CONTROL.SPSEL，强制使用 MSP */
    BIC R3, R3, #2
    MSR CONTROL, R3

    /* 6. 指令流水线同步屏障 */
    ISB

    /* 7. 跳转至 C 现场处理函数 (参数 reason, detail, extra 仍在 R0, R1, R2 中保持完好) */
    B fault_capture_c

nested_fault
    /* 二次重入死循环停机 */
    B nested_fault
}
