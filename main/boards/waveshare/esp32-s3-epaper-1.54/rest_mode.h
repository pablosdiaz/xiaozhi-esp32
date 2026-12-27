#pragma once

#include <esp_timer.h>

#include <cstdint>
#include <functional>

#include "rest_policy.h"

class CustomLcdDisplay;
class TelegramMessenger;

// Saves battery: a few seconds after a conversation it turns off the Wi-Fi and the wake word, and
// the BOOT button brings them back. The clock and the alarm keep working. Every few minutes it
// connects for a moment to look for Telegram messages. Everything runs on the main task.
class RestMode {
public:
    // `is_busy` tells whether another feature of the board needs the device awake.
    void Initialize(CustomLcdDisplay* display, TelegramMessenger* telegram,
                    std::function<bool()> is_busy);
    // The user wants to talk. Returns false if the device is awake and can do it right now.
    bool Press();

private:
    CustomLcdDisplay* display_ = nullptr;
    TelegramMessenger* telegram_ = nullptr;
    std::function<bool()> is_busy_;
    esp_timer_handle_t timer_ = nullptr;
    RestPolicy policy_;
    bool enabled_ = true;
    uint32_t polls_before_check_ = 0;
    int64_t beep_until_us_ = 0;  // Beep when the assistant starts listening, until this time

    void Tick();
    void StopWifi();
};
