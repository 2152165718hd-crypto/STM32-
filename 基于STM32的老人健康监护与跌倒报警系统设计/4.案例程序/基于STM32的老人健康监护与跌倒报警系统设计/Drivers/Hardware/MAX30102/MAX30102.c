#include "Hardware/MAX30102/MAX30102.h"
#include "Hardware/SoftI2C/SoftI2C.h"
#include "SYSTEM/delay/delay.h"

#include <string.h>

#define MAX30102_ADDR 0xAEU
#define MAX30102_REG_INTR_STATUS_1 0x00U
#define MAX30102_REG_INTR_STATUS_2 0x01U
#define MAX30102_REG_INTR_ENABLE_1 0x02U
#define MAX30102_REG_INTR_ENABLE_2 0x03U
#define MAX30102_REG_FIFO_WR_PTR 0x04U
#define MAX30102_REG_OVF_COUNTER 0x05U
#define MAX30102_REG_FIFO_RD_PTR 0x06U
#define MAX30102_REG_FIFO_DATA 0x07U
#define MAX30102_REG_FIFO_CONFIG 0x08U
#define MAX30102_REG_MODE_CONFIG 0x09U
#define MAX30102_REG_SPO2_CONFIG 0x0AU
#define MAX30102_REG_LED1_PA 0x0CU
#define MAX30102_REG_LED2_PA 0x0DU
#define MAX30102_REG_PILOT_PA 0x10U

/* Vendor MH-ET LIVE / MAXREFDES117: no-finger IR is typically a few thousand. */
#define MAX30102_FINGER_ON_IR 8000UL
#define MAX30102_FINGER_OFF_IR 3000UL
#define MAX30102_FINGER_OFF_MS 800U
#define MAX30102_SPO2_WIN 100U
#define MAX30102_SPO2_MIN_SAMPLES 50U
#define MAX30102_BPM_AVG 4U
#define MAX30102_FIFO_BURST 16U
#define MAX30102_IR_AC_MIN 20UL
#define MAX30102_RED_AC_MIN 15UL
#define MAX30102_RETRY_MS 2000U

static SoftI2C_Bus_t s_bus;
static MAX30102_Data_t s_data = {0};

/* SparkFun MAX3010x heartRate.cpp state (MIT, Jeff Rowberg / SparkFun). */
static int16_t IR_AC_Max = 20;
static int16_t IR_AC_Min = -20;
static int16_t IR_AC_Signal_Current = 0;
static int16_t IR_AC_Signal_Previous = 0;
static int16_t IR_Average_Estimated;
static int16_t positiveEdge = 0;
static int16_t negativeEdge = 0;
static int32_t ir_avg_reg = 0;
static int16_t cbuf[32];
static uint8_t fir_offset = 0U;
static const uint16_t FIRCoeffs[12] = {172U, 321U, 579U, 927U, 1360U, 1858U, 2390U, 2916U, 3391U, 3768U, 4012U, 4096U};

/* Maxim AN6409 / MAXREFDES117 uch_spo2_table, index = R * 100. */
static const uint8_t s_spo2_table[184] = {
    95, 95, 95, 96, 96, 96, 97, 97, 97, 97, 97, 98, 98, 98, 98, 98, 99, 99, 99, 99,
    99, 99, 99, 99, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100,
    100, 100, 100, 100, 99, 99, 99, 99, 99, 99, 99, 99, 98, 98, 98, 98, 98, 98, 97, 97,
    97, 97, 96, 96, 96, 96, 95, 95, 95, 94, 94, 94, 93, 93, 93, 92, 92, 92, 91, 91,
    90, 90, 89, 89, 89, 88, 88, 87, 87, 86, 86, 85, 85, 84, 84, 83, 82, 82, 81, 81,
    80, 80, 79, 78, 78, 77, 76, 76, 75, 74, 74, 73, 72, 72, 71, 70, 69, 69, 68, 67,
    66, 66, 65, 64, 63, 62, 62, 61, 60, 59, 58, 57, 56, 56, 55, 54, 53, 52, 51, 50,
    49, 48, 47, 46, 45, 44, 43, 42, 41, 40, 39, 38, 37, 36, 35, 34, 33, 31, 30, 29,
    28, 27, 26, 25, 23, 22, 21, 20, 19, 17, 16, 15, 14, 12, 11, 10, 9, 7, 6, 5,
    3, 2, 1
};

