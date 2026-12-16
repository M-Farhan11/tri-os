#include "audio.h"
#include "ports.h"
#include "timer.h"

namespace {
bool muted = false;
int volume_pct = 80;
}

void audio_beep(uint32_t freq_hz, uint32_t duration_ms) {
    if (muted || volume_pct <= 0 || freq_hz < 20 || freq_hz > 20000) return;
    uint32_t div = 1193182u / freq_hz;
    outb(0x43, 0xB6);
    outb(0x42, static_cast<uint8_t>(div & 0xFF));
    outb(0x42, static_cast<uint8_t>((div >> 8) & 0xFF));

    uint8_t tmp = inb(0x61);
    if ((tmp & 3) != 3) outb(0x61, tmp | 3);

    uint32_t ticks = (duration_ms * TIMER_HZ) / 1000;
    if (ticks == 0) ticks = 1;
    uint32_t end = timer_ticks() + ticks;
    while (static_cast<int32_t>(timer_ticks() - end) < 0) {}

    outb(0x61, static_cast<uint8_t>(inb(0x61) & 0xFC));
}

void audio_set_muted(bool m) { muted = m; }
bool audio_is_muted() { return muted; }
void audio_set_volume(int percent) {
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    volume_pct = percent;
}
int audio_volume() { return volume_pct; }
