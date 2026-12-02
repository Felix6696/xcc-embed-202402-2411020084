#include "clock_display.h"
#include "main.h"
#include <stdio.h>
#include <string.h>

#define LCD_CMD  (*(volatile uint16_t *)0x6C000000UL)
#define LCD_DATA (*(volatile uint16_t *)0x6C000080UL)
#define W 320U
#define H 240U
#define WHITE 0xFFFFU
#define INK 0x196DU
#define BLUE 0x125CU
#define GREEN 0x8667U
#define RED 0xB904U
#define YELLOW 0xFFE0U

/* Five-bit rows; unspecified entries (including space) are blank. */
static const uint8_t font[96][7] = {
    ['%'-32]={25,26,2,4,8,11,19}, ['+'-32]={0,4,4,31,4,4,0},
    ['-'-32]={0,0,0,31,0,0,0}, ['.'-32]={0,0,0,0,0,12,12},
    ['0'-32]={14,17,19,21,25,17,14}, ['1'-32]={4,12,4,4,4,4,14},
    ['2'-32]={14,17,1,2,4,8,31}, ['3'-32]={30,1,1,14,1,1,30},
    ['4'-32]={2,6,10,18,31,2,2}, ['5'-32]={31,16,16,30,1,1,30},
    ['6'-32]={6,8,16,30,17,17,14}, ['7'-32]={31,1,2,4,8,8,8},
    ['8'-32]={14,17,17,14,17,17,14}, ['9'-32]={14,17,17,15,1,2,12},
    [':'-32]={0,12,12,0,12,12,0},
    ['A'-32]={14,17,17,31,17,17,17}, ['B'-32]={30,17,17,30,17,17,30},
    ['C'-32]={14,17,16,16,16,17,14}, ['D'-32]={30,17,17,17,17,17,30},
    ['E'-32]={31,16,16,30,16,16,31}, ['F'-32]={31,16,16,30,16,16,16},
    ['G'-32]={14,17,16,23,17,17,14}, ['H'-32]={17,17,17,31,17,17,17},
    ['I'-32]={14,4,4,4,4,4,14}, ['J'-32]={7,2,2,2,2,18,12},
    ['K'-32]={17,18,20,24,20,18,17}, ['L'-32]={16,16,16,16,16,16,31},
    ['M'-32]={17,27,21,21,17,17,17}, ['N'-32]={17,25,21,19,17,17,17},
    ['O'-32]={14,17,17,17,17,17,14}, ['P'-32]={30,17,17,30,16,16,16},
    ['Q'-32]={14,17,17,17,21,18,13}, ['R'-32]={30,17,17,30,20,18,17},
    ['S'-32]={15,16,16,14,1,1,30}, ['T'-32]={31,4,4,4,4,4,4},
    ['U'-32]={17,17,17,17,17,17,14}, ['V'-32]={17,17,17,17,17,10,4},
    ['W'-32]={17,17,17,21,21,21,10}, ['X'-32]={17,17,10,4,10,17,17},
    ['Y'-32]={17,17,10,4,4,4,4}, ['Z'-32]={31,1,2,4,8,16,31},
    ['a'-32]={0,0,14,1,15,17,15}, ['b'-32]={16,16,22,25,17,17,30},
    ['c'-32]={0,0,14,16,16,16,14}, ['d'-32]={1,1,13,19,17,17,15},
    ['e'-32]={0,0,14,17,31,16,14}, ['f'-32]={6,9,8,28,8,8,8},
    ['g'-32]={0,0,15,17,15,1,14}, ['h'-32]={16,16,22,25,17,17,17},
    ['i'-32]={4,0,12,4,4,4,14}, ['j'-32]={2,0,6,2,2,18,12},
    ['k'-32]={16,16,18,20,24,20,18}, ['l'-32]={12,4,4,4,4,4,14},
    ['m'-32]={0,0,26,21,21,17,17}, ['n'-32]={0,0,22,25,17,17,17},
    ['o'-32]={0,0,14,17,17,17,14}, ['p'-32]={0,0,30,17,30,16,16},
    ['q'-32]={0,0,15,17,15,1,1}, ['r'-32]={0,0,22,25,16,16,16},
    ['s'-32]={0,0,15,16,14,1,30}, ['t'-32]={8,8,30,8,8,9,6},
    ['u'-32]={0,0,17,17,17,19,13}, ['v'-32]={0,0,17,17,17,10,4},
    ['w'-32]={0,0,17,17,21,21,10}, ['x'-32]={0,0,17,10,4,10,17},
    ['y'-32]={0,0,17,17,15,1,14}, ['z'-32]={0,0,31,2,4,8,31}
};

