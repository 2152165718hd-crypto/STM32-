#include "Services/Sensor/sensor_service.h"
#include "Services/Time/time_service.h"
#include "Services/Actuator/actuator_service.h"
#include "Common/config_model.h"
#include "Common/date_time.h"
#include "BSP/aht30.h"
#include "BSP/bmp280.h"
#include "BSP/dc01.h"
#include "BSP/mq135.h"
#include "BSP/pcf8563.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { checks++; if(!(x)) { printf("FAIL services %d: %s\n",__LINE__,#x); exit(1); } } while(0)

static unsigned checks;
AHT30Diagnostics aht30_diag;
BMP280Diagnostics bmp280_diag;
volatile DC01Diagnostics dc01_diag;
uint32_t mq135_errors;
PCF8563Diagnostics pcf8563_diag;
static DC01Reading dc;
static DateTime rtc={2026,10,9,12,0,0,5};
static uint8_t rtc_ok=1,rtc_write_ok=1,aht_busy,bmp_ok=1,gas_result=1;
static uint32_t triggers,rtc_writes;
static uint8_t fan_output,buzzer_output,led_output;
void AHT30_Init(uint32_t now) { (void)now; }
void AHT30_Process(uint32_t now) { (void)now; }
void AHT30_Start(void) { triggers++; }
uint8_t AHT30_Read(uint32_t now,uint32_t started,int32_t *t,int32_t *h)
{
    if(aht_busy) {
        if(now-started<250U) return 2;
        aht30_diag.errors++; return 0;
    }
    *t=2550; *h=5010; return 1;
}
void BMP280_Init(void) {}
void BMP280_Start(void) {}
uint8_t BMP280_Read(int32_t *pressure)
{ if(!bmp_ok) { bmp280_diag.errors++; return 0; } *pressure=101325; return 1; }
void DC01_Init(void) {}
void DC01_Process(uint32_t now) { if(now-dc.updated_ms>5000U) dc.valid=0; }
const DC01Reading *DC01_Value(void) { return &dc; }
void MQ135_Init(void) {}
void MQ135_Start(void) {}
uint8_t MQ135_Read(MQ135Reading *reading)
{
    reading->index=6000; reading->adc_raw=2234; reading->ao_mv=gas_result==2?4600:2700;
    if(gas_result!=1) mq135_errors++;
    return gas_result;
}
void PCF8563_Init(void) {}
uint8_t PCF8563_Read(DateTime *date)
{
    if(!rtc_ok) { pcf8563_diag.errors++; pcf8563_diag.present=0; return 0; }
    pcf8563_diag.present=1; *date=rtc; return 1;
}
uint8_t PCF8563_Write(const DateTime *date)
{ rtc_writes++; if(rtc_write_ok) rtc=*date; return rtc_write_ok; }
void Fan_Set(uint8_t on) { fan_output=on; }
void Buzzer_Set(uint8_t on) { buzzer_output=on; }
void Led_Set(uint8_t mask) { led_output=mask; }

