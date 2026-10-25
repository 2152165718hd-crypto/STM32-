/**
 ******************************************************************************
 * @file    sys.c
 * @brief   系统底层硬件服务与时钟控制实现
 *          - STM32F411 96MHz 主频与 48MHz USB 时钟树数学推导与硬件配置
 *          - HSE 晶振失效时 16MHz HSI 平滑回退降级容错机制
 *          - Flash ART 加速器 (指令/数据缓存、预取缓冲) 使能
 *          - 芯片出厂 96 位硬件 UID 与 Flash 容量读取
 ******************************************************************************
 */

#include "SYSTEM/sys/sys.h"
#include "stm32f4xx_hal.h"

/* 系统时钟状态全局记录 */
volatile sys_clock_status_t g_sys_clock_status = SYS_CLOCK_FAILED;

/* 系统引导健康状态全局记录 */
volatile sys_boot_error_t g_sys_boot_error = SYS_BOOT_OK;

/* 时钟配置失败时的阶段与 HAL 错误码 (高位 0x100 代表 OSC 失败, 0x200 代表 Clock 失败) */
volatile uint32_t g_sys_clock_error;

/**
 * @brief  获取当前 CPU 主频 (Hz)
 */
uint32_t sys_get_clock_hz(void)
{
    return SystemCoreClock;
}

/**
 * @brief       读取 STM32F411 芯片出厂硬件规格与 96 位唯一标识 UID
 * @param[out]  info: 存放查询结果的结构体首地址
 * @note        【系统内存基地址规范】：
 *              - FLASHSIZE_BASE (0x1FFF7A22): ST 官方只读存储区，存放 16 位整型 Flash 容量 (KB)；
 *              - UID_BASE (0x1FFF7A10): ST 官方只读存储区，存放 96 位 (3 个 32 位字) 出厂物理 UID；
 *              - SRAM 容量: STM32F411CEU6 片上静态存储器恒定为 128KB。
 */
void sys_get_device_info(sys_device_info_t *info)
{
    if (info == NULL) return;
    info->cpu_hz = SystemCoreClock;
    info->flash_kb = *(const uint16_t *)FLASHSIZE_BASE;
    info->sram_kb = 128U;
    for (uint32_t i = 0U; i < 3U; ++i)
    {
        info->uid[i] = *(const uint32_t *)(UID_BASE + i * sizeof(uint32_t));
    }
}

/**
 * @brief 触发 Cortex-M4 硬件系统级软复位
 */
void sys_soft_reset(void) { NVIC_SystemReset(); }

/**
 * @brief 执行 WFI 低功耗等待指令
 */
void sys_wfi_set(void) { __WFI(); }

/**
 * @brief 关闭全局中断 (PRIMASK 置 1)
 */
void sys_intx_disable(void) { __disable_irq(); }

/**
 * @brief 开启全局中断 (PRIMASK 清 0)
 */
void sys_intx_enable(void) { __enable_irq(); }

/**
 * @brief 设置主堆栈指针 (MSP)
 */
void sys_msr_msp(uint32_t addr) { __set_MSP(addr); }

/**
 * @brief       初始化 NVIC 优先级分组为 Group 4 (全抢占优先级，无子优先级)
 * @note        【FreeRTOS 规范约束】：
 *              Cortex-M4 架构下，FreeRTOS 官方明确要求将优先级分组全部配置为抢占优先级
 *              (NVIC_PRIORITYGROUP_4，即 4 位全部用于 Preemption Priority，范围 0~15)，
 *              严禁分配子优先级 (Subpriority)，否则会导致中断嵌套时优先级反转和内核混乱。
 */
void sys_nvic_init(void)
{
    HAL_NVIC_SetPriorityGrouping(NVIC_PRIORITYGROUP_4);
}

/**
 * @brief       配置中断向量表偏移地址 (VTOR)
 * @param[in]   baseaddr: 向量表基址
 * @param[in]   offset: 偏移量 (低 9 位自动对齐为 0，符合 ARM 512 字节对齐标准)
 */