static uint32_t s_ir_win[MAX30102_SPO2_WIN];
static uint32_t s_red_win[MAX30102_SPO2_WIN];
static uint8_t s_win_idx = 0U;
static uint8_t s_win_cnt = 0U;
static uint32_t s_last_beat_ms = 0U;
static uint16_t s_bpm_buf[MAX30102_BPM_AVG];
static uint8_t s_bpm_idx = 0U;
static uint8_t s_bpm_cnt = 0U;
static uint32_t s_no_finger_ms = 0U;
static uint32_t s_last_spo2_ms = 0U;
static uint32_t s_last_sample_ms = 0U;
static uint32_t s_last_init_ms = 0U;

static int32_t MAX30102_Mul16(int16_t x, int16_t y)
{
    return ((int32_t)x * (int32_t)y);
}

static int16_t MAX30102_AverageDc(int32_t *p, uint16_t x)
{
    *p += ((((int32_t)x << 15) - *p) >> 4);
    return (int16_t)(*p >> 15);
}

static int16_t MAX30102_LowPassFir(int16_t din)
{
    int32_t z;
    uint8_t i;

    cbuf[fir_offset] = din;
    z = MAX30102_Mul16((int16_t)FIRCoeffs[11], cbuf[(fir_offset - 11U) & 0x1FU]);
    for (i = 0U; i < 11U; i++)
    {
        z += MAX30102_Mul16((int16_t)FIRCoeffs[i],
                            (int16_t)(cbuf[(fir_offset - i) & 0x1FU] + cbuf[(fir_offset - 22U + i) & 0x1FU]));
    }
    fir_offset = (uint8_t)((fir_offset + 1U) & 0x1FU);
    return (int16_t)(z >> 15);
}

static uint8_t MAX30102_CheckForBeat(int32_t sample)
{
    uint8_t beat = 0U;
    int16_t delta;

    IR_AC_Signal_Previous = IR_AC_Signal_Current;
    IR_Average_Estimated = MAX30102_AverageDc(&ir_avg_reg, (uint16_t)sample);
    IR_AC_Signal_Current = MAX30102_LowPassFir((int16_t)(sample - IR_Average_Estimated));

    if ((IR_AC_Signal_Previous < 0) && (IR_AC_Signal_Current >= 0))
    {
        IR_AC_Max = IR_AC_Signal_Current;
        positiveEdge = 1;
        negativeEdge = 0;
        IR_AC_Min = 0;
    }

    if ((IR_AC_Signal_Previous > 0) && (IR_AC_Signal_Current <= 0))
    {
        positiveEdge = 0;
        negativeEdge = 1;
        IR_AC_Max = 0;
    }

    if ((positiveEdge != 0) && (IR_AC_Signal_Current > IR_AC_Signal_Previous))
    {
        IR_AC_Max = IR_AC_Signal_Current;
    }
    if ((negativeEdge != 0) && (IR_AC_Signal_Current < IR_AC_Signal_Previous))
    {
        IR_AC_Min = IR_AC_Signal_Current;
    }

    if ((positiveEdge != 0) && (IR_AC_Signal_Current < (IR_AC_Max / 2)))
    {
        delta = (int16_t)(IR_AC_Max - IR_AC_Min);
        if ((delta > 20) && (delta < 1000))
        {
            beat = 1U;
        }
        positiveEdge = 0;
    }

    return beat;
}

static void MAX30102_ResetBeatState(void)
{
    IR_AC_Max = 20;
    IR_AC_Min = -20;
    IR_AC_Signal_Current = 0;
    IR_AC_Signal_Previous = 0;
    IR_Average_Estimated = 0;
    positiveEdge = 0;
    negativeEdge = 0;
    ir_avg_reg = 0;
    fir_offset = 0U;
    memset(cbuf, 0, sizeof(cbuf));
}

static void MAX30102_ClearMeasure(void)
{
    uint8_t i;

    s_data.finger_on = 0U;
    s_data.heart_rate = 0U;
    s_data.spo2 = 0U;
    s_data.spo2_valid = 0U;
    s_win_cnt = 0U;
    s_win_idx = 0U;
    s_bpm_cnt = 0U;
    s_bpm_idx = 0U;
    s_last_beat_ms = 0U;
    s_no_finger_ms = 0U;
    MAX30102_ResetBeatState();
    for (i = 0U; i < MAX30102_SPO2_WIN; i++)
    {
        s_ir_win[i] = 0U;
        s_red_win[i] = 0U;
    }
}

