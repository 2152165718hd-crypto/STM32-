#ifndef AHT30_H
#define AHT30_H
#include "stm32f1xx_hal.h"

/* Pin, polarity and peripheral configuration for this driver. */
#define AHT30_I2C_PORT GPIOB
#define AHT30_I2C_SCL GPIO_PIN_0
#define AHT30_I2C_SDA GPIO_PIN_1
#define AHT30_GPIO_CLK_ENABLE() __HAL_RCC_GPIOB_CLK_ENABLE()
#define AHT30_ADDRESS 0x38U

#include <stdint.h>
typedef struct { uint32_t errors; uint8_t status; } AHT30Diagnostics;
extern AHT30Diagnostics aht30_diag;
void AHT30_Init(uint32_t now);
void AHT30_Process(uint32_t now);
void AHT30_Start(void);
/* 0: failed, 1: valid, 2: conversion still busy. */
uint8_t AHT30_Read(uint32_t now,uint32_t started,int32_t *temperature,int32_t *humidity);
uint8_t Aht_Decode(const uint8_t frame[7],int32_t *temperature,int32_t *humidity);
#endif
