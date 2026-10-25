#ifndef DATE_TIME_H
#define DATE_TIME_H
#include "Common/monitor_types.h"
uint8_t Date_Valid(const DateTime *date);
uint8_t Date_DaysInMonth(uint16_t year,uint8_t month);
uint32_t Date_ToUtc(const DateTime *date);
void Date_FromUtc(uint32_t utc,DateTime *date);
#endif
