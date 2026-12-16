// CMOS Real-Time Clock driver (ports 0x70 / 0x71).
#pragma once
#include <stdint.h>

struct DateTime {
    uint16_t year;
    uint8_t month, day;
    uint8_t hour, minute, second;
};

void rtc_init();
DateTime rtc_now();
void rtc_set_tz_offset_minutes(int minutes);
int rtc_tz_offset_minutes();
