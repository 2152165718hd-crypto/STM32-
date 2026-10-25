#include "fan.h"
void Fan_Init(void)
{
    GPIO_InitTypeDef gpio={0};
    FAN_GPIO_CLK_ENABLE();
    Fan_Set(0);
    gpio.Pin=FAN_PIN; gpio.Mode=GPIO_MODE_OUTPUT_PP; gpio.Speed=GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(FAN_PORT,&gpio);
}
void Fan_Set(uint8_t on)
{
    HAL_GPIO_WritePin(FAN_PORT,FAN_PIN,(on==FAN_ACTIVE_HIGH)?GPIO_PIN_SET:GPIO_PIN_RESET);
}
