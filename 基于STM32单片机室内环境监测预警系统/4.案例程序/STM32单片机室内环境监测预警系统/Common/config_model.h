#ifndef CONFIG_MODEL_H
#define CONFIG_MODEL_H
#include "Common/monitor_types.h"
extern const int32_t Config_Minimum[SENSOR_COUNT];
extern const int32_t Config_Maximum[SENSOR_COUNT];
void Config_Default(AppConfig *config);
uint8_t Config_Validate(const AppConfig *config);
#endif
