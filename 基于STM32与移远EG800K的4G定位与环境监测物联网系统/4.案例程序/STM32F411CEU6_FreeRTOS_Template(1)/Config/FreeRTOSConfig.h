/**
 ******************************************************************************
 * @file    FreeRTOSConfig.h
 * @brief   FreeRTOS 核心配置文件
 *          针对 STM32F411CEU6 (Cortex-M4F @ 96MHz, 128KB SRAM) 深度调优：
 *          - 启用抢占式多任务调度与时间片轮转
 *          - 启用 ARM Cortex-M4 硬件 CLZ 前导零单周期最高优先级选型算法 (O(1) 复杂度)
 *          - 启用 heap_4 首次适应及相邻碎片自动合并内存管理算法 (32KB 堆空间)
 *          - 启用 Method 2 深度魔数 (0xa5) 栈溢出检测与内存分配失败安全钩子
 *          - 配置基于 DWT 周期计数器的 375kHz 高精任务运行时间与 CPU 占用率统计
 *          - 深度解析并配置 Cortex-M4 BASEPRI 中断优先级隔离机制
 ******************************************************************************
 */

#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

#if defined(__ICCARM__) || defined(__CC_ARM) || defined(__ARMCC_VERSION) || defined(__GNUC__)
    #include <stdint.h>
    extern uint32_t SystemCoreClock;
#endif

/* ====================================================================
 * 1. 核心调度器算法与基础参数配置
 * ==================================================================== */

/**
 * @brief 启用抢占式调度器 (Preemptive Scheduler)
 *        1: 高优先级任务就绪时立即抢占当前低优先级任务 CPU 执行权；
 *        0: 协作式调度 (Cooperative)，任务必须显式让步才会切换。
 */
#define configUSE_PREEMPTION                    1

/**
 * @brief 启用 Cortex-M4 硬件指令优化任务选型 (Port Optimised Task Selection)
 *        【算法思路】：
 *        - 通用 C 算法: 遍历就绪列表位图，耗时为 O(N) 且随就绪优先级分布波动；
 *        - 硬件优化算法: 利用 Cortex-M4 内核专有的硬件指令 CLZ (Count Leading Zeros)，
 *          在单个 CPU 周期内通过硬件位计算直接提取最高优先级就绪任务 (O(1) 恒定耗时)，
 *          极大加快任务调度器上下文切换速度。
 */
#define configUSE_PORT_OPTIMISED_TASK_SELECTION 1

/**
 * @brief 禁用无节拍低功耗模式 (Tickless Idle)
 *        0: 保持常规 SysTick 运行；1: 在空闲任务中停止滴答并配置低功耗唤醒定时器。
 */
#define configUSE_TICKLESS_IDLE                 0

/**
 * @brief CPU 核心主频频率 (STM32F411 配置为 96MHz)
 */
#define configCPU_CLOCK_HZ                      (SystemCoreClock)

/**
 * @brief 操作系统节拍频率 (1000Hz = 1ms 一个 Tick 周期)
 */
#define configTICK_RATE_HZ                      ((TickType_t)1000)

/**
 * @brief 系统支持的最大任务优先级层级数 (0 ~ 31 共 32 个优先级)
 *        数值越大优先级越高，0 为最低优先级 (空闲任务占用)。
 */
#define configMAX_PRIORITIES                    32

/**
 * @brief 空闲任务 (Idle Task) 的堆栈深度 (以 32 位字为单位)
 *        128 字 = 512 字节，满足空闲任务清理已删除任务控制块的需求。
 */
#define configMINIMAL_STACK_SIZE                ((uint16_t)128)

/**
 * @brief 任务描述性名称的最大字符长度 (包含 '\\0')
 */
#define configMAX_TASK_NAME_LEN                 16

/**
 * @brief 系统节拍计数器 TickType_t 的位宽
 *        0: 采用 32 位无符号整型；1: 采用 16 位整型。
 *        96MHz 下 32 位 Tick 运行约 49.7 天才会发生一次溢出回绕。
 */
#define configUSE_16_BIT_TICKS                  0

/**
 * @brief 空闲任务优先级与同优先级就绪任务让步策略
 *        1: 若用户任务与空闲任务同为优先级 0，空闲任务执行一次后主动让出 CPU。
 */
#define configIDLE_SHOULD_YIELD                 1

/**
 * @brief 启用轻量级任务通知机制 (Task Notifications)
 *        相比传统信号量与事件标志组，任务通知速度提升 45%，且无需额外分配内存。
 */
#define configUSE_TASK_NOTIFICATIONS            1

/**
 * @brief 每个任务拥有的任务通知数组槽位个数
 */
#define configTASK_NOTIFICATION_ARRAY_ENTRIES   1

/**
 * @brief 启用互斥锁 (Mutexes，支持优先级继承 Priority Inheritance 以防止优先级反转)
 */
#define configUSE_MUTEXES                       1

/**
 * @brief 启用递归互斥锁 (Recursive Mutexes，允许同一任务重复嵌套获取，配合计数器释放)
 */
