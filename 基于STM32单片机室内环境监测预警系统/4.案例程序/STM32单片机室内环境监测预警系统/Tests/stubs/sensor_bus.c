#include "sensor_bus.h"
#include "hal_io.h"
#include <string.h>
SoftI2C *Test_Buses[4];
unsigned Test_BusCount,Test_BusInitCount,Test_BusClockErrors;
void Test_ResetBuses(void) { Test_BusCount=Test_BusInitCount=Test_BusClockErrors=0; }
static uint8_t Ready(SoftI2C *bus)
{
    unsigned i;
    for(i=0;i<Test_BusCount;i++) if(Test_Buses[i]==bus) return 1;
    return 0;
}
void SI_Init(SoftI2C *bus)
{
    Test_BusInitCount++;
    if(!(Test_Clocks&(bus->port==GPIOA?1U:2U))) Test_BusClockErrors++;
    if(!Ready(bus) && Test_BusCount<4U) Test_Buses[Test_BusCount++]=bus;
}
uint8_t SI_Recover(SoftI2C *bus) { return Ready(bus); }
uint8_t SI_Probe(SoftI2C *bus,uint8_t address) { (void)address; return Ready(bus); }
uint8_t SI_Write(SoftI2C *bus,uint8_t address,const uint8_t *data,uint16_t length)
{ (void)address; (void)data; (void)length; return Ready(bus); }
uint8_t SI_Read(SoftI2C *bus,uint8_t address,uint8_t *data,uint16_t length)
{
    (void)address; memset(data,0,length);
    if(length==1) data[0]=0x18;
    return Ready(bus);
}
uint8_t SI_MemRead(SoftI2C *bus,uint8_t address,uint16_t reg,uint8_t reg_size,uint8_t *data,uint16_t length)
{ (void)bus; (void)address; (void)reg; (void)reg_size; memset(data,0,length); return 0; }
uint8_t SI_MemWrite(SoftI2C *bus,uint8_t address,uint16_t reg,uint8_t reg_size,const uint8_t *data,uint16_t length)
{ (void)address; (void)reg; (void)reg_size; (void)data; (void)length; return Ready(bus); }
