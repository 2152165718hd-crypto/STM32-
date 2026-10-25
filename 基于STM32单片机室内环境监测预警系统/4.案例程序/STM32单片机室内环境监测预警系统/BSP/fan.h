#ifndef FAN_H
#define FAN_H
#include "stm32f1xx_hal.h"

/* Pin, polarity and peripheral configuration for this driver. */
#define FAN_PORT GPIOB
#define FAN_PIN GPIO_PIN_8
#define FAN_ACTIVE_HIGH 0U
#define FAN_GPIO_CLK_ENABLE() __HAL_RCC_GPIOB_CLK_ENABLE()

#include <stdint.h>
void Fan_Init(void);
void Fan_Set(uint8_t on);
#endif
