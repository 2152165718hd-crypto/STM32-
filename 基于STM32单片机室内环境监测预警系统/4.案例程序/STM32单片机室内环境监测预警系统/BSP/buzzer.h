#ifndef BUZZER_H
#define BUZZER_H
#include "stm32f1xx_hal.h"

/* Pin, polarity and peripheral configuration for this driver. */
#define BUZZER_PORT GPIOA
#define BUZZER_PIN GPIO_PIN_6
#define BUZZER_ACTIVE_HIGH 0U
#define BUZZER_GPIO_CLK_ENABLE() __HAL_RCC_GPIOA_CLK_ENABLE()

#include <stdint.h>
void Buzzer_Init(void);
void Buzzer_Set(uint8_t on);
#endif
