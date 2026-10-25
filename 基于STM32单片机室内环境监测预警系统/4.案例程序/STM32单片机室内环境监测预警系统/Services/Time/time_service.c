#include "Services/Time/time_service.h"
#include "BSP/pcf8563.h"
#include "Common/date_time.h"

static DateTime time_date;
static TimeStatus time_status;
static uint32_t last_read;
static void Refresh(void)
{
    time_status.valid=0; time_status.utc_seconds=0;
    if(PCF8563_Read(&time_date) && !pcf8563_diag.low_voltage && !pcf8563_diag.stopped && Date_Valid(&time_date)) {
        time_status.valid=1; time_status.utc_seconds=Date_ToUtc(&time_date);
    }
}
void Time_Init(uint32_t now) { Refresh(); last_read=now; }
void Time_Process(uint32_t now)
{
    if(now-last_read>=1000U) { last_read=now; Refresh(); }
}
const DateTime *Time_DateTime(void) { return &time_date; }
const TimeStatus *Time_Status(void) { return &time_status; }
void Time_Diagnostics(TimeDiagnostics *diagnostics)
{
    diagnostics->errors=pcf8563_diag.errors; diagnostics->present=pcf8563_diag.present;
    diagnostics->low_voltage=pcf8563_diag.low_voltage; diagnostics->stopped=pcf8563_diag.stopped;
}
uint8_t Time_SetTime(const DateTime *date)
{
    DateTime normalized; uint8_t ok;
    if(!Date_Valid(date)) return 0;
    Date_FromUtc(Date_ToUtc(date),&normalized);
    ok=PCF8563_Write(&normalized); Refresh();
    return (uint8_t)(ok && time_status.valid);
}