static const char *const weekday[] = {
    "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday"
};

static void window(unsigned x, unsigned y, unsigned width, unsigned height)
{
    unsigned x1 = x + width - 1U, y1 = y + height - 1U;
    LCD_CMD = 0x2A; LCD_DATA = x >> 8; LCD_DATA = x & 255U;
    LCD_DATA = x1 >> 8; LCD_DATA = x1 & 255U;
    LCD_CMD = 0x2B; LCD_DATA = y >> 8; LCD_DATA = y & 255U;
    LCD_DATA = y1 >> 8; LCD_DATA = y1 & 255U;
    LCD_CMD = 0x2C;
}

static void fill(unsigned x, unsigned y, unsigned width, unsigned height, uint16_t color)
{
    unsigned n = width * height;
    window(x, y, width, height);
    while (n--) LCD_DATA = color;
}

/* Render a complete opaque band, including both margins. Thus a newly
 * centered short weekday overwrites every pixel of the previous long one. */
static void band(const char *text, unsigned x, unsigned y, unsigned width,
                 unsigned cell, unsigned height, bool center,
                 uint16_t fg, uint16_t bg)
{
    uint8_t masks[24];
    unsigned row, p, i, j, left, right, len = (unsigned)strlen(text);
    unsigned glyph_width = cell - (cell >= 18U ? 4U : 2U);
    if (cell > sizeof masks || len * cell > width || (!center && len * cell + 14U > width))
        return;
    left = center ? (width - len * cell) / 2U : 14U;
    right = width - left - len * cell;
    for (p = 0; p < cell; ++p)
        masks[p] = (p < glyph_width) ? (uint8_t)(16U >> (p * 5U / glyph_width)) : 0;
    window(x, y, width, height);
    for (row = 0; row < height; ++row) {
        unsigned glyph_row = row * 7U / height;
        for (i = 0; i < left; ++i) LCD_DATA = bg;
        for (i = 0; i < len; ++i) {
            uint8_t bits = font[(uint8_t)text[i] - 32U][glyph_row];
            for (j = 0; j < cell; ++j) LCD_DATA = (bits & masks[j]) ? fg : bg;
        }
        for (i = 0; i < right; ++i) LCD_DATA = bg;
    }
}

void Display_Init(void)
{
    /* Board's ILI9341, 16-bit 8080 FSMC. Reset is tied to NRST. The
     * software reset also covers a Keil download without physical NRST. */
    HAL_Delay(50);
    LCD_CMD = 0x01;
    HAL_Delay(120);  /* Also allow reset while the panel was already awake. */
    LCD_CMD = 0xCF; LCD_DATA = 0x00; LCD_DATA = 0xC1; LCD_DATA = 0x30;
    LCD_CMD = 0xED; LCD_DATA = 0x64; LCD_DATA = 0x03; LCD_DATA = 0x12; LCD_DATA = 0x81;
    LCD_CMD = 0xE8; LCD_DATA = 0x85; LCD_DATA = 0x10; LCD_DATA = 0x7A;
    LCD_CMD = 0xCB; LCD_DATA = 0x39; LCD_DATA = 0x2C; LCD_DATA = 0x00; LCD_DATA = 0x34; LCD_DATA = 0x02;
    LCD_CMD = 0xF7; LCD_DATA = 0x20;
    LCD_CMD = 0xEA; LCD_DATA = 0x00; LCD_DATA = 0x00;
    LCD_CMD = 0xC0; LCD_DATA = 0x1B;
    LCD_CMD = 0xC1; LCD_DATA = 0x01;
    LCD_CMD = 0xC5; LCD_DATA = 0x30; LCD_DATA = 0x30;
    LCD_CMD = 0xC7; LCD_DATA = 0xB7;
    LCD_CMD = 0x36; LCD_DATA = 0x68;
    LCD_CMD = 0x3A; LCD_DATA = 0x55;
    LCD_CMD = 0xB1; LCD_DATA = 0x00; LCD_DATA = 0x1A;
    LCD_CMD = 0xB6; LCD_DATA = 0x0A; LCD_DATA = 0xA2;
    LCD_CMD = 0xF2; LCD_DATA = 0x00;
    LCD_CMD = 0x26; LCD_DATA = 0x01;
    LCD_CMD = 0x11;
    HAL_Delay(120);
    fill(0, 0, W, H / 2U, WHITE);
    fill(0, H / 2U, W, H / 2U, BLUE);
    fill(64, 60, 192, 40, GREEN);
    band("USART Clock + DHT11 Monitor", 0, 25, W, 9, 14, true, INK, WHITE);
    LCD_CMD = 0x29;
}