static void MAX30102_PushBpm(uint16_t bpm)
{
    uint8_t i;
    uint32_t sum = 0U;

    s_bpm_buf[s_bpm_idx] = bpm;
    s_bpm_idx = (uint8_t)((s_bpm_idx + 1U) % MAX30102_BPM_AVG);
    if (s_bpm_cnt < MAX30102_BPM_AVG)
    {
        s_bpm_cnt++;
    }
    for (i = 0U; i < s_bpm_cnt; i++)
    {
        sum += s_bpm_buf[i];
    }
    s_data.heart_rate = (uint8_t)(sum / s_bpm_cnt);
}

static void MAX30102_UpdateSpo2(void)
{
    uint8_t i;
    uint32_t ir_min = 0xFFFFFFFFUL;
    uint32_t ir_max = 0U;
    uint32_t red_min = 0xFFFFFFFFUL;
    uint32_t red_max = 0U;
    uint32_t ir_sum = 0U;
    uint32_t red_sum = 0U;
    uint32_t ir_dc;
    uint32_t red_dc;
    uint32_t ir_ac;
    uint32_t red_ac;
    uint32_t ratio_x100;
    uint8_t n = s_win_cnt;

    if (n < MAX30102_SPO2_MIN_SAMPLES)
    {
        return;
    }

    for (i = 0U; i < n; i++)
    {
        if (s_ir_win[i] < ir_min)
        {
            ir_min = s_ir_win[i];
        }
        if (s_ir_win[i] > ir_max)
        {
            ir_max = s_ir_win[i];
        }
        if (s_red_win[i] < red_min)
        {
            red_min = s_red_win[i];
        }
        if (s_red_win[i] > red_max)
        {
            red_max = s_red_win[i];
        }
        ir_sum += s_ir_win[i];
        red_sum += s_red_win[i];
    }

    ir_dc = ir_sum / n;
    red_dc = red_sum / n;
    ir_ac = ir_max - ir_min;
    red_ac = red_max - red_min;
    if ((ir_dc < 1U) || (red_dc < 1U) || (ir_ac < MAX30102_IR_AC_MIN) || (red_ac < MAX30102_RED_AC_MIN))
    {
        return;
    }

    /* Vendor: R*100 = (ACred * DCir * 100) / (ACir * DCred), lookup uch_spo2_table. */
    ratio_x100 = (uint32_t)(((uint64_t)red_ac * (uint64_t)ir_dc * 100ULL) /
                            ((uint64_t)ir_ac * (uint64_t)red_dc));
    if ((ratio_x100 < 2U) || (ratio_x100 >= 184U))
    {
        return;
    }

    s_data.spo2 = s_spo2_table[ratio_x100];
    s_data.spo2_valid = 1U;
}

static uint8_t MAX30102_ReadFifoCount(uint8_t *count)
{
    uint8_t wr = 0U;
    uint8_t rd = 0U;
    uint8_t ovf = 0U;

    if (SoftI2C_ReadReg(&s_bus, MAX30102_ADDR, MAX30102_REG_FIFO_WR_PTR, &wr) == 0U)
    {
        return 0U;
    }
    if (SoftI2C_ReadReg(&s_bus, MAX30102_ADDR, MAX30102_REG_FIFO_RD_PTR, &rd) == 0U)
    {
        return 0U;
    }
    (void)SoftI2C_ReadReg(&s_bus, MAX30102_ADDR, MAX30102_REG_OVF_COUNTER, &ovf);

    wr &= 0x1FU;
    rd &= 0x1FU;
    *count = (uint8_t)((wr - rd) & 0x1FU);
    if ((*count == 0U) && (ovf != 0U))
    {
        *count = 32U;
    }
    return 1U;
}

