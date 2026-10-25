#include "APPLICATION/StepCount/StepCount.h"

#define STEP_MA_LEN 8U
#define STEP_MIN_AMP 0.38f
#define STEP_MIN_MS 250U
#define STEP_MAX_MS 1500U
#define STEP_EDGE 0.12f

static float s_ma[STEP_MA_LEN];
static uint8_t s_ma_idx = 0U;
static uint8_t s_ma_cnt = 0U;
static float s_prev1 = 1.0f;
static float s_prev2 = 1.0f;
static float s_peak = 1.0f;
static float s_valley = 1.0f;
static float s_threshold = 1.05f;
static uint8_t s_seek_peak = 1U;
static uint32_t s_last_step_ms = 0U;
static uint32_t s_steps = 0U;

static float StepCount_Ma(float svm)
{
    uint8_t i;
    float sum = 0.0f;

    s_ma[s_ma_idx] = svm;
    s_ma_idx = (uint8_t)((s_ma_idx + 1U) % STEP_MA_LEN);
    if (s_ma_cnt < STEP_MA_LEN)
    {
        s_ma_cnt++;
    }
    for (i = 0U; i < s_ma_cnt; i++)
    {
        sum += s_ma[i];
    }
    return sum / (float)s_ma_cnt;
}

void StepCount_Init(void)
{
    uint8_t i;

    for (i = 0U; i < STEP_MA_LEN; i++)
    {
        s_ma[i] = 1.0f;
    }
    s_ma_idx = 0U;
    s_ma_cnt = 0U;
    s_prev1 = 1.0f;
    s_prev2 = 1.0f;
    s_peak = 1.0f;
    s_valley = 1.0f;
    s_threshold = 1.05f;
    s_seek_peak = 1U;
    s_last_step_ms = 0U;
    s_steps = 0U;
}

void StepCount_Reset(void)
{
    StepCount_Init();
}

uint32_t StepCount_Get(void)
{
    return s_steps;
}

void StepCount_Update(float svm_g, uint32_t now_ms)
{
    float filt;
    uint32_t interval;

    filt = StepCount_Ma(svm_g);

    if (s_seek_peak != 0U)
    {
        if (filt > s_peak)
        {
            s_peak = filt;
        }
        if ((s_prev1 < s_prev2) && (filt < s_prev1) && ((s_peak - filt) >= STEP_EDGE))
        {
            interval = now_ms - s_last_step_ms;
            if ((s_last_step_ms != 0U) &&
                ((s_peak - s_valley) >= STEP_MIN_AMP) &&
                (s_peak > s_threshold) &&
                (interval >= STEP_MIN_MS) &&
                (interval <= STEP_MAX_MS) &&
                (s_steps < 100000UL))
            {
                s_steps++;
            }
            s_last_step_ms = now_ms;
            s_threshold = (s_peak + s_valley) * 0.5f;
            if (s_threshold < 1.02f)
            {
                s_threshold = 1.02f;
            }
            s_seek_peak = 0U;
            s_valley = filt;
        }
    }
    else
    {
        if (filt < s_valley)
        {
            s_valley = filt;
        }
        if ((s_prev1 > s_prev2) && (filt > s_prev1) && ((filt - s_valley) >= STEP_EDGE))
        {
            s_seek_peak = 1U;
            s_peak = filt;
        }
    }

    s_prev2 = s_prev1;
    s_prev1 = filt;
}
