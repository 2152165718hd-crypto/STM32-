#ifndef APP_LOGIC_H
#define APP_LOGIC_H
#include "Common/monitor_types.h"
extern const int32_t App_Hysteresis[SENSOR_COUNT];
extern const int32_t App_SeverityDelta[SENSOR_COUNT];
void Alarm_Evaluate(AlarmState *alarm,const SensorSnapshot *sample,const AppConfig *config);
void Alarm_Mute(AlarmState *alarm,uint8_t muted);
#endif
