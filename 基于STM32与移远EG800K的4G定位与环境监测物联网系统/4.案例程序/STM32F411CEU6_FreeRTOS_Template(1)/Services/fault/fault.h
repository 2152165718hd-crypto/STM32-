/**
 ******************************************************************************
 * @file    fault.h
 * @brief   系统级故障诊断与崩溃现场快照捕获公开头文件
 *          - 故障原因枚举 (硬件异常、断言失败、栈溢出、内存耗尽、时钟/调度器故障)
 *          - 32 位全寄存器与 SCB 故障状态寄存器快照结构体 (CrashDump_t)
 *          - 纯汇编非返回故障处理总入口 fault_stop 声明
 ******************************************************************************
 */

#ifndef SERVICES_FAULT_H
#define SERVICES_FAULT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 崩溃现场有效魔数 ('CRAS' = 0x43524153)
 *        在所有原始硬件寄存器捕获并经过 DMB 内存屏障后最后写入，标记快照完整可用
 */
#define CRASH_DUMP_MAGIC            0x43524153U

/**
 * @brief 独立应急堆栈大小 (单位: 字节)
 *        预分配 1024 字节 8 字节对齐的专属 RAM 栈，保证在主栈/任务栈溢出时故障处理代码仍能运行
 */
#define FAULT_EMERGENCY_STACK_BYTES 1024U

/**
 * @brief 系统故障类型分类码
 */
typedef enum
{
    FAULT_EXCEPTION = 1,        /*!< Cortex-M4 内核异常 (HardFault / NMI / MemManage / BusFault / UsageFault) */
    FAULT_ASSERT = 2,           /*!< FreeRTOS 或系统级断言失败 (configASSERT 触发) */
    FAULT_STACK_OVERFLOW = 3,   /*!< FreeRTOS 任务堆栈深度溢出 (Method 2 栈末尾魔数被篡改) */
    FAULT_MALLOC_FAILED = 4,    /*!< FreeRTOS 动态内存堆申请失败 (pvPortMalloc 返回 NULL) */
    FAULT_CLOCK_FAILED = 5,     /*!< 系统时钟配置致命失败 (HSE 与 HSI 降级均无法锁定) */
    FAULT_USB_INIT_FAILED = 6,  /*!< USB CDC 协议栈底层初始化失败 */
    FAULT_SCHEDULER_FAILED = 7, /*!< FreeRTOS 调度器启动失败或异常退出 */
    FAULT_HAL_INIT_FAILED = 8   /*!< STM32 HAL 基础库初始化失败 */
} fault_reason_t;

/**
 * @brief 系统崩溃全现场 RAM 快照结构体 (供 Keil / GDB 调试器直接观察)
 */
typedef struct
{
    uint32_t magic;         /*!< 状态魔数 (CRASH_DUMP_MAGIC)，最后写入；复位后失效 */
    uint32_t version;       /*!< 快照数据结构格式版本号 (当前为 1) */
    uint32_t reason;        /*!< 故障类型码 (取值见 fault_reason_t) */
    uint32_t detail;        /*!< 原始详细信息 (断言时为源码文件名指针，时钟失败时为 HAL 错误码；handler 绝不解引用) */
    uint32_t extra;         /*!< 原始附加信息 (断言时为源码行号，栈溢出时为任务名称指针) */
    
    /* 崩溃瞬间的核心寄存器与状态掩码快照 */
    uint32_t msp;           /*!< 主堆栈指针 (Main Stack Pointer) 原始值 */
    uint32_t psp;           /*!< 进程堆栈指针 (Process Stack Pointer) 原始值 */
    uint32_t exc_return;    /*!< 异常入口时 LR 的魔数值 (如 0xFFFFFFFD，决定模式与 FPU 浮点帧) */
    uint32_t ipsr;          /*!< 中断程序状态寄存器 (当前生效的异常向量号) */
    uint32_t control;       /*!< CONTROL 寄存器 (SPSEL 栈指针选择位与特权级别) */
    uint32_t basepri;       /*!< BASEPRI 基础中断优先级屏蔽寄存器当前值 */
    uint32_t primask;       /*!< PRIMASK 中断屏蔽状态寄存器当前值 */
    
    /* Cortex-M4 内核 SCB 故障状态寄存器快照 */
    uint32_t hfsr;          /*!< 硬故障状态寄存器 (HardFault Status Register) */
    uint32_t cfsr;          /*!< 可配置故障状态寄存器 (UFSR + BFSR + MMFSR) */
    uint32_t bfar;          /*!< 总线故障地址寄存器 (总线错误时捕获的非法访问物理地址) */
    uint32_t mmfar;         /*!< 内存管理故障地址寄存器 (MPU 违规访问的物理地址) */
    uint32_t shcsr;         /*!< 系统处理程序控制及状态寄存器 (各异常使能及挂起状态) */
    uint32_t dfsr;          /*!< 调试故障状态寄存器 (断点或调试事件) */
    uint32_t afsr;          /*!< 辅助故障状态寄存器 */
    
    /* 崩溃瞬间硬件自动压栈的核心通用寄存器 (仅当 frame_valid == 1 时有效) */
    uint32_t r0;            /*!< 通用寄存器 R0 压栈值 */
    uint32_t r1;            /*!< 通用寄存器 R1 压栈值 */
    uint32_t r2;            /*!< 通用寄存器 R2 压栈值 */
    uint32_t r3;            /*!< 通用寄存器 R3 压栈值 */
    uint32_t r12;           /*!< 通用寄存器 R12 压栈值 */
    uint32_t lr;            /*!< 链接寄存器 LR 压栈值 (发生崩溃的函数返回地址) */
    uint32_t pc;            /*!< 程序计数器 PC 压栈值 (触发异常崩溃的确切指令物理地址！) */
    uint32_t psr;           /*!< 程序状态寄存器 xPSR 压栈值 */
    uint32_t frame_valid;   /*!< 硬件压栈帧解析有效性标志 (1: 解析成功; 0: 堆栈损坏或越界丢弃) */
} CrashDump_t;

/**
 * @brief 系统全局崩溃快照实例导出 (供调试器在 Watch 窗口直接定位变量名 g_crash_dump)
 */
extern volatile CrashDump_t g_crash_dump;

/**
 * @brief       系统致命故障处理总入口 (纯裸汇编跳转实现，绝不返回)
 * @param[in]   reason: 故障原因码 (取值见 fault_reason_t)
 * @param[in]   detail: 详细信息 (如断言文件名字针或硬件错误码)
 * @param[in]   extra: 附加信息 (如行号或任务名指针)
 */
void fault_stop(uint32_t reason, uint32_t detail, uint32_t extra);

#ifdef __cplusplus
}
#endif

#endif /* SERVICES_FAULT_H */
