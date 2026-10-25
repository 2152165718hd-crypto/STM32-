/* Execute the real BSP using simulated peripheral registers and HAL callbacks. */
#define bsp_modem_init uart_test_init
#define bsp_modem_write uart_test_write
#define bsp_modem_tx_idle uart_test_idle
#define bsp_modem_read uart_test_read
#define bsp_modem_discard uart_test_discard
#define bsp_modem_loss_epoch uart_test_loss
#define bsp_modem_poll_recover uart_test_recover
#define bsp_modem_uart_irq uart_test_irq
#define bsp_modem_rx_dma_irq uart_test_rx_irq
#define bsp_modem_tx_dma_irq uart_test_tx_irq
#define HAL_UARTEx_RxEventCallback uart_test_rx_event
#define HAL_UART_TxCpltCallback uart_test_tx_complete
#define HAL_UART_ErrorCallback uart_test_error
#include "Drivers/BSP/Modem/bsp_modem.c"
#include "task.h"
extern void test_assert(int value,unsigned line);
#define CHECK(x) test_assert(!!(x),__LINE__)
static unsigned abort_receive,abort_transmit,transmit_failure;
HAL_StatusTypeDef HAL_DMA_Init(DMA_HandleTypeDef *h) {(void)h;return HAL_OK;}
HAL_StatusTypeDef HAL_UART_Init(UART_HandleTypeDef *h) {(void)h;return HAL_OK;}
void HAL_GPIO_Init(GPIO_TypeDef *gpio,GPIO_InitTypeDef *init) {(void)gpio;(void)init;}
void HAL_NVIC_SetPriority(IRQn_Type irq,uint32_t preempt,uint32_t sub) {(void)irq;(void)sub;CHECK(preempt==6);}
void HAL_NVIC_EnableIRQ(IRQn_Type irq) {(void)irq;}
HAL_StatusTypeDef HAL_UARTEx_ReceiveToIdle_DMA(UART_HandleTypeDef *h,uint8_t *data,uint16_t n) {(void)h;(void)data;rx_dma.Instance->NDTR=n;return HAL_OK;}
HAL_StatusTypeDef HAL_UART_Transmit_DMA(UART_HandleTypeDef *h,const uint8_t *data,uint16_t n) {(void)h;(void)data;(void)n;return transmit_failure?HAL_ERROR:HAL_OK;}
HAL_StatusTypeDef HAL_UART_AbortTransmit(UART_HandleTypeDef *h) {(void)h;abort_transmit++;return HAL_OK;}
HAL_StatusTypeDef HAL_UART_AbortReceive(UART_HandleTypeDef *h) {(void)h;abort_receive++;return HAL_OK;}
void HAL_UART_IRQHandler(UART_HandleTypeDef *h) {(void)h;}
void HAL_DMA_IRQHandler(DMA_HandleTypeDef *h) {(void)h;}
uint32_t HAL_GetTick(void) {return (uint32_t)xTaskGetTickCount();}
static void cursor(unsigned at) {rx_dma.Instance->NDTR=(uint32_t)(sizeof(dma_rx)-at);}
void test_uart_bsp(void) {
    uint8_t out[4096];unsigned count;
    CHECK(uart_test_init());for(unsigned i=0;i<sizeof(dma_rx);i++) dma_rx[i]=(uint8_t)i;
    cursor(1024);uart_test_rx_event(&uart,1024);CHECK(uart_test_read(out,sizeof(out))==1024 && out[1023]==255);
    cursor(2048);uart_test_rx_event(&uart,2048);CHECK(uart_test_read(out,sizeof(out))==1024 && out[1023]==255);
    cursor(128);uart_test_rx_event(&uart,128);CHECK(uart_test_read(out,sizeof(out))==128);
    /* IDLE is serviced before a pending HT: use the live position, not stale 1024. */
    cursor(1500);uart_test_rx_event(&uart,1500);CHECK(uart_test_read(out,sizeof(out))==1372);
    uart_test_rx_event(&uart,1024);CHECK(!uart_test_read(out,sizeof(out)));
    cursor(2048);uart_test_rx_event(&uart,2048);CHECK(uart_test_read(out,sizeof(out))==548);
    for(unsigned cycle=0;cycle<3;cycle++) {cursor(1024);uart_test_rx_event(&uart,1024);cursor(2048);uart_test_rx_event(&uart,2048);}
    CHECK(uart_test_loss()==2048 && uart_test_read(out,sizeof(out))==4096);
    cursor(100);uart_test_rx_event(&uart,100);CHECK(uart_test_read(out,sizeof(out))==100);
    CHECK(uart_test_write("AT\r\n",4) && !uart_test_idle());CHECK(!uart_test_write("x",1));uart_test_tx_complete(&uart);CHECK(uart_test_idle());
    CHECK(!uart_test_write(out,2049) && !uart_test_write(out,0));
    uart_test_error(&uart);uart_test_recover();CHECK(abort_receive==1 && rx_position==0);
    cursor(200);uart_test_rx_event(&uart,200);uart_test_discard();count=(unsigned)uart_test_read(out,sizeof(out));CHECK(!count);
    transmit_failure=1;CHECK(!uart_test_write("AT",2) && uart_test_idle() && abort_transmit==1);transmit_failure=0;
    CHECK(uart_test_write("AT",2));tx_started=HAL_GetTick()-3001U;uart_test_recover();CHECK(uart_test_idle() && abort_transmit==2);
}
