#ifndef __MPU6050_H
#define __MPU6050_H

#include "stm32f1xx_hal.h"
#include <stdint.h>

#define MPU6050_SCL_PORT GPIOA
#define MPU6050_SCL_PIN GPIO_PIN_2
#define MPU6050_SDA_PORT GPIOA
#define MPU6050_SDA_PIN GPIO_PIN_1
#define MPU6050_INT_PORT GPIOA
#define MPU6050_INT_PIN GPIO_PIN_0

#define MPU6050_ACCEL_LSB_PER_G 4096.0f

typedef struct
{
    int16_t ax;
    int16_t ay;
    int16_t az;
    int16_t gx;
    int16_t gy;
    int16_t gz;
    float ax_g;
    float ay_g;
    float az_g;
    float svm_g;
} MPU6050_Data_t;

uint8_t MPU6050_Init(void);
uint8_t MPU6050_Read(MPU6050_Data_t *data);
uint8_t MPU6050_IsReady(void);

#endif
