#include "lab_app.h"
#include "main.h"
#include "tim.h"
#include "clock_display.h"
#include "clock_protocol.h"
#include "dht_sensor.h"
#include <stdio.h>

#define SEG_PORT (*(volatile uint16_t *)0x68000000UL)
#define UART_ERRORS (USART_SR_ORE | USART_SR_FE | USART_SR_NE | USART_SR_PE)
#define KEY_DEBOUNCE_MS 20U

/* Keil ARMCC: fail the link if the firmware starts to depend on semihosting. */
#if defined(__CC_ARM)
#pragma import(__use_no_semihosting)
void _sys_exit(int code)
{
    (void)code;
    __disable_irq();
    for (;;) {}
}
#endif

volatile ClockDiagnostics clock_diag;
/* TIM6/TIM7 share preemption priority 2; foreground masks IRQs for clock changes/snapshots. */
static ClockTime clock_state = {0U, 1U, 1U, 6U, 0U, 0U, 0U}; /* Unsynced local baseline. */
static bool clock_synced;
static ClockRx rx;
static uint8_t rx_ring[256], tx_ring[256];
static volatile uint8_t rx_head, rx_tail, tx_head, tx_tail;
static volatile bool rx_fault;
static uint32_t reported_attempts;
static uint8_t key_age[3], key_stable, scan_index;
static uint16_t scan_words[6];

/* Foreground is the sole TX producer. Publish only complete lines; the ISR
 * never waits for the PC, and overflow cannot produce a half-written line. */
static void queue_line(const char *line, int len)
{
    uint8_t cursor = tx_head;
    if (len <= 0 || len > (uint8_t)(tx_tail - cursor - 1U)) {
        ++clock_diag.tx_overflow;
        return;
    }
    while (len--) tx_ring[cursor++] = (uint8_t)*line++;
    __DMB();
    tx_head = cursor;
    USART1->CR1 |= USART_CR1_TXEIE;
}

static void commit(const ClockTime *value)
{
    /* Reset the subsecond phase. UG loads the prescaler immediately. */
    TIM6->CR1 &= ~TIM_CR1_CEN;
    TIM6->EGR = TIM_EGR_UG;
    __HAL_TIM_CLEAR_FLAG(&htim6, TIM_FLAG_UPDATE);
    NVIC_ClearPendingIRQ(TIM6_DAC_IRQn);
    clock_state = *value;
    clock_synced = true;
    TIM6->CR1 |= TIM_CR1_CEN;
}

void App_USART1_IRQHandler(void)
{
    uint32_t sr = USART1->SR;
    if (sr & (USART_SR_RXNE | UART_ERRORS)) {
        uint8_t value = (uint8_t)USART1->DR;  /* SR then DR clears RXNE/errors. */
        uint8_t next = (uint8_t)(rx_head + 1U);
        if (sr & UART_ERRORS) {
            ++clock_diag.uart_errors;
            rx_fault = true;
        } else if (!rx_fault) {
            ++clock_diag.rx_bytes;
            if (next == rx_tail) {
                ++clock_diag.rx_overflow;
                rx_fault = true;
            } else {
                rx_ring[rx_head] = value;
                __DMB();
                rx_head = next;
            }
        }
    }
    if ((USART1->CR1 & USART_CR1_TXEIE) && (USART1->SR & USART_SR_TXE)) {
        if (tx_head != tx_tail) USART1->DR = tx_ring[tx_tail++];
        if (tx_head == tx_tail) USART1->CR1 &= ~USART_CR1_TXEIE;
    }
}

static void handle_commands(void)
{
    uint8_t budget = 64U;
    while (budget--) {
        uint8_t value;
        uint32_t irq_state;
        ClockCommand command;
        FrameResult result;
        char reply[48];
        irq_state = __get_PRIMASK();
        __disable_irq();
        if (rx_fault) {
            rx_tail = rx_head;
            rx_fault = false;
            ClockRx_Desync(&rx);
        }
        if (rx_tail == rx_head) {
            __set_PRIMASK(irq_state);
            return;
        }
        value = rx_ring[rx_tail++];
        __set_PRIMASK(irq_state);
        result = ClockRx_Push(&rx, value, &command);
        if (result == FRAME_PENDING) continue;
        if (result == FRAME_ACCEPTED) {
            /* Commit together with the TIM6 phase reset; ACK only afterwards. */
            irq_state = __get_PRIMASK();
            __disable_irq();
            commit(&command.time);
            __set_PRIMASK(irq_state);
            ++clock_diag.accepted;
        } else ++clock_diag.rejected;
        queue_line(reply, snprintf(reply, sizeof reply, "ACK,%s,%s\n", command.id,
                           result == FRAME_ACCEPTED ? "OK" : "INVALID_TIME"));
    }
}

