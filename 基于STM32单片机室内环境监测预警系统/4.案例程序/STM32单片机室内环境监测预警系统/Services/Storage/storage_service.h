#ifndef STORAGE_SERVICE_H
#define STORAGE_SERVICE_H
#include "Services/Storage/storage_format.h"
typedef struct {
    uint16_t count;
    uint8_t ready,online,config_pending,clearing,history_ready;
    uint32_t errors,dropped,first_utc,last_utc,config_sequence,history_sequence;
} StorageStatus;
typedef struct { uint32_t errors; uint8_t present; } StorageDiagnostics;
void Storage_Diagnostics(StorageDiagnostics *diagnostics);
/* App initializes AT24C256 before this service loads persistent configuration. */
void Storage_Init(AppConfig *config);
void Storage_Process(uint32_t now);
uint8_t Storage_RequestConfig(const AppConfig *config);
uint8_t Storage_ClearHistory(void);
void Storage_Append(const SensorSnapshot *sample,const AlarmState *alarm,uint8_t fan,uint8_t buzzer);
uint8_t Storage_RequestHistory(uint16_t offset_from_newest);
const HistoryRecord *Storage_CurrentHistory(void);
const StorageStatus *Storage_Status(void);
#endif
