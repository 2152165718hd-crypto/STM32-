#include "aht30.h"
#include "soft_i2c.h"

static SoftI2C aht30_i2c={AHT30_I2C_PORT,AHT30_I2C_SCL,AHT30_I2C_SDA,0};

AHT30Diagnostics aht30_diag;
static uint8_t init_step,init_address,init_regs[3];
static uint32_t deadline;

void AHT30_Init(uint32_t now)
{
    AHT30_GPIO_CLK_ENABLE(); SI_Init(&aht30_i2c);
    init_step=1; deadline=now+500U;
}
void AHT30_Process(uint32_t now)
{
    uint8_t f[3];
    if(!init_step || (int32_t)(now-deadline)<0) return;
    if(init_step==1) {
        if(!SI_Read(&aht30_i2c,AHT30_ADDRESS,&aht30_diag.status,1)) goto error;
        if((aht30_diag.status&0x18)==0x18) { init_step=0; return; }
        init_address=0x1B; init_step=2;
    }
    if(init_step==2) {
        f[0]=init_address; f[1]=0; f[2]=0;
        if(!SI_Write(&aht30_i2c,AHT30_ADDRESS,f,3)) goto error;
        deadline=now+5; init_step=3;
    } else if(init_step==3) {
        if(!SI_Read(&aht30_i2c,AHT30_ADDRESS,init_regs,3)) goto error;
        deadline=now+10; init_step=4;
    } else {
        f[0]=(uint8_t)(0xB0|init_address); f[1]=init_regs[1]; f[2]=init_regs[2];
        if(!SI_Write(&aht30_i2c,AHT30_ADDRESS,f,3)) goto error;
        if(init_address==0x1E) init_step=0;
        else { init_address=(uint8_t)(init_address==0x1B?0x1C:0x1E); init_step=2; }
        deadline=now+10;
    }
    return;
error: aht30_diag.errors++; init_step=0;
}
void AHT30_Start(void)
{
    static const uint8_t command[3]={0xAC,0x33,0};
    if(!init_step && !SI_Write(&aht30_i2c,AHT30_ADDRESS,command,3)) aht30_diag.errors++;
}
uint8_t AHT30_Read(uint32_t now,uint32_t started,int32_t *t,int32_t *h)
{
    uint8_t frame[7];
    if(!init_step && SI_Read(&aht30_i2c,AHT30_ADDRESS,frame,7)) {
        aht30_diag.status=frame[0];
        if((frame[0]&0x80) && now-started<250U) return 2;
        if(Aht_Decode(frame,t,h)) return 1;
        init_step=1; deadline=now+10;
    }
    aht30_diag.errors++; return 0;
}

/* Device decoding/compensation; see THIRD_PARTY.md for sources. */
uint8_t Aht_Decode(const uint8_t f[7],int32_t *t,int32_t *h)
{
    uint8_t crc=0xFF,i,j; uint32_t raw;
    if((f[0]&0x98)!=0x18) return 0;
    for(i=0;i<6;i++) { crc^=f[i]; for(j=0;j<8;j++) crc=(uint8_t)((crc&0x80)?(crc<<1)^0x31:crc<<1); }
    if(crc!=f[6]) return 0;
    raw=((uint32_t)f[1]<<12)|((uint32_t)f[2]<<4)|(f[3]>>4);
    *h=(int32_t)(((uint64_t)raw*10000+524288)/1048576);
    raw=((uint32_t)(f[3]&15)<<16)|((uint32_t)f[4]<<8)|f[5];
    *t=(int32_t)(((uint64_t)raw*20000+524288)/1048576)-5000;
    return (uint8_t)(*t>=-4000 && *t<=8500 && *h<=10000);
}
