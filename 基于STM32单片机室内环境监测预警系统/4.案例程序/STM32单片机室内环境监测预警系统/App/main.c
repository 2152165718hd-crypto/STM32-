#include "main.h"

#include "App/Menu.h"
#include "App/app.h"
#include "Services/Menu/MenuFramework.h"
#include "Core/runtime_stats.h"
#include "Services/Cloud/cloud_service.h"

int main(void)
{
    uint8_t last_mqtt = 0xFFU;
    uint8_t last_wifi = 0xFFU;

    Runtime_Init();
    HAL_Init();
    sys_stm32_clock_init(RCC_PLL_MUL9);
    delay_init(72);

    App_Init();
    User_MenuInit();

    while (1)
    {
        uint8_t mqtt_connected;
        uint8_t wifi_connected;
        KeyEvent_t key;
        Runtime_Process(HAL_GetTick());

        App_Process(HAL_GetTick());
        key = Key_Scan();
        User_MenuProcess(key, HAL_GetTick());

        mqtt_connected = Cloud_Status()->mqtt_connected;
        wifi_connected = Cloud_Status()->wifi_connected;
        if ((mqtt_connected != last_mqtt) || (wifi_connected != last_wifi))
        {
            last_mqtt = mqtt_connected;
            last_wifi = wifi_connected;
            MF_Invalidate();
        }

        User_MenuRender(HAL_GetTick());
    }
}
