/**
 ******************************************************************************
 * @file    delay.c
 * @brief   系统高精度延时服务与运行时间统计驱动实现
 *          - 基于 ARM Cortex-M4 内核 DWT (Data Watchpoint and Trace) 硬件周期计数器
 *          - 自动判别当前 CPU 上下文 (线程模式 / ISR 中断 / 临界区 / 调度器状态)
 *          - 重定向覆盖 STM32 HAL 默认的 HAL_Delay 实现，消除多任务下的空转浪费
 *          - 内置 64 位无损累加扩展与 CPU 占用率基点万分比算法
 ******************************************************************************
 */

#include "SYSTEM/delay/delay.h"
#include "app_config.h"
#include "stm32f4xx_hal.h"
#include "FreeRTOS.h"
#include "task.h"

/* ========================================================================== */
/*                      DWT 周期算法与定点运算私有内联实现                     */
/* ========================================================================== */

/**
 * @brief 运行时间 64 位累加器上下文结构体
 */
typedef struct
{
    uint64_t cycles;    /*!< 累计的 64 位 CPU 周期总数 */
    uint32_t previous;  /*!< 上一次采样时 DWT->CYCCNT 的原始 32 位值 */
} runtime_accumulator_t;

/**
 * @brief DWT 周期差额无损累加与 FreeRTOS 统计单位缩放算法 (每 256 周期计 1 次)
 */
static inline uint64_t runtime_accumulate(runtime_accumulator_t *clock, uint32_t now)
{
    clock->cycles += (uint32_t)(now - clock->previous);
    clock->previous = now;
    return clock->cycles >> 8;
}

/**
 * @brief 微秒延时安全分片计算算法 (防 32 位乘法溢出，单片最大 1000us)
 */
static inline uint32_t delay_cycle_chunk(uint32_t us, uint32_t cycles_per_us)
{
    uint32_t max_us = 1000U;
    if (cycles_per_us == 0U) return 0U;
    if (max_us > UINT32_MAX / cycles_per_us) max_us = UINT32_MAX / cycles_per_us;
    return us < max_us ? us : max_us;
}

/**
 * @brief 毫秒转换 FreeRTOS 任务延时节拍算法 (含向上取整与相位补偿)
 */
static inline uint64_t delay_task_ticks(uint32_t ms, uint32_t tick_rate)
{
    return ms == 0U ? 0U : ((uint64_t)ms * tick_rate + 999U) / 1000U + 1U;
}

/**
 * @brief 计算 CPU 占用率基点万分比算法 (0 ~ 10000 对应 0.00% ~ 100.00%，64 位防溢出缩放)
 */
static inline uint32_t runtime_percent_basis_points(uint64_t part, uint64_t total)
{
    if (total == 0U) return 0U;
    if (part >= total) return 10000U;
    while (total > UINT64_MAX / 10000U)
    {
        total >>= 1;
        part >>= 1;
    }
    return (uint32_t)(part * 10000U / total);
}

/* ========================================================================== */
/*                      延时与统计驱动主体逻辑                                 */
/* ========================================================================== */

/* 每微秒对应的 CPU 周期数 (例如 96MHz 系统时钟下为 96) */
static uint32_t s_cycles_per_us;

/* DWT 硬件计数器是否已初始化的标志 */
static uint8_t s_dwt_initialized;

/* 64 位运行时间统计累加器实例 */
static runtime_accumulator_t s_runtime;

/**
 * @brief       初始化 DWT 硬件周期计数器及微秒延时基准
 * @param[in]   sysclk_mhz: 系统主频 (MHz)，传入 0 则从 SystemCoreClock 自动换算
 */
void delay_init(uint16_t sysclk_mhz)
{
    uint32_t mask = __get_PRIMASK();
    __disable_irq();

    /* 计算每微秒时钟周期数，做下限 16MHz (内部 RC 振荡器) 保护 */
    s_cycles_per_us = sysclk_mhz != 0U ? sysclk_mhz : SystemCoreClock / 1000000U;
    if (s_cycles_per_us == 0U) s_cycles_per_us = 16U;

    /* 开启跟踪模块时钟 (TRCENA) 与 DWT 硬件周期计数器 (CYCCNTENA) */
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

    if (!s_dwt_initialized)
    {
        /* 记录启动时的初值，累加周期初值置 0 */
        s_runtime.previous = DWT->CYCCNT;
        s_runtime.cycles = 0U;
        s_dwt_initialized = 1U;
    }

    __set_PRIMASK(mask);
}

