#include "alarm_clock.h"

#include <esp_log.h>

#include <algorithm>
#include <ctime>
#include <expected>

#include "alarm_sound.h"
#include "application.h"
#include "audio_codec.h"
#include "board.h"
#include "custom_lcd_display.h"
#include "mcp_server.h"
#include "settings.h"

#define TAG "AlarmClock"

using namespace alarm_schedule;

namespace {
constexpr int64_t kRingDurationUs = 5LL * 60 * 1000 * 1000;
// After a power cut, an alarm this recent still rings; an older one is dropped.
constexpr int64_t kMissedGraceSeconds = 10 * 60;
constexpr int kMinimumRingVolume = 80;
constexpr const char* kNotSynchronized =
    "El reloj todavía no tiene la hora. Hace falta conexión a internet al encender.";

std::string_view AlarmSound() {
    return {reinterpret_cast<const char*>(alarm_sound_ogg), alarm_sound_ogg_size};
}
}  // namespace

void AlarmClock::Initialize(CustomLcdDisplay* display, std::function<bool()> may_ring) {
    display_ = display;
    may_ring_ = std::move(may_ring);
    RegisterTools();

    esp_timer_create_args_t args = {
        .callback =
            [](void* arg) {
                auto self = static_cast<AlarmClock*>(arg);
                // Never queue more than one tick while the main loop is busy.
                if (!self->tick_pending_.exchange(true)) {
                    Application::GetInstance().Schedule([self]() {
                        self->tick_pending_ = false;
                        self->Tick();
                    });
                }
            },
        .arg = this,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "alarm_clock",
        .skip_unhandled_events = true,
    };
    ESP_ERROR_CHECK(esp_timer_create(&args, &timer_));
    ESP_ERROR_CHECK(esp_timer_start_periodic(timer_, 1000 * 1000));
}

bool AlarmClock::StopRinging() {
    if (!ringing_.exchange(false)) {
        return false;
    }
    Application::GetInstance().Schedule([this]() { FinishRinging(true); });
    return true;
}

void AlarmClock::Load(int64_t now) {
    loaded_ = true;
    Settings settings("alarm");
    hour_ = std::clamp<int>(settings.GetInt("hour", 7), 0, 23);
    minute_ = std::clamp<int>(settings.GetInt("minute", 0), 0, 59);
    repeat_ = static_cast<Repeat>(std::clamp<int>(settings.GetInt("repeat", 0), 0, 3));
    next_ = settings.GetInt("next", 0);
    snooze_ = settings.GetInt("snooze", 0);

    bool changed = false;
    if (next_ != 0 && now - next_ > kMissedGraceSeconds) {
        ESP_LOGW(TAG, "Alarm missed while the device was off");
        next_ = repeat_ == Repeat::kOnce ? 0 : NextOccurrence(now, hour_, minute_, repeat_);
        changed = true;
    }
    if (snooze_ != 0 && now - snooze_ > kMissedGraceSeconds) {
        snooze_ = 0;
        changed = true;
    }
    if (changed) {
        Save();
    }
    UpdateDisplay();
}

void AlarmClock::Save() {
    Settings settings("alarm", true);
    settings.SetInt("hour", hour_);
    settings.SetInt("minute", minute_);
    settings.SetInt("repeat", static_cast<int>(repeat_));
    settings.SetInt("next", static_cast<int32_t>(next_));
    settings.SetInt("snooze", static_cast<int32_t>(snooze_));
}

void AlarmClock::Tick() {
    const int64_t now = time(nullptr);
    if (now < kFirstValidTime) {
        return;
    }
    if (!loaded_) {
        Load(now);
    }

    auto& app = Application::GetInstance();
    const bool idle = app.GetDeviceState() == kDeviceStateIdle;

    if (ringing_) {
        if (!idle) {
            // The user started talking: the conversation owns the speaker now.
            if (ringing_.exchange(false)) {
                FinishRinging(false);
            }
        } else if (esp_timer_get_time() - ring_started_us_ > kRingDurationUs) {
            if (ringing_.exchange(false)) {
                FinishRinging(true);
            }
        } else if (app.GetAudioService().IsPlaybackIdle()) {
            app.PlaySound(AlarmSound());
        }
        return;
    }

    // An alarm that falls due during a conversation waits for it to end.
    const bool due = (next_ != 0 && now >= next_) || (snooze_ != 0 && now >= snooze_);
    if (due && idle && may_ring_()) {
        StartRinging(now);
    }
}

void AlarmClock::StartRinging(int64_t now) {
    ESP_LOGI(TAG, "Ringing");
    if (next_ != 0 && now >= next_) {
        next_ = repeat_ == Repeat::kOnce ? 0 : NextOccurrence(now, hour_, minute_, repeat_);
    }
    snooze_ = 0;
    Save();

    auto codec = Board::GetInstance().GetAudioCodec();
    previous_volume_ = -1;
    if (codec->output_volume() < kMinimumRingVolume) {
        previous_volume_ = codec->output_volume();
        codec->SetOutputVolume(kMinimumRingVolume);
    }
    ring_started_us_ = esp_timer_get_time();
    ringing_ = true;
    UpdateDisplay();
    Application::GetInstance().PlaySound(AlarmSound());
}

