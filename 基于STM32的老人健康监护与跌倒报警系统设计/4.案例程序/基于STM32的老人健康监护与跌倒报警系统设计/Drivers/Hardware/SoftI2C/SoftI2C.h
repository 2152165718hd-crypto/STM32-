#ifndef __SOFT_I2C_H
#define __SOFT_I2C_H

#include "stm32f1xx_hal.h"
#include <stdint.h>

typedef struct
{
    GPIO_TypeDef *scl_port;
    uint16_t scl_pin;
    GPIO_TypeDef *sda_port;
    uint16_t sda_pin;
} SoftI2C_Bus_t;

void SoftI2C_Init(SoftI2C_Bus_t *bus);
uint8_t SoftI2C_WriteReg(SoftI2C_Bus_t *bus, uint8_t dev_addr, uint8_t reg, uint8_t data);
uint8_t SoftI2C_ReadReg(SoftI2C_Bus_t *bus, uint8_t dev_addr, uint8_t reg, uint8_t *data);
uint8_t SoftI2C_ReadRegs(SoftI2C_Bus_t *bus, uint8_t dev_addr, uint8_t reg, uint8_t *buf, uint8_t len);

#endif
