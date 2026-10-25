#include "at24c256.h"
#include "soft_i2c.h"

static SoftI2C at24c256_i2c={AT24C256_I2C_PORT,AT24C256_I2C_SCL,AT24C256_I2C_SDA,0};
#include <string.h>

AT24C256Diagnostics at24c256_diag;
static uint8_t buffer[AT24C256_WRITE_SIZE],state,result;
static uint16_t address,length,offset;
static uint32_t deadline,poll_at;

void AT24C256_Init(void)
{
    AT24C256_GPIO_CLK_ENABLE(); SI_Init(&at24c256_i2c);
    state=0; result=0;
    at24c256_diag.present=SI_Probe(&at24c256_i2c,AT24C256_ADDRESS);
}
uint8_t AT24C256_Read(uint16_t start,uint8_t *data,uint16_t size)
{
    if(!size || !data || (uint32_t)start+size>AT24C256_CAPACITY || state) return 0;
    if(!SI_MemRead(&at24c256_i2c,AT24C256_ADDRESS,start,2,data,size)) {
        at24c256_diag.errors++; at24c256_diag.present=0; return 0;
    }
    at24c256_diag.present=1; return 1;
}
uint8_t AT24C256_BeginWrite(uint16_t start,const uint8_t *data,uint16_t size)
{
    if(state || !size || size>sizeof(buffer) || !data || (uint32_t)start+size>AT24C256_CAPACITY) return 0;
    memcpy(buffer,data,size); address=start; length=size; offset=0; result=0; state=1; return 1;
}
uint8_t AT24C256_Busy(void) { return (uint8_t)(state!=0); }
uint8_t AT24C256_Result(void) { uint8_t completed=result; result=0; return completed; }
void AT24C256_Process(uint32_t now)
{
    if(state==1) {
        uint16_t start=(uint16_t)(address+offset);
        uint16_t size=(uint16_t)(AT24C256_PAGE_SIZE-start%AT24C256_PAGE_SIZE);
        if(size>length-offset) size=(uint16_t)(length-offset);
        if(!SI_MemWrite(&at24c256_i2c,AT24C256_ADDRESS,start,2,buffer+offset,size)) goto error;
        offset=(uint16_t)(offset+size); state=2; deadline=now+20U; poll_at=now+1U;
    } else if(state==2 && (int32_t)(now-poll_at)>=0) {
        if(SI_Probe(&at24c256_i2c,AT24C256_ADDRESS)) {
            at24c256_diag.present=1;
            if(offset==length) { state=0; result=1; } else state=1;
        } else if((int32_t)(now-deadline)>=0) goto error;
        poll_at=now+1U;
    }
    return;
error:
    state=0; result=2; at24c256_diag.errors++; at24c256_diag.present=0;
    (void)SI_Recover(&at24c256_i2c);
}
