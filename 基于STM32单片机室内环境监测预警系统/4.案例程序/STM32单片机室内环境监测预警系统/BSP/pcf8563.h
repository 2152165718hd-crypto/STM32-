#ifndef PCF8563_H
#define PCF8563_H
#include "stm32f1xx_hal.h"

/* Pin, polarity and peripheral configuration for this driver. */
#define PCF8563_I2C_PORT GPIOA
#define PCF8563_I2C_SCL GPIO_PIN_2
#define PCF8563_I2C_SDA GPIO_PIN_3
#define PCF8563_AUX_PORT GPIOA
#define PCF8563_AUX_PINS (GPIO_PIN_0|GPIO_PIN_1)
#define PCF8563_GPIO_CLK_ENABLE() __HAL_RCC_GPIOA_CLK_ENABLE()
#define PCF8563_ADDRESS 0x51U

#include "Common/monitor_types.h"
typedef struct { uint32_t errors; uint8_t present,low_voltage,stopped; } PCF8563Diagnostics;
extern PCF8563Diagnostics pcf8563_diag;
void PCF8563_Init(void);
uint8_t PCF8563_Read(DateTime *date);
uint8_t PCF8563_Write(const DateTime *date);
#endif
