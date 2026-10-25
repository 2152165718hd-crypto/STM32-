#ifndef CLOUD_SERVICE_H
#define CLOUD_SERVICE_H
#include "Core/project_config.h"
#include "Services/Cloud/cloud_codec.h"
typedef struct {
    uint32_t sent,accepted,failed,dropped,reply_code;
    uint8_t configured,wifi_connected,mqtt_connected,state,error,credentials_ready;
    uint32_t esp_diagnostic;
} CloudStatus;
typedef struct {
    uint8_t (*commit_config)(const AppConfig *config);
    void (*set_mute)(uint8_t muted);
} CloudCommandHandlers;
typedef struct {
    const SensorSnapshot *sample;
    const AppConfig *config;
    const AlarmState *alarm;
    CloudValues values;
    uint32_t revision;
} CloudInputs;
/* Handlers must outlive the service. Inputs are borrowed only during Process. */
void Cloud_Init(const CloudCommandHandlers *handlers);
void Cloud_Process(uint32_t now,const CloudInputs *inputs);
void Cloud_OnAlarm(const AlarmState *alarm,const SensorSnapshot *sample);
const CloudStatus *Cloud_Status(void);
#endif
