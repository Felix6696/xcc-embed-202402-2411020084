#ifndef DHT_SENSOR_H
#define DHT_SENSOR_H

#include "dht_frame.h"

#define DHT_LOG_SIZE 16U

typedef enum { DHT_STANDALONE, DHT_DEBUG_ATTACHED, DHT_HALT_DETECTED } DhtContext;
typedef struct {
    uint32_t tick_ms, halt_gap_us;
    DhtResult result;
    DhtContext context;
    uint8_t bits;
} DhtLogEntry;

typedef struct {
    uint32_t attempts, ok, standalone_errors, standalone_streak;
    uint32_t debug_attached_errors, debug_pauses;
    uint32_t log_total;  /* Next index = log_total % DHT_LOG_SIZE. */
    DhtLogEntry log[DHT_LOG_SIZE];
} DhtDiagnostics;

extern volatile DhtDiagnostics dht_diag;
void Dht_Init(void);
bool Dht_Poll(void);   /* true while a transaction is in progress */
void Dht_OnEdge(void);
DhtResult Dht_Get(DhtSample *sample, bool *has_sample);

#endif
