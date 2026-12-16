#pragma once

#include <lvgl.h>

#include <string>

// Large clock shown while the assistant is idle. Plain LVGL: the caller holds the display lock.
class ClockView {
public:
    // Inserted right above `below` so the bars and the low battery popup stay on top.
    void Create(lv_obj_t* screen, lv_obj_t* below);
    void SetVisible(bool visible);
    bool visible() const { return visible_; }
    // Touches only what changed: every invalidation costs an e-paper refresh.
    void Update(const std::string& time, const std::string& date, const std::string& climate,
                const std::string& footer, bool highlight);

private:
    lv_obj_t* root_ = nullptr;
    lv_obj_t* time_label_ = nullptr;
    lv_obj_t* date_label_ = nullptr;
    lv_obj_t* climate_label_ = nullptr;
    lv_obj_t* footer_label_ = nullptr;
    bool visible_ = false;
    bool highlight_ = false;
};
