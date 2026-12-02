#ifndef DHT_FRAME_H
#define DHT_FRAME_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    DHT_WAITING, DHT_OK, DHT_TIMEOUT, DHT_PULSE, DHT_CHECKSUM,
    DHT_DEBUG_PAUSE, DHT_START_LATE, DHT_BUS_LOW, DHT_RANGE
} DhtResult;

typedef struct {
    uint32_t edge_us;
    uint8_t phase, bits, bytes[5];
} DhtFrame;

typedef struct {
    int16_t temp_x10;
    uint16_t humi_x10;
} DhtSample;

void DhtFrame_Start(DhtFrame *f, uint32_t release_us);
DhtResult DhtFrame_Edge(DhtFrame *f, uint32_t now_us, bool high);
bool DhtFrame_Expired(const DhtFrame *f, uint32_t now_us);
DhtResult DhtFrame_Decode(const uint8_t data[5], DhtSample *sample);

#endif
