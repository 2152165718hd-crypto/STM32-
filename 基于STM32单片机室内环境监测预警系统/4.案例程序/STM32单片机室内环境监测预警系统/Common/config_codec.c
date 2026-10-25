#include "Common/config_codec.h"
#include "Common/config_model.h"
#include <string.h>

const char *const Config_FieldNames[CONFIG_FIELD_COUNT]={
    "temperature_low","temperature_high","humidity_low","humidity_high",
    "particle_low","particle_high","pressure_low","pressure_high",
    "gas_index_low","gas_index_high","sample_seconds","record_seconds","report_seconds",
    "display_mode","fan_mode","fan_manual_on","buzzer_manual_on"
};
int32_t Config_GetField(const AppConfig *c,uint8_t f)
{
    if(f<10) return f&1?c->limit[f/2].high:c->limit[f/2].low;
    switch(f) { case 10:return c->sample_seconds; case 11:return c->record_seconds; case 12:return c->report_seconds;
    case 13:return c->display_manual; case 14:return c->fan_manual; case 15:return c->fan_on; default:return c->buzzer_on; }
}
void Config_SetField(AppConfig *c,uint8_t f,int32_t v)
{
    if(f<10) { if(f&1) c->limit[f/2].high=v; else c->limit[f/2].low=v; return; }
    switch(f) { case 10:c->sample_seconds=(uint16_t)v; break; case 11:c->record_seconds=(uint16_t)v; break;
    case 12:c->report_seconds=(uint16_t)v; break; case 13:c->display_manual=(uint8_t)v; break;
    case 14:c->fan_manual=(uint8_t)v; break; case 15:c->fan_on=(uint8_t)v; break; default:c->buzzer_on=(uint8_t)v; break; }
}
typedef struct { const char *pos,*end; } Reader;
static void Space(Reader *r) { while(r->pos<r->end && (*r->pos==' ' || *r->pos=='\t' || *r->pos=='\r' || *r->pos=='\n')) r->pos++; }
static uint8_t Eat(Reader *r,char c) { Space(r); if(r->pos==r->end || *r->pos!=c) return 0; r->pos++; return 1; }
static uint8_t Name(Reader *r,const char **name,uint16_t *n)
{
    const char *start;
    if(!Eat(r,'"')) return 0;
    start=r->pos;
    while(r->pos<r->end && *r->pos!='"') {
        char c=*r->pos++;
        if(!((c>='a' && c<='z') || (c>='0' && c<='9') || c=='_') || r->pos-start>32) return 0;
    }
    *name=start; *n=(uint16_t)(r->pos-start);
    return (uint8_t)(*n && Eat(r,'"') && Eat(r,':'));
}
static uint8_t Bool(Reader *r,uint8_t *v)
{
    Space(r);
    if(r->end-r->pos>=4 && !memcmp(r->pos,"true",4)) { *v=1; r->pos+=4; return 1; }
    if(r->end-r->pos>=5 && !memcmp(r->pos,"false",5)) { *v=0; r->pos+=5; return 1; }
    return 0;
}
/* Decimal/scientific JSON numbers converted exactly to fixed point, without float. */
static uint8_t Number(Reader *r,uint8_t decimals,int32_t *value)
{
    uint32_t n=0; uint8_t negative=0,digits=0,fraction=0,exp_negative=0,exp_digits=0;
    int16_t exponent=0,shift; const char *start;
    Space(r);
    if(r->pos<r->end && *r->pos=='-') { negative=1; r->pos++; }
    start=r->pos;
    while(r->pos<r->end && *r->pos>='0' && *r->pos<='9') {
        if(n>214748364U || (n==214748364U && *r->pos>'7')) return 0;
        n=n*10U+(uint32_t)(*r->pos++-'0'); digits++;
    }
    if(!digits || (digits>1 && *start=='0')) return 0;
    if(r->pos<r->end && *r->pos=='.') {
        r->pos++;
        while(r->pos<r->end && *r->pos>='0' && *r->pos<='9') {
            if(++fraction>9 || n>214748364U || (n==214748364U && *r->pos>'7')) return 0;
            n=n*10U+(uint32_t)(*r->pos++-'0');
        }
        if(!fraction) return 0;
    }
    if(r->pos<r->end && (*r->pos=='e' || *r->pos=='E')) {
        r->pos++;
        if(r->pos<r->end && (*r->pos=='-' || *r->pos=='+')) exp_negative=(uint8_t)(*r->pos++=='-');
        while(r->pos<r->end && *r->pos>='0' && *r->pos<='9') {
            if(++exp_digits>2) return 0;
            exponent=(int16_t)(exponent*10+*r->pos++-'0');
        }
        if(!exp_digits || exponent>9) return 0;
    }
    if(exp_negative) exponent=(int16_t)-exponent;
    shift=(int16_t)(decimals+exponent-fraction);
    while(shift>0) { if(n>214748364U) return 0; n*=10U; shift--; }
    while(shift<0) { if(n%10U) return 0; n/=10U; shift++; }
    *value=negative?-(int32_t)n:(int32_t)n; return 1;
}
uint8_t Config_ParseParams(const char *json,uint16_t length,const AppConfig *base,AppConfig *output)
{
    Reader r; AppConfig draft; uint32_t seen=0;
    if(!json || !base || !output || !length || length>480) return 0;
    r.pos=json; r.end=json+length; draft=*base;
    if(!Eat(&r,'{')) return 0;
    while(r.pos<r.end) {
        const char *name; uint16_t n; uint8_t f,b; int32_t value;
        if(!Name(&r,&name,&n)) return 0;
        for(f=0;f<CONFIG_FIELD_COUNT;f++) if(strlen(Config_FieldNames[f])==n && !memcmp(name,Config_FieldNames[f],n)) break;
        if(f==CONFIG_FIELD_COUNT || (seen&(1UL<<f))) return 0;
        if(f>=15) { if(!Bool(&r,&b)) return 0; value=b; }
        else if(!Number(&r,(uint8_t)(f<10 && f/2!=SENSOR_PARTICLE?2:0),&value)) return 0;
        /* Check before narrowing to uint16/uint8, preventing wraparound acceptance. */
        if(f>=10 && (value<0 || value>(f<13?3600:1))) return 0;
        Config_SetField(&draft,f,value); seen|=1UL<<f;
        Space(&r);
        if(r.pos<r.end && *r.pos==',') { r.pos++; continue; }
        break;
    }
    if(!seen || !Eat(&r,'}')) return 0;
    Space(&r);
    if(r.pos!=r.end || !Config_Validate(&draft)) return 0;
    *output=draft; return 1;
}
uint8_t Config_ParseMute(const char *json,uint16_t length,uint8_t *muted)
{
    Reader r; const char *name; uint16_t n; uint8_t value;
    if(!json || !muted || !length || length>64) return 0;
    r.pos=json; r.end=json+length;
    if(!Eat(&r,'{') || !Name(&r,&name,&n) || n!=5 || memcmp(name,"muted",5) ||
       !Bool(&r,&value) || !Eat(&r,'}')) return 0;
    Space(&r); if(r.pos!=r.end) return 0;
    *muted=value; return 1;
}