void sys_nvic_set_vector_table(uint32_t baseaddr, uint32_t offset)
{
    SCB->VTOR = baseaddr | (offset & 0xFFFFFE00U);
}

/**
 * @brief 进入深度睡眠待机模式 (Standby Mode)
 */
void sys_standby(void)
{
    __HAL_RCC_PWR_CLK_ENABLE();
    SET_BIT(PWR->CR, PWR_CR_PDDS);
    SET_BIT(SCB->SCR, SCB_SCR_SLEEPDEEP_Msk);
    __WFI();
}

/**
 * @brief       外部时钟故障时的 HSI 16MHz 平滑降级回退机制
 * @retval      1: 成功降级至 16MHz 内部 RC 时钟
 *              0: 降级回退失败 (硬件严重损坏)
 * @note        【降级执行细节】：
 *              1. 启动内部 16MHz 高速 RC 振荡器 (HSI)；
 *              2. 将系统主时钟 SYSCLK 切换为 HSI，分频器全部设置为 DIV1；
 *              3. 维持 Flash 等待周期为 3 WS，避免在分频切换过渡期产生取指冲突；
 *              4. 彻底关闭发生故障的外部 HSE 晶振与 PLL，防止错误时钟信号持续震荡干扰系统。
 */
static uint8_t fallback_hsi(void)
{
    RCC_OscInitTypeDef osc = {0};
    RCC_ClkInitTypeDef clock = {0};

    /* 1. 使能 HSI 内部高速 RC 振荡器 */
    osc.OscillatorType = RCC_OSCILLATORTYPE_HSI;
    osc.HSIState = RCC_HSI_ON;
    osc.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
    osc.PLL.PLLState = RCC_PLL_NONE;
    if (HAL_RCC_OscConfig(&osc) != HAL_OK) return 0U;

    /* 2. 将 SYSCLK 时钟源直接切至 HSI (16MHz) */
    clock.ClockType = RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    clock.SYSCLKSource = RCC_SYSCLKSOURCE_HSI;
    clock.AHBCLKDivider = RCC_SYSCLK_DIV1;
    clock.APB1CLKDivider = RCC_HCLK_DIV1;
    clock.APB2CLKDivider = RCC_HCLK_DIV1;
    if (HAL_RCC_ClockConfig(&clock, FLASH_LATENCY_3) != HAL_OK) return 0U;

    /* 3. 关闭外部 HSE 晶振与 PLL */
    osc.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    osc.HSEState = RCC_HSE_OFF;
    osc.PLL.PLLState = RCC_PLL_OFF;
    if (HAL_RCC_OscConfig(&osc) != HAL_OK) return 0U;

    return 1U;
}

