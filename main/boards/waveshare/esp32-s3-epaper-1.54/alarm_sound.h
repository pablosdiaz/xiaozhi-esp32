#pragma once

#include <cstddef>
#include <cstdint>

// Alarm tone: Ogg Opus, 16 kHz mono, 60 ms frames. Keep it under 1.2 s (the decode queue size),
// because PlaySound() blocks the main loop while the queue is full.
extern const uint8_t alarm_sound_ogg[];
extern const size_t alarm_sound_ogg_size;
