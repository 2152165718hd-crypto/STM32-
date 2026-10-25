#ifndef DC01_H
#define DC01_H
#include "stm32f1xx_hal.h"

/* Pin, polarity and peripheral configuration for this driver. */
#define DC01_UART USART3
#define DC01_UART_IRQn USART3_IRQn
#define DC01_UART_IRQHandler USART3_IRQHandler
#define DC01_UART_CLK_ENABLE() __HAL_RCC_USART3_CLK_ENABLE()
#define DC01_UART_CLOCK_HZ() HAL_RCC_GetPCLK1Freq()
#define DC01_TX_PORT GPIOB
#define DC01_RX_PORT GPIOB
#define DC01_TX_PIN GPIO_PIN_10
#define DC01_RX_PIN GPIO_PIN_11
#define DC01_GPIO_CLK_ENABLE() __HAL_RCC_GPIOB_CLK_ENABLE()
#define DC01_BAUD 9600U

#include <stdint.h>
typedef struct { uint32_t frames,errors,overruns; uint8_t last_frame[4]; } DC01Diagnostics;
typedef struct { uint32_t updated_ms; uint16_t particle; uint8_t valid; } DC01Reading;
extern volatile DC01Diagnostics dc01_diag;
void DC01_Init(void);
void DC01_IRQHandler(void);
void DC01_Process(uint32_t now);
const DC01Reading *DC01_Value(void);
uint8_t Dc_Decode(const uint8_t frame[4],uint16_t *particle);
#endif
