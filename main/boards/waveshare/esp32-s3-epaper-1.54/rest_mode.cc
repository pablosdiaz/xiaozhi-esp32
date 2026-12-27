#include "rest_mode.h"

#include <esp_log.h>

#include "application.h"
#include "assets/lang_config.h"
#include "custom_lcd_display.h"
#include "mcp_server.h"
#include "settings.h"
#include "telegram_messenger.h"
#include "wifi_manager.h"

#define TAG "RestMode"

namespace {
constexpr uint64_t kTickUs = 250 * 1000;
constexpr int64_t kBeepUs = 20LL * 1000 * 1000;
}  // namespace

void RestMode::Initialize(CustomLcdDisplay* display, TelegramMessenger* telegram,
                          std::function<bool()> is_busy) {
    display_ = display;
    telegram_ = telegram;
    is_busy_ = std::move(is_busy);
    enabled_ = Settings("rest").GetBool("enabled", true);

    const esp_timer_create_args_t args = {
        .callback =
            [](void* arg) {
                auto self = static_cast<RestMode*>(arg);
                Application::GetInstance().Schedule([self]() { self->Tick(); });
            },
        .arg = this,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "rest_mode",
        .skip_unhandled_events = true,
    };
    ESP_ERROR_CHECK(esp_timer_create(&args, &timer_));
    ESP_ERROR_CHECK(esp_timer_start_periodic(timer_, kTickUs));

    McpServer::GetInstance().AddTool(
        "self.power.set_saving",
        "Activa o desactiva el ahorro de batería. Con el ahorro, el asistente apaga el wifi al "
        "terminar de hablar, se despierta con el botón y revisa los mensajes de Telegram cada 5 "
        "minutos. Sin el ahorro, escucha siempre y los mensajes llegan en el momento, pero la "
        "batería dura menos. Usala solo si el usuario lo pide.",
        PropertyList({Property("enabled", kPropertyTypeBoolean)}),
        [this](const PropertyList& properties) -> ToolResult {
            enabled_ = properties["enabled"].value<bool>();
            Settings("rest", true).SetBool("enabled", enabled_);
            return ReturnValue(std::string(enabled_ ? "Ahorro de batería activado."
                                                    : "Ahorro de batería desactivado."));
        });
}

bool RestMode::Press() {
    if (!policy_.Press()) {
        return false;
    }
    // Connecting takes a few seconds: let the user know that the button worked
    Application::GetInstance().PlaySound(Lang::Sounds::OGG_POPUP);
    return true;
}

void RestMode::StopWifi() {
    // Without the wake word the audio service turns off the microphone by itself
    Application::GetInstance().GetAudioService().EnableWakeWordDetection(false);
    WifiManager::GetInstance().StopStation();
}

void RestMode::Tick() {
    auto& app = Application::GetInstance();
    const int64_t now = esp_timer_get_time();

    if (beep_until_us_ != 0) {
        if (app.GetDeviceState() == kDeviceStateListening) {
            app.PlaySound(Lang::Sounds::OGG_POPUP);
            beep_until_us_ = 0;
        } else if (now > beep_until_us_) {
            beep_until_us_ = 0;
        }
    }

    if (app.GetDeviceState() == kDeviceStateIdle) {
        telegram_->CloseSendConnection();
    }

    auto& wifi = WifiManager::GetInstance();
    const RestPolicy::Input input = {
        .enabled = enabled_,
        .busy = !app.CanEnterSleepMode() || telegram_->IsBusy() || is_busy_(),
        .connected = wifi.IsConnected(),
        .network_in_use = telegram_->IsPolling(),
        .wants_checks = telegram_->IsConfigured(),
        .checked = telegram_->poll_count() != polls_before_check_,
    };
    switch (policy_.Update(input, now / 1000)) {
        case RestPolicy::Action::kNone:
            break;
        case RestPolicy::Action::kPauseNetwork:
            telegram_->SetPolling(TelegramMessenger::Polling::kPaused);
            break;
        case RestPolicy::Action::kResumeNetwork:
            telegram_->SetPolling(TelegramMessenger::Polling::kContinuous);
            break;
        case RestPolicy::Action::kStopWifi:
            ESP_LOGI(TAG, "Resting");
            StopWifi();
            break;
        case RestPolicy::Action::kStartWifi:
            ESP_LOGI(TAG, "Connecting");
            wifi.StartStation();
            break;
        case RestPolicy::Action::kCheck:
            polls_before_check_ = telegram_->poll_count();
            telegram_->SetPolling(TelegramMessenger::Polling::kQuick);
            break;
        case RestPolicy::Action::kStartChat:
            telegram_->SetPolling(TelegramMessenger::Polling::kContinuous);
            beep_until_us_ = now + kBeepUs;
            app.ToggleChatState();
            break;
        case RestPolicy::Action::kReportNoWifi:
            StopWifi();
            display_->ShowNotification("Sin wifi", 10000);
            app.PlaySound(Lang::Sounds::OGG_EXCLAMATION);
            break;
    }
}
