#include "clock_view.h"

#include <cstring>

LV_FONT_DECLARE(clock_font_digits);

namespace {
void SetText(lv_obj_t* label, const std::string& text) {
    if (std::strcmp(lv_label_get_text(label), text.c_str()) != 0) {
        lv_label_set_text(label, text.c_str());
    }
}
}  // namespace

void ClockView::Create(lv_obj_t* screen, lv_obj_t* below) {
    root_ = lv_obj_create(screen);
    lv_obj_remove_style_all(root_);
    lv_obj_set_size(root_, LV_PCT(100), LV_PCT(100));
    lv_obj_remove_flag(root_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_to_index(root_, lv_obj_get_index(below) + 1);

    time_label_ = lv_label_create(root_);
    lv_obj_set_style_text_font(time_label_, &clock_font_digits, 0);
    lv_label_set_text(time_label_, "");
    lv_obj_align(time_label_, LV_ALIGN_TOP_MID, 0, 32);

    date_label_ = lv_label_create(root_);
    lv_label_set_text(date_label_, "");
    lv_obj_align(date_label_, LV_ALIGN_TOP_MID, 0, 107);

    climate_label_ = lv_label_create(root_);
    lv_label_set_text(climate_label_, "");
    lv_obj_align(climate_label_, LV_ALIGN_TOP_MID, 0, 134);

    footer_label_ = lv_label_create(root_);
    lv_label_set_text(footer_label_, "");
    lv_obj_set_width(footer_label_, LV_PCT(96));
    lv_label_set_long_mode(footer_label_, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(footer_label_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_pad_ver(footer_label_, 4, 0);
    lv_obj_align(footer_label_, LV_ALIGN_BOTTOM_MID, 0, -2);
}

void ClockView::SetVisible(bool visible) {
    if (root_ == nullptr || visible == visible_) {
        return;
    }
    visible_ = visible;
    if (visible) {
        lv_obj_remove_flag(root_, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);
    }
}

void ClockView::Update(const std::string& time, const std::string& date, const std::string& climate,
                       const std::string& footer, bool highlight) {
    if (root_ == nullptr) {
        return;
    }
    SetText(time_label_, time);
    SetText(date_label_, date);
    SetText(climate_label_, climate);
    SetText(footer_label_, footer);
    if (highlight != highlight_) {
        highlight_ = highlight;
        if (highlight) {
            // Swap the current theme colours so the notice reads in light and dark.
            lv_obj_t* screen = lv_obj_get_parent(root_);
            lv_obj_set_style_bg_opa(footer_label_, LV_OPA_COVER, 0);
            lv_obj_set_style_bg_color(footer_label_,
                                      lv_obj_get_style_text_color(screen, LV_PART_MAIN), 0);
            lv_obj_set_style_text_color(footer_label_,
                                        lv_obj_get_style_bg_color(screen, LV_PART_MAIN), 0);
        } else {
            lv_obj_set_style_bg_opa(footer_label_, LV_OPA_TRANSP, 0);
            lv_obj_remove_local_style_prop(footer_label_, LV_STYLE_TEXT_COLOR, 0);
        }
    }
}
