#include "firmware_updater.h"

#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <memory>

#include "application.h"
#include "assets/lang_config.h"
#include "board.h"
#include "mcp_server.h"
#include "update_version.h"
#include "worker_task.h"

#define TAG "FirmwareUpdater"

// Set by the GitHub Actions build: its number and the repository that publishes it.
#ifndef ASISTENTE_VERSION
#define ASISTENTE_VERSION 0
#endif
#ifndef ASISTENTE_REPO
#define ASISTENTE_REPO ""
#endif

namespace {
constexpr int kTimeoutMs = 10000;
constexpr int kMaxRedirects = 5;
constexpr uint64_t kTickUs = 500 * 1000;
constexpr int64_t kMinWaitUs = 3LL * 1000 * 1000;   // Let the assistant start answering
constexpr int64_t kMaxWaitUs = 25LL * 1000 * 1000;  // ...and do not wait forever for it
constexpr int64_t kCloseWaitUs = 15LL * 1000 * 1000;
constexpr const char* kRepository = ASISTENTE_REPO;
}  // namespace

// Follows GitHub's redirects. Returns the final address and, if `body` is given, the start of the
// answer.
std::expected<std::string, std::string> FirmwareUpdater::Resolve(const std::string& start,
                                                                 std::string* body,
                                                                 size_t max_body) {
    auto network = Board::GetInstance().GetNetwork();
    if (network == nullptr) {
        return std::unexpected(std::string("no hay conexión"));
    }
    std::string url = start;
    for (int redirect = 0; redirect <= kMaxRedirects; ++redirect) {
        auto http = network->CreateHttp(4);
        http->SetTimeout(kTimeoutMs);
        http->SetHeader("User-Agent", "XiaoZhi-ESP32");
        if (!http->Open("GET", url)) {
            return std::unexpected(std::string("no hay conexión con GitHub"));
        }
        const auto status = http->GetStatusCode();
        if (!status) {
            return std::unexpected(std::string("GitHub no responde"));
        }
        if (*status >= 300 && *status < 400) {
            const std::string location = http->GetResponseHeader("Location");
            http->Close();
            if (!update_version::IsSafeRedirect(location)) {
                return std::unexpected(std::string("GitHub respondió una dirección rara"));
            }
            url = location;
            continue;
        }
        if (*status == 404) {
            http->Close();
            return std::unexpected(std::string("todavía no hay ninguna versión publicada"));
        }
        if (*status != 200) {
            http->Close();
            return std::unexpected("GitHub respondió con el error " + std::to_string(*status));
        }
        if (body != nullptr) {
            body->assign(max_body, '\0');
            size_t total = 0;
            while (total < max_body) {
                const auto count = http->Read(body->data() + total, max_body - total);
                if (!count || *count <= 0) {
                    break;
                }
                total += *count;
            }
            body->resize(total);
        }
        http->Close();
        return url;
    }
    return std::unexpected(std::string("demasiadas redirecciones"));
}

