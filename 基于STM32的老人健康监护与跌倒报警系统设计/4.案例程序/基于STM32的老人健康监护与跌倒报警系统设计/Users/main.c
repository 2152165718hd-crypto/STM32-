#include "main.h"

#include "APPLICATION/HealthApp/HealthApp.h"
#include "APPLICATION/Menu/Menu.h"
#include "APPLICATION/Menu/MenuFramework.h"
#include "Hardware/Alarm/Alarm.h"
#include "Hardware/ESP_01S/ESP_01S.h"
#include "onenet.h"

int main(void)
{
    HAL_Init();
    sys_stm32_clock_init(RCC_PLL_MUL9);
    delay_init(72);

    Alarm_Init();
    OLED_Init();
    Key_Init();
    HealthApp_Init();
    User_MenuInit();
    (void)OneNet_Init();
    HealthApp_BindCloud();

    while (1)
    {
        OneNet_Process();
        HealthApp_Process();
        Menu_Process();
        MF_Process(Key_Scan());
        MF_Render();
    }
}
