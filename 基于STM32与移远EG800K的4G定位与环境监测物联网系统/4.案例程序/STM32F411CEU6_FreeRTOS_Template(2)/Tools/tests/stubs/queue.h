#include "FreeRTOS.h"
typedef void *QueueHandle_t;
QueueHandle_t xQueueCreateStatic(unsigned depth,unsigned size,uint8_t *data,StaticQueue_t *memory);
int xQueueSend(QueueHandle_t queue,const void *item,TickType_t timeout);
int xQueueReceive(QueueHandle_t queue,void *item,TickType_t timeout);
