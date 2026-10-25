#include "led.h"
static void InitPin(GPIO_TypeDef *port,uint16_t pin)
{
    GPIO_InitTypeDef gpio={0};
    /* Load the inactive level before enabling the output. */
    HAL_GPIO_WritePin(port,pin,LED_ACTIVE_HIGH?GPIO_PIN_RESET:GPIO_PIN_SET);
    gpio.Pin=pin; gpio.Mode=GPIO_MODE_OUTPUT_PP; gpio.Speed=GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(port,&gpio);
}
void Led_Init(void)
{
    LED_GPIO_CLK_ENABLE();
    InitPin(LED1_PORT,LED1_PIN); InitPin(LED2_PORT,LED2_PIN);
    InitPin(LED3_PORT,LED3_PIN); InitPin(LED4_PORT,LED4_PIN);
}
void Led_Set(uint8_t mask)
{
    HAL_GPIO_WritePin(LED1_PORT,LED1_PIN,((mask&1)!=0)==LED_ACTIVE_HIGH?GPIO_PIN_SET:GPIO_PIN_RESET);
    HAL_GPIO_WritePin(LED2_PORT,LED2_PIN,((mask&2)!=0)==LED_ACTIVE_HIGH?GPIO_PIN_SET:GPIO_PIN_RESET);
    HAL_GPIO_WritePin(LED3_PORT,LED3_PIN,((mask&4)!=0)==LED_ACTIVE_HIGH?GPIO_PIN_SET:GPIO_PIN_RESET);
    HAL_GPIO_WritePin(LED4_PORT,LED4_PIN,((mask&8)!=0)==LED_ACTIVE_HIGH?GPIO_PIN_SET:GPIO_PIN_RESET);
}
