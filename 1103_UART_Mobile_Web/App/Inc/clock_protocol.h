#ifndef CLOCK_PROTOCOL_H
#define CLOCK_PROTOCOL_H

#include <stdbool.h>
#include <stdint.h>

#define CLOCK_ID_SIZE 16U
#define CLOCK_LINE_MAX 80U

typedef struct {
    uint8_t year;   /* 00..99 -> 2000..2099 */
    uint8_t month, day, weekday;  /* Monday=1, ..., Sunday=7 */
    uint8_t hour, minute, second;
} ClockTime;

typedef enum { FRAME_PENDING, FRAME_ACCEPTED, FRAME_REJECTED } FrameResult;

typedef struct {
    char id[CLOCK_ID_SIZE + 1U];
    ClockTime time;
} ClockCommand;

typedef struct {
    char bytes[CLOCK_LINE_MAX];
    uint8_t used;
    bool drop;
} ClockRx;

/* Call after UART data loss: ignore the rest of the damaged line. */
void ClockRx_Desync(ClockRx *rx);
FrameResult ClockRx_Push(ClockRx *rx, uint8_t byte, ClockCommand *command);
void Clock_Tick(ClockTime *t);
void Clock_Adjust(ClockTime *t, uint8_t key);

#endif
