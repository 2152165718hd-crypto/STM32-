#include "BSP/at24c256.h"
#include "BSP/soft_i2c.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { checks++; if(!(x)) { printf("FAIL EEPROM %d: %s\n",__LINE__,#x); exit(1); } } while(0)

static unsigned checks;
static SoftI2C *eeprom_bus;
static uint8_t memory[32768],online=1,nack,write_failure,read_failure;
static uint32_t now,busy_until,writes,recoveries;
uint8_t SI_Probe(SoftI2C *bus,uint8_t address)
{
    CHECK(bus==eeprom_bus && address==0x50);
    return (uint8_t)(online && !nack && (int32_t)(now-busy_until)>=0);
}
void SI_Init(SoftI2C *bus)
{
    CHECK(bus->port==GPIOB && bus->scl==GPIO_PIN_0 && bus->sda==GPIO_PIN_1);
    eeprom_bus=bus;
}
uint8_t SI_Recover(SoftI2C *bus) { CHECK(bus==eeprom_bus); recoveries++; return 1; }
uint8_t SI_MemRead(SoftI2C *bus,uint8_t address,uint16_t reg,uint8_t reg_size,uint8_t *data,uint16_t length)
{
    CHECK(bus==eeprom_bus && address==0x50 && reg_size==2);
    if(!online || read_failure) return 0;
    memcpy(data,memory+reg,length); return 1;
}
uint8_t SI_MemWrite(SoftI2C *bus,uint8_t address,uint16_t reg,uint8_t reg_size,const uint8_t *data,uint16_t length)
{
    uint16_t i;
    CHECK(bus==eeprom_bus && address==0x50 && reg_size==2);
    if(!online || write_failure) return 0;
    /* Emulate the chip's page wrap: a cross-page command corrupts this round trip. */
    for(i=0;i<length;i++) memory[(reg&~63U)|((reg+i)&63U)]=data[i];
    writes++; busy_until=now+5U; return 1;
}
static void Step(void) { AT24C256_Process(now++); }
static void Drain(void)
{
    unsigned limit=100;
    while(AT24C256_Busy() && limit--) Step();
    CHECK(!AT24C256_Busy());
}
int main(void)
{
    uint8_t source[128],expected[128],readback[128]; unsigned i;
    uint32_t previous_writes,previous_errors;
    for(i=0;i<128;i++) source[i]=(uint8_t)i;
    memset(memory,0xFF,sizeof(memory)); AT24C256_Init();
    CHECK(at24c256_diag.present && !AT24C256_Busy() && !AT24C256_Result());
    CHECK(!AT24C256_BeginWrite(0,source,0));
    CHECK(!AT24C256_BeginWrite(0,0,1));
    CHECK(!AT24C256_BeginWrite(0,source,129));
    CHECK(!AT24C256_BeginWrite(32767,source,2));
    CHECK(!AT24C256_Read(0,readback,0) && !AT24C256_Read(0,0,1));
    CHECK(!AT24C256_Read(32767,readback,2));
    memcpy(expected,source,128);
    CHECK(AT24C256_BeginWrite(62,source,128));
    memset(source,0xEE,128); /* BeginWrite must own its input buffer. */
    CHECK(AT24C256_Busy() && !AT24C256_Result());
    CHECK(!AT24C256_BeginWrite(0,source,1) && !AT24C256_Read(0,readback,1));
    Drain();
    CHECK(writes==3 && AT24C256_Result()==1 && AT24C256_Result()==0);
    CHECK(AT24C256_Read(62,readback,128) && !memcmp(readback,expected,128));
    CHECK(memory[61]==0xFF && memory[190]==0xFF);
    CHECK(AT24C256_BeginWrite(32767,source,1)); Drain();
    CHECK(AT24C256_Result()==1 && memory[32767]==0xEE);
    previous_errors=at24c256_diag.errors; nack=1;
    CHECK(AT24C256_BeginWrite(256,source,1)); Step();
    previous_writes=writes;
    Drain();
    CHECK(writes==previous_writes && recoveries==1 && at24c256_diag.errors==previous_errors+1);
    CHECK(!at24c256_diag.present && AT24C256_Result()==2 && AT24C256_Result()==0);
    nack=0; write_failure=1; previous_errors=at24c256_diag.errors;
    CHECK(AT24C256_BeginWrite(0,source,1)); Step();
    CHECK(!AT24C256_Busy() && AT24C256_Result()==2 && at24c256_diag.errors==previous_errors+1 && recoveries==2);
    write_failure=0; read_failure=1;
    CHECK(!AT24C256_Read(0,readback,1) && !at24c256_diag.present);
    read_failure=0; CHECK(AT24C256_Read(0,readback,1) && at24c256_diag.present);
    now=0xFFFFFFFCU; busy_until=now;
    CHECK(AT24C256_BeginWrite(64,source,64)); Drain();
    CHECK(now<100 && AT24C256_Result()==1 && !memcmp(memory+64,source,64));
    previous_writes=writes; Step(); CHECK(writes==previous_writes && !AT24C256_Result());
    printf("PASS %u EEPROM assertions: page boundaries, async ownership, timeout, retry, tick wrap\n",checks);
    return 0;
}
