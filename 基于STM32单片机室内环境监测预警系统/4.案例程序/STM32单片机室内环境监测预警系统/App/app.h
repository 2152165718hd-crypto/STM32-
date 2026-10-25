#ifndef APP_H
#define APP_H
#include "Common/monitor_types.h"
void App_Init(void);
void App_Process(uint32_t now);
const AppConfig *App_Config(void);
const SensorSnapshot *App_Sample(void);
AlarmState *App_Alarm(void);
uint8_t App_CommitConfig(const AppConfig *config);
void App_SetMute(uint8_t muted);
void App_StartLedTest(void);
uint8_t App_Fan(void);
uint8_t App_Buzzer(void);
uint8_t App_Leds(void);
uint32_t App_Revision(void);
#endif
