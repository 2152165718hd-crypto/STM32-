#ifndef __MENU_H
#define __MENU_H

#include "stm32f1xx_hal.h"
#include "BSP/key.h"

void User_MenuInit(void);
void User_MenuProcess(KeyEvent_t key,uint32_t now);
void User_MenuRender(uint32_t now);
void User_MenuHome(void);
uint8_t User_MenuDashboard(void);
uint8_t User_MenuState(void);

#endif
