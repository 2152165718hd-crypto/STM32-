#ifndef __STEP_COUNT_H
#define __STEP_COUNT_H

#include <stdint.h>

void StepCount_Init(void);
void StepCount_Update(float svm_g, uint32_t now_ms);
uint32_t StepCount_Get(void);
void StepCount_Reset(void);

#endif
