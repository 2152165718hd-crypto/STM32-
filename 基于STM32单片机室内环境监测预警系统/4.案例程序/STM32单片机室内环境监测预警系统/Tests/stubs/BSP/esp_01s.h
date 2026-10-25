#ifndef TEST_ESP_H
#define TEST_ESP_H
#include <stdint.h>
#define ESP_CONFIG_HAS_PLACEHOLDER_CREDENTIALS 0U
uint8_t ESP_IsWifiConnected(void);
uint32_t ESP_DiagnosticState(void);
#endif
