#include "Services/Storage/storage_format.h"
#include "Common/config_model.h"
#include "Common/crc16.h"
#include <string.h>
static void Put16(uint8_t *p,uint16_t v) { p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8); }
static void Put32(uint8_t *p,uint32_t v) { Put16(p,(uint16_t)v); Put16(p+2,(uint16_t)(v>>16)); }
static uint16_t Get16(const uint8_t *p) { return (uint16_t)(p[0]|((uint16_t)p[1]<<8)); }
uint32_t Disk_Get32(const uint8_t *p) { return Get16(p)|((uint32_t)Get16(p+2)<<16); }
void Config_EncodeDisk(uint8_t *b,const AppConfig *c,uint32_t seq,uint32_t epoch)
{
    uint8_t i; memset(b,0,128); memcpy(b,"ENV2",4); Put16(b+4,2); Put16(b+6,128);
    Put32(b+8,seq); Put32(b+12,epoch);
    for(i=0;i<SENSOR_COUNT;i++) { Put32(b+16+i*8,(uint32_t)c->limit[i].low); Put32(b+20+i*8,(uint32_t)c->limit[i].high); }
    Put16(b+56,c->sample_seconds); Put16(b+58,c->record_seconds); Put16(b+60,c->report_seconds);
    b[62]=c->display_manual; b[63]=c->fan_manual; b[64]=c->fan_on; b[65]=c->buzzer_on;
    Put16(b+125,Crc16_Calculate(b,125)); b[127]=0xA5;
}
uint8_t Config_DecodeDisk(const uint8_t *b,AppConfig *c,uint32_t *seq,uint32_t *epoch)
{
    uint8_t i;
    if(b[127]!=0xA5 || memcmp(b,"ENV2",4) || Get16(b+4)!=2 || Get16(b+6)!=128 || Get16(b+125)!=Crc16_Calculate(b,125)) return 0;
    memset(c,0,sizeof(*c));
    for(i=0;i<SENSOR_COUNT;i++) { c->limit[i].low=(int32_t)Disk_Get32(b+16+i*8); c->limit[i].high=(int32_t)Disk_Get32(b+20+i*8); }
    c->sample_seconds=Get16(b+56); c->record_seconds=Get16(b+58); c->report_seconds=Get16(b+60);
    c->display_manual=b[62]; c->fan_manual=b[63]; c->fan_on=b[64]; c->buzzer_on=b[65];
    if(!Config_Validate(c)) return 0;
    *seq=Disk_Get32(b+8); *epoch=Disk_Get32(b+12); return 1;
}
void History_EncodeDisk(uint8_t *b,const HistoryRecord *r)
{
    memset(b,0,32); Put32(b,r->sequence); Put32(b+4,r->sample.utc_seconds);
    Put16(b+8,(uint16_t)r->sample.value[0]); Put16(b+10,(uint16_t)r->sample.value[1]);
    Put16(b+12,(uint16_t)r->sample.value[2]); Put16(b+14,(uint16_t)r->sample.value[4]); Put32(b+16,(uint32_t)r->sample.value[3]);
    b[20]=r->sample.valid_mask; b[21]=r->alarm_mask; b[22]=r->high_mask;
    b[23]=(uint8_t)((r->level&3)|(r->muted<<2)|(r->fan<<3)|(r->buzzer<<4)|(r->sample.rtc_valid<<5)|(r->forced<<6));
    Put32(b+24,r->epoch); b[30]=2; Put16(b+28,Crc16_Calculate(b,28)); b[31]=0xA5;
}
uint8_t History_DecodeDisk(const uint8_t *b,HistoryRecord *r)
{
    if(b[31]!=0xA5 || b[30]!=2 || Get16(b+28)!=Crc16_Calculate(b,28) || (b[20]&~SENSOR_ALL)) return 0;
    memset(r,0,sizeof(*r)); r->sequence=Disk_Get32(b); r->sample.utc_seconds=Disk_Get32(b+4);
    r->sample.value[0]=(int16_t)Get16(b+8); r->sample.value[1]=Get16(b+10);
    r->sample.value[2]=Get16(b+12); r->sample.value[4]=Get16(b+14); r->sample.value[3]=(int32_t)Disk_Get32(b+16);
    r->sample.valid_mask=b[20]; r->alarm_mask=b[21]; r->high_mask=b[22]; r->level=b[23]&3;
    r->muted=(b[23]>>2)&1; r->fan=(b[23]>>3)&1; r->buzzer=(b[23]>>4)&1; r->sample.rtc_valid=(b[23]>>5)&1; r->forced=(b[23]>>6)&1;
    r->epoch=Disk_Get32(b+24); return 1;
}