static uint8_t MAX30102_ReadSample(uint32_t *red, uint32_t *ir)
{
    uint8_t raw[6];

    if (SoftI2C_ReadRegs(&s_bus, MAX30102_ADDR, MAX30102_REG_FIFO_DATA, raw, 6U) == 0U)
    {
        return 0U;
    }
    *red = (((uint32_t)raw[0] << 16) | ((uint32_t)raw[1] << 8) | raw[2]) & 0x3FFFFUL;
    *ir = (((uint32_t)raw[3] << 16) | ((uint32_t)raw[4] << 8) | raw[5]) & 0x3FFFFUL;
    return 1U;
}

static uint8_t MAX30102_IntReady(void)
{
    return (HAL_GPIO_ReadPin(MAX30102_INT_PORT, MAX30102_INT_PIN) == GPIO_PIN_RESET) ? 1U : 0U;
}

static uint8_t MAX30102_Configure(void)
{
    uint8_t dummy = 0U;

    /* MAXREFDES117 / MH-ET LIVE STM32F103C8T6 example init sequence. */
    if (SoftI2C_WriteReg(&s_bus, MAX30102_ADDR, MAX30102_REG_INTR_ENABLE_1, 0xC0U) == 0U)
    {
        return 0U;
    }
    if (SoftI2C_WriteReg(&s_bus, MAX30102_ADDR, MAX30102_REG_INTR_ENABLE_2, 0x00U) == 0U)
    {
        return 0U;
    }
    if (SoftI2C_WriteReg(&s_bus, MAX30102_ADDR, MAX30102_REG_FIFO_WR_PTR, 0x00U) == 0U)
    {
        return 0U;
    }
    if (SoftI2C_WriteReg(&s_bus, MAX30102_ADDR, MAX30102_REG_OVF_COUNTER, 0x00U) == 0U)
    {
        return 0U;
    }
    if (SoftI2C_WriteReg(&s_bus, MAX30102_ADDR, MAX30102_REG_FIFO_RD_PTR, 0x00U) == 0U)
    {
        return 0U;
    }
    /* sample avg = 1, fifo rollover = false, almost full = 17 */
    if (SoftI2C_WriteReg(&s_bus, MAX30102_ADDR, MAX30102_REG_FIFO_CONFIG, 0x0FU) == 0U)
    {
        return 0U;
    }
    /* SpO2 mode (Red + IR) */
    if (SoftI2C_WriteReg(&s_bus, MAX30102_ADDR, MAX30102_REG_MODE_CONFIG, 0x03U) == 0U)
    {
        return 0U;
    }
    /* ADC 4096nA, 100Hz, pulse width 411us (18-bit) */
    if (SoftI2C_WriteReg(&s_bus, MAX30102_ADDR, MAX30102_REG_SPO2_CONFIG, 0x27U) == 0U)
    {
        return 0U;
    }
    /* ~7.2mA LED current, same as vendor example */
    if (SoftI2C_WriteReg(&s_bus, MAX30102_ADDR, MAX30102_REG_LED1_PA, 0x24U) == 0U)
    {
        return 0U;
    }
    if (SoftI2C_WriteReg(&s_bus, MAX30102_ADDR, MAX30102_REG_LED2_PA, 0x24U) == 0U)
    {
        return 0U;
    }
    (void)SoftI2C_WriteReg(&s_bus, MAX30102_ADDR, MAX30102_REG_PILOT_PA, 0x7FU);
    (void)SoftI2C_ReadReg(&s_bus, MAX30102_ADDR, MAX30102_REG_INTR_STATUS_1, &dummy);
    (void)SoftI2C_ReadReg(&s_bus, MAX30102_ADDR, MAX30102_REG_INTR_STATUS_2, &dummy);
    return 1U;
}

uint8_t MAX30102_Init(void)
{
    GPIO_InitTypeDef gpio = {0};
    uint8_t dummy = 0U;

    s_bus.scl_port = MAX30102_SCL_PORT;
    s_bus.scl_pin = MAX30102_SCL_PIN;
    s_bus.sda_port = MAX30102_SDA_PORT;
    s_bus.sda_pin = MAX30102_SDA_PIN;
    SoftI2C_Init(&s_bus);

    __HAL_RCC_GPIOA_CLK_ENABLE();
    gpio.Pin = MAX30102_INT_PIN;
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(MAX30102_INT_PORT, &gpio);

    memset(&s_data, 0, sizeof(s_data));
    MAX30102_ClearMeasure();
    s_last_init_ms = HAL_GetTick();

    /* Vendor main.cpp: reset, wait, clear status, then init. Do not gate on Part ID. */
    (void)SoftI2C_WriteReg(&s_bus, MAX30102_ADDR, MAX30102_REG_MODE_CONFIG, 0x40U);
    delay_ms(100U);
    (void)SoftI2C_ReadReg(&s_bus, MAX30102_ADDR, MAX30102_REG_INTR_STATUS_1, &dummy);

    if (MAX30102_Configure() == 0U)
    {
        return 0U;
    }

    s_data.ready = 1U;
    s_last_spo2_ms = HAL_GetTick();
    s_last_sample_ms = s_last_spo2_ms;
    return 1U;
}

