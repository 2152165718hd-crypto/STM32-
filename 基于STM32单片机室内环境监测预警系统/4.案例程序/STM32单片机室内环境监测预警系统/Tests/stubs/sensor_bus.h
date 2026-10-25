#ifndef TEST_SENSOR_BUS_H
#define TEST_SENSOR_BUS_H
#include "BSP/soft_i2c.h"
extern SoftI2C *Test_Buses[4];
extern unsigned Test_BusCount,Test_BusInitCount,Test_BusClockErrors;
void Test_ResetBuses(void);
#endif