/**
 * @brief       STM32F411 系统时钟树初始化配置函数
 * @retval      sys_clock_status_t: SYS_CLOCK_HSE_OK / SYS_CLOCK_HSI_DEGRADED / SYS_CLOCK_FAILED
 * @note        【时钟拓扑参数数学推导】：
 *              1. 核心目标：
 *                 - 兼顾 STM32F411 高性能主频 (极限 100MHz，此处配置为稳定的 96MHz)；
 *                 - 必须精确产生 48MHz 专用时钟供给 USB OTG FS (全速 USB 物理层强制要求 48MHz ±0.25%)。
 *              2. PLL 参数推导过程：
 *                 - 外部晶振 HSE = 25 MHz (WeAct BlackPill 核心板标配 25MHz 无源晶振)；
 *                 - PLLM = 25：$VCO_{IN} = HSE / 25 = 1\text{MHz}$ (符合 PLL 输入端 1~2MHz 推荐范围)；
 *                 - PLLN = 192：$VCO_{OUT} = 1\text{MHz} \times 192 = 192\text{MHz}$ (符合 100~432MHz 压控振荡器范围)；
 *                 - PLLP = 2：$SYSCLK = 192\text{MHz} / 2 = 96\text{MHz}$ (系统主频与 AHB 总线 HCLK)；
 *                 - PLLQ = 4：$USB\_CLK = 192\text{MHz} / 4 = 48\text{MHz}$ (完美满足 USB 物理层时钟)；
 *              3. 总线分频：
 *                 - AHB 分频 = DIV1: HCLK = 96 MHz (Core, DMA, Flash)；
 *                 - APB1 分频 = DIV2: PCLK1 = 48 MHz (APB1 上限为 50MHz，48MHz 充分逼近上限且定时器倍频为 96MHz)；
 *                 - APB2 分频 = DIV1: PCLK2 = 96 MHz (APB2 上限为 100MHz，96MHz 达到极限性能)；
 *              4. Flash 延时与 ART 预取加速：
 *                 在 3.3V 供电且主频为 96MHz 时，必须配置 FLASH_LATENCY_3 (3 个等待周期)。
 *                 配置完成后开启指令缓存 (ICache)、数据缓存 (DCache) 与预取缓冲器 (Prefetch)，
 *                 消除 CPU 访问 Flash 的等待周期，实现 0-wait 状态运行性能。
 */
sys_clock_status_t sys_stm32_clock_init(void)
{
    RCC_OscInitTypeDef osc = {0};
    RCC_ClkInitTypeDef clock = {0};
    HAL_StatusTypeDef status;

    /* 1. 使能电源管理模块时钟并配置调压器电压范围为 Scale 1 (支持最高 100MHz 运行模式) */
    __HAL_RCC_PWR_CLK_ENABLE();
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

    /* 2. 规范 NVIC 优先级分组为 Group 4 (全抢占) */
    sys_nvic_init();

    /* 3. 配置主锁相环 (Main PLL) 参数 */
    osc.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    osc.HSEState = RCC_HSE_ON;
    osc.PLL.PLLState = RCC_PLL_ON;
    osc.PLL.PLLSource = RCC_PLLSOURCE_HSE;
    osc.PLL.PLLM = 25U;
    osc.PLL.PLLN = 192U;
    osc.PLL.PLLP = RCC_PLLP_DIV2;
    osc.PLL.PLLQ = 4U;
    status = HAL_RCC_OscConfig(&osc);
    g_sys_clock_error = (status == HAL_OK) ? 0U : (0x100U | (uint32_t)status);

    /* 4. 配置系统时钟源与各总线分频系数 */
    if (status == HAL_OK)
    {
        clock.ClockType = RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
        clock.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
        clock.AHBCLKDivider = RCC_SYSCLK_DIV1;
        clock.APB1CLKDivider = RCC_HCLK_DIV2;
        clock.APB2CLKDivider = RCC_HCLK_DIV1;
        status = HAL_RCC_ClockConfig(&clock, FLASH_LATENCY_3);
        if (status != HAL_OK)
        {
            g_sys_clock_error = 0x200U | (uint32_t)status;
        }
    }

    /* 5. 若上述外部时钟配置任一环节失败，触发内部 16MHz HSI 平滑降级 */
    if (status != HAL_OK)
    {
        g_sys_clock_status = fallback_hsi() ? SYS_CLOCK_HSI_DEGRADED : SYS_CLOCK_FAILED;
        g_sys_boot_error = SYS_BOOT_CLOCK_DEGRADED;
        return g_sys_clock_status;
    }

    /* 6. 时钟树锁定成功，启用 Flash ART 自适应实时加速引擎 */
    __HAL_FLASH_INSTRUCTION_CACHE_ENABLE();
    __HAL_FLASH_DATA_CACHE_ENABLE();
    __HAL_FLASH_PREFETCH_BUFFER_ENABLE();

    g_sys_clock_status = SYS_CLOCK_HSE_OK;
    return g_sys_clock_status;
}
