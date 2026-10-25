/* GPIO bus transport adapted from the project's AT24C256 module template.
 * Open drain, clock stretch timeout, nine-clock recovery, no conversion waits. */
#include "soft_i2c.h"
#include "Core/delay.h"
static void Line(SoftI2C *b,uint16_t pin,uint8_t high)
{
    uint32_t bit=0,shift;
    volatile uint32_t *config;
    while((pin>>bit)!=1U) bit++;
    shift=(bit&7U)*4U;
    config=bit<8U?&b->port->CRL:&b->port->CRH;
    if(high) {
        b->port->BSRR=pin;
        /* F1 output-open-drain has no internal pull-up. Release as input-pull-up
         * so the board also works with modules lacking their own bus resistors. */
        *config=(*config & ~(15UL<<shift)) | (8UL<<shift);
    } else {
        b->port->BRR=pin;
        *config=(*config & ~(15UL<<shift)) | (7UL<<shift);
    }
}
static void SDA(SoftI2C *b,uint8_t level) { Line(b,b->sda,level); }
static void SCL(SoftI2C *b,uint8_t level) { Line(b,b->scl,level); }
static void Pause(void) { delay_us(8); }
static uint8_t ClockHigh(SoftI2C *b)
{
    uint8_t n=25; SCL(b,1);
    while(HAL_GPIO_ReadPin(b->port,b->scl)==GPIO_PIN_RESET && n--) delay_us(2);
    return (uint8_t)(HAL_GPIO_ReadPin(b->port,b->scl)==GPIO_PIN_SET);
}
static uint8_t Stop(SoftI2C *b) { SDA(b,0); Pause(); if(!ClockHigh(b)) return 0; Pause(); SDA(b,1); Pause(); return 1; }
uint8_t SI_Recover(SoftI2C *b)
{
    uint8_t n; SDA(b,1);
    for(n=0;n<9 && HAL_GPIO_ReadPin(b->port,b->sda)==GPIO_PIN_RESET;n++) {
        SCL(b,0); Pause(); if(!ClockHigh(b)) return 0; Pause();
    }
    return (uint8_t)(Stop(b) && HAL_GPIO_ReadPin(b->port,b->sda)==GPIO_PIN_SET);
}
static uint8_t Start(SoftI2C *b)
{
    SDA(b,1); if(!ClockHigh(b)) return 0; Pause();
    if(HAL_GPIO_ReadPin(b->port,b->sda)==GPIO_PIN_RESET) return 0;
    SDA(b,0); Pause(); SCL(b,0); return 1;
}
static uint8_t Put(SoftI2C *b,uint8_t value)
{
    uint8_t n,ack;
    for(n=0;n<8;n++) { SDA(b,(uint8_t)(value&0x80)); Pause(); if(!ClockHigh(b)) return 0; Pause(); SCL(b,0); value<<=1; }
    SDA(b,1); Pause(); if(!ClockHigh(b)) return 0; Pause();
    ack=(uint8_t)(HAL_GPIO_ReadPin(b->port,b->sda)==GPIO_PIN_RESET); SCL(b,0); return ack;
}
static uint8_t Get(SoftI2C *b,uint8_t *value,uint8_t ack)
{
    uint8_t n; *value=0; SDA(b,1);
    for(n=0;n<8;n++) { Pause(); if(!ClockHigh(b)) return 0; Pause(); *value=(uint8_t)((*value<<1)|(HAL_GPIO_ReadPin(b->port,b->sda)==GPIO_PIN_SET)); SCL(b,0); }
    SDA(b,(uint8_t)!ack); Pause(); if(!ClockHigh(b)) return 0; Pause(); SCL(b,0); SDA(b,1); return 1;
}
static uint8_t Finish(SoftI2C *b,uint8_t ok)
{
    if(!Stop(b)) ok=0;
    if(!ok) { b->errors++; (void)SI_Recover(b); }
    return ok;
}
void SI_Init(SoftI2C *b)
{
    GPIO_InitTypeDef g={0};
    SDA(b,1); SCL(b,1); g.Pin=b->scl|b->sda; g.Mode=GPIO_MODE_INPUT;
    g.Pull=GPIO_PULLUP; g.Speed=GPIO_SPEED_FREQ_HIGH; HAL_GPIO_Init(b->port,&g); (void)SI_Recover(b);
}
uint8_t SI_Probe(SoftI2C *b,uint8_t addr)
{
    uint8_t ok=(uint8_t)(Start(b) && Put(b,(uint8_t)(addr<<1)));
    /* NACK is expected during EEPROM programming and during a diagnostic scan. */
    (void)Stop(b); return ok;
}
uint8_t SI_Write(SoftI2C *b,uint8_t addr,const uint8_t *data,uint16_t len)
{
    uint8_t ok=(uint8_t)(Start(b) && Put(b,(uint8_t)(addr<<1)));
    while(ok && len--) ok=Put(b,*data++); return Finish(b,ok);
}
uint8_t SI_Read(SoftI2C *b,uint8_t addr,uint8_t *data,uint16_t len)
{
    uint8_t ok=(uint8_t)(len && Start(b) && Put(b,(uint8_t)((addr<<1)|1)));
    while(ok && len) { len--; ok=Get(b,data++,(uint8_t)(len!=0)); } return Finish(b,ok);
}
uint8_t SI_MemRead(SoftI2C *b,uint8_t addr,uint16_t reg,uint8_t rs,uint8_t *data,uint16_t len)
{
    uint8_t ok=(uint8_t)(Start(b) && Put(b,(uint8_t)(addr<<1)));
    if(ok && rs==2) ok=Put(b,(uint8_t)(reg>>8));
    if(ok) ok=Put(b,(uint8_t)reg);
    if(ok) ok=(uint8_t)(Start(b) && Put(b,(uint8_t)((addr<<1)|1)));
    while(ok && len) { len--; ok=Get(b,data++,(uint8_t)(len!=0)); } return Finish(b,ok);
}
uint8_t SI_MemWrite(SoftI2C *b,uint8_t addr,uint16_t reg,uint8_t rs,const uint8_t *data,uint16_t len)
{
    uint8_t ok=(uint8_t)(Start(b) && Put(b,(uint8_t)(addr<<1)));
    if(ok && rs==2) ok=Put(b,(uint8_t)(reg>>8)); if(ok) ok=Put(b,(uint8_t)reg);
    while(ok && len--) ok=Put(b,*data++); return Finish(b,ok);
}
