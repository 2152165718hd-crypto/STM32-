#ifndef TEST_HAL_H
#define TEST_HAL_H
#include <stdint.h>
typedef struct { volatile uint32_t CRL,CRH,IDR,ODR,BSRR,BRR; } GPIO_TypeDef;
typedef struct { volatile uint32_t SR,DR,BRR,CR1,CR2,CR3; } USART_TypeDef;
typedef struct { uint32_t unused; } ADC_TypeDef;
typedef struct { uint32_t Pin,Mode,Pull,Speed; } GPIO_InitTypeDef;
typedef enum { GPIO_PIN_RESET=0, GPIO_PIN_SET=1 } GPIO_PinState;
typedef enum { HAL_OK=0, HAL_ERROR=1, HAL_BUSY=2, HAL_TIMEOUT=3 } HAL_StatusTypeDef;
typedef struct {
    uint32_t ScanConvMode,ContinuousConvMode,DiscontinuousConvMode;
    uint32_t ExternalTrigConv,DataAlign,NbrOfConversion;
} ADC_InitTypeDef;
typedef struct { ADC_TypeDef *Instance; ADC_InitTypeDef Init; } ADC_HandleTypeDef;
typedef struct { uint32_t Channel,Rank,SamplingTime; } ADC_ChannelConfTypeDef;
extern GPIO_TypeDef Test_GPIOA,Test_GPIOB;
extern USART_TypeDef Test_USART3;
extern ADC_TypeDef Test_ADC1;
#define GPIOA (&Test_GPIOA)
#define GPIOB (&Test_GPIOB)
#define USART3 (&Test_USART3)
#define ADC1 (&Test_ADC1)
#define GPIO_PIN_0 0x0001U
#define GPIO_PIN_1 0x0002U
#define GPIO_PIN_2 0x0004U
#define GPIO_PIN_3 0x0008U
#define GPIO_PIN_4 0x0010U
#define GPIO_PIN_5 0x0020U
#define GPIO_PIN_6 0x0040U
#define GPIO_PIN_7 0x0080U
#define GPIO_PIN_8 0x0100U
#define GPIO_PIN_9 0x0200U
#define GPIO_PIN_10 0x0400U
#define GPIO_PIN_11 0x0800U
#define GPIO_PIN_12 0x1000U
#define GPIO_PIN_13 0x2000U
#define GPIO_PIN_14 0x4000U
#define GPIO_PIN_15 0x8000U
#define GPIO_MODE_INPUT 0U
#define GPIO_MODE_OUTPUT_PP 1U
#define GPIO_MODE_ANALOG 2U
#define GPIO_MODE_AF_PP 3U
#define GPIO_PULLUP 1U
#define GPIO_NOPULL 0U
#define GPIO_SPEED_FREQ_LOW 0U
#define GPIO_SPEED_FREQ_HIGH 3U
#define USART3_IRQn 39U
#define USART_CR1_UE (1U<<13)
#define USART_CR1_RE (1U<<2)
#define USART_CR1_TE (1U<<3)
#define USART_CR1_RXNEIE (1U<<5)
#define USART_SR_PE (1U<<0)
#define USART_SR_FE (1U<<1)
#define USART_SR_NE (1U<<2)
#define USART_SR_ORE (1U<<3)
#define USART_SR_RXNE (1U<<5)
#define ADC_SCAN_DISABLE 0U
#define DISABLE 0U
#define ADC_SOFTWARE_START 0U
#define ADC_DATAALIGN_RIGHT 0U
#define ADC_CHANNEL_7 7U
#define ADC_REGULAR_RANK_1 1U
#define ADC_SAMPLETIME_239CYCLES_5 7U
#define RCC_ADCPCLK2_DIV6 6U
#define __HAL_RCC_GPIOA_CLK_ENABLE() Test_EnableClock(0U)
#define __HAL_RCC_GPIOB_CLK_ENABLE() Test_EnableClock(1U)
#define __HAL_RCC_ADC1_CLK_ENABLE() Test_EnableClock(2U)
#define __HAL_RCC_USART3_CLK_ENABLE() Test_EnableClock(3U)
#define __HAL_RCC_ADC_CONFIG(divider) ((void)(divider))
void Test_EnableClock(uint32_t clock);
void HAL_GPIO_Init(GPIO_TypeDef *port,GPIO_InitTypeDef *config);
void HAL_GPIO_WritePin(GPIO_TypeDef *port,uint16_t pins,GPIO_PinState state);
GPIO_PinState HAL_GPIO_ReadPin(GPIO_TypeDef *port,uint16_t pin);
void HAL_NVIC_SetPriority(uint32_t irq,uint32_t priority,uint32_t subpriority);
void HAL_NVIC_EnableIRQ(uint32_t irq);
uint32_t HAL_RCC_GetPCLK1Freq(void);
HAL_StatusTypeDef HAL_ADC_Init(ADC_HandleTypeDef *adc);
HAL_StatusTypeDef HAL_ADCEx_Calibration_Start(ADC_HandleTypeDef *adc);
HAL_StatusTypeDef HAL_ADC_ConfigChannel(ADC_HandleTypeDef *adc,ADC_ChannelConfTypeDef *channel);
HAL_StatusTypeDef HAL_ADC_Start(ADC_HandleTypeDef *adc);
HAL_StatusTypeDef HAL_ADC_Stop(ADC_HandleTypeDef *adc);
HAL_StatusTypeDef HAL_ADC_PollForConversion(ADC_HandleTypeDef *adc,uint32_t timeout);
uint32_t HAL_ADC_GetValue(ADC_HandleTypeDef *adc);
uint32_t HAL_GetTick(void);
#endif
