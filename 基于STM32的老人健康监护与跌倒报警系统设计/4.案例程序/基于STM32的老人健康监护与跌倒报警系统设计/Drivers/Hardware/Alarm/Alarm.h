#ifndef __ALARM_H
#define __ALARM_H

#include "stm32f1xx_hal.h"
#include <stdint.h>

#define ALARM_BUZZER_PORT GPIOA
#define ALARM_BUZZER_PIN GPIO_PIN_3
#define ALARM_LED_PORT GPIOA
#define ALARM_LED_PIN GPIO_PIN_4

typedef enum
{
    ALARM_MODE_OFF = 0,
    ALARM_MODE_VITAL,
    ALARM_MODE_FALL
} AlarmMode_t;

void Alarm_Init(void);
void Alarm_SetMode(AlarmMode_t mode);
void Alarm_Process(void);
void Alarm_SetBuzzerEnable(uint8_t enable);
uint8_t Alarm_GetBuzzerEnable(void);
uint8_t *Alarm_BuzzerEnablePtr(void);
void Alarm_OnBuzzerToggle(void);
void Alarm_SetLedOn(uint8_t on);
uint8_t Alarm_GetLedOn(void);
uint8_t *Alarm_LedOnPtr(void);
void Alarm_OnLedToggle(void);
void Alarm_Beep(uint32_t ms);

#endif
