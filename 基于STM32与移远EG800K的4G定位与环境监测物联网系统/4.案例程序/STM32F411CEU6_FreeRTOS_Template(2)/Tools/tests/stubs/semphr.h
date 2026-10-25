#include "FreeRTOS.h"
typedef void *SemaphoreHandle_t;
SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *memory);
int xSemaphoreTake(SemaphoreHandle_t lock,TickType_t timeout);
int xSemaphoreGive(SemaphoreHandle_t lock);
