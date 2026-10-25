#include "Common/config_model.h"
#include <string.h>
const int32_t Config_Minimum[SENSOR_COUNT] = {-4000, 0, 0, 30000, 0};
const int32_t Config_Maximum[SENSOR_COUNT] = {8500, 10000, 16383, 110000, 10000};
void Config_Default(AppConfig *c)
{
    static const int32_t low[SENSOR_COUNT] = {1000,2000,0,90000,0};
    static const int32_t high[SENSOR_COUNT] = {3500,8000,75,110000,6000};
    uint8_t i;
    memset(c,0,sizeof(*c));
    for(i=0;i<SENSOR_COUNT;i++) { c->limit[i].low=low[i]; c->limit[i].high=high[i]; }
    c->sample_seconds=2; c->record_seconds=60; c->report_seconds=5;
}

uint8_t Config_Validate(const AppConfig *c)
{
    uint8_t i;
    if(!c || c->sample_seconds<2 || c->sample_seconds>60 || c->record_seconds<10 ||
       c->record_seconds>3600 || c->record_seconds<c->sample_seconds ||
       c->report_seconds<2 || c->report_seconds>3600 || c->display_manual>1 ||
       c->fan_manual>1 || c->fan_on>1 || c->buzzer_on>1) return 0;
    for(i=0;i<SENSOR_COUNT;i++) {
        if(c->limit[i].low<Config_Minimum[i] || c->limit[i].high>Config_Maximum[i] ||
           c->limit[i].low>=c->limit[i].high) return 0;
    }
    return 1;
}

