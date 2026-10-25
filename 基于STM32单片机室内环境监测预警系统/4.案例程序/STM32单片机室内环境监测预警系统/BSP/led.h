#ifndef LED_H
#define LED_H
#include "stm32f1xx_hal.h"

/* Pin, polarity and peripheral configuration for this driver. */
#define LED1_PORT GPIOA
#define LED1_PIN GPIO_PIN_5
#define LED2_PORT GPIOA
#define LED2_PIN GPIO_PIN_4
#define LED3_PORT GPIOB
#define LED3_PIN GPIO_PIN_5
#define LED4_PORT GPIOB
#define LED4_PIN GPIO_PIN_9
#define LED_ACTIVE_HIGH 0U
#define LED_GPIO_CLK_ENABLE() do { __HAL_RCC_GPIOA_CLK_ENABLE(); __HAL_RCC_GPIOB_CLK_ENABLE(); } while(0)

#include <stdint.h>
void Led_Init(void);
void Led_Set(uint8_t mask);
#endif
