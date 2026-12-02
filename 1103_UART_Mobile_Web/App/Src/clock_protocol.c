#include "clock_protocol.h"

static uint8_t days_in_month(uint8_t year, uint8_t month)
{
    static const uint8_t days[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    /* Within 2000..2099, the Gregorian leap-year rule reduces to /4. */
    return (month == 2U && year % 4U == 0U) ? 29U : days[month - 1U];
}

static bool hex_digit(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
}

static bool read_pair(const char *p, uint8_t *value)
{
    if (p[0] < '0' || p[0] > '9' || p[1] < '0' || p[1] > '9') return false;
    *value = (uint8_t)((p[0] - '0') * 10 + p[1] - '0');
    return true;
}

static bool parse_time(const char *b, uint8_t n, ClockTime *t)
{
    uint8_t m, y;
    uint16_t days = 5U; /* 2000-01-01 was Saturday (Monday offset 0). */
    if (n != 43U || b[22] != '2' || b[23] != '0' || b[26] != '-' ||
        b[29] != '-' || b[32] != ',' || b[35] != ':' || b[38] != ':' ||
        b[41] != ',' || !read_pair(b + 24, &t->year) ||
        !read_pair(b + 27, &t->month) || !read_pair(b + 30, &t->day) ||
        !read_pair(b + 33, &t->hour) || !read_pair(b + 36, &t->minute) ||
        !read_pair(b + 39, &t->second)) return false;
    if (!t->month || t->month > 12U || !t->day ||
        t->day > days_in_month(t->year, t->month) || t->hour > 23U ||
        t->minute > 59U || t->second > 59U) return false;
    for (y = 0U; y < t->year; ++y) days += y % 4U == 0U ? 366U : 365U;
    for (m = 1U; m < t->month; ++m) days += days_in_month(t->year, m);
    days += t->day - 1U;
    t->weekday = (uint8_t)(days % 7U + 1U);
    return b[42] == '0' + t->weekday;
}

void ClockRx_Desync(ClockRx *rx)
{
    rx->used = 0U;
    rx->drop = true;
}

FrameResult ClockRx_Push(ClockRx *rx, uint8_t byte, ClockCommand *command)
{
    const char *b = rx->bytes;
    uint8_t n, i;
    if (byte != '\n') {
        if (!rx->drop) {
            if (rx->used == sizeof rx->bytes ||
                ((byte < 32U || byte > 126U) && byte != '\r'))
                ClockRx_Desync(rx);
            else rx->bytes[rx->used++] = (char)byte;
        }
        return FRAME_PENDING;
    }
    n = rx->used;
    rx->used = 0U;
    if (rx->drop) {
        rx->drop = false;
        return FRAME_PENDING;
    }
    if (n && b[n - 1U] == '\r') --n;
    /* Only a recognized TIME with a trustworthy ID can get an ACK. */
    if (n < 22U || b[0] != 'T' || b[1] != 'I' || b[2] != 'M' ||
        b[3] != 'E' || b[4] != ',' || b[21] != ',') return FRAME_PENDING;
    for (i = 0U; i < CLOCK_ID_SIZE; ++i) {
        if (!hex_digit(b[5U + i])) return FRAME_PENDING;
        command->id[i] = b[5U + i];
    }
    command->id[CLOCK_ID_SIZE] = '\0';
    return parse_time(b, n, &command->time) ? FRAME_ACCEPTED : FRAME_REJECTED;
}

void Clock_Tick(ClockTime *t)
{
    if (++t->second < 60U) return;
    t->second = 0U;
    if (++t->minute < 60U) return;
    t->minute = 0U;
    if (++t->hour < 24U) return;
    t->hour = 0U;
    t->weekday = (uint8_t)(t->weekday % 7U + 1U);
    if (++t->day <= days_in_month(t->year, t->month)) return;
    t->day = 1U;
    if (++t->month <= 12U) return;
    t->month = 1U;
    t->year = (uint8_t)((t->year + 1U) % 100U);
}

void Clock_Adjust(ClockTime *t, uint8_t key)
{
    if (key == 0U) t->hour = (uint8_t)((t->hour + 1U) % 24U);
    if (key == 1U) t->minute = (uint8_t)((t->minute + 1U) % 60U);
    if (key == 2U) t->second = (uint8_t)((t->second + 1U) % 60U);
}
