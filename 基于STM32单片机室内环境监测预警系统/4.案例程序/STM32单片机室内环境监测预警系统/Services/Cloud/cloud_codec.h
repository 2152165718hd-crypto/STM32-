#ifndef CLOUD_CODEC_H
#define CLOUD_CODEC_H
#include "Common/monitor_types.h"
typedef struct {
    uint16_t history_count;
    uint8_t fan,buzzer,leds,storage_fault,config_pending;
} CloudValues;
/* Five small property batches, all using actual model units. Returns 0 on overflow. */
uint16_t Cloud_BuildProperties(char *out,uint16_t capacity,const char *id,uint8_t group,
    const SensorSnapshot *sample,const AppConfig *config,const AlarmState *alarm,const CloudValues *values);
uint16_t Cloud_BuildAlarm(char *out,uint16_t capacity,const AlarmState *alarm,uint8_t faults,uint8_t time_valid);
#endif
