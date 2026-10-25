#include "buzzer.h"
void Buzzer_Init(void)
{
    GPIO_InitTypeDef gpio={0};
    BUZZER_GPIO_CLK_ENABLE();
    Buzzer_Set(0);
    gpio.Pin=BUZZER_PIN; gpio.Mode=GPIO_MODE_OUTPUT_PP; gpio.Speed=GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(BUZZER_PORT,&gpio);
}
void Buzzer_Set(uint8_t on)
{
    HAL_GPIO_WritePin(BUZZER_PORT,BUZZER_PIN,(on==BUZZER_ACTIVE_HIGH)?GPIO_PIN_SET:GPIO_PIN_RESET);
}
