#ifndef RTC_H
#define RTC_H

#include <stdint.h>

enum { RTC_VRAM = 1, RTC_SOUND = 2, RTC_RAM = 4, RTC_GTE = 8 };

extern uint32_t gte_warp;

void rtc_strike(int targets, int intensity, uint32_t seed);

#endif
