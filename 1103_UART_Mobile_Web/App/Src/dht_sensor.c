#include "dht_sensor.h"
#include "main.h"

#define DHT_INTERVAL_MS 2050U
#define START_LOW_US 20000U
#define START_MAX_US 30000U
#define HALT_MARGIN_US 12U
#define DATA_MODER_SHIFT (13U * 2U)
#define DATA_MODER_MASK (3UL << DATA_MODER_SHIFT)
#define DATA_MODER_OUTPUT (1UL << DATA_MODER_SHIFT)

enum { IDLE, HOST_LOW, CAPTURE, FINISHED };

volatile DhtDiagnostics dht_diag;
static volatile uint8_t stage;
static uint32_t next_ms, low_us, anchor_us, anchor_cpu, cycles_per_us, halt_gap_us;
static bool attached;
static DhtFrame frame;
static DhtResult transaction_result, last_result;
static DhtSample last_sample;
static bool has_sample;

static bool debugger_enabled(void)
{
    return (CoreDebug->DHCSR & CoreDebug_DHCSR_C_DEBUGEN_Msk) != 0U;
}

static void release_line(void)
{
    DHT11_DATA_GPIO_Port->MODER &= ~DATA_MODER_MASK;  /* input, board pull-up */
}

static void finish(DhtResult result)
{
    EXTI->IMR &= ~DHT11_DATA_Pin;
    release_line();
    EXTI->PR = DHT11_DATA_Pin;
    transaction_result = result;
    __DMB();
    stage = FINISHED;
}

/* TIM2 runs across halt; CYCCNT does not. The CPU measurement encloses
 * the TIM2 interval, so execution of a preempting IRQ cannot look like a halt. */
static bool debug_halt_detected(uint32_t *now)
{
    uint32_t elapsed_us, core_us, cpu;
    *now = TIM2->CNT;
    cpu = DWT->CYCCNT;
    attached = attached || debugger_enabled();
    if (!attached || !(DWT->CTRL & DWT_CTRL_CYCCNTENA_Msk)) return false;
    elapsed_us = *now - anchor_us;
    core_us = (cpu - anchor_cpu) / cycles_per_us;
    if (elapsed_us <= core_us || elapsed_us - core_us <= HALT_MARGIN_US) return false;
    halt_gap_us = elapsed_us - core_us;
    return true;
}

static void start_low(void)
{
    if (!(DHT11_DATA_GPIO_Port->IDR & DHT11_DATA_Pin)) {
        frame.bits = 0U;
        finish(DHT_BUS_LOW);
        return;
    }
    anchor_cpu = DWT->CYCCNT;
    anchor_us = TIM2->CNT;
    frame.bits = 0U;
    DHT11_DATA_GPIO_Port->BSRR = (uint32_t)DHT11_DATA_Pin << 16;
    DHT11_DATA_GPIO_Port->MODER = (DHT11_DATA_GPIO_Port->MODER & ~DATA_MODER_MASK) |
                                   DATA_MODER_OUTPUT;
    low_us = TIM2->CNT;
    stage = HOST_LOW;
}

void Dht_Init(void)
{
    EXTI->IMR &= ~DHT11_DATA_Pin;
    EXTI->PR = DHT11_DATA_Pin;
    DHT11_DATA_GPIO_Port->OTYPER |= DHT11_DATA_Pin;   /* never drive high */
    DBGMCU->APB1FZ &= ~DBGMCU_APB1_FZ_DBG_TIM2_STOP;
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    cycles_per_us = SystemCoreClock / 1000000U;
    next_ms = HAL_GetTick() + DHT_INTERVAL_MS;
}

bool Dht_Poll(void)
{
    uint32_t now, elapsed, irq_state;
    DhtLogEntry entry;
    DhtSample sample;

    if (stage == IDLE) {
        if ((int32_t)(HAL_GetTick() - next_ms) < 0) return false;
        attached = debugger_enabled();
        halt_gap_us = 0U;
        ++dht_diag.attempts;
        start_low();
    }
    if (stage == HOST_LOW) {
        if (debug_halt_detected(&now)) finish(DHT_DEBUG_PAUSE);
        else {
            elapsed = now - low_us;
            if (elapsed > START_MAX_US) finish(DHT_START_LATE);
            else if (elapsed >= START_LOW_US) {
                /* Enable the edge path before releasing; ignore our rising edge. */
                DhtFrame_Start(&frame, now);
                EXTI->PR = DHT11_DATA_Pin;
                __DMB();
                stage = CAPTURE;
                EXTI->IMR |= DHT11_DATA_Pin;
                release_line();
            }
        }
    }
    if (stage == CAPTURE) {
        /* Keep a pending edge and the timeout path from completing the same frame. */
        irq_state = __get_PRIMASK();
        __disable_irq();
        if (stage == CAPTURE) {
            if (debug_halt_detected(&now)) finish(DHT_DEBUG_PAUSE);
            else if (!(EXTI->PR & DHT11_DATA_Pin) && DhtFrame_Expired(&frame, now))
                finish(DHT_TIMEOUT);
        }
        __set_PRIMASK(irq_state);
    }
    if (stage != FINISHED) return true;

    last_result = transaction_result;
    if (last_result == DHT_OK) last_result = DhtFrame_Decode(frame.bytes, &sample);
    entry.tick_ms = HAL_GetTick();
    entry.halt_gap_us = halt_gap_us;
    entry.result = last_result;
    entry.context = (last_result == DHT_DEBUG_PAUSE) ? DHT_HALT_DETECTED :
                    (attached ? DHT_DEBUG_ATTACHED : DHT_STANDALONE);
    entry.bits = frame.bits;
    if (last_result == DHT_OK) {
        last_sample = sample;
        has_sample = true;
        ++dht_diag.ok;
        dht_diag.standalone_streak = 0U;
    } else if (entry.context == DHT_HALT_DETECTED) ++dht_diag.debug_pauses;
    else if (entry.context == DHT_DEBUG_ATTACHED) ++dht_diag.debug_attached_errors;
    else {
        ++dht_diag.standalone_errors;
        ++dht_diag.standalone_streak;
    }
    dht_diag.log[dht_diag.log_total % DHT_LOG_SIZE] = entry;
    ++dht_diag.log_total;
    next_ms = entry.tick_ms + DHT_INTERVAL_MS;
    stage = IDLE;
    return false;
}

void Dht_OnEdge(void)
{
    uint32_t now;
    DhtResult result;
    bool high;
    if (stage != CAPTURE) return;
    if (debug_halt_detected(&now)) {
        finish(DHT_DEBUG_PAUSE);
        return;
    }
    high = (DHT11_DATA_GPIO_Port->IDR & DHT11_DATA_Pin) != 0U;
    result = DhtFrame_Edge(&frame, now, high);
    if (result != DHT_WAITING) {
        if (debug_halt_detected(&now)) result = DHT_DEBUG_PAUSE;
        finish(result);
    }
}

DhtResult Dht_Get(DhtSample *sample, bool *valid)
{
    *valid = has_sample;
    *sample = last_sample;
    return last_result;
}
