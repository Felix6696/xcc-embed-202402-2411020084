#ifndef CLOCK_DISPLAY_H
#define CLOCK_DISPLAY_H
#include "clock_protocol.h"
#include "dht_frame.h"

void Display_Init(void);
void Display_Update(const ClockTime *time, bool synced, const DhtSample *sample,
                    bool has_sample, DhtResult status);

#endif
