#ifndef TEST_HAL_IO_H
#define TEST_HAL_IO_H
#include "stm32f1xx_hal.h"
typedef struct { GPIO_TypeDef *port; uint16_t pins; uint8_t kind; uint32_t value; } TestGPIOEvent;
enum { TEST_GPIO_WRITE=1, TEST_GPIO_INIT=2 };
extern TestGPIOEvent Test_GPIOEvents[64];
extern unsigned Test_GPIOEventCount;
extern uint32_t Test_Clocks,Test_ClockErrors,Test_IRQEnabled,Test_ADCValue;
extern HAL_StatusTypeDef Test_ADCResult;
void Test_ResetHardware(void);
#endif
