#include "hal_io.h"
#include <string.h>
GPIO_TypeDef Test_GPIOA,Test_GPIOB;
USART_TypeDef Test_USART3;
ADC_TypeDef Test_ADC1;
TestGPIOEvent Test_GPIOEvents[64];
unsigned Test_GPIOEventCount;
uint32_t Test_Clocks,Test_ClockErrors,Test_IRQEnabled,Test_ADCValue;
HAL_StatusTypeDef Test_ADCResult;
void Test_ResetHardware(void)
{
    memset(&Test_GPIOA,0,sizeof(Test_GPIOA)); memset(&Test_GPIOB,0,sizeof(Test_GPIOB));
    memset(&Test_USART3,0,sizeof(Test_USART3));
    Test_GPIOA.IDR=Test_GPIOB.IDR=0xFFFFU;
    Test_Clocks=Test_ClockErrors=Test_IRQEnabled=Test_ADCValue=0;
    Test_GPIOEventCount=0; Test_ADCResult=HAL_OK;
}
void Test_EnableClock(uint32_t clock) { Test_Clocks|=1U<<clock; }
static void Event(GPIO_TypeDef *port,uint16_t pins,uint8_t kind,uint32_t value)
{
    unsigned clock=(port==GPIOA?0U:1U);
    if(!(Test_Clocks&(1U<<clock))) Test_ClockErrors++;
    if(Test_GPIOEventCount<64U) {
        TestGPIOEvent *event=&Test_GPIOEvents[Test_GPIOEventCount++];
        event->port=port; event->pins=pins; event->kind=kind; event->value=value;
    }
}
void HAL_GPIO_Init(GPIO_TypeDef *port,GPIO_InitTypeDef *config)
{ Event(port,(uint16_t)config->Pin,TEST_GPIO_INIT,config->Mode); }
void HAL_GPIO_WritePin(GPIO_TypeDef *port,uint16_t pins,GPIO_PinState state)
{
    Event(port,pins,TEST_GPIO_WRITE,(uint32_t)state);
    if(state==GPIO_PIN_SET) port->ODR|=pins; else port->ODR&=~(uint32_t)pins;
}
GPIO_PinState HAL_GPIO_ReadPin(GPIO_TypeDef *port,uint16_t pin)
{ return (port->IDR&pin)?GPIO_PIN_SET:GPIO_PIN_RESET; }
void HAL_NVIC_SetPriority(uint32_t irq,uint32_t priority,uint32_t subpriority)
{ (void)irq; (void)priority; (void)subpriority; }
void HAL_NVIC_EnableIRQ(uint32_t irq) { Test_IRQEnabled=irq; }
uint32_t HAL_RCC_GetPCLK1Freq(void) { return 36000000U; }
HAL_StatusTypeDef HAL_ADC_Init(ADC_HandleTypeDef *adc) { (void)adc; return HAL_OK; }
HAL_StatusTypeDef HAL_ADCEx_Calibration_Start(ADC_HandleTypeDef *adc) { (void)adc; return HAL_OK; }
HAL_StatusTypeDef HAL_ADC_ConfigChannel(ADC_HandleTypeDef *adc,ADC_ChannelConfTypeDef *channel)
{ (void)adc; (void)channel; return HAL_OK; }
HAL_StatusTypeDef HAL_ADC_Start(ADC_HandleTypeDef *adc) { (void)adc; return HAL_OK; }
HAL_StatusTypeDef HAL_ADC_Stop(ADC_HandleTypeDef *adc) { (void)adc; return HAL_OK; }
HAL_StatusTypeDef HAL_ADC_PollForConversion(ADC_HandleTypeDef *adc,uint32_t timeout)
{ (void)adc; (void)timeout; return Test_ADCResult; }
uint32_t HAL_ADC_GetValue(ADC_HandleTypeDef *adc) { (void)adc; return Test_ADCValue; }
