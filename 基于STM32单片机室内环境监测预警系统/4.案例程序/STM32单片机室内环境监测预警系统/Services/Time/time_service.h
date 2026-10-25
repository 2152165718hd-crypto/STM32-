#ifndef TIME_SERVICE_H
#define TIME_SERVICE_H
#include "Common/monitor_types.h"
typedef struct { uint32_t utc_seconds; uint8_t valid; } TimeStatus;
typedef struct { uint32_t errors; uint8_t present,low_voltage,stopped; } TimeDiagnostics;
/* App initializes PCF8563 before this service reads the initial time. */
void Time_Init(uint32_t now);
void Time_Process(uint32_t now);
const DateTime *Time_DateTime(void);
const TimeStatus *Time_Status(void);
void Time_Diagnostics(TimeDiagnostics *diagnostics);
uint8_t Time_SetTime(const DateTime *date);
#endif