#define configUSE_RECURSIVE_MUTEXES             1

/**
 * @brief 启用计数型信号量 (Counting Semaphores，用于资源计数与事件统计)
 */
#define configUSE_COUNTING_SEMAPHORES           1

/**
 * @brief 队列注册表深度 (便于第三方调试器可视化解析队列)
 */
#define configQUEUE_REGISTRY_SIZE               8

/**
 * @brief 启用队列集 (Queue Sets，允许任务同时阻塞在多个队列或信号量上)
 */
#define configUSE_QUEUE_SETS                    1

/**
 * @brief 启用同优先级任务时间片轮转调度 (Time Slicing)
 *        1: 处于相同优先级的就绪任务，在每个 Tick 滴答发生时自动轮流占用 CPU。
 */
#define configUSE_TIME_SLICING                  1

#define configUSE_NEWLIB_REENTRANT              0
#define configENABLE_BACKWARD_COMPATIBILITY     0
#define configNUM_THREAD_LOCAL_STORAGE_POINTERS 5

/* ====================================================================
 * 2. 内存管理算法配置 (基于 heap_4.c 动态堆管理)
 * ====================================================================
 * 【heap_4 内存管理算法原理】：
 * 1. 采用首次适应 (First Fit) 算法从静态大数组 ucHeap 中分配内存块；
 * 2. 核心特性：自动碎片合并 (Coalescing)。当任务释放内存时，算法自动检测被释放块
 *    的前后相邻块是否同样处于空闲状态，若是则自动将其融合为一块连续的大内存块，
 *    彻底化解传统嵌入式内存分配中由反复申请/释放不同尺寸内存块导致的内存碎片枯竭问题。
 * ==================================================================== */

/**
 * @brief 支持静态内存分配 (USB、空闲任务、软件定时器使用固定存储)
 */
#define configSUPPORT_STATIC_ALLOCATION         1

/**
 * @brief 启用动态内存分配 (支持 xTaskCreate / xQueueCreate / pvPortMalloc)
 */
#define configSUPPORT_DYNAMIC_ALLOCATION        1

/**
 * @brief FreeRTOS 管理的系统总动态堆内存大小
 *        保留 32 KB；任务容量取决于各任务栈/TCB/动态对象大小。
 *        静态 USB 缓冲、故障栈等另外占用 SRAM，应结合 map 与实板高水位核对。
 */
#define configTOTAL_HEAP_SIZE                   ((size_t)(32 * 1024))

#define configAPPLICATION_ALLOCATED_HEAP        0

/* ====================================================================
 * 3. 运行时健康监控与安全钩子配置
 * ==================================================================== */

/**
 * @brief 禁用空闲任务钩子 (Idle Hook)
 */
#define configUSE_IDLE_HOOK                     0

/**
 * @brief 禁用时间片滴答钩子 (Tick Hook)
 */
#define configUSE_TICK_HOOK                     0

/**
 * @brief 任务堆栈深度溢出检测 (Stack Overflow Detection Method 2)
 *        【算法思路】：
 *        - 方法 1: 仅检查切出任务时的 SP 指针是否越界 (无法防御跳跃式压栈越界)；
 *        - 方法 2: 任务创建时将栈空间全量填充魔数 0xa5。在每次任务切出时，调度器检查
 *          该任务栈最末尾的 16 个字节。一旦任意一个字节被改写，立即触发
 *          vApplicationStackOverflowHook()，在独立应急栈上保存原始 RAM 现场。
 */
#define configCHECK_FOR_STACK_OVERFLOW          2

/**
 * @brief 启用动态内存申请失败安全钩子 (Malloc Failed Hook)
 *        当 pvPortMalloc() 遇到堆内存不足返回 NULL 时自动触发报警。
 */
#define configUSE_MALLOC_FAILED_HOOK            1

#define configUSE_DAEMON_TASK_STARTUP_HOOK      0

/* ====================================================================
 * 4. 任务状态追踪与 CPU 运行时间统计配置
 * ==================================================================== */

/**
 * @brief 启用跟踪与有容量限制的 uxTaskGetSystemState 快照
 */
#define configUSE_TRACE_FACILITY                1

/**
 * @brief 禁用无长度限制且临时申请堆内存的内核格式化辅助函数
 */
#define configUSE_STATS_FORMATTING_FUNCTIONS    0

/**
 * @brief 启用 64 位任务 CPU 运行时间累计统计
 */
#define configGENERATE_RUN_TIME_STATS           1

#define configRUN_TIME_COUNTER_TYPE             uint64_t

#if (configGENERATE_RUN_TIME_STATS == 1)
    /* SysTick samples DWT; unsigned deltas extend it before division by 256. */
    extern uint64_t sys_get_runtime_counter(void);
    extern void sys_runtime_counter_init(void);
    #define portCONFIGURE_TIMER_FOR_RUN_TIME_STATS() sys_runtime_counter_init()
    #define portGET_RUN_TIME_COUNTER_VALUE()         sys_get_runtime_counter()
