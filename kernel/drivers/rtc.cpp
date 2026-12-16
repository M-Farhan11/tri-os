#include "rtc.h"
#include "cpu.h"
#include "ports.h"

namespace {
constexpr uint16_t CMOS_ADDR = 0x70;
constexpr uint16_t CMOS_DATA = 0x71;
int tz_offset_min = 0;

uint8_t read_cmos(uint8_t reg) {
    outb(CMOS_ADDR, reg);
    return inb(CMOS_DATA);
}

bool update_in_progress() { return (read_cmos(0x0A) & 0x80) != 0; }

uint8_t from_bcd(uint8_t val) { return static_cast<uint8_t>((val & 0x0F) + ((val >> 4) * 10)); }
}  // namespace

void rtc_init() {}

DateTime rtc_now() {
    InterruptLock lock;
    while (update_in_progress()) {}
    uint8_t sec = read_cmos(0x00);
    uint8_t min = read_cmos(0x02);
    uint8_t hr  = read_cmos(0x04);
    uint8_t day = read_cmos(0x07);
    uint8_t mon = read_cmos(0x08);
    uint8_t yr  = read_cmos(0x09);
    uint8_t reg_b = read_cmos(0x0B);

    if (!(reg_b & 0x04)) {
        sec = from_bcd(sec);
        min = from_bcd(min);
        hr = from_bcd(static_cast<uint8_t>(hr & 0x7F)) | (hr & 0x80);
        day = from_bcd(day);
        mon = from_bcd(mon);
        yr = from_bcd(yr);
    }
    if (!(reg_b & 0x02) && (hr & 0x80)) {
        hr = static_cast<uint8_t>(((hr & 0x7F) + 12) % 24);
    }

    int total_min = static_cast<int>(hr) * 60 + static_cast<int>(min) + tz_offset_min;
    int day_adj = 0;
    while (total_min < 0) { total_min += 1440; day_adj--; }
    while (total_min >= 1440) { total_min -= 1440; day_adj++; }
    int d = static_cast<int>(day) + day_adj;
    if (d < 1) d = 1;
    if (d > 31) d = 31;

    return {
        static_cast<uint16_t>(2000 + yr),
        mon ? mon : static_cast<uint8_t>(1),
        static_cast<uint8_t>(d),
        static_cast<uint8_t>(total_min / 60),
        static_cast<uint8_t>(total_min % 60),
        sec,
    };
}

void rtc_set_tz_offset_minutes(int minutes) { tz_offset_min = minutes; }
int rtc_tz_offset_minutes() { return tz_offset_min; }
