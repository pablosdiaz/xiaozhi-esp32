#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>

// SHTC3 conversions, kept free of ESP-IDF so they can be tested on the host.
namespace climate_math {

struct Climate {
    float temperature;  // °C
    float humidity;     // %RH
};

inline uint8_t Crc8(const uint8_t* data, size_t length) {
    uint8_t crc = 0xFF;
    for (size_t i = 0; i < length; ++i) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc & 0x80) ? (crc << 1) ^ 0x31 : crc << 1;
        }
    }
    return crc;
}

// Frame: temperature (2 bytes) + CRC, humidity (2 bytes) + CRC.
inline std::optional<Climate> Decode(const uint8_t frame[6]) {
    if (Crc8(frame, 2) != frame[2] || Crc8(frame + 3, 2) != frame[5]) {
        return std::nullopt;
    }
    return Climate{175.0f * (frame[0] << 8 | frame[1]) / 65536.0f - 45.0f,
                   100.0f * (frame[3] << 8 | frame[4]) / 65536.0f};
}

// The board warms its own sensor. Cooler air with the same moisture has a higher relative
// humidity, so both values have to be corrected (Magnus formula).
inline Climate RemoveSelfHeating(const Climate& measured, float offset) {
    auto saturation = [](float t) { return std::exp(17.62f * t / (243.12f + t)); };
    const float temperature = measured.temperature - offset;
    const float humidity =
        measured.humidity * saturation(measured.temperature) / saturation(temperature);
    return {temperature, std::fmin(std::fmax(humidity, 0.0f), 100.0f)};
}

// Whole number for the screen that ignores small wobbles: every change refreshes the e-paper.
inline int Steady(int shown, float value, float margin) {
    return std::fabs(value - shown) > margin ? static_cast<int>(std::lround(value)) : shown;
}

inline std::string Decimal(float value) {
    char text[16];
    std::snprintf(text, sizeof(text), "%.1f", value);
    for (char* c = text; *c; ++c) {
        if (*c == '.')
            *c = ',';
    }
    return text;
}

}  // namespace climate_math
