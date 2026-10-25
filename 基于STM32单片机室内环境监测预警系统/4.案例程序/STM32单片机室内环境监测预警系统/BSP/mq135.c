#include "mq135.h"

uint32_t mq135_errors;
static ADC_HandleTypeDef adc;
void MQ135_Init(void)
{
    GPIO_InitTypeDef gpio={0}; ADC_ChannelConfTypeDef channel={0};
    MQ135_GPIO_CLK_ENABLE(); MQ135_ADC_CLK_ENABLE(); MQ135_ADC_CLK_CONFIG();
    gpio.Mode=GPIO_MODE_ANALOG; gpio.Pin=MQ135_PIN; HAL_GPIO_Init(MQ135_PORT,&gpio);
    adc.Instance=MQ135_ADC; adc.Init.ScanConvMode=ADC_SCAN_DISABLE; adc.Init.ContinuousConvMode=DISABLE;
    adc.Init.DiscontinuousConvMode=DISABLE; adc.Init.ExternalTrigConv=ADC_SOFTWARE_START;
    adc.Init.DataAlign=ADC_DATAALIGN_RIGHT; adc.Init.NbrOfConversion=1;
    if(HAL_ADC_Init(&adc)!=HAL_OK || HAL_ADCEx_Calibration_Start(&adc)!=HAL_OK) mq135_errors++;
    channel.Channel=MQ135_CHANNEL; channel.Rank=ADC_REGULAR_RANK_1; channel.SamplingTime=ADC_SAMPLETIME_239CYCLES_5;
    if(HAL_ADC_ConfigChannel(&adc,&channel)!=HAL_OK) mq135_errors++;
}
void MQ135_Start(void) { if(HAL_ADC_Start(&adc)!=HAL_OK) mq135_errors++; }
uint8_t MQ135_Read(MQ135Reading *reading)
{
    uint8_t result=0;
    if(HAL_ADC_PollForConversion(&adc,0)==HAL_OK) {
        reading->adc_raw=(uint16_t)HAL_ADC_GetValue(&adc);
        Gas_Convert(reading->adc_raw,&reading->ao_mv,&reading->index);
        result=(uint8_t)(reading->ao_mv<=4550U?1:2);
    }
    if(result!=1) mq135_errors++;
    (void)HAL_ADC_Stop(&adc); return result;
}

/* Device decoding/compensation; see THIRD_PARTY.md for sources. */
void Gas_Convert(uint16_t adc,uint16_t *ao,int32_t *index)
{
    /* ADC input=AO*2/3; VDDA=3.300V; AO maximum=4.500V. */
    uint32_t mv=((uint32_t)adc*4950U+2047U)/4095U;
    *ao=(uint16_t)mv; *index=(int32_t)((mv*10000U+2250U)/4500U);
    if(*index>10000) *index=10000;
}
