#include "APPLICATION/FallDetect/FallDetect.h"

#include <math.h>

#define FALL_FREEFALL_G 0.60f
#define FALL_IMPACT_G 2.80f
#define FALL_TILT_DEG 60.0f
#define FALL_RECOVER_DEG 45.0f
#define FALL_STILL_DEV_G 0.28f
#define FALL_FREEFALL_HOLD_MS 40U
#define FALL_IMPACT_WIN_MS 400U
#define FALL_POSTURE_DELAY_MS 200U
#define FALL_STILL_MS 2500U
#define FALL_SVM_FILT_LEN 4U
#define RAD_TO_DEG 57.2957795f

typedef enum
{
    FALL_ST_IDLE = 0,
    FALL_ST_FREEFALL,
    FALL_ST_IMPACT,
    FALL_ST_POSTURE,
    FALL_ST_LOCKED
} FallState_t;

static FallState_t s_state = FALL_ST_IDLE;
static uint8_t s_alarm = 0U;
static uint32_t s_state_tick = 0U;
static uint32_t s_freefall_tick = 0U;
static float s_svm_buf[FALL_SVM_FILT_LEN];
static uint8_t s_svm_idx = 0U;
static uint8_t s_svm_cnt = 0U;

static float FallDetect_FilterSvm(float svm)
{
    uint8_t i;
    float sum = 0.0f;

    s_svm_buf[s_svm_idx] = svm;
    s_svm_idx = (uint8_t)((s_svm_idx + 1U) % FALL_SVM_FILT_LEN);
    if (s_svm_cnt < FALL_SVM_FILT_LEN)
    {
        s_svm_cnt++;
    }
    for (i = 0U; i < s_svm_cnt; i++)
    {
        sum += s_svm_buf[i];
    }
    return sum / (float)s_svm_cnt;
}

static float FallDetect_TiltDeg(float ax, float ay, float az)
{
    float horiz = sqrtf((ax * ax) + (ay * ay));
    return atan2f(horiz, fabsf(az)) * RAD_TO_DEG;
}

void FallDetect_Init(void)
{
    uint8_t i;

    s_state = FALL_ST_IDLE;
    s_alarm = 0U;
    s_state_tick = 0U;
    s_freefall_tick = 0U;
    s_svm_idx = 0U;
    s_svm_cnt = 0U;
    for (i = 0U; i < FALL_SVM_FILT_LEN; i++)
    {
        s_svm_buf[i] = 1.0f;
    }
}

uint8_t FallDetect_IsAlarm(void)
{
    return s_alarm;
}

void FallDetect_Clear(void)
{
    s_alarm = 0U;
    s_state = FALL_ST_IDLE;
    s_svm_idx = 0U;
    s_svm_cnt = 0U;
}

void FallDetect_Update(float ax_g, float ay_g, float az_g, float svm_g, uint32_t now_ms)
{
    float svm;
    float tilt;
    uint8_t still;

    if (s_state == FALL_ST_LOCKED)
    {
        s_alarm = 1U;
        return;
    }

    /* Reject I2C-zero / saturated samples so boot cannot latch a false fall. */
    if ((svm_g < 0.20f) || (svm_g > 6.00f))
    {
        return;
    }

    svm = FallDetect_FilterSvm(svm_g);
    tilt = FallDetect_TiltDeg(ax_g, ay_g, az_g);
    still = ((fabsf(svm - 1.0f) < FALL_STILL_DEV_G) && (tilt >= FALL_TILT_DEG)) ? 1U : 0U;

    switch (s_state)
    {
    case FALL_ST_IDLE:
        if (svm < FALL_FREEFALL_G)
        {
            s_state = FALL_ST_FREEFALL;
            s_state_tick = now_ms;
            s_freefall_tick = now_ms;
        }
        break;

    case FALL_ST_FREEFALL:
        if (svm < FALL_FREEFALL_G)
        {
            if ((now_ms - s_state_tick) >= FALL_FREEFALL_HOLD_MS)
            {
                s_freefall_tick = s_state_tick;
            }
        }
        if (svm >= FALL_IMPACT_G)
        {
            if ((now_ms - s_freefall_tick) <= FALL_IMPACT_WIN_MS)
            {
                s_state = FALL_ST_IMPACT;
                s_state_tick = now_ms;
            }
            else
            {
                s_state = FALL_ST_IDLE;
            }
        }
        else if ((now_ms - s_freefall_tick) > FALL_IMPACT_WIN_MS)
        {
            s_state = FALL_ST_IDLE;
        }
        break;

    case FALL_ST_IMPACT:
        if ((now_ms - s_state_tick) >= FALL_POSTURE_DELAY_MS)
        {
            if (tilt >= FALL_TILT_DEG)
            {
                s_state = FALL_ST_POSTURE;
                s_state_tick = now_ms;
            }
            else
            {
                s_state = FALL_ST_IDLE;
            }
        }
        break;

    case FALL_ST_POSTURE:
        if (tilt < FALL_RECOVER_DEG)
        {
            s_state = FALL_ST_IDLE;
            break;
        }
        if (still != 0U)
        {
            if ((now_ms - s_state_tick) >= FALL_STILL_MS)
            {
                s_state = FALL_ST_LOCKED;
                s_alarm = 1U;
            }
        }
        else
        {
            s_state_tick = now_ms;
        }
        break;

    default:
        s_state = FALL_ST_IDLE;
        break;
    }
}
