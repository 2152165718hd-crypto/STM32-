#ifndef RUNTIME_STATS_H
#define RUNTIME_STATS_H
#include <stdint.h>
typedef struct { uint32_t loops,max_loop_ms; uint16_t stack_free_min; } RuntimeStats;
extern RuntimeStats App_RuntimeStats;
void Runtime_Init(void);
void Runtime_Process(uint32_t now);
#endif
