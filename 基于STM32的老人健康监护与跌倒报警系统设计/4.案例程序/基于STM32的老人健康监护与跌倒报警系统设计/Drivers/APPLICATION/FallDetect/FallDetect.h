#ifndef __FALL_DETECT_H
#define __FALL_DETECT_H

#include <stdint.h>

void FallDetect_Init(void);
void FallDetect_Update(float ax_g, float ay_g, float az_g, float svm_g, uint32_t now_ms);
uint8_t FallDetect_IsAlarm(void);
void FallDetect_Clear(void);

#endif