void AlarmClock::FinishRinging(bool silence) {
    if (silence && Application::GetInstance().GetDeviceState() == kDeviceStateIdle) {
        Application::GetInstance().GetAudioService().ResetDecoder();
    }
    auto codec = Board::GetInstance().GetAudioCodec();
    if (previous_volume_ >= 0 && codec->output_volume() == kMinimumRingVolume) {
        codec->SetOutputVolume(previous_volume_);
    }
    previous_volume_ = -1;
    UpdateDisplay();
}

void AlarmClock::UpdateDisplay() {
    if (ringing_) {
        display_->SetClockFooter("¡A despertar!", true);
    } else if (snooze_ != 0) {
        display_->SetClockFooter("Suena " + TimeText(snooze_), false);
    } else if (next_ != 0) {
        display_->SetClockFooter("Alarma " + TimeText(next_), false);
    } else {
        display_->SetClockFooter("", false);
    }
}

std::string AlarmClock::Describe(int64_t now) const {
    std::string text;
    if (next_ != 0) {
        const int64_t minutes = (next_ - now + 59) / 60;
        text = "Alarma: " + DayText(now, next_) + " a las " + TimeText(next_) + ", " +
               RepeatText(repeat_) + ". Faltan " + std::to_string(minutes / 60) + " h " +
               std::to_string(minutes % 60) + " min.";
    } else {
        text = "No hay ninguna alarma fijada.";
    }
    if (snooze_ != 0) {
        text += " Pospuesta: vuelve a sonar a las " + TimeText(snooze_) + ".";
    }
    return text;
}

void AlarmClock::RegisterTools() {
    auto& server = McpServer::GetInstance();

    server.AddTool(
        "self.alarm.set",
        "Fija la alarma para despertar al usuario. Reemplaza la alarma anterior.\n"
        "`hour` y `minute` son hora local de 24 horas. Si dice 'despertame a las 7' sin aclarar, "
        "es de la mañana.\n"
        "`repeat`: `once` (una vez, por defecto), `daily` (todos los días), `weekdays` (lunes a "
        "viernes) o `weekends` (sábado y domingo).\n"
        "Para una hora relativa ('en dos horas') llamá antes a `self.alarm.get`.\n"
        "Después confirmá en voz alta el día y la hora que devuelve esta herramienta.",
        PropertyList({Property("hour", kPropertyTypeInteger, 0, 23),
                      Property("minute", kPropertyTypeInteger, 0, 0, 59),
                      Property("repeat", kPropertyTypeString, std::string("once"))}),
        [this](const PropertyList& properties) -> ToolResult {
            const int64_t now = time(nullptr);
            if (now < kFirstValidTime) {
                return std::unexpected(std::string(kNotSynchronized));
            }
            const auto repeat = ParseRepeat(properties["repeat"].value<std::string>());
            if (!repeat) {
                return std::unexpected(
                    std::string("repeat debe ser once, daily, weekdays o weekends"));
            }
            loaded_ = true;
            hour_ = properties["hour"].value<int>();
            minute_ = properties["minute"].value<int>();
            repeat_ = *repeat;
            next_ = NextOccurrence(now, hour_, minute_, repeat_);
            snooze_ = 0;
            Save();
            UpdateDisplay();
            return ReturnValue(Describe(now));
        });

    server.AddTool(
        "self.alarm.get",
        "Devuelve la fecha y la hora local del aparato y la alarma fijada. Usala cuando el "
        "usuario pregunte qué hora es, qué día es o a qué hora suena la alarma.",
        PropertyList(), [this](const PropertyList&) -> ToolResult {
            const time_t now = time(nullptr);
            if (now < kFirstValidTime) {
                return std::unexpected(std::string(kNotSynchronized));
            }
            if (!loaded_) {
                Load(now);
            }
            struct tm local;
            localtime_r(&now, &local);
            char date[16];
            strftime(date, sizeof(date), "%d/%m/%Y", &local);
            return ReturnValue(std::string("Ahora: ") + WeekdayName(Weekday(now)) + " " + date +
                               ", " + TimeText(now) + ". " + Describe(now));
        });

    server.AddTool("self.alarm.cancel",
                   "Cancela la alarma y también la que esté pospuesta. Usala cuando el usuario "
                   "pida borrar o desactivar la alarma.",
                   PropertyList(), [this](const PropertyList&) -> ToolResult {
                       loaded_ = true;
                       next_ = 0;
                       snooze_ = 0;
                       Save();
                       UpdateDisplay();
                       return ReturnValue(std::string("Alarma cancelada."));
                   });

    server.AddTool(
        "self.alarm.snooze",
        "Vuelve a hacer sonar la alarma dentro de unos minutos, sin cambiar la alarma fijada. "
        "Usala cuando el usuario diga 'cinco minutos más' o 'posponé la alarma'.",
        PropertyList({Property("minutes", kPropertyTypeInteger, 5, 1, 60)}),
        [this](const PropertyList& properties) -> ToolResult {
            const int64_t now = time(nullptr);
            if (now < kFirstValidTime) {
                return std::unexpected(std::string(kNotSynchronized));
            }
            if (!loaded_) {
                Load(now);
            }
            snooze_ = now + properties["minutes"].value<int>() * 60;
            Save();
            UpdateDisplay();
            return ReturnValue("La alarma vuelve a sonar a las " + TimeText(snooze_) + ".");
        });
}
