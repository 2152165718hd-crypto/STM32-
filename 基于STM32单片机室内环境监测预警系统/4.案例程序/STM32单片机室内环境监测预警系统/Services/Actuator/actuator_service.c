#include "Services/Actuator/actuator_service.h"
#include "BSP/fan.h"
#include "BSP/buzzer.h"
#include "BSP/led.h"

static ActuatorState actuator_state;
static uint8_t led_test;
static uint32_t led_at;
static uint8_t AlarmLeds(const AlarmState *alarm,uint32_t now)
{
    uint8_t i,mask=0;
    for(i=0;i<4;i++) {
        uint8_t level=i?alarm->level[i+1]:(alarm->level[0]>alarm->level[1]?alarm->level[0]:alarm->level[1]);
        if(level && (level==1 || now%500U<250U)) mask|=(uint8_t)(1U<<i);
    }
    return mask;
}
void Actuator_Init(void)
{
    actuator_state.fan=0; actuator_state.buzzer=0; actuator_state.leds=0; led_test=0;
}
void Actuator_StartLedTest(uint32_t now) { led_test=1; led_at=now; }
const ActuatorState *Actuator_State(void) { return &actuator_state; }
void Actuator_Process(uint32_t now,const AppConfig *config,const AlarmState *alarm)
{
    actuator_state.fan=(uint8_t)(alarm->fan_forced || (config->fan_manual && config->fan_on));
    actuator_state.buzzer=(uint8_t)(alarm->mask ?
        (!alarm->muted && (now%(alarm->max_level==2?400U:2000U)<(alarm->max_level==2?200U:250U))) : config->buzzer_on);
    actuator_state.leds=AlarmLeds(alarm,now);
    if(alarm->mask) led_test=0;
    if(led_test) {
        if(now-led_at>=1000U) led_test=0;
        else actuator_state.leds=(uint8_t)(1U<<((now-led_at)/250U));
    }
    Fan_Set(actuator_state.fan); Buzzer_Set(actuator_state.buzzer); Led_Set(actuator_state.leds);
}
