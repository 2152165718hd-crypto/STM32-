#ifndef ACTUATOR_SERVICE_H
#define ACTUATOR_SERVICE_H
#include "Common/monitor_types.h"
typedef struct { uint8_t fan,buzzer,leds; } ActuatorState;
void Actuator_Init(void);
void Actuator_Process(uint32_t now,const AppConfig *config,const AlarmState *alarm);
void Actuator_StartLedTest(uint32_t now);
const ActuatorState *Actuator_State(void);
#endif
