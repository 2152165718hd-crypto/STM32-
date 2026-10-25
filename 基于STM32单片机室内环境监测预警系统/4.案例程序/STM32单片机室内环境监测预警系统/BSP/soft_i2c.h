#ifndef SOFT_I2C_H
#define SOFT_I2C_H
#include "stm32f1xx_hal.h"
typedef struct { GPIO_TypeDef *port; uint16_t scl,sda; uint32_t errors; } SoftI2C;
/* Each device owns its bus descriptor and enables its GPIO clock before init. */
void SI_Init(SoftI2C *bus);
uint8_t SI_Recover(SoftI2C *bus);
uint8_t SI_Probe(SoftI2C *bus,uint8_t addr);
uint8_t SI_Write(SoftI2C *bus,uint8_t addr,const uint8_t *data,uint16_t len);
uint8_t SI_Read(SoftI2C *bus,uint8_t addr,uint8_t *data,uint16_t len);
uint8_t SI_MemRead(SoftI2C *bus,uint8_t addr,uint16_t reg,uint8_t reg_size,uint8_t *data,uint16_t len);
uint8_t SI_MemWrite(SoftI2C *bus,uint8_t addr,uint16_t reg,uint8_t reg_size,const uint8_t *data,uint16_t len);
#endif
