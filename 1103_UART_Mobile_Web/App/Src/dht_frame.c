#include "dht_frame.h"

/* Edge clock runs at 1 MHz. Allow tolerance for sensor and IRQ latency. */
#define EDGE_TIMEOUT_US 130U
#define BIT_SPLIT_US 45U

enum { REPLY_FALL, REPLY_RISE, REPLY_END, BIT_RISE, BIT_FALL, TAIL_RISE };

void DhtFrame_Start(DhtFrame *f, uint32_t release_us)
{
    *f = (DhtFrame){0};
    f->edge_us = release_us;
}

bool DhtFrame_Expired(const DhtFrame *f, uint32_t now_us)
{
    return now_us - f->edge_us > EDGE_TIMEOUT_US;
}

DhtResult DhtFrame_Edge(DhtFrame *f, uint32_t now_us, bool high)
{
    uint32_t width = now_us - f->edge_us;
    uint8_t index;

    if (width > EDGE_TIMEOUT_US) return DHT_TIMEOUT;
    switch (f->phase) {
    case REPLY_FALL:
        if (high) return DHT_WAITING; /* Our open-drain release rising edge. */
        if (width < 5U || width > 100U) return DHT_PULSE;
        f->phase = REPLY_RISE;
        break;
    case REPLY_RISE:
    case REPLY_END:
        if (high != (f->phase == REPLY_RISE) || width < 55U || width > 115U)
            return DHT_PULSE;
        ++f->phase;
        break;
    case BIT_RISE:
        if (!high || width < 32U || width > 75U) return DHT_PULSE;
        f->phase = BIT_FALL;
        break;
    case BIT_FALL:
        if (high || width < 12U || width > 95U) return DHT_PULSE;
        index = f->bits / 8U;
        f->bytes[index] = (uint8_t)((f->bytes[index] << 1) | (width >= BIT_SPLIT_US));
        f->phase = (++f->bits == 40U) ? TAIL_RISE : BIT_RISE;
        break;
    case TAIL_RISE:
        if (!high || width < 28U || width > 95U) return DHT_PULSE;
        return DHT_OK;
    default:
        return DHT_PULSE;
    }
    f->edge_us = now_us;
    return DHT_WAITING;
}

DhtResult DhtFrame_Decode(const uint8_t data[5], DhtSample *sample)
{
    int16_t t;
    if ((uint8_t)(data[0] + data[1] + data[2] + data[3]) != data[4])
        return DHT_CHECKSUM;

    t = (int16_t)(data[2] * 10U + (data[3] & 0x7FU));
    sample->temp_x10 = (data[3] & 0x80U) ? (int16_t)-t : t;
    sample->humi_x10 = (uint16_t)(data[0] * 10U + data[1]);
    if (sample->temp_x10 < -400 || sample->temp_x10 > 800 ||
        sample->humi_x10 > 1000U) return DHT_RANGE;
    return DHT_OK;
}