void Display_Update(const ClockTime *t, bool synced, const DhtSample *s,
                    bool valid, DhtResult status)
{
    static bool ready, last_synced, last_valid;
    static ClockTime last_time;
    static DhtSample last_sample;
    static DhtResult last_status;
    static const char *const statuses[] = {
        "DHT11: WARMING UP", "DHT11: OK", "DHT11: ERR TIMEOUT",
        "DHT11: ERR TIMING", "DHT11: ERR CHECKSUM", "DHT11: ERR DEBUG PAUSE",
        "DHT11: ERR START LATE", "DHT11: ERR BUS LOW", "DHT11: ERR RANGE"
    };
    char text[40];
    unsigned temp;
    bool time_start = !ready || synced != last_synced;

    if (time_start)
        band(synced ? "Initialized by PC" : "UNSYNCED: Local baseline", 0, 44, W, 9, 12, true, INK, WHITE);
    if (time_start || t->hour != last_time.hour || t->minute != last_time.minute ||
        t->second != last_time.second) {
        (void)snprintf(text, sizeof text, "%02u:%02u:%02u",
                                  (unsigned)t->hour, (unsigned)t->minute, (unsigned)t->second);
        band(text, 64, 63, 192, 22, 34, true, RED, GREEN);
    }
    if (time_start || t->year != last_time.year || t->month != last_time.month ||
        t->day != last_time.day || t->weekday != last_time.weekday) {
        (void)snprintf(text, sizeof text, "%04u-%02u-%02u  %s",
                                  2000U + t->year, (unsigned)t->month, (unsigned)t->day,
                                  weekday[t->weekday - 1U]);
        band(text, 0, 104, W, 12, 14, true, INK, WHITE);
    }
    if (!ready || valid != last_valid || s->temp_x10 != last_sample.temp_x10) {
        temp = (unsigned)(s->temp_x10 < 0 ? -s->temp_x10 : s->temp_x10);
        if (valid) (void)snprintf(text, sizeof text, "Temp: %s%u.%u C",
                                  s->temp_x10 < 0 ? "-" : "", temp / 10U, temp % 10U);
        band(valid ? text : "Temp: --.- C", 0, 128, W, 17, 21, false, WHITE, BLUE);
    }
    if (!ready || valid != last_valid || s->humi_x10 != last_sample.humi_x10) {
        if (valid) (void)snprintf(text, sizeof text, "Humi: %u.%u %%RH",
                                  s->humi_x10 / 10U, s->humi_x10 % 10U);
        band(valid ? text : "Humi: --.- %RH", 0, 154, W, 17, 21, false, WHITE, BLUE);
    }
    if (!ready || status != last_status || valid != last_valid) {
        band((valid && status != DHT_OK) ? "Last valid reading" : "",
             0, 192, W, 10, 12, false, YELLOW, BLUE);
        band(statuses[status], 0, 213, W, 12, 14, false,
             status == DHT_OK || status == DHT_WAITING ? WHITE : YELLOW, BLUE);
    }
    ready = true;
    last_time = *t;
    last_synced = synced;
    last_valid = valid;
    last_sample = *s;
    last_status = status;
}