static void TimeCases(void)
{
    DateTime date; TimeDiagnostics diagnostics; uint32_t utc=Date_ToUtc(&rtc);
    Time_Init(0); CHECK(Time_Status()->valid && Time_Status()->utc_seconds==utc);
    rtc.second++; Time_Process(999); CHECK(Time_Status()->utc_seconds==utc);
    Time_Process(1000); CHECK(Time_Status()->utc_seconds==utc+1);
    pcf8563_diag.low_voltage=1; Time_Process(2000);
    CHECK(!Time_Status()->valid && !Time_Status()->utc_seconds);
    pcf8563_diag.low_voltage=0; pcf8563_diag.stopped=1; Time_Process(3000); CHECK(!Time_Status()->valid);
    pcf8563_diag.stopped=0; rtc.month=13; Time_Process(4000); CHECK(!Time_Status()->valid);
    rtc.month=10; rtc_ok=0; Time_Process(5000); Time_Diagnostics(&diagnostics);
    CHECK(!Time_Status()->valid && !diagnostics.present && diagnostics.errors==1);
    rtc_ok=1; date=rtc; date.day=10; date.weekday=0;
    CHECK(Time_SetTime(&date) && rtc.weekday==6 && Time_DateTime()->day==10);
    date.month=13; CHECK(!Time_SetTime(&date) && rtc_writes==1);
    date.month=10; rtc_write_ok=0; CHECK(!Time_SetTime(&date)); rtc_write_ok=1;
}
static void SensorCases(void)
{
    const SensorSnapshot *sample; SensorDiagnostics diagnostics;
    Time_Init(0); dc.particle=23; dc.valid=1; dc.updated_ms=1; Sensor_Init(0);
    Sensor_Process(549,2); CHECK(triggers==0 && !Sensor_TakeSample());
    Sensor_Process(550,2); CHECK(triggers==1 && !Sensor_TakeSample());
    Sensor_Process(639,2); CHECK(!Sensor_TakeSample());
    Sensor_Process(640,2); sample=Sensor_Snapshot();
    CHECK(Sensor_TakeSample()==1 && Sensor_TakeSample()==0);
    CHECK(sample->sequence==1 && sample->valid_mask==31 && sample->rtc_valid);
    CHECK(sample->value[0]==2550 && sample->value[1]==5010 && sample->value[2]==23 && sample->value[3]==101325);
    CHECK(sample->adc_raw==2234 && sample->gas_ao_mv==2700 && sample->value[4]==6000);
    CHECK(sample->updated_ms[0]==640 && sample->updated_ms[2]==1);
    aht_busy=1; bmp_ok=0; gas_result=2;
    Sensor_Process(2550,2); Sensor_Process(2640,2);
    CHECK(sample->sequence==1 && !Sensor_TakeSample());
    Sensor_Process(2800,2);
    CHECK(sample->sequence==2 && Sensor_TakeSample() && sample->valid_mask==4);
    CHECK(sample->gas_ao_mv==4600 && sample->updated_ms[4]==2800);
    aht_busy=0; bmp_ok=1; gas_result=1;
    Sensor_Process(4550,2); Sensor_Process(4640,2);
    CHECK(sample->sequence==3 && Sensor_TakeSample() && sample->valid_mask==31);
    Sensor_Process(5002,2);
    CHECK(!(sample->valid_mask&4) && !Sensor_TakeSample() && sample->sequence==3);
    pcf8563_diag.low_voltage=1; Time_Process(6000); Sensor_Process(6000,2);
    CHECK(!sample->rtc_valid && !sample->utc_seconds);
    Sensor_Diagnostics(&diagnostics);
    CHECK(diagnostics.aht_errors==1 && diagnostics.bmp_errors==1 && diagnostics.adc_errors==1);
}
static void Apply(uint32_t now,const AppConfig *config,const AlarmState *alarm)
{
    const ActuatorState *state;
    Actuator_Process(now,config,alarm); state=Actuator_State();
    CHECK(state->fan==fan_output && state->buzzer==buzzer_output && state->leds==led_output);
}
static void ActuatorCases(void)
{
    AppConfig config; AlarmState alarm={0};
    Config_Default(&config); Actuator_Init(); Apply(0,&config,&alarm);
    CHECK(!fan_output && !buzzer_output && !led_output);
    config.fan_manual=1; config.fan_on=1; config.buzzer_on=1; Apply(300,&config,&alarm);
    CHECK(fan_output && buzzer_output);
    config.fan_on=0; alarm.mask=4; alarm.high_mask=4; alarm.fan_forced=1;
    alarm.max_level=1; alarm.level[2]=1; Apply(0,&config,&alarm);
    CHECK(fan_output && buzzer_output && led_output==2);
    Apply(250,&config,&alarm); CHECK(!buzzer_output && fan_output && led_output==2);
    Apply(2000,&config,&alarm); CHECK(buzzer_output);
    alarm.muted=1; Apply(2000,&config,&alarm); CHECK(!buzzer_output && fan_output && led_output==2);
    alarm.muted=0; alarm.max_level=2; alarm.level[2]=2; Apply(100,&config,&alarm);
    CHECK(buzzer_output && led_output==2);
    Apply(300,&config,&alarm); CHECK(!buzzer_output && !led_output);
    Apply(400,&config,&alarm); CHECK(buzzer_output);
    memset(&alarm,0,sizeof(alarm)); Config_Default(&config);
    Actuator_StartLedTest(10000);
    Apply(10000,&config,&alarm); CHECK(led_output==1);
    Apply(10250,&config,&alarm); CHECK(led_output==2);
    Apply(10500,&config,&alarm); CHECK(led_output==4);
    Apply(10750,&config,&alarm); CHECK(led_output==8);
    Apply(11000,&config,&alarm); CHECK(!led_output);
    Actuator_StartLedTest(12000); alarm.mask=4; alarm.level[2]=1; alarm.max_level=1;
    Apply(12300,&config,&alarm); CHECK(led_output==2);
    memset(&alarm,0,sizeof(alarm)); Apply(12500,&config,&alarm); CHECK(!led_output);
    Actuator_StartLedTest(0xFFFFFF00U); Apply(1,&config,&alarm); CHECK(led_output==2);
    Apply(744,&config,&alarm); CHECK(!led_output);
}
int main(void)
{
    TimeCases(); SensorCases(); ActuatorCases();
    printf("PASS %u service assertions: sampling, validity, RTC, actuator priority, mute, LED timing\n",checks);
    return 0;
}