#endif

/* ====================================================================
 * 5. 软件定时器 (Software Timers) 配置
 * ==================================================================== */

/**
 * @brief 启用 FreeRTOS 软件定时器
 */
#define configUSE_TIMERS                        1

/**
 * @brief 软件定时器后台服务守护任务 (Tmr Svc) 优先级
 *        设为最高优先级 (31)，保证软件定时器回调准时触发。
 */
#define configTIMER_TASK_PRIORITY               (configMAX_PRIORITIES - 1)

/**
 * @brief 软件定时器命令消息队列深度
 */
#define configTIMER_QUEUE_LENGTH                10

/**
 * @brief 软件定时器后台服务任务的堆栈深度 (字为单位，256 字 = 1024 字节)
 */
#define configTIMER_TASK_STACK_DEPTH            (configMINIMAL_STACK_SIZE * 2)

/* ====================================================================
 * 6. Cortex-M4 硬件中断优先级隔离配置 (关键中的关键)
 * ====================================================================
 * 【Cortex-M4 中断屏蔽与 BASEPRI 机制核心原理】：
 * 1. STM32F4 NVIC 实现了 4 位中断优先级 (0 ~ 15，数值越小，硬件优先级越高)；
 * 2. 关键分水岭：configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY = 5
 *    - 优先级 0 ~ 4 (更高优先级)：称为“零延迟中断 (Zero-latency Interrupts)”。
 *      FreeRTOS 临界区 (taskENTER_CRITICAL) 通过向 BASEPRI 寄存器写入 5 对应的掩码，
 *      只屏蔽优先级 >= 5 的中断，绝对不会阻断 0~4 级中断。
 *      因此超高紧急度的硬件外设 (如电机 FOC 环控制) 必须配置在 0~4 级，获得纯零延迟响应。
 *      注意：此类中断中绝不可调用任何 FreeRTOS API！
 *    - 优先级 5 ~ 15 (受管辖优先级)：被 FreeRTOS 临界区安全保护。
 *      在此区间内的所有外设中断中，均允许安全调用以 "FromISR" 结尾的 FreeRTOS API。
 * ==================================================================== */

#ifdef __NVIC_PRIO_BITS
    #define configPRIO_BITS                     __NVIC_PRIO_BITS
#else
    #define configPRIO_BITS                     4                       /* STM32F4 使用 4 位优先级 (0~15) */
#endif

/**
 * @brief Cortex-M4 库最低硬件中断优先级 (15 为最低)
 */
#define configLIBRARY_LOWEST_INTERRUPT_PRIORITY         15

/**
 * @brief FreeRTOS 可管理的最大系统调用中断优先级 (5 级及更低数值允许调用 FromISR API)
 */
#define configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY    5

/**
 * @brief 转换为 Cortex-M4 寄存器高位对齐格式的内核中断优先级与系统调用屏蔽优先级
 */
#define configKERNEL_INTERRUPT_PRIORITY         (configLIBRARY_LOWEST_INTERRUPT_PRIORITY << (8 - configPRIO_BITS))
#define configMAX_SYSCALL_INTERRUPT_PRIORITY    (configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY << (8 - configPRIO_BITS))

/* ====================================================================
 * 7. 可选 FreeRTOS API 编译包含宏开关
 * ==================================================================== */
#define INCLUDE_vTaskPrioritySet                1
#define INCLUDE_uxTaskPriorityGet               1
#define INCLUDE_vTaskDelete                     1
#define INCLUDE_vTaskSuspend                    1
#define INCLUDE_vTaskDelayUntil                 1
#define INCLUDE_vTaskDelay                      1
#define INCLUDE_eTaskGetState                   1
#define INCLUDE_xTaskGetSchedulerState          1
#define INCLUDE_xTimerPendFunctionCall          1
#define INCLUDE_xQueueGetMutexHolder            1
#define INCLUDE_uxTaskGetStackHighWaterMark     1

/* ====================================================================
 * 8. 全局断言机制 (Assertion)
 * ==================================================================== */

/**
 * @brief 系统断言失败外部处理函数声明 (实现在 Core/stm32f4xx_it.c)
 */
void vAssertCalled(const char *pcFile, uint32_t ulLine);

/**
 * @brief FreeRTOS 断言宏定义
 *        当表达式 x 为假时，保存原始文件地址和行号到 RAM 快照并快闪 LED。
 */
#define configASSERT( x ) if ((x) == 0) { vAssertCalled(__FILE__, __LINE__); }

/* ====================================================================
 * 9. 中断向量服务函数重映射
 * ==================================================================== */

/**
 * @brief 将 FreeRTOS 底层汇编服务函数映射到 CMSIS 标准启动向量表名称
 */
#define vPortSVCHandler     SVC_Handler
#define xPortPendSVHandler  PendSV_Handler
/* 注意：SysTick_Handler 在 Core/stm32f4xx_it.c 中手动实现，内部桥接调用 xPortSysTickHandler */

#endif /* FREERTOS_CONFIG_H */
