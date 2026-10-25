#ifndef TEST_FREERTOS_H
#define TEST_FREERTOS_H
#include <stdint.h>
#include <stddef.h>
typedef uint32_t TickType_t;
typedef struct {unsigned dummy;} StaticSemaphore_t;
typedef struct {unsigned dummy;} StaticQueue_t;
typedef struct {unsigned dummy;} StaticEventGroup_t;
#define pdTRUE 1
#define pdMS_TO_TICKS(n) (n)
#define taskENTER_CRITICAL() ((void)0)
#define taskEXIT_CRITICAL() ((void)0)
void test_assert(int value,unsigned line);
#define configASSERT(x) test_assert(!!(x),__LINE__)
#endif