static void report_sample(const DhtSample *sample, DhtResult status)
{
    static const char *const errors[] = {
        "WAITING", "OK", "TIMEOUT", "PULSE", "CHECKSUM", "DEBUG_PAUSE",
        "START_LATE", "BUS_LOW", "RANGE"
    };
    char line[40];
    int len;
    if (reported_attempts == dht_diag.log_total) return;
    reported_attempts = dht_diag.log_total;
    if (status == DHT_OK)
        len = snprintf(line, sizeof line, "ENV,%d,%u\n",
                       (int)sample->temp_x10, (unsigned)sample->humi_x10);
    else len = snprintf(line, sizeof line, "ERR,%s\n", errors[status]);
    queue_line(line, len);
}

static void keys_poll(void)
{
    uint8_t raw = (uint8_t)(~GPIOE->IDR & 7U);
    uint8_t i, bit;
    for (i = 0U; i < 3U; ++i) {
        bit = (uint8_t)(1U << i);
        if ((raw & bit) == (key_stable & bit)) key_age[i] = 0U;
        else if (++key_age[i] >= KEY_DEBOUNCE_MS) {
            key_age[i] = 0U;
            key_stable ^= bit;
            if (raw & bit) Clock_Adjust(&clock_state, i);
        }
    }
}

static void scan(void)
{
    static const uint8_t code[10] = {
        0xC0, 0xF9, 0xA4, 0xB0, 0x99, 0x92, 0x82, 0xF8, 0x80, 0x90
    };
    uint8_t i, digits[6], low;
    if (!scan_index) {
        digits[0] = clock_state.hour / 10U;
        digits[1] = clock_state.hour % 10U;
        digits[2] = clock_state.minute / 10U;
        digits[3] = clock_state.minute % 10U;
        digits[4] = clock_state.second / 10U;
        digits[5] = clock_state.second % 10U;
        for (i = 0U; i < 6U; ++i) {
            low = code[digits[i]];
            if (i == 1U || i == 3U) low &= 0x7FU;
            scan_words[i] = (uint16_t)(((0xFF00U & ~(0x100U << i))) | low);
        }
    }
    SEG_PORT = 0xFFFFU;
    SEG_PORT = scan_words[scan_index];
    if (++scan_index == 6U) scan_index = 0U;
}

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *timer)
{
    if (timer->Instance == TIM6) {
        Clock_Tick(&clock_state);
    } else if (timer->Instance == TIM7) {
        keys_poll();
        scan();
    }
}

void HAL_GPIO_EXTI_Callback(uint16_t pin)
{
    if (pin == DHT11_DATA_Pin) Dht_OnEdge();
}

void App_Init(void)
{
    uint32_t flags;
    SEG_PORT = 0xFFFFU;
    if (HAL_TIM_Base_Start(&htim2) != HAL_OK) Error_Handler();
    Dht_Init();
    TIM6->CR1 |= TIM_CR1_URS;  /* UG resets phase without requesting an IRQ. */
    __HAL_TIM_CLEAR_FLAG(&htim6, TIM_FLAG_UPDATE);
    __HAL_TIM_CLEAR_FLAG(&htim7, TIM_FLAG_UPDATE);
    if (HAL_TIM_Base_Start_IT(&htim6) != HAL_OK ||
        HAL_TIM_Base_Start_IT(&htim7) != HAL_OK) Error_Handler();
    flags = USART1->SR; (void)flags; (void)USART1->DR;
    USART1->CR3 |= USART_CR3_EIE;
    USART1->CR1 |= USART_CR1_RXNEIE;
    Display_Init();
}

void App_Poll(void)
{
    DhtSample sample;
    ClockTime snapshot;
    DhtResult status;
    bool synced, has_sample;
    uint32_t irq_state;
    /* No foreground LCD transfer during the short DHT transaction. The timer
     * and USART interrupts remain enabled during capture and LCD rendering. */
    if (Dht_Poll()) return;
    handle_commands();
    irq_state = __get_PRIMASK();
    __disable_irq();
    snapshot = clock_state;
    synced = clock_synced;
    __set_PRIMASK(irq_state);
    status = Dht_Get(&sample, &has_sample);
    report_sample(&sample, status);
    Display_Update(&snapshot, synced, &sample, has_sample, status);
}
