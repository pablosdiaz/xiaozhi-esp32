#pragma once

#include <driver/i2c_master.h>
#include <esp_timer.h>

#include <atomic>
#include <optional>

#include "climate_math.h"

class CustomLcdDisplay;

// On-board SHTC3: shows room temperature and humidity under the clock and answers by voice.
// Everything runs on the main task. A missing or failing sensor never stops the assistant.
class ClimateSensor {
public:
    void Initialize(i2c_master_bus_handle_t bus, CustomLcdDisplay* display);

private:
    CustomLcdDisplay* display_ = nullptr;
    i2c_master_dev_handle_t device_ = nullptr;
    esp_timer_handle_t timer_ = nullptr;
    std::atomic<bool> update_pending_ = false;
    int failures_ = 0;
    bool shown_ = false;
    int shown_temperature_ = 0;
    int shown_humidity_ = 0;

    void RegisterTools();
    bool Send(uint16_t command);
    std::optional<climate_math::Climate> Measure();
    std::optional<climate_math::Climate> Read();
    void Update();
};
