#include "BSP/aht30.h"
#include "BSP/bmp280.h"
#include "BSP/at24c256.h"
#include "BSP/pcf8563.h"
#include "BSP/dc01.h"
#include "BSP/mq135.h"
#include "BSP/fan.h"
#include "BSP/buzzer.h"
#include "BSP/led.h"
#include "stubs/hal_io.h"
#include "stubs/sensor_bus.h"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x) do { checks++; if(!(x)) { printf("FAIL BSP %d: %s\n",__LINE__,#x); exit(1); } } while(0)
static unsigned checks;
static void InactiveBeforeOutput(GPIO_TypeDef *port,uint16_t pin)
{
    unsigned i,write=64,init=64;
    for(i=0;i<Test_GPIOEventCount;i++) {
        const TestGPIOEvent *event=&Test_GPIOEvents[i];
        if(event->port!=port || event->pins!=pin) continue;
        if(event->kind==TEST_GPIO_WRITE && write==64) { write=i; CHECK(event->value==GPIO_PIN_SET); }
        if(event->kind==TEST_GPIO_INIT && init==64) { init=i; CHECK(event->value==GPIO_MODE_OUTPUT_PP); }
    }
    CHECK(write<init && init<64);
    CHECK((port->ODR&pin)==pin);
}
static void Outputs(void)
{
    Test_ResetHardware();
    Fan_Init(); Buzzer_Init(); Led_Init();
    CHECK(!Test_ClockErrors);
    InactiveBeforeOutput(FAN_PORT,FAN_PIN);
    InactiveBeforeOutput(BUZZER_PORT,BUZZER_PIN);
    InactiveBeforeOutput(LED1_PORT,LED1_PIN); InactiveBeforeOutput(LED2_PORT,LED2_PIN);
    InactiveBeforeOutput(LED3_PORT,LED3_PIN); InactiveBeforeOutput(LED4_PORT,LED4_PIN);
    Fan_Set(1); Buzzer_Set(1); CHECK(!(FAN_PORT->ODR&FAN_PIN) && !(BUZZER_PORT->ODR&BUZZER_PIN));
    Led_Set(5);
    CHECK(!(LED1_PORT->ODR&LED1_PIN) && (LED2_PORT->ODR&LED2_PIN));
    CHECK(!(LED3_PORT->ODR&LED3_PIN) && (LED4_PORT->ODR&LED4_PIN));
    Fan_Set(0); Buzzer_Set(0); Led_Set(0);
    CHECK((FAN_PORT->ODR&FAN_PIN) && (BUZZER_PORT->ODR&BUZZER_PIN));
}
static void DeviceBuses(void)
{
    unsigned i,j;
    Test_ResetHardware(); Test_ResetBuses();
    AHT30_Init(0); BMP280_Init(); AT24C256_Init(); PCF8563_Init();
    CHECK(Test_BusCount==4 && Test_BusInitCount==4 && !Test_BusClockErrors);
    for(i=0;i<3;i++) {
        CHECK(Test_Buses[i]->port==GPIOB && Test_Buses[i]->scl==GPIO_PIN_0 && Test_Buses[i]->sda==GPIO_PIN_1);
        for(j=i+1;j<4;j++) CHECK(Test_Buses[i]!=Test_Buses[j]);
    }
    CHECK(Test_Buses[3]->port==GPIOA && Test_Buses[3]->scl==GPIO_PIN_2 && Test_Buses[3]->sda==GPIO_PIN_3);
    CHECK(at24c256_diag.present);
    AHT30_Process(500); CHECK(Test_BusInitCount==4 && !aht30_diag.errors);
}
static void SerialAndADC(void)
{
    const uint8_t frame[4]={0xA5,1,0x2C,0x52};
    MQ135Reading gas; unsigned i; uint32_t errors;
    Test_ResetHardware(); DC01_Init();
    CHECK(!Test_ClockErrors && Test_IRQEnabled==USART3_IRQn && (Test_Clocks&8U));
    CHECK(DC01_UART->BRR==3750U);
    for(i=0;i<4;i++) { DC01_UART->SR=USART_SR_RXNE; DC01_UART->DR=frame[i]; DC01_IRQHandler(); }
    DC01_Process(1); CHECK(DC01_Value()->valid && DC01_Value()->particle==172 && dc01_diag.frames==1);
    DC01_Process(6000); CHECK(!DC01_Value()->valid);
    MQ135_Init(); CHECK(!Test_ClockErrors && (Test_Clocks&4U));
    Test_ADCValue=3723; MQ135_Start();
    CHECK(MQ135_Read(&gas)==1 && gas.adc_raw==3723 && gas.ao_mv==4500 && gas.index==10000);
    errors=mq135_errors; Test_ADCResult=HAL_TIMEOUT;
    CHECK(!MQ135_Read(&gas) && mq135_errors==errors+1);
}
int main(void)
{
    Outputs(); DeviceBuses(); SerialAndADC();
    printf("PASS %u BSP assertions: standalone initialization, safe output levels, private I2C, UART, ADC\n",checks);
    return 0;
}