/**
 * @brief       严格检查当前 CPU 状态是否允许安全执行 FreeRTOS 任务阻塞 (休眠)
 * @retval      1: 允许安全调用 vTaskDelay() 进行阻塞
 *              0: 处于非安全上下文，必须使用轮询忙等待
 */
uint8_t delay_can_block(void)
{
    return (uint8_t)(__get_IPSR() == 0U && __get_PRIMASK() == 0U &&
        __get_BASEPRI() == 0U && __get_FAULTMASK() == 0U &&
        xTaskGetSchedulerState() == taskSCHEDULER_RUNNING);
}

/**
 * @brief       重置并重新对齐 64 位运行时间统计计数器
 */
void sys_runtime_counter_init(void)
{
    uint32_t mask;
    if (!s_dwt_initialized) delay_init(0U);
    mask = __get_PRIMASK(); __disable_irq();
    s_runtime.cycles = 0U;
    s_runtime.previous = DWT->CYCCNT;
    __DMB(); __set_PRIMASK(mask);
}

/**
 * @brief       读取并刷新系统 64 位运行时计数 (单位: 256 CPU 周期)
 * @retval      uint64_t: 返回折算为 375kHz 时钟的计数值
 */
uint64_t sys_get_runtime_counter(void)
{
    uint32_t mask;
    uint64_t ticks;
    if (!s_dwt_initialized) delay_init(0U);
    mask = __get_PRIMASK(); __disable_irq();
    ticks = runtime_accumulate(&s_runtime, DWT->CYCCNT);
    __DMB(); __set_PRIMASK(mask);
    return ticks;
}

/**
 * @brief 周期性采样 DWT 硬件计数器 (供 SysTick 中断调用，防止 44.7 秒回绕丢步)
 */
void sys_runtime_counter_sample(void) { (void)sys_get_runtime_counter(); }

/**
 * @brief 计算任务 CPU 占用率基点万分比 (0 ~ 10000 对应 0.00% ~ 100.00%)
 */
uint32_t sys_runtime_percent_basis_points(uint64_t part, uint64_t total)
{ return runtime_percent_basis_points(part, total); }

/**
 * @brief       微秒级硬件精确实时延时 (DWT 硬件周期轮询)
 * @param[in]   us: 期望延时的微秒数
 */
void delay_us(uint32_t us)
{
    if (us == 0U) return;
    if (!s_dwt_initialized) delay_init(0U);
    while (us != 0U)
    {
        uint32_t chunk = delay_cycle_chunk(us, s_cycles_per_us);
        uint32_t cycles = chunk * s_cycles_per_us;
        uint32_t start = DWT->CYCCNT;
        /* 利用无符号减法 (now - start) 轮询等待硬件时钟周期消耗完毕 */
        while ((uint32_t)(DWT->CYCCNT - start) < cycles) { }
        sys_runtime_counter_sample();
        us -= chunk;
    }
}

/**
 * @brief       毫秒级智能自适应延时
 * @param[in]   ms: 延时毫秒数
 */
void delay_ms(uint32_t ms)
{
    if (ms == 0U) return;
    if (delay_can_block())
    {
        uint64_t ticks = delay_task_ticks(ms, configTICK_RATE_HZ);
        while (ticks != 0U)
        {
            TickType_t chunk = ticks >= portMAX_DELAY ? portMAX_DELAY - 1U : (TickType_t)ticks;
            vTaskDelay(chunk);
            ticks -= chunk;
        }
    }
    else
    {
        /* 强制约束非阻塞环境中的忙等待耗时，防止中断中恶意长时间空转 */
        configASSERT(ms <= DELAY_MAX_BUSY_MS);
        while (ms-- != 0U) delay_us(1000U);
    }
}

/**
 * @brief       重定向覆盖 STM32 HAL 官方的弱定义延时函数 HAL_Delay
 * @param[in]   ms: 延时毫秒数
 */
void HAL_Delay(uint32_t ms) { delay_ms(ms); }
