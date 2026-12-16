// PC Speaker audio driver (PIT channel 2 + port 0x61).
#pragma once
#include <stdint.h>

void audio_beep(uint32_t freq_hz, uint32_t duration_ms);
void audio_set_muted(bool muted);
bool audio_is_muted();
void audio_set_volume(int percent);  // 0..100 (non-zero plays speaker tones)
int audio_volume();
