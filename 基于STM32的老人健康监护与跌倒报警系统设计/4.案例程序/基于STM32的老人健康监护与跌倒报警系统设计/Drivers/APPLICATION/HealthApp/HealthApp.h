#ifndef __HEALTH_APP_H
#define __HEALTH_APP_H

#include <stdint.h>

typedef struct
{
    uint8_t heart_rate;
    uint8_t spo2;
    uint8_t finger_on;
    uint8_t spo2_valid;
    uint32_t step_count;
    uint8_t fall_alarm;
    uint8_t vital_alarm;
    uint8_t alarm_flags;
    uint32_t alarm_seq;
    uint32_t report_seq;
    uint8_t gps_valid;
    uint8_t wifi_ok;
    uint8_t mqtt_ok;
    uint8_t sensor_mpu;
    uint8_t sensor_max;
    char latitude[16];
    char longitude[16];
    char beijing_time[9];
    int32_t hr_max;
    int32_t spo2_min;
    uint8_t buzzer_en;
    uint8_t led_on;
} HealthSnapshot_t;

void HealthApp_Init(void);
void HealthApp_Process(void);
void HealthApp_ClearFallAlarm(void);
const HealthSnapshot_t *HealthApp_GetSnapshot(void);
int32_t *HealthApp_HrMaxPtr(void);
int32_t *HealthApp_Spo2MinPtr(void);
void HealthApp_OnLocalThreshold(int32_t value);
void HealthApp_ResetThreshold(void);
void HealthApp_BuzzerTest(void);
void HealthApp_BindCloud(void);

#endif
