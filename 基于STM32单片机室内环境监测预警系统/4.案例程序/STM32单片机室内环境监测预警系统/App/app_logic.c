#include "App/app_logic.h"
#include <string.h>
const int32_t App_Hysteresis[SENSOR_COUNT] = {50, 200, 5, 200, 300};
const int32_t App_SeverityDelta[SENSOR_COUNT] = {500, 1000, 75, 2000, 2000};

void Alarm_Mute(AlarmState *a, uint8_t muted) { a->muted=(uint8_t)(muted && a->mask); }
void Alarm_Evaluate(AlarmState *a,const SensorSnapshot *s,const AppConfig *c)
{
    uint8_t i, old_mask=a->mask, old_high=a->high_mask, old_level[SENSOR_COUNT];
    uint8_t remind=0, recovered=0;
    memcpy(old_level,a->level,sizeof(old_level));
    a->mask=0; a->high_mask=0; a->max_level=0; a->changed=0; a->event=0;
    for(i=0;i<SENSOR_COUNT;i++) {
        if(s->valid_mask & (1U<<i)) {
            int32_t v=s->value[i], lo=c->limit[i].low, hi=c->limit[i].high;
            int32_t h=App_Hysteresis[i];
            int8_t dir=(v<lo)?-1:((v>hi)?1:0);
            /* Keep a non-empty recovery interval even for narrow user limits. */
            if(h>(hi-lo)/2) h=(hi-lo)/2;
            if(dir) {
                uint8_t level=(uint8_t)((dir<0 ? lo-v : v-hi)>=App_SeverityDelta[i] ? 2:1);
                if(!a->direction[i] || dir!=a->direction[i] || level>a->level[i]) remind=1;
                a->direction[i]=dir; a->level[i]=level; a->recovery[i]=0;
            } else if(a->direction[i]) {
                if((a->direction[i]>0 ? v<=hi-h : v>=lo+h)) {
                    if(++a->recovery[i]>=3) {
                        a->direction[i]=0; a->level[i]=0; a->recovery[i]=0; recovered=1;
                    }
                } else a->recovery[i]=0;
            }
        } else a->recovery[i]=0; /* Faults cannot clear a latched alarm. */
        if(a->direction[i]) {
            a->mask|=(uint8_t)(1U<<i);
            if(a->direction[i]>0) a->high_mask|=(uint8_t)(1U<<i);
            if(a->level[i]>a->max_level) a->max_level=a->level[i];
        }
    }
    a->fan_forced=(uint8_t)((a->high_mask & ((1U<<SENSOR_PARTICLE)|(1U<<SENSOR_GAS)))!=0);
    if(remind) { a->muted=0; a->notify=1; }
    if(!a->mask) a->muted=0;
    if(old_mask!=a->mask || old_high!=a->high_mask || memcmp(old_level,a->level,sizeof(old_level))) {
        a->changed=1;
        a->event=(uint8_t)(!old_mask && a->mask ? 1 : (recovered && !remind ? 3:2));
    }
}

