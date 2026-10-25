#include "Services/Cloud/cloud_codec.h"
#include "Common/config_codec.h"
#include "Common/sensor_format.h"
#include "Common/text_format.h"
typedef struct { char *out; uint16_t size,pos; uint8_t count,failed; } Builder;
static const char *const sensors[5]={"temperature","humidity","particle","pressure","gas_index"};
static void Append(Builder *b,const char *fmt,...)
{
    uint16_t n; va_list args;
    if(b->failed) return;
    va_start(args,fmt); n=Text_VFormat(b->out+b->pos,(uint16_t)(b->size-b->pos),fmt,args); va_end(args);
    if(n>=b->size-b->pos) b->failed=1; else b->pos=(uint16_t)(b->pos+n);
}
static void Property(Builder *b,const char *key,const char *value,const SensorSnapshot *s)
{
    Append(b,"%s\"%s\":{\"value\":%s",b->count?",":"",key,value);
    if(s && s->rtc_valid) Append(b,",\"time\":%lu000",(unsigned long)s->utc_seconds);
    Append(b,"}"); b->count++;
}
static void Integer(Builder *b,const char *key,int32_t v)
{
    char n[12]; (void)Text_Format(n,sizeof(n),"%ld",(long)v); Property(b,key,n,0);
}
static void Boolean(Builder *b,const char *key,uint8_t v) { Property(b,key,v?"true":"false",0); }
uint16_t Cloud_BuildProperties(char *out,uint16_t capacity,const char *id,uint8_t group,
    const SensorSnapshot *s,const AppConfig *c,const AlarmState *a,const CloudValues *v)
{
    Builder b={out,capacity,0,0,0}; uint8_t i;
    if(!out || capacity<16 || !id || group>4) return 0;
    Append(&b,"{\"id\":\"%s\",\"version\":\"1.0\",\"params\":{",id);
    if(!group) {
        for(i=0;i<5;i++) if(s->valid_mask&(1U<<i)) {
            char number[20]; Sensor_FormatValue(number,sizeof(number),(SensorId)i,s->value[i]); Property(&b,sensors[i],number,s);
        }
    } else if(group==1) {
        Boolean(&b,"fan_state",v->fan); Boolean(&b,"buzzer_state",v->buzzer); Boolean(&b,"fan_forced",a->fan_forced);
        Boolean(&b,"muted",a->muted); Boolean(&b,"rtc_valid",s->rtc_valid); Boolean(&b,"storage_fault",v->storage_fault);
        Boolean(&b,"config_pending",v->config_pending); Integer(&b,"led_mask",v->leds);
        Integer(&b,"alarm_mask",a->mask); Integer(&b,"alarm_high_mask",a->high_mask); Integer(&b,"alarm_level",a->max_level);
        Integer(&b,"fault_mask",(uint8_t)(SENSOR_ALL^s->valid_mask)); Integer(&b,"history_count",v->history_count);
    } else {
        uint8_t first=group==2?0:(group==3?6:13),last=group==2?6:(group==3?13:17);
        for(i=first;i<last;i++) {
            int32_t value=Config_GetField(c,i);
            if(i<10) { char number[20]; Sensor_FormatValue(number,sizeof(number),(SensorId)(i/2),value); Property(&b,Config_FieldNames[i],number,0); }
            else if(i>=15) Boolean(&b,Config_FieldNames[i],(uint8_t)value);
            else Integer(&b,Config_FieldNames[i],value);
        }
    }
    Append(&b,"}}"); return b.failed || !b.count?0:b.pos;
}
uint16_t Cloud_BuildAlarm(char *out,uint16_t capacity,const AlarmState *a,uint8_t faults,uint8_t time_valid)
{
    uint16_t n=Text_Format(out,capacity,"{\"alarm_mask\":%u,\"high_mask\":%u,\"level\":%u,\"fault_mask\":%u,\"time_valid\":%s}",
        (unsigned)a->mask,(unsigned)a->high_mask,(unsigned)a->max_level,(unsigned)faults,time_valid?"true":"false");
    return n<capacity?n:0;
}