void FirmwareUpdater::Initialize() {
    const esp_timer_create_args_t args = {
        .callback =
            [](void* arg) {
                auto self = static_cast<FirmwareUpdater*>(arg);
                Application::GetInstance().Schedule([self]() { self->Tick(); });
            },
        .arg = this,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "fw_update",
        .skip_unhandled_events = true,
    };
    ESP_ERROR_CHECK(esp_timer_create(&args, &timer_));
    ESP_LOGI(TAG, "Version %d from %s", ASISTENTE_VERSION, kRepository);

    McpServer::GetInstance().AddTool(
        "self.firmware.update",
        "Actualiza el programa del asistente por wifi a la última versión publicada. Usala cuando "
        "el usuario diga 'actualizate' o pregunte si hay una versión nueva o cuál tiene. Con "
        "`only_check` solo informa, sin instalar. La configuración se conserva. Si instala, decí "
        "en "
        "una frase que se va a reiniciar en uno o dos minutos y que no lo desenchufen.",
        PropertyList({Property("only_check", kPropertyTypeBoolean, false)}),
        [this](const PropertyList& properties) -> ToolResult {
            if (busy_) {
                return std::unexpected(std::string("Ya se está actualizando."));
            }
            if (ASISTENTE_VERSION == 0 || kRepository[0] == '\0') {
                return std::unexpected(std::string(
                    "Esta versión no se compiló en GitHub, así que no se puede actualizar sola. "
                    "Hay que instalar una vez por cable una versión nueva."));
            }
            std::expected<std::string, std::string> found;
            std::string text;
            if (!RunInWorkerTask("fw_check", [&]() {
                    found =
                        Resolve(update_version::LatestUrl(kRepository, "version.txt"), &text, 32);
                })) {
                return std::unexpected(std::string("No hay memoria para buscar la versión."));
            }
            if (!found) {
                return std::unexpected("No se pudo buscar la versión nueva: " + found.error() +
                                       ".");
            }
            const auto latest = update_version::Parse(text);
            if (!latest) {
                return std::unexpected(std::string("La versión publicada no se entiende."));
            }
            const std::string current = "Tiene la versión " + std::to_string(ASISTENTE_VERSION);
            if (*latest <= ASISTENTE_VERSION) {
                return ReturnValue(current + ", que es la última.");
            }
            if (properties["only_check"].value<bool>()) {
                return ReturnValue(current + " y hay una nueva, la " + std::to_string(*latest) +
                                   ". Para instalarla, el usuario puede decir 'actualizate'.");
            }
            busy_ = true;
            pending_version_ = *latest;
            requested_at_us_ = esp_timer_get_time();
            spoke_ = false;
            closing_ = false;
            esp_timer_start_periodic(timer_, kTickUs);
            return ReturnValue(current + ". Instalando la versión " + std::to_string(*latest) +
                               ": se reinicia sola en uno o dos minutos.");
        });
}

// Starts once the assistant said that it is updating, after closing the conversation: the
// firmware can only be replaced from the idle state.
void FirmwareUpdater::Tick() {
    auto& app = Application::GetInstance();
    const auto state = app.GetDeviceState();
    const int64_t waited = esp_timer_get_time() - requested_at_us_;
    spoke_ = spoke_ || state == kDeviceStateSpeaking;
    const bool answered = spoke_ && state != kDeviceStateSpeaking;
    if (waited < kMinWaitUs || (!answered && waited < kMaxWaitUs)) {
        return;
    }
    if (state != kDeviceStateIdle) {
        if (waited > kMaxWaitUs + kCloseWaitUs) {
            esp_timer_stop(timer_);
            busy_ = false;
            app.Alert("Error", "No se pudo actualizar", "cancel", Lang::Sounds::OGG_EXCLAMATION);
        } else if (!closing_ && (state == kDeviceStateListening || state == kDeviceStateSpeaking)) {
            closing_ = true;
            app.ToggleChatState();
        }
        return;
    }
    esp_timer_stop(timer_);
    struct Start {
        FirmwareUpdater* self;
        int version;
    };
    auto start = new Start{this, pending_version_};
    auto task = [](void* arg) {
        std::unique_ptr<Start> start(static_cast<Start*>(arg));
        start->self->Install(start->version);
        start.reset();
        vTaskDelete(nullptr);
    };
    if (xTaskCreate(task, "fw_install", 10240, start, 5, nullptr) != pdPASS) {
        delete start;
        busy_ = false;
        app.Alert("Error", "No se pudo actualizar", "cancel", Lang::Sounds::OGG_EXCLAMATION);
    }
}

void FirmwareUpdater::Install(int version) {
    auto& app = Application::GetInstance();
    const std::string tag = "asistente-" + std::to_string(version);
    ESP_LOGI(TAG, "Installing %s", tag.c_str());
    const auto url =
        Resolve(update_version::ReleaseUrl(kRepository, version, "xiaozhi.bin"), nullptr, 0);
    if (url) {
        app.UpgradeFirmware(*url, tag);  // Reboots if it works, and warns if it fails
        app.Schedule([&app]() { app.SetDeviceState(kDeviceStateIdle); });
    } else {
        ESP_LOGE(TAG, "%s", url.error().c_str());
        app.Schedule([&app]() {
            app.Alert("Error", "No se pudo actualizar", "cancel", Lang::Sounds::OGG_EXCLAMATION);
        });
    }
    // Still here: the old version keeps running
    busy_ = false;
}
