#ifndef STORAGE_FORMAT_H
#define STORAGE_FORMAT_H
#include "Common/monitor_types.h"
#define STORAGE_CAPACITY 992U
#define STORAGE_RECORD_SIZE 32U
#define STORAGE_HISTORY_BASE 1024U
#define STORAGE_CONFIG_SIZE 128U
typedef struct {
    uint32_t sequence,epoch;
    SensorSnapshot sample;
    uint8_t alarm_mask,high_mask,level,muted,fan,buzzer,forced;
} HistoryRecord;
void Config_EncodeDisk(uint8_t bytes[128],const AppConfig *config,uint32_t sequence,uint32_t epoch);
uint8_t Config_DecodeDisk(const uint8_t bytes[128],AppConfig *config,uint32_t *sequence,uint32_t *epoch);
void History_EncodeDisk(uint8_t bytes[32],const HistoryRecord *record);
uint8_t History_DecodeDisk(const uint8_t bytes[32],HistoryRecord *record);
uint32_t Disk_Get32(const uint8_t *p);
#endif
