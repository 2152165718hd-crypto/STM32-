#ifndef SENSOR_SERVICE_H
#define SENSOR_SERVICE_H
#include "Common/monitor_types.h"
typedef struct {
    uint32_t aht_errors,bmp_errors,dc_frames,dc_errors,dc_overruns,adc_errors;
    uint8_t bmp_address,aht_status;
} SensorDiagnostics;
/* App initializes the sensor drivers before resetting this service. */
void Sensor_Init(uint32_t now);
void Sensor_Process(uint32_t now,uint16_t sample_seconds);
uint8_t Sensor_TakeSample(void);
const SensorSnapshot *Sensor_Snapshot(void);
/* Collect diagnostics on demand; counters remain owned by each driver. */
void Sensor_Diagnostics(SensorDiagnostics *diagnostics);
#endif
