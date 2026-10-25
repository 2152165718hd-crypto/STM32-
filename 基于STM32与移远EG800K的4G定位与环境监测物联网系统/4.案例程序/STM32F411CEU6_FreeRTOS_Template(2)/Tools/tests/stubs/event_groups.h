#include "FreeRTOS.h"
typedef void *EventGroupHandle_t;
EventGroupHandle_t xEventGroupCreateStatic(StaticEventGroup_t *memory);
uint32_t xEventGroupSetBits(EventGroupHandle_t group,uint32_t bits);
uint32_t xEventGroupClearBits(EventGroupHandle_t group,uint32_t bits);
uint32_t xEventGroupGetBits(EventGroupHandle_t group);
