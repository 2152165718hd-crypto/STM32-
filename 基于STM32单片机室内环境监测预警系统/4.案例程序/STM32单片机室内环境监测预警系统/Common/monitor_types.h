#ifndef MONITOR_TYPES_H
#define MONITOR_TYPES_H
#include <stdint.h>

typedef enum { SENSOR_TEMP, SENSOR_HUMIDITY, SENSOR_PARTICLE, SENSOR_PRESSURE,
               SENSOR_GAS, SENSOR_COUNT } SensorId;
#define SENSOR_ALL 31U
/* Values: centi-degrees C, centi-%RH, ug/m3, Pa, centi-percent. */
typedef struct {
    int32_t value[SENSOR_COUNT];
    uint32_t updated_ms[SENSOR_COUNT];
    uint32_t sequence;
    uint32_t utc_seconds;
    uint16_t adc_raw, gas_ao_mv;
    uint8_t valid_mask, rtc_valid;
} SensorSnapshot;

typedef struct { int32_t low, high; } SensorLimit;
typedef struct {
    SensorLimit limit[SENSOR_COUNT];
    uint16_t sample_seconds, record_seconds, report_seconds;
    uint8_t display_manual, fan_manual, fan_on, buzzer_on;
} AppConfig;

typedef struct {
    uint16_t year;
    uint8_t month, day, hour, minute, second, weekday;
} DateTime;

typedef struct {
    int8_t direction[SENSOR_COUNT];
    uint8_t level[SENSOR_COUNT], recovery[SENSOR_COUNT];
    uint8_t mask, high_mask, max_level, muted, notify;
    uint8_t fan_forced, changed, event; /* event: 1 occur, 2 upgrade/change, 3 recovery */
} AlarmState;

#endif
