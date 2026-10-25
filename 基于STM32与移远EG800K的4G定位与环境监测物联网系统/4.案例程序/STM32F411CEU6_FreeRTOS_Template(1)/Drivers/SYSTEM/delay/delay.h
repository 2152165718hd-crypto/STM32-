/**
 ******************************************************************************
 * @file    delay.h
 * @brief   系统高精度延时服务与运行时间统计头文件
 *          - 基于 Cortex-M4 内核 DWT 硬件周期计数器的微秒级硬件延时
 *          - 智能上下文自适应的毫秒级延时 (阻塞休眠 / 轮询忙等待自动切换)
 *          - 64 位宽系统运行时时间统计 API (375kHz 分辨率)
 ******************************************************************************
 */

#ifndef SYSTEM_DELAY_H
#define SYSTEM_DELAY_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief       初始化 DWT 硬件计数器及延时基准
 * @param[in]   sysclk_mhz: 系统主频兆赫数 (如 96MHz 传入 96；传入 0 则自动根据 SystemCoreClock 计算)
 * @note        必须在系统时钟树配置完成后调用；若在初始化前调用 delay_us() 会触发自动懒加载初始化。
 */
void delay_init(uint16_t sysclk_mhz);

/**
 * @brief       微秒级硬件高精度忙等待延时
 * @param[in]   us: 延时微秒数
 * @note        采用 DWT 硬件周期计数器轮询，内部采用安全分片防溢出机制，不依赖操作系统中断。
 */
void delay_us(uint32_t us);

/**
 * @brief       毫秒级智能自适应延时 (重定向 HAL_Delay 的底层实现)
 * @param[in]   ms: 延时毫秒数
 * @note        【智能上下文自适应机制】：
 *              1. 在常规任务上下文 (调度器运行且中断未被屏蔽)：自动调用 vTaskDelay 进行阻塞休眠，
 *                 让出 CPU 供其他就绪任务执行，充分发挥 RTOS 多任务性能；
 *              2. 在非阻塞上下文 (中断服务函数 ISR、临界区、调度器未启动或挂起)：自动降级为
 *                 DWT 轮询忙等待，单次最大延时受 DELAY_MAX_BUSY_MS (1000ms) 硬限制保护。
 */
void delay_ms(uint32_t ms);

/**
 * @brief       判断当前上下文是否允许执行 FreeRTOS 阻塞操作
 * @retval      1: 允许阻塞 (当前处于线程模式、无中断嵌套、中断掩码全开、调度器处于 RUNNING 状态)
 *              0: 禁止阻塞 (处于中断、临界区或关中断状态)
 */
uint8_t delay_can_block(void);

/**
 * @brief       重置并重新初始化 64 位运行时间统计计数器
 */
void sys_runtime_counter_init(void);

/**
 * @brief       刷新并采样一次 DWT 硬件计数器 (消除 44.7s 溢出回绕)
 * @note        在 SysTick 中断及长延时循环中周期性被调用。
 */
void sys_runtime_counter_sample(void);

/**
 * @brief       获取系统从启动至今累计流逝的时间计数
 * @return      uint64_t: 以 256 CPU 周期为 1 个单位 (96MHz 下为 375kHz，约 2.67 微秒精度)
 */
uint64_t sys_get_runtime_counter(void);

/**
 * @brief       计算任务 CPU 占用率基点万分比 (0 ~ 10000 对应 0.00% ~ 100.00%)
 * @param[in]   part: 该任务消耗的时间计数
 * @param[in]   total: 统计区间内系统运行的总时间计数
 * @return      uint32_t: 万分比数值
 */
uint32_t sys_runtime_percent_basis_points(uint64_t part, uint64_t total);

#ifdef __cplusplus
}
#endif

#endif /* SYSTEM_DELAY_H */
