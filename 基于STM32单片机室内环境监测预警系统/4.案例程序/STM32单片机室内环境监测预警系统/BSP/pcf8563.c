#include "pcf8563.h"
#include "soft_i2c.h"

static SoftI2C pcf8563_i2c={PCF8563_I2C_PORT,PCF8563_I2C_SCL,PCF8563_I2C_SDA,0};

PCF8563Diagnostics pcf8563_diag;
static uint8_t BCD(uint8_t value) { return (uint8_t)((value/10)*16+value%10); }
static uint8_t FromBCD(uint8_t value) { return (uint8_t)((value>>4)*10+(value&15)); }
static uint8_t BCD_Valid(uint8_t value) { return (uint8_t)((value&15)<=9 && (value>>4)<=9); }

void PCF8563_Init(void)
{
    GPIO_InitTypeDef gpio={0};
    PCF8563_GPIO_CLK_ENABLE(); SI_Init(&pcf8563_i2c);
    gpio.Mode=GPIO_MODE_INPUT; gpio.Pull=GPIO_NOPULL; gpio.Pin=PCF8563_AUX_PINS;
    HAL_GPIO_Init(PCF8563_AUX_PORT,&gpio);
}
uint8_t PCF8563_Read(DateTime *date)
{
    uint8_t frame[7],i,control;
    if(!SI_MemRead(&pcf8563_i2c,PCF8563_ADDRESS,0,1,&control,1) ||
       !SI_MemRead(&pcf8563_i2c,PCF8563_ADDRESS,2,1,frame,7)) {
        pcf8563_diag.errors++; pcf8563_diag.present=0; return 0;
    }
    pcf8563_diag.present=1; pcf8563_diag.low_voltage=(uint8_t)((frame[0]&0x80)!=0);
    pcf8563_diag.stopped=(uint8_t)((control&0x20)!=0);
    frame[0]&=0x7F; frame[1]&=0x7F; frame[2]&=0x3F; frame[3]&=0x3F; frame[4]&=7; frame[5]&=0x1F;
    for(i=0;i<7;i++) if(i!=4 && !BCD_Valid(frame[i])) { pcf8563_diag.errors++; return 0; }
    date->second=FromBCD(frame[0]); date->minute=FromBCD(frame[1]); date->hour=FromBCD(frame[2]);
    date->day=FromBCD(frame[3]); date->weekday=frame[4]; date->month=FromBCD(frame[5]); date->year=2000+FromBCD(frame[6]);
    return 1;
}
uint8_t PCF8563_Write(const DateTime *date)
{
    uint8_t frame[7],stop=0x20,run=0,ok;
    frame[0]=BCD(date->second); frame[1]=BCD(date->minute); frame[2]=BCD(date->hour); frame[3]=BCD(date->day);
    frame[4]=date->weekday; frame[5]=BCD(date->month); frame[6]=BCD((uint8_t)(date->year-2000));
    if(!SI_MemWrite(&pcf8563_i2c,PCF8563_ADDRESS,0,1,&stop,1)) return 0;
    ok=SI_MemWrite(&pcf8563_i2c,PCF8563_ADDRESS,2,1,frame,7);
    if(!SI_MemWrite(&pcf8563_i2c,PCF8563_ADDRESS,0,1,&run,1)) ok=0;
    return ok;
}
