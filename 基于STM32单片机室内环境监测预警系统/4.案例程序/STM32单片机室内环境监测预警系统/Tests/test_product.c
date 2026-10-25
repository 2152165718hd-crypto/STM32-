#include "App/app_logic.h"
#include "Services/Storage/storage_service.h"
#include "Common/config_codec.h"
#include "Services/Cloud/cloud_codec.h"
#include "Common/text_format.h"
#include "BSP/aht30.h"
#include "BSP/bmp280.h"
#include "BSP/dc01.h"
#include "BSP/mq135.h"
#include "BSP/at24c256.h"
#include "Common/config_model.h"
#include "Common/date_time.h"
#include "Common/crc16.h"
#include "Services/Actuator/actuator_service.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(v) do { checks++; if(!(v)) { printf("FAIL line %d: %s\n",__LINE__,#v); exit(1); } } while(0)
static unsigned checks;
static uint8_t eeprom[32768],write_pending[128],busy,result,online=1,fail_write;
static uint16_t pending_address,pending_length;
static uint32_t tick;
AT24C256Diagnostics at24c256_diag;
void AT24C256_Init(void) { busy=0; result=0; at24c256_diag.present=online; }
void AT24C256_Process(uint32_t now) { (void)now; }
void Fan_Set(uint8_t on) { (void)on; }
void Buzzer_Set(uint8_t on) { (void)on; }
void Led_Set(uint8_t mask) { (void)mask; }
uint8_t AT24C256_Read(uint16_t a,uint8_t *d,uint16_t n) { if(!online || busy || (uint32_t)a+n>32768) return 0; memcpy(d,eeprom+a,n); return 1; }
uint8_t AT24C256_BeginWrite(uint16_t a,const uint8_t *d,uint16_t n)
{ if(!online || busy || !n || n>128 || (uint32_t)a+n>32768) return 0; memcpy(write_pending,d,n); pending_address=a; pending_length=n; busy=1; result=0; return 1; }
uint8_t AT24C256_Busy(void) { return busy; }
uint8_t AT24C256_Result(void) { uint8_t r=result; result=0; return r; }
static void Step(void)
{
    if(busy) {
        if(fail_write) { memcpy(eeprom+pending_address,write_pending,pending_length/2); result=2; fail_write=0; }
        else { memcpy(eeprom+pending_address,write_pending,pending_length); result=1; }
        busy=0;
    }
    Storage_Process(tick++);
}
static void Drain(unsigned n) { while(n--) Step(); }
static void Boot(AppConfig *c) { AT24C256_Init(); Storage_Init(c); Drain(1010); }
static SensorSnapshot Sample(void)
{ SensorSnapshot s={0}; s.value[0]=2500; s.value[1]=5000; s.value[2]=10; s.value[3]=100000; s.value[4]=1000; s.valid_mask=31; s.rtc_valid=1; s.utc_seconds=1791500000; return s; }
static void Logic(void)
{
    AppConfig c; AlarmState a={0}; SensorSnapshot s=Sample(); uint8_t i;
    Config_Default(&c); CHECK(Config_Validate(&c));
    c.limit[0].low=c.limit[0].high; CHECK(!Config_Validate(&c)); Config_Default(&c);
    c.sample_seconds=60; c.record_seconds=10; CHECK(!Config_Validate(&c)); Config_Default(&c);
    Alarm_Evaluate(&a,&s,&c); CHECK(!a.mask);
    for(i=0;i<SENSOR_COUNT;i++) {
        memset(&a,0,sizeof(a)); s=Sample(); s.value[i]=c.limit[i].low-1;
        Alarm_Evaluate(&a,&s,&c); CHECK(a.mask==(1U<<i) && a.level[i]==1 && a.notify);
        a.notify=0; Alarm_Mute(&a,1); Alarm_Evaluate(&a,&s,&c); CHECK(a.muted && !a.notify);
        s.value[i]=c.limit[i].low-App_SeverityDelta[i]; Alarm_Evaluate(&a,&s,&c); CHECK(a.level[i]==2 && !a.muted && a.notify);
        s.valid_mask=0; Alarm_Evaluate(&a,&s,&c); CHECK(a.mask==(1U<<i));
        s.valid_mask=31; s.value[i]=c.limit[i].low+App_Hysteresis[i];
        Alarm_Evaluate(&a,&s,&c); Alarm_Evaluate(&a,&s,&c); CHECK(a.mask==(1U<<i));
        Alarm_Evaluate(&a,&s,&c); CHECK(!a.mask && !a.muted && a.event==3);
        s=Sample(); s.value[i]=c.limit[i].high+1; memset(&a,0,sizeof(a)); Alarm_Evaluate(&a,&s,&c);
        CHECK(a.high_mask==(1U<<i) && a.level[i]==1);
    }
    memset(&a,0,sizeof(a)); s=Sample(); s.value[2]=76; Alarm_Evaluate(&a,&s,&c); CHECK(a.fan_forced);
    Alarm_Mute(&a,1); a.notify=0; s.value[4]=6001; Alarm_Evaluate(&a,&s,&c); CHECK(!a.muted && a.notify && a.mask==20);
    s.value[2]=70; Alarm_Evaluate(&a,&s,&c); Alarm_Evaluate(&a,&s,&c); s.value[2]=74; Alarm_Evaluate(&a,&s,&c);
    CHECK(a.recovery[2]==0 && a.fan_forced);
    s.value[2]=70; Alarm_Evaluate(&a,&s,&c); Alarm_Evaluate(&a,&s,&c); Alarm_Evaluate(&a,&s,&c); CHECK(a.mask==16 && a.fan_forced);
    s.value[4]=5500; Alarm_Evaluate(&a,&s,&c); Alarm_Evaluate(&a,&s,&c); Alarm_Evaluate(&a,&s,&c); CHECK(!a.fan_forced);
    c.limit[0].low=2499; c.limit[0].high=2501; s=Sample(); s.value[0]=2498; Alarm_Evaluate(&a,&s,&c);
    s.value[0]=2500; Alarm_Evaluate(&a,&s,&c); Alarm_Evaluate(&a,&s,&c); Alarm_Evaluate(&a,&s,&c); CHECK(!a.mask);
}
static void SensorsAndTime(void)
{
    BmpCalibration b={27504,36477,26435,-1000,-10685,3024,2855,140,-7,15500,-14600,6000};
    int32_t t,p,h,g; uint16_t pm,mv;
    uint8_t dc[4]={0xA5,1,0x2C,0x52}; uint8_t f[7]={0x18,0x80,0,6,0,0,0};
    uint8_t crc=0xFF,i,j;
    DateTime date={2026,10,9,9,59,19,0},copy;
    CHECK(Bmp_Compensate(&b,519888,415148,&t,&p)); CHECK(t==2508 && p==100653);
    b.p1=0; CHECK(!Bmp_Compensate(&b,519888,415148,&t,&p));
    CHECK(Dc_Decode(dc,&pm) && pm==172); dc[3]^=1; CHECK(!Dc_Decode(dc,&pm));
    for(i=0;i<6;i++) { crc^=f[i]; for(j=0;j<8;j++) crc=(uint8_t)((crc&0x80)?(crc<<1)^0x31:crc<<1); } f[6]=crc;
    CHECK(Aht_Decode(f,&t,&h) && t==2500 && h==5000); f[2]^=1; CHECK(!Aht_Decode(f,&t,&h));
    Gas_Convert(3723,&mv,&g); CHECK(mv==4500 && g==10000); Gas_Convert(0,&mv,&g); CHECK(!mv && !g);
    CHECK(Date_ToUtc(&date)==1791511159UL); Date_FromUtc(Date_ToUtc(&date),&copy);
    CHECK(copy.year==2026 && copy.month==10 && copy.day==9 && copy.hour==9 && copy.weekday==5);
    date.year=2000; date.month=2; date.day=29; CHECK(Date_Valid(&date));
    date.year=2001; CHECK(!Date_Valid(&date)); date.year=2100; CHECK(!Date_Valid(&date));
    for(i=0;i<100;i++) { date.year=(uint16_t)(2000+i); date.day=1; date.month=1; Date_FromUtc(Date_ToUtc(&date),&copy); CHECK(copy.year==date.year && copy.day==1); }
}
static void Persistence(void)
{
    AppConfig c,read; AlarmState alarm={0}; SensorSnapshot s=Sample();
    uint8_t pristine[32768]; unsigned cut,i;
    memset(eeprom,0xFF,sizeof(eeprom)); Boot(&c); CHECK(Storage_Status()->ready && !Storage_Status()->config_pending);
    memcpy(pristine,eeprom,sizeof(eeprom));
    /* A power loss at each transaction stage must yield either whole config. */
    for(cut=0;cut<7;cut++) {
        memcpy(eeprom,pristine,sizeof(eeprom)); Boot(&c); c.sample_seconds=3;
        CHECK(Storage_RequestConfig(&c)); Drain(cut); busy=0; result=0; Boot(&read);
        CHECK(read.sample_seconds==2 || read.sample_seconds==3); CHECK(Config_Validate(&read));
    }
    memcpy(eeprom,pristine,sizeof(eeprom)); Boot(&c);
    for(i=0;i<1000;i++) { s.utc_seconds=1791500000+i; Storage_Append(&s,&alarm,0,0); Drain(10); }
    CHECK(Storage_Status()->count==992 && Storage_Status()->history_sequence==1000);
    CHECK(Storage_Status()->first_utc==1791500008 && Storage_Status()->last_utc==1791500999);
    CHECK(Storage_RequestHistory(991)); Drain(1000); CHECK(Storage_CurrentHistory() && Storage_CurrentHistory()->sequence==9);
    Boot(&read); CHECK(Storage_Status()->count==992 && Storage_Status()->history_sequence==1000);
    s.utc_seconds++; Storage_Append(&s,&alarm,1,0); Step(); Step(); fail_write=1; Step(); Drain(6100);
    CHECK(Storage_Status()->ready && Storage_Status()->count==991 && Storage_Status()->dropped==1);
    /* Epoch switch is durable only after a full config commit. */
    memcpy(pristine,eeprom,sizeof(eeprom));
    for(cut=0;cut<7;cut++) {
        memcpy(eeprom,pristine,sizeof(eeprom)); Boot(&c); CHECK(Storage_ClearHistory()); Drain(cut); busy=0; result=0; Boot(&read);
        CHECK(Storage_Status()->count==991 || Storage_Status()->count==0);
    }
    Boot(&c); if(Storage_Status()->count) { CHECK(Storage_ClearHistory()); Drain(10); }
    CHECK(!Storage_Status()->count); Storage_Append(&s,&alarm,0,0); Drain(10); CHECK(Storage_Status()->count==1);
    Boot(&read); CHECK(Storage_Status()->count==1);
    /* A corrupt newest config must fall back to the other valid copy. */
    c=read; c.record_seconds=120; Storage_RequestConfig(&c); Drain(10);
    eeprom[Storage_Status()->config_sequence%2?7:135]^=0x40; Boot(&read); CHECK(Config_Validate(&read));
    online=0; Boot(&read); CHECK(!Storage_Status()->ready && !Storage_Status()->online); online=1; Drain(6100); CHECK(Storage_Status()->ready);
}
static void CloudCodec(void)
{
    AppConfig base,out,before; AlarmState a={0}; SensorSnapshot s=Sample();
    CloudValues v={992,1,0,15,0,1}; char text[512],filename[64]; uint8_t group,muted=0;
    const char *good="{\"temperature_low\":-10.25,\"temperature_high\":3.5e1,\"pressure_low\":900.01,\"fan_mode\":1,\"fan_manual_on\":true}";
    const char *bad[]={
        "{}","{\"temperature_low\":50}","{\"temperature_low\":-40.01}",
        "{\"temperature_high\":85.01}","{\"temperature_high\":35.001}","{\"temperature_high\":01}",
        "{\"temperature_high\":35.}","{\"temperature_high\":+35}","{\"temperature_high\":\"35\"}",
        "{\"temperature_high\":35,\"temperature_high\":36}","{\"unknown\":1}",
        "{\"temperature\":25}","{\"sample_seconds\":65538}","{\"display_mode\":256}",
        "{\"sample_seconds\":2.1}","{\"sample_seconds\":60,\"record_seconds\":10}",
        "{\"fan_manual_on\":1}","{\"fan_manual_on\":true}x","{\"fan_manual_on\":tru}",
        "{\"temperature_high\":35,}","{\"temperature_high\":35e999}","{\"temperature_high\":2147483648}",
        "{\"temperature_high\":35\u0000}","[\"temperature_high\",35]",
        "{\"temperature_high\":35\"sample_seconds\":2}","{\"temperature_high\":35e-2}",
    };
    unsigned i;
    Config_Default(&base); before=base;
    CHECK(Config_ParseParams(good,(uint16_t)strlen(good),&base,&out));
    CHECK(out.limit[0].low==-1025 && out.limit[0].high==3500 && out.limit[3].low==90001 && out.fan_on && out.fan_manual);
    for(i=0;i<sizeof(bad)/sizeof(bad[0]);i++) { out=before; CHECK(!Config_ParseParams(bad[i],(uint16_t)strlen(bad[i]),&base,&out)); CHECK(!memcmp(&out,&before,sizeof(out))); }
    CHECK(Config_ParseMute("{\"muted\":true}",14,&muted) && muted);
    CHECK(!Config_ParseMute("{\"muted\":true,\"x\":1}",20,&muted));
    CHECK(!Config_ParseMute("{\"muted\":1}",11,&muted));
    a.level[0]=1; a.level[1]=2; Actuator_Process(300,&base,&a); CHECK(!(Actuator_State()->leds&1)); Actuator_Process(100,&base,&a); CHECK(Actuator_State()->leds&1);
    for(group=0;group<5;group++) {
        FILE *f; uint16_t n=Cloud_BuildProperties(text,sizeof(text),"1234567890123",group,&s,&base,&a,&v);
        CHECK(n && n<sizeof(text) && strlen(text)==n);
        snprintf(filename,sizeof(filename),"Output/Tests/cloud-group-%u.json",group);
        f=fopen(filename,"wb"); CHECK(f!=0); fwrite(text,1,n,f); fclose(f);
    }
    CHECK(!Cloud_BuildProperties(text,32,"123",0,&s,&base,&a,&v));
    s.valid_mask=30; CHECK(Cloud_BuildProperties(text,sizeof(text),"1",0,&s,&base,&a,&v)); CHECK(!strstr(text,"\"temperature\""));
    s.rtc_valid=0; CHECK(Cloud_BuildProperties(text,sizeof(text),"1",0,&s,&base,&a,&v)); CHECK(!strstr(text,"\"time\""));
    s.valid_mask=0; CHECK(!Cloud_BuildProperties(text,sizeof(text),"1",0,&s,&base,&a,&v));
    CHECK(Text_Format(text,12,"%02u:%02u:%02u",1U,2U,3U)==8 && !strcmp(text,"01:02:03"));
}
int main(void) { Logic(); SensorsAndTime(); Persistence(); CloudCodec(); printf("PASS %u assertions: alarms, formulas, dates, persistence, cloud JSON codec\n",checks); return 0; }
