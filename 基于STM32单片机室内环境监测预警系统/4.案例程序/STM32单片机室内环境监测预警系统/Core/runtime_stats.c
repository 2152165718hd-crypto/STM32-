#include "Core/runtime_stats.h"
#include "stm32f1xx_hal.h"
extern uint32_t __initial_sp[];
RuntimeStats App_RuntimeStats;
static uint32_t *stack_bottom,last_loop,last_scan;
void Runtime_Init(void)
{
    uint32_t *p,*limit=(uint32_t *)((__get_MSP()-64U)&~3U);
    stack_bottom=__initial_sp-512;
    for(p=stack_bottom;p<limit;p++) *p=0xA55AA55AU;
    App_RuntimeStats.stack_free_min=(uint16_t)((uint8_t *)limit-(uint8_t *)stack_bottom);
    last_loop=HAL_GetTick();
}
void Runtime_Process(uint32_t now)
{
    uint32_t elapsed=now-last_loop;
    if(App_RuntimeStats.loops && elapsed>App_RuntimeStats.max_loop_ms) App_RuntimeStats.max_loop_ms=elapsed;
    App_RuntimeStats.loops++;
    last_loop=now;
    if(now-last_scan>=1000) {
        uint32_t *p=stack_bottom;
        uint16_t free_bytes;
        while(p<__initial_sp && *p==0xA55AA55AU) p++;
        free_bytes=(uint16_t)((uint8_t *)p-(uint8_t *)stack_bottom);
        if(free_bytes<App_RuntimeStats.stack_free_min) App_RuntimeStats.stack_free_min=free_bytes;
        last_scan=now;
    }
}
