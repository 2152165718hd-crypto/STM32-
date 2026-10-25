#include "Hardware/Alarm/Alarm.h"

#define ALARM_LED_ON_LEVEL GPIO_PIN_RESET
#define ALARM_LED_OFF_LEVEL GPIO_PIN_SET
/* 3-pin active buzzer: I/O low = on, I/O high = off. */
#define ALARM_BUZZER_ON_LEVEL GPIO_PIN_RESET
#define ALARM_BUZZER_OFF_LEVEL GPIO_PIN_SET

static AlarmMode_t s_mode = ALARM_MODE_OFF;
static uint32_t s_last_tick = 0U;
static uint8_t s_phase = 0U;
static uint8_t s_buzzer_en = 0U;
static uint8_t s_led_on = 0U;
static uint32_t s_beep_until = 0U;

static void Alarm_Led(uint8_t on)
{
    HAL_GPIO_WritePin(ALARM_LED_PORT, ALARM_LED_PIN,
                      on ? ALARM_LED_ON_LEVEL : ALARM_LED_OFF_LEVEL);
}

static void Alarm_BuzzerRaw(uint8_t on)
{
    HAL_GPIO_WritePin(ALARM_BUZZER_PORT, ALARM_BUZZER_PIN,
                      on ? ALARM_BUZZER_ON_LEVEL : ALARM_BUZZER_OFF_LEVEL);
}

static void Alarm_ConfigPins(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOA_CLK_ENABLE();

    /* STM32F1 takes ODR as soon as CRL becomes output. Write idle first. */
    HAL_GPIO_WritePin(ALARM_BUZZER_PORT, ALARM_BUZZER_PIN, ALARM_BUZZER_OFF_LEVEL);
    HAL_GPIO_WritePin(ALARM_LED_PORT, ALARM_LED_PIN, ALARM_LED_OFF_LEVEL);

    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    gpio.Pin = ALARM_LED_PIN;
    HAL_GPIO_Init(ALARM_LED_PORT, &gpio);
    gpio.Pin = ALARM_BUZZER_PIN;
    HAL_GPIO_Init(ALARM_BUZZER_PORT, &gpio);

    HAL_GPIO_WritePin(ALARM_BUZZER_PORT, ALARM_BUZZER_PIN, ALARM_BUZZER_OFF_LEVEL);
    HAL_GPIO_WritePin(ALARM_LED_PORT, ALARM_LED_PIN, ALARM_LED_OFF_LEVEL);
}

static uint8_t Alarm_BeepActive(uint32_t now)
{
    if (s_beep_until == 0U)
    {
        return 0U;
    }
    if (now >= s_beep_until)
    {
        s_beep_until = 0U;
        return 0U;
    }
    return 1U;
}

static void Alarm_Buzzer(uint8_t on)
{
    uint32_t now = HAL_GetTick();

    if (Alarm_BeepActive(now) != 0U)
    {
        Alarm_BuzzerRaw(1U);
        return;
    }
    Alarm_BuzzerRaw(on);
}

void Alarm_Init(void)
{
    s_buzzer_en = 0U;
    s_led_on = 0U;
    s_beep_until = 0U;
    s_mode = ALARM_MODE_OFF;
    s_phase = 0U;
    s_last_tick = HAL_GetTick();
    Alarm_ConfigPins();
    Alarm_BuzzerRaw(0U);
    Alarm_Led(0U);
}

void Alarm_SetMode(AlarmMode_t mode)
{
    if (s_mode != mode)
    {
        s_mode = mode;
        s_phase = 0U;
        s_last_tick = HAL_GetTick();
        if (mode == ALARM_MODE_OFF)
        {
            Alarm_Buzzer(s_buzzer_en);
            Alarm_Led(s_led_on);
        }
    }
}

void Alarm_SetBuzzerEnable(uint8_t enable)
{
    s_buzzer_en = (enable != 0U) ? 1U : 0U;
    Alarm_OnBuzzerToggle();
}

uint8_t Alarm_GetBuzzerEnable(void)
{
    return s_buzzer_en;
}

uint8_t *Alarm_BuzzerEnablePtr(void)
{
    return &s_buzzer_en;
}

void Alarm_OnBuzzerToggle(void)
{
    if (s_mode == ALARM_MODE_OFF)
    {
        s_beep_until = 0U;
        Alarm_Buzzer(s_buzzer_en);
    }
}

void Alarm_SetLedOn(uint8_t on)
{
    s_led_on = (on != 0U) ? 1U : 0U;
    Alarm_OnLedToggle();
}

uint8_t Alarm_GetLedOn(void)
{
    return s_led_on;
}

uint8_t *Alarm_LedOnPtr(void)
{
    return &s_led_on;
}

void Alarm_OnLedToggle(void)
{
    if (s_mode == ALARM_MODE_OFF)
    {
        Alarm_Led(s_led_on);
    }
}

void Alarm_Beep(uint32_t ms)
{
    if (ms == 0U)
    {
        s_beep_until = 0U;
        Alarm_Buzzer((s_mode == ALARM_MODE_OFF) ? s_buzzer_en : 1U);
        return;
    }
    s_beep_until = HAL_GetTick() + ms;
    Alarm_BuzzerRaw(1U);
}

void Alarm_Process(void)
{
    uint32_t now = HAL_GetTick();
    uint32_t elapsed = now - s_last_tick;

    if (s_mode == ALARM_MODE_OFF)
    {
        Alarm_Buzzer(s_buzzer_en);
        Alarm_Led(s_led_on);
        return;
    }

    if (s_mode == ALARM_MODE_FALL)
    {
        Alarm_Buzzer(1U);
        if (elapsed >= 200U)
        {
            s_phase ^= 1U;
            s_last_tick = now;
            Alarm_Led(s_phase);
        }
        return;
    }

    if (elapsed >= ((s_phase != 0U) ? 200U : 800U))
    {
        s_phase ^= 1U;
        s_last_tick = now;
        Alarm_Led(s_phase);
    }
    Alarm_Buzzer(s_phase);
}
