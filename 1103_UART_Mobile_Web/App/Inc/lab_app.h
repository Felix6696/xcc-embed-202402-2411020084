#ifndef LAB_APP_H
#define LAB_APP_H

#include <stdint.h>

typedef struct {
    uint32_t rx_bytes, accepted, rejected, uart_errors, rx_overflow, tx_overflow;
} ClockDiagnostics;

extern volatile ClockDiagnostics clock_diag;
void App_Init(void);
void App_Poll(void);
void App_USART1_IRQHandler(void);

#endif
