#ifndef BMP280_H
#define BMP280_H
#include "stm32f1xx_hal.h"

/* Pin, polarity and peripheral configuration for this driver. */
#define BMP280_I2C_PORT GPIOB
#define BMP280_I2C_SCL GPIO_PIN_0
#define BMP280_I2C_SDA GPIO_PIN_1
#define BMP280_GPIO_CLK_ENABLE() __HAL_RCC_GPIOB_CLK_ENABLE()

#include <stdint.h>
typedef struct {
    uint16_t t1,p1;
    int16_t t2,t3,p2,p3,p4,p5,p6,p7,p8,p9;
} BmpCalibration;
typedef struct { uint32_t errors; uint8_t address; } BMP280Diagnostics;
extern BMP280Diagnostics bmp280_diag;
void BMP280_Init(void);
void BMP280_Start(void);
uint8_t BMP280_Read(int32_t *pressure);
uint8_t Bmp_DecodeCalibration(const uint8_t data[24],BmpCalibration *calibration);
uint8_t Bmp_Compensate(const BmpCalibration *calibration,int32_t raw_temperature,
    int32_t raw_pressure,int32_t *temperature,int32_t *pressure);
#endif
