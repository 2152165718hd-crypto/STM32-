#include "BSP/soft_i2c.h"
#include "stubs/hal_io.h"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x) do { checks++; if(!(x)) { printf("FAIL I2C %d: %s\n",__LINE__,#x); exit(1); } } while(0)
static unsigned checks,delays;
void delay_us(uint32_t microseconds) { (void)microseconds; delays++; }
int main(void)
{
    SoftI2C high={GPIOB,GPIO_PIN_10,GPIO_PIN_11,0};
    SoftI2C low={GPIOA,GPIO_PIN_0,GPIO_PIN_1,0};
    uint8_t byte=0;
    Test_ResetHardware(); __HAL_RCC_GPIOA_CLK_ENABLE(); __HAL_RCC_GPIOB_CLK_ENABLE();
    GPIOB->CRL=0x12345678UL; GPIOB->CRH=0x11111111UL;
    GPIOA->CRL=0x11111111UL; GPIOA->CRH=0x87654321UL;
    SI_Init(&high);
    CHECK(GPIOB->CRL==0x12345678UL && GPIOB->CRH==0x11118811UL);
    SI_Init(&low);
    CHECK(GPIOA->CRL==0x11111188UL && GPIOA->CRH==0x87654321UL);
    CHECK(!Test_ClockErrors && !high.errors && !low.errors);
    CHECK(SI_Recover(&high) && SI_Recover(&low));
    CHECK(!SI_Probe(&high,0x38) && !high.errors);
    CHECK(!SI_Write(&high,0x38,&byte,1) && high.errors==1 && !low.errors);
    GPIOB->IDR&=~(uint32_t)GPIO_PIN_10; delays=0;
    CHECK(!SI_Recover(&high) && delays<100U);
    CHECK(GPIOA->CRL==0x11111188UL && GPIOA->CRH==0x87654321UL);
    printf("PASS %u software I2C assertions: low/high GPIO remapping, independent buses, bounded recovery\n",checks);
    return 0;
}
