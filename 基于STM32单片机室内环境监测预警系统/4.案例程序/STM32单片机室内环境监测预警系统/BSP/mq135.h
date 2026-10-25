#ifndef MQ135_H
#define MQ135_H
#include "stm32f1xx_hal.h"

/* Pin, polarity and peripheral configuration for this driver. */
#define MQ135_PORT GPIOA
#define MQ135_PIN GPIO_PIN_7
#define MQ135_GPIO_CLK_ENABLE() __HAL_RCC_GPIOA_CLK_ENABLE()
#define MQ135_ADC ADC1
#define MQ135_CHANNEL ADC_CHANNEL_7
#define MQ135_ADC_CLK_ENABLE() __HAL_RCC_ADC1_CLK_ENABLE()
#define MQ135_ADC_CLK_CONFIG() __HAL_RCC_ADC_CONFIG(RCC_ADCPCLK2_DIV6)

#include <stdint.h>
typedef struct { int32_t index; uint16_t adc_raw,ao_mv; } MQ135Reading;
extern uint32_t mq135_errors;
void MQ135_Init(void);
void MQ135_Start(void);
/* 0: ADC failed, 1: valid, 2: voltage outside the board envelope. */
uint8_t MQ135_Read(MQ135Reading *reading);
void Gas_Convert(uint16_t adc,uint16_t *ao_mv,int32_t *index);
#endif
