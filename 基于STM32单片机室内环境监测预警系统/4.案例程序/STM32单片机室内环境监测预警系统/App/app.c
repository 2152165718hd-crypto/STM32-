#include "App/app.h"
#include "App/app_logic.h"
#include "Common/config_model.h"
#include "Services/Sensor/sensor_service.h"
#include "Services/Time/time_service.h"
#include "Services/Storage/storage_service.h"
#include "Services/Actuator/actuator_service.h"
#include "Services/Cloud/cloud_service.h"
#include "BSP/fan.h"
#include "BSP/buzzer.h"
#include "BSP/led.h"
#include "BSP/oled.h"
#include "BSP/key.h"
#include "BSP/pcf8563.h"
#include "BSP/aht30.h"
#include "BSP/bmp280.h"
#include "BSP/dc01.h"
#include "BSP/mq135.h"
#include "BSP/at24c256.h"
#if APP_CLOUD_ENABLE
#include "BSP/esp_01s.h"
#endif
#include "stm32f1xx_hal.h"

static AppConfig config;
static AlarmState alarm;
static uint32_t revision,record_at;
static const CloudCommandHandlers cloud_handlers={App_CommitConfig,App_SetMute};
void App_Init(void)
{
    uint32_t now;
    Fan_Init(); Buzzer_Init(); Led_Init();
    OLED_Init(); Key_Init();
    now=HAL_GetTick();
    PCF8563_Init(); Time_Init(now);
    AHT30_Init(now); BMP280_Init(); DC01_Init(); MQ135_Init();
    Sensor_Init(now);
    AT24C256_Init(); Storage_Init(&config);
    Actuator_Init(); record_at=now;
#if APP_CLOUD_ENABLE
    (void)ESP_Init();
#endif
    Cloud_Init(&cloud_handlers);
}
const AppConfig *App_Config(void) { return &config; }
const SensorSnapshot *App_Sample(void) { return Sensor_Snapshot(); }
AlarmState *App_Alarm(void) { return &alarm; }
uint8_t App_Fan(void) { return Actuator_State()->fan; }
uint8_t App_Buzzer(void) { return Actuator_State()->buzzer; }
uint8_t App_Leds(void) { return Actuator_State()->leds; }
uint32_t App_Revision(void) { return revision; }
uint8_t App_CommitConfig(const AppConfig *candidate)
{
    if(!Config_Validate(candidate)) return 0;
    config=*candidate; revision++;
    (void)Storage_RequestConfig(candidate); return 1;
}
void App_SetMute(uint8_t muted) { Alarm_Mute(&alarm,muted); revision++; }
void App_StartLedTest(void) { if(!alarm.mask) Actuator_StartLedTest(HAL_GetTick()); }
void App_Process(uint32_t now)
{
    const SensorSnapshot *sample=Sensor_Snapshot();
    const StorageStatus *storage=Storage_Status();
    const ActuatorState *outputs=Actuator_State();
    CloudInputs inputs; uint8_t sampled;
    inputs.sample=sample; inputs.config=&config; inputs.alarm=&alarm; inputs.revision=revision;
    inputs.values.history_count=storage->count; inputs.values.storage_fault=(uint8_t)!storage->online;
    inputs.values.config_pending=storage->config_pending;
    inputs.values.fan=outputs->fan; inputs.values.buzzer=outputs->buzzer; inputs.values.leds=outputs->leds;
    Cloud_Process(now,&inputs);
    Time_Process(now); Sensor_Process(now,config.sample_seconds); sampled=Sensor_TakeSample();
    if(sampled) {
        Alarm_Evaluate(&alarm,sample,&config);
        if(alarm.changed) { revision++; Cloud_OnAlarm(&alarm,sample); }
    }
    Actuator_Process(now,&config,&alarm);
    if(sampled && alarm.changed) Storage_Append(sample,&alarm,outputs->fan,outputs->buzzer);
    if(now-record_at>=(uint32_t)config.record_seconds*1000U) {
        record_at=now; Storage_Append(sample,&alarm,outputs->fan,outputs->buzzer);
    }
    Storage_Process(now);
}
