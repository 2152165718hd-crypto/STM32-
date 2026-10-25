#include "dc01.h"

volatile DC01Diagnostics dc01_diag;
static DC01Reading reading;
static uint8_t frame[4],position;
static volatile uint8_t rx[64],head,tail;
static uint32_t last_byte;

void DC01_Init(void)
{
    GPIO_InitTypeDef gpio={0};
    DC01_GPIO_CLK_ENABLE(); DC01_UART_CLK_ENABLE();
    gpio.Pin=DC01_TX_PIN; gpio.Mode=GPIO_MODE_AF_PP; gpio.Speed=GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(DC01_TX_PORT,&gpio);
    gpio.Pin=DC01_RX_PIN; gpio.Mode=GPIO_MODE_INPUT; gpio.Pull=GPIO_PULLUP;
    HAL_GPIO_Init(DC01_RX_PORT,&gpio);
    DC01_UART->CR1=0; DC01_UART->CR2=0; DC01_UART->CR3=0;
    DC01_UART->BRR=(DC01_UART_CLOCK_HZ()+DC01_BAUD/2)/DC01_BAUD;
    DC01_UART->CR1=USART_CR1_UE|USART_CR1_RE|USART_CR1_TE|USART_CR1_RXNEIE;
    HAL_NVIC_SetPriority(DC01_UART_IRQn,1,0); HAL_NVIC_EnableIRQ(DC01_UART_IRQn);
}
void DC01_IRQHandler(void)
{
    uint32_t status=DC01_UART->SR; uint8_t byte,next;
    if(status&(USART_SR_RXNE|USART_SR_ORE|USART_SR_FE|USART_SR_NE|USART_SR_PE)) {
        byte=(uint8_t)DC01_UART->DR;
        if(status&(USART_SR_ORE|USART_SR_FE|USART_SR_NE|USART_SR_PE)) dc01_diag.overruns++;
        else {
            next=(uint8_t)((head+1)&63);
            if(next==tail) dc01_diag.overruns++;
            else { rx[head]=byte; head=next; }
        }
    }
}
void DC01_Process(uint32_t now)
{
    uint8_t budget=32;
    if(now-last_byte>100U) position=0;
    while(tail!=head && budget--) {
        uint8_t byte=rx[tail],i; uint16_t value;
        tail=(uint8_t)((tail+1)&63); last_byte=now;
        if(byte==0xA5) { frame[0]=byte; position=1; }
        else if(position) {
            frame[position++]=byte;
            if(position==4) {
                for(i=0;i<4;i++) dc01_diag.last_frame[i]=frame[i];
                position=0;
                if(Dc_Decode(frame,&value)) {
                    reading.particle=value; reading.updated_ms=now; reading.valid=1; dc01_diag.frames++;
                } else { dc01_diag.errors++; reading.valid=0; }
            }
        }
    }
    if(now-reading.updated_ms>5000U) reading.valid=0;
}
const DC01Reading *DC01_Value(void) { return &reading; }

/* Device decoding/compensation; see THIRD_PARTY.md for sources. */
uint8_t Dc_Decode(const uint8_t f[4],uint16_t *v)
{
    if(f[0]!=0xA5 || (f[1]&0x80) || (f[2]&0x80) || f[3]!=((f[0]+f[1]+f[2])&0x7F)) return 0;
    *v=(uint16_t)(((uint16_t)f[1]<<7)|f[2]); return 1;
}
