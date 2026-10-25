#ifndef AT24C256_H
#define AT24C256_H
#include "stm32f1xx_hal.h"

/* Pin, polarity and peripheral configuration for this driver. */
#define AT24C256_I2C_PORT GPIOB
#define AT24C256_I2C_SCL GPIO_PIN_0
#define AT24C256_I2C_SDA GPIO_PIN_1
#define AT24C256_GPIO_CLK_ENABLE() __HAL_RCC_GPIOB_CLK_ENABLE()
#define AT24C256_ADDRESS 0x50U

#include <stdint.h>
#define AT24C256_CAPACITY 32768UL
#define AT24C256_PAGE_SIZE 64U
#define AT24C256_WRITE_SIZE 128U
typedef struct { uint32_t errors; uint8_t present; } AT24C256Diagnostics;
extern AT24C256Diagnostics at24c256_diag;
void AT24C256_Init(void);
uint8_t AT24C256_Read(uint16_t address,uint8_t *data,uint16_t length);
uint8_t AT24C256_BeginWrite(uint16_t address,const uint8_t *data,uint16_t length);
void AT24C256_Process(uint32_t now);
uint8_t AT24C256_Busy(void);
/* Consumes completion: 0 none, 1 success, 2 failure. */
uint8_t AT24C256_Result(void);
#endif