void MAX30102_Process(void)
{
    uint8_t count = 0U;
    uint8_t n;
    uint8_t dummy = 0U;
    uint32_t red;
    uint32_t ir;
    uint32_t now;
    uint32_t delta;
    uint8_t keep_sample;

    now = HAL_GetTick();
    if (s_data.ready == 0U)
    {
        if ((now - s_last_init_ms) >= MAX30102_RETRY_MS)
        {
            (void)MAX30102_Init();
        }
        return;
    }

    /* Vendor read_fifo() always clears interrupt status first. */
    (void)SoftI2C_ReadReg(&s_bus, MAX30102_ADDR, MAX30102_REG_INTR_STATUS_1, &dummy);
    (void)SoftI2C_ReadReg(&s_bus, MAX30102_ADDR, MAX30102_REG_INTR_STATUS_2, &dummy);

    if (MAX30102_ReadFifoCount(&count) == 0U)
    {
        count = 0U;
    }
    if ((count == 0U) && (MAX30102_IntReady() != 0U))
    {
        count = 1U;
    }
    if (count > MAX30102_FIFO_BURST)
    {
        count = MAX30102_FIFO_BURST;
    }

    for (n = 0U; n < count; n++)
    {
        if (MAX30102_ReadSample(&red, &ir) == 0U)
        {
            break;
        }
        s_last_sample_ms = now;

        keep_sample = 0U;
        if (ir >= MAX30102_FINGER_ON_IR)
        {
            s_no_finger_ms = 0U;
            s_data.finger_on = 1U;
            keep_sample = 1U;
        }
        else if (s_data.finger_on != 0U)
        {
            if (ir >= MAX30102_FINGER_OFF_IR)
            {
                s_no_finger_ms = 0U;
                keep_sample = 1U;
            }
            else if (s_no_finger_ms == 0U)
            {
                s_no_finger_ms = now;
            }
        }

        if (keep_sample == 0U)
        {
            continue;
        }

        s_ir_win[s_win_idx] = ir;
        s_red_win[s_win_idx] = red;
        s_win_idx = (uint8_t)((s_win_idx + 1U) % MAX30102_SPO2_WIN);
        if (s_win_cnt < MAX30102_SPO2_WIN)
        {
            s_win_cnt++;
        }

        if (MAX30102_CheckForBeat((int32_t)(ir >> 2)) != 0U)
        {
            if (s_last_beat_ms != 0U)
            {
                delta = now - s_last_beat_ms;
                if ((delta >= 300U) && (delta <= 2000U))
                {
                    MAX30102_PushBpm((uint16_t)(60000UL / delta));
                }
            }
            s_last_beat_ms = now;
        }
    }

    if ((s_data.finger_on != 0U) && ((now - s_last_spo2_ms) >= 1000U))
    {
        MAX30102_UpdateSpo2();
        s_last_spo2_ms = now;
    }

    if ((s_last_beat_ms != 0U) && ((now - s_last_beat_ms) > 3000U))
    {
        s_data.heart_rate = 0U;
        s_bpm_cnt = 0U;
        s_last_beat_ms = 0U;
    }

    if ((s_data.finger_on != 0U) && (s_no_finger_ms != 0U) &&
        ((now - s_no_finger_ms) > MAX30102_FINGER_OFF_MS))
    {
        MAX30102_ClearMeasure();
        s_last_spo2_ms = now;
    }

    if ((now - s_last_sample_ms) > MAX30102_RETRY_MS)
    {
        s_data.ready = 0U;
        s_last_init_ms = now;
    }
}

const MAX30102_Data_t *MAX30102_GetData(void)
{
    return &s_data;
}
