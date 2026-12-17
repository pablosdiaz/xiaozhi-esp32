#pragma once

#include <esp_timer.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>

#include "alarm_schedule.h"

class CustomLcdDisplay;

// Wake-up alarm set by voice through MCP tools. It runs on the device, so it also rings
// without network. All state belongs to the main task except `ringing_`.
class AlarmClock {
public:
    // `may_ring` can hold a due alarm for a moment.
    void Initialize(CustomLcdDisplay* display, std::function<bool()> may_ring);
    // Safe from any task, e.g. a button callback. Returns false when nothing was ringing.
    bool StopRinging();
    bool IsRinging() const { return ringing_; }

private:
    CustomLcdDisplay* display_ = nullptr;
    std::function<bool()> may_ring_;
    esp_timer_handle_t timer_ = nullptr;
    std::atomic<bool> tick_pending_ = false;
    std::atomic<bool> ringing_ = false;

    bool loaded_ = false;
    int hour_ = 7;
    int minute_ = 0;
    alarm_schedule::Repeat repeat_ = alarm_schedule::Repeat::kOnce;
    int64_t next_ = 0;    // 0 = no alarm
    int64_t snooze_ = 0;  // 0 = not snoozed

    int64_t ring_started_us_ = 0;
    int previous_volume_ = -1;

    void RegisterTools();
    void Tick();
    void Load(int64_t now);
    void Save();
    void StartRinging(int64_t now);
    void FinishRinging(bool silence);
    void UpdateDisplay();
    std::string Describe(int64_t now) const;
};
