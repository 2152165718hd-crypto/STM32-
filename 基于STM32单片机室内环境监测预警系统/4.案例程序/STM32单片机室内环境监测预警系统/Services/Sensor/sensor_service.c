#include "Services/Sensor/sensor_service.h"
#include "Services/Time/time_service.h"
#include "BSP/aht30.h"
#include "BSP/bmp280.h"
#include "BSP/dc01.h"
#include "BSP/mq135.h"
#include <string.h>

static SensorSnapshot sensor_snapshot;
static uint32_t next_sample,sample_start;
static uint8_t sample_state,sample_ready;
void Sensor_Init(uint32_t now)
{
    memset(&sensor_snapshot,0,sizeof(sensor_snapshot)); sample_state=0; sample_ready=0;
    next_sample=now+550U;
}
void Sensor_Process(uint32_t now,uint16_t seconds)
{
    const DC01Reading *dc;
    const TimeStatus *time;
    uint8_t result; int32_t temperature,humidity,pressure; MQ135Reading gas;
    DC01_Process(now); dc=DC01_Value();
    sensor_snapshot.value[SENSOR_PARTICLE]=dc->particle;
    sensor_snapshot.updated_ms[SENSOR_PARTICLE]=dc->updated_ms;
    sensor_snapshot.valid_mask&=(uint8_t)~(1U<<SENSOR_PARTICLE);
    if(dc->valid) sensor_snapshot.valid_mask|=1U<<SENSOR_PARTICLE;
    time=Time_Status(); sensor_snapshot.rtc_valid=time->valid; sensor_snapshot.utc_seconds=time->utc_seconds;
    AHT30_Process(now);
    if(sample_state==0 && (int32_t)(now-next_sample)>=0) {
        sample_start=now; next_sample=now+(uint32_t)seconds*1000U; sample_state=1;
        AHT30_Start(); BMP280_Start(); MQ135_Start();
    } else if(sample_state==1 && now-sample_start>=90U) {
        sensor_snapshot.valid_mask&=1U<<SENSOR_PARTICLE;
        result=AHT30_Read(now,sample_start,&temperature,&humidity);
        if(result==2) return;
        if(result==1) {
            sensor_snapshot.value[SENSOR_TEMP]=temperature; sensor_snapshot.value[SENSOR_HUMIDITY]=humidity;
            sensor_snapshot.valid_mask|=3;
            sensor_snapshot.updated_ms[SENSOR_TEMP]=now; sensor_snapshot.updated_ms[SENSOR_HUMIDITY]=now;
        }
        if(BMP280_Read(&pressure)) {
            sensor_snapshot.value[SENSOR_PRESSURE]=pressure; sensor_snapshot.valid_mask|=1U<<SENSOR_PRESSURE;
            sensor_snapshot.updated_ms[SENSOR_PRESSURE]=now;
        }
        result=MQ135_Read(&gas);
        if(result) {
            sensor_snapshot.adc_raw=gas.adc_raw; sensor_snapshot.gas_ao_mv=gas.ao_mv; sensor_snapshot.value[SENSOR_GAS]=gas.index;
            if(result==1) sensor_snapshot.valid_mask|=1U<<SENSOR_GAS;
            sensor_snapshot.updated_ms[SENSOR_GAS]=now;
        }
        sensor_snapshot.sequence++; sample_ready=1; sample_state=0;
    }
}
uint8_t Sensor_TakeSample(void) { uint8_t ready=sample_ready; sample_ready=0; return ready; }
const SensorSnapshot *Sensor_Snapshot(void) { return &sensor_snapshot; }
void Sensor_Diagnostics(SensorDiagnostics *diagnostics)
{
    diagnostics->aht_errors=aht30_diag.errors; diagnostics->bmp_errors=bmp280_diag.errors;
    diagnostics->dc_frames=dc01_diag.frames; diagnostics->dc_errors=dc01_diag.errors; diagnostics->dc_overruns=dc01_diag.overruns;
    diagnostics->adc_errors=mq135_errors; diagnostics->bmp_address=bmp280_diag.address; diagnostics->aht_status=aht30_diag.status;
}
