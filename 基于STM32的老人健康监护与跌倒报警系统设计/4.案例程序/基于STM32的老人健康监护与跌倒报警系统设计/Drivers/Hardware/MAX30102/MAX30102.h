#ifndef __MAX30102_H
#define __MAX30102_H

#include "stm32f1xx_hal.h"
#include <stdint.h>

#define MAX30102_SCL_PORT GPIOA
#define MAX30102_SCL_PIN GPIO_PIN_7
#define MAX30102_SDA_PORT GPIOA
#define MAX30102_SDA_PIN GPIO_PIN_6
#define MAX30102_INT_PORT GPIOA
#define MAX30102_INT_PIN GPIO_PIN_5

typedef struct
{
    uint8_t heart_rate;
    uint8_t spo2;
    uint8_t finger_on;
    uint8_t spo2_valid;
    uint8_t ready;
} MAX30102_Data_t;

uint8_t MAX30102_Init(void);
void MAX30102_Process(void);
const MAX30102_Data_t *MAX30102_GetData(void);

#endif
