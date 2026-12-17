#include "telegram_messenger.h"

#include <esp_log.h>
#include <esp_random.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <cstdio>
#include <cstring>

#include "application.h"
#include "board.h"
#include "custom_lcd_display.h"
#include "mcp_server.h"
#include "settings.h"
#include "telegram_text.h"
#include "wifi_manager.h"

#define TAG "Telegram"

using namespace telegram_text;

namespace {
constexpr int kTimeoutMs = 8000;
constexpr size_t kMaxMessageBytes = 3500;  // Telegram allows 4096 characters
constexpr size_t kMaxNameBytes = 40;
constexpr size_t kMaxFormBytes = 1024;
constexpr uint64_t kSetupUs = 10ULL * 60 * 1000 * 1000;
constexpr uint64_t kCloseDelayUs = 5ULL * 1000 * 1000;

constexpr const char* kPageStart =
    "<!DOCTYPE html><html lang=es><meta charset=utf-8>"
    "<meta name=viewport content='width=device-width,initial-scale=1'><title>Telegram</title>"
    "<style>body{font:18px sans-serif;max-width:30em;margin:auto;padding:1em;line-height:1.5}"
    "input,button,.b{display:block;box-sizing:border-box;width:100%;font:inherit;padding:.7em;"
    "margin:.4em 0 1em;border:1px solid #777;border-radius:.4em}"
    "button,.b{background:#111;color:#fff;text-align:center;text-decoration:none}"
    ".n{border-left:4px solid #b00;padding-left:.7em}</style><h1>Mensajes a Telegram</h1>";

std::string FormPage(const std::string& notice) {
    std::string page;
    if (!notice.empty()) {
        page = "<p class=n>" + notice + "</p>";
    }
    page +=
        "<ol><li>En Telegram, abrí <a href='https://t.me/BotFather' target=_blank>@BotFather</a> "
        "y mandale <b>/newbot</b>.<li>Elegí un nombre y un usuario terminado en <b>bot</b>."
        "<li>Copiá la clave que te da y pegala acá.</ol>"
        "<form method=post action=/guardar><label>¿A quién le va a escribir?"
        "<input name=nombre value=Pablo maxlength=40 required></label>"
        "<label>Clave del bot<input name=clave autocomplete=off autocapitalize=off "
        "spellcheck=false placeholder='123456789:AA...' required></label>"
        "<button>Continuar</button></form>";
    return page;
}

struct TaskWork {
    std::function<void()> work;
    SemaphoreHandle_t done;
};
}  // namespace

void TelegramMessenger::Initialize(CustomLcdDisplay* display) {
    display_ = display;
    esp_timer_create_args_t args = {
        .callback =
            [](void* arg) {
                auto self = static_cast<TelegramMessenger*>(arg);
                Application::GetInstance().Schedule([self]() { self->CloseSetup(); });
            },
        .arg = this,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "telegram_setup",
        .skip_unhandled_events = true,
    };
    ESP_ERROR_CHECK(esp_timer_create(&args, &close_timer_));
    RegisterTools();
}

// Takes ownership of `parameters`. Never logs the URL: it contains the token.
TelegramMessenger::ApiResult TelegramMessenger::Call(const std::string& token, const char* method,
                                                     cJSON* parameters) {
    CJsonUniquePtr owned(parameters);
    CJsonStringUniquePtr body(cJSON_PrintUnformatted(owned.get()));
    auto network = Board::GetInstance().GetNetwork();
    if (!body || network == nullptr) {
        return std::unexpected(ApiError::kNoNetwork);
    }
    auto http = network->CreateHttp(4);
    http->SetTimeout(kTimeoutMs);
    http->SetHeader("Content-Type", "application/json");
    http->SetContent(std::string(body.get()));
    if (!http->Open("POST", "https://api.telegram.org/bot" + token + "/" + method)) {
        ESP_LOGE(TAG, "%s: could not connect", method);
        return std::unexpected(ApiError::kNoNetwork);
    }
    const auto status = http->GetStatusCode();
    if (!status) {
        // The request went out, so Telegram may have accepted it.
        ESP_LOGE(TAG, "%s: no answer", method);
        http->Close();
        return std::unexpected(ApiError::kUnconfirmed);
    }
    const std::string answer = http->ReadAll();
    http->Close();
    if (*status != 200) {
        ESP_LOGE(TAG, "%s: HTTP %d", method, *status);
        return std::unexpected(*status == 401 || *status == 404 ? ApiError::kUnauthorized
                                                                : ApiError::kRejected);
    }
    return CJsonUniquePtr(cJSON_Parse(answer.c_str()));
}

TelegramMessenger::ApiResult TelegramMessenger::SendText(const std::string& token,
                                                         const std::string& chat,
                                                         const std::string& text) {
    cJSON* parameters = cJSON_CreateObject();
    cJSON_AddStringToObject(parameters, "chat_id", chat.c_str());
    cJSON_AddStringToObject(parameters, "text", text.c_str());
    return Call(token, "sendMessage", parameters);
}

// A TLS handshake needs more stack than the main task can spare. Waits for `work` to finish.
bool TelegramMessenger::RunInTask(std::function<void()> work) {
    TaskWork task{std::move(work), xSemaphoreCreateBinary()};
    if (task.done == nullptr) {
        return false;
    }
    const bool created = xTaskCreate(
                             [](void* arg) {
                                 auto task = static_cast<TaskWork*>(arg);
                                 task->work();
                                 xSemaphoreGive(task->done);
                                 vTaskDelete(nullptr);
                             },
                             "telegram", 8192, &task, 3, nullptr) == pdPASS;
    if (created) {
        xSemaphoreTake(task.done, portMAX_DELAY);
    }
    vSemaphoreDelete(task.done);
    return created;
}

bool TelegramMessenger::OpenSetup(std::string& address) {
    auto& wifi = WifiManager::GetInstance();
    if (wifi.IsConfigMode() || !wifi.IsConnected()) {
        return false;
    }
    address = wifi.GetIpAddress();
    if (server_ == nullptr) {
        httpd_config_t config = HTTPD_DEFAULT_CONFIG();
        config.stack_size = 10240;  // The handlers open TLS connections
        config.max_open_sockets = 3;
        config.lru_purge_enable = true;
        if (httpd_start(&server_, &config) != ESP_OK) {
            server_ = nullptr;
            return false;
        }
        httpd_uri_t form = {};
        form.uri = "/";
        form.method = HTTP_GET;
        form.handler = [](httpd_req_t* request) { return Reply(request, FormPage("")); };
        form.user_ctx = this;
        httpd_register_uri_handler(server_, &form);

        httpd_uri_t save = {};
        save.uri = "/guardar";
        save.method = HTTP_POST;
        save.user_ctx = this;
        save.handler = [](httpd_req_t* request) {
            auto self = static_cast<TelegramMessenger*>(request->user_ctx);
            if (request->content_len > kMaxFormBytes) {
                return Reply(request, FormPage("Los datos son demasiado largos."));
            }
            std::string body(request->content_len, '\0');
            size_t received = 0;
            while (received < body.size()) {
                const int count =
                    httpd_req_recv(request, body.data() + received, body.size() - received);
                if (count <= 0) {
                    return ESP_FAIL;
                }
                received += count;
            }
            return Reply(request, self->HandleSave(body));
        };
        httpd_register_uri_handler(server_, &save);

        httpd_uri_t verify = {};
        verify.uri = "/verificar";
        verify.method = HTTP_POST;
        verify.user_ctx = this;
        verify.handler = [](httpd_req_t* request) {
            auto self = static_cast<TelegramMessenger*>(request->user_ctx);
            return Reply(request, self->HandleVerify());
        };
        httpd_register_uri_handler(server_, &verify);
    }
    esp_timer_stop(close_timer_);
    esp_timer_start_once(close_timer_, kSetupUs);
    display_->SetClockNotice("Telegram en:", address);
    return true;
}

void TelegramMessenger::CloseSetup() {
    if (server_ != nullptr) {
        httpd_stop(server_);
        server_ = nullptr;
    }
    pending_name_.clear();
    pending_token_.clear();
    pending_bot_.clear();
    pending_code_.clear();
    display_->SetClockNotice("", "");
}

esp_err_t TelegramMessenger::Reply(httpd_req_t* request, const std::string& content) {
    httpd_resp_set_type(request, "text/html; charset=utf-8");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    const std::string page = kPageStart + content;
    return httpd_resp_send(request, page.c_str(), page.size());
}

std::string TelegramMessenger::LinkPage(const std::string& notice) const {
    const std::string name = EscapeHtml(pending_name_);
    std::string page;
    if (!notice.empty()) {
        page = "<p class=n>" + notice + "</p>";
    }
    // A bot can only write to someone who opened it first.
    page += "<p>La clave funciona. Ahora <b>" + name +
            "</b> tiene que abrir el bot desde su Telegram y tocar <b>Iniciar</b>.</p>"
            "<a class=b target=_blank href='https://t.me/" +
            pending_bot_ + "?start=" + pending_code_ +
            "'>1. Abrir el bot en Telegram</a><p>Si el botón Iniciar no aparece, mandale al bot: "
            "<b>/start " +
            pending_code_ +
            "</b></p><form method=post action=/verificar><button>2. Ya toqué Iniciar</button>"
            "</form>";
    return page;
}

std::string TelegramMessenger::HandleSave(const std::string& body) {
    const std::string name = FormField(body, "nombre");
    const std::string token = FormField(body, "clave");
    if (name.empty() || name.size() > kMaxNameBytes) {
        return FormPage("Falta el nombre, o es demasiado largo.");
    }
    if (!IsValidToken(token)) {
        return FormPage("Esa clave no tiene el formato correcto. Copiala completa.");
    }
    const auto answer = Call(token, "getMe", cJSON_CreateObject());
    if (!answer) {
        return FormPage(answer.error() == ApiError::kUnauthorized
                            ? "Telegram no reconoce esa clave. Copiala de nuevo."
                            : "No se pudo conectar con Telegram. Probá otra vez.");
    }
    const cJSON* username =
        cJSON_GetObjectItem(cJSON_GetObjectItem(answer->get(), "result"), "username");
    if (!cJSON_IsString(username)) {
        return FormPage("Telegram dio una respuesta inesperada. Probá otra vez.");
    }
    char code[17];
    std::snprintf(code, sizeof(code), "%08lx%08lx", static_cast<unsigned long>(esp_random()),
                  static_cast<unsigned long>(esp_random()));
    pending_name_ = name;
    pending_token_ = token;
    pending_bot_ = EscapeHtml(username->valuestring);
    pending_code_ = code;
    return LinkPage("");
}

std::string TelegramMessenger::HandleVerify() {
    if (pending_code_.empty()) {
        return FormPage("Empezá de nuevo, por favor.");
    }
    cJSON* parameters = cJSON_CreateObject();
    cJSON_AddNumberToObject(parameters, "offset", -10);  // Only the latest messages
    const auto answer = Call(pending_token_, "getUpdates", parameters);
    if (!answer) {
        return LinkPage("No se pudo consultar a Telegram. Probá otra vez.");
    }
    std::string chat;
    const std::string expected = "/start " + pending_code_;
    const cJSON* update = nullptr;
    cJSON_ArrayForEach (update, cJSON_GetObjectItem(answer->get(), "result")) {
        const cJSON* message = cJSON_GetObjectItem(update, "message");
        const cJSON* text = cJSON_GetObjectItem(message, "text");
        const cJSON* from = cJSON_GetObjectItem(message, "chat");
        const cJSON* id = cJSON_GetObjectItem(from, "id");
        const cJSON* type = cJSON_GetObjectItem(from, "type");
        // The code proves that this chat belongs to whoever has this page open.
        if (cJSON_IsString(text) && expected == text->valuestring && cJSON_IsNumber(id) &&
            cJSON_IsString(type) && std::strcmp(type->valuestring, "private") == 0) {
            char number[24];
            std::snprintf(number, sizeof(number), "%.0f", id->valuedouble);
            chat = number;
        }
    }
    if (chat.empty()) {
        return LinkPage("Todavía no llegó el aviso. Tocá Iniciar en el bot y probá otra vez.");
    }
    if (!SendText(pending_token_, chat,
                  "¡Listo! Desde ahora vas a recibir acá los mensajes del asistente.")) {
        return LinkPage("No se pudo mandar el mensaje de prueba. Probá otra vez.");
    }
    {
        Settings settings("telegram", true);
        settings.SetString("token", pending_token_);
        settings.SetString("chat", chat);
        settings.SetString("name", pending_name_);
    }
    const std::string name = EscapeHtml(pending_name_);
    pending_code_.clear();
    // Leave time for the last page to load.
    esp_timer_stop(close_timer_);
    esp_timer_start_once(close_timer_, kCloseDelayUs);
    return "<p><b>¡Listo!</b> Le mandé un mensaje de prueba a " + name +
           ".</p><p>Ahora decile al asistente: <b>«Mandá este mensaje a " + name +
           ": ya llegué a casa»</b>.</p><p>Podés cerrar esta página.</p>";
}

void TelegramMessenger::RegisterTools() {
    auto& server = McpServer::GetInstance();

    server.AddTool(
        "self.telegram.send",
        "Envía por Telegram un mensaje dictado por el usuario. Usala cuando diga 'mandá este "
        "mensaje a Pablo: ...' o 'enviar un mensaje'.\n"
        "`recipient`: nombre del destinatario tal como lo dijo.\n"
        "`message`: solo el texto dictado, completo y con sus palabras, sin la orden inicial. No "
        "lo resumas, no lo cambies y no agregues nada.\n"
        "Si ya dictó el mensaje, enviálo sin pedir confirmación. Si todavía no lo dictó, pedíselo "
        "y esperá a que termine o diga 'enviar'.\n"
        "Decí que se envió únicamente si esta herramienta responde que se envió.",
        PropertyList(
            {Property("recipient", kPropertyTypeString), Property("message", kPropertyTypeString)}),
        [](const PropertyList& properties) -> ToolResult {
            std::string token, chat, name;
            {
                Settings settings("telegram");
                token = settings.GetString("token");
                chat = settings.GetString("chat");
                name = settings.GetString("name");
            }
            if (token.empty() || chat.empty()) {
                return std::unexpected(
                    std::string("Telegram todavía no está configurado. Decile al usuario que diga "
                                "'configurar Telegram'."));
            }
            if (!IsSamePerson(properties["recipient"].value<std::string>(), name)) {
                return std::unexpected("No se envió. El único contacto configurado es " + name +
                                       ".");
            }
            const std::string message = Trim(properties["message"].value<std::string>());
            if (message.empty()) {
                return std::unexpected(std::string("No se envió: falta el texto del mensaje."));
            }
            if (message.size() > kMaxMessageBytes) {
                return std::unexpected(std::string("No se envió: el mensaje es demasiado largo."));
            }
            ApiResult result = std::unexpected(ApiError::kNoNetwork);
            RunInTask([&]() { result = SendText(token, chat, message); });
            if (result) {
                return ReturnValue("Mensaje enviado a " + name + ".");
            }
            switch (result.error()) {
                case ApiError::kUnconfirmed:
                    return std::unexpected(std::string(
                        "Telegram no respondió. No se sabe si el mensaje llegó: avisale al usuario "
                        "y no lo reenvíes sin preguntarle."));
                case ApiError::kUnauthorized:
                    return std::unexpected(std::string(
                        "No se envió: la clave del bot ya no sirve. Hay que configurar Telegram "
                        "de nuevo."));
                case ApiError::kRejected:
                    return std::unexpected("No se envió: Telegram lo rechazó. Puede que " + name +
                                           " haya bloqueado el bot.");
                default:
                    return std::unexpected(
                        std::string("No se envió: no hay conexión con Telegram."));
            }
        });

    server.AddTool(
        "self.telegram.setup",
        "Abre durante 10 minutos una página en la red wifi de la casa para configurar el bot de "
        "Telegram y el contacto. Usala solo cuando el usuario pida 'configurar Telegram'. Leele "
        "la dirección que devuelve, despacio y número por número. Nunca le pidas la clave del bot "
        "por voz.",
        PropertyList(), [this](const PropertyList&) -> ToolResult {
            std::string address;
            if (!OpenSetup(address)) {
                return std::unexpected(std::string("No se pudo abrir la página de configuración."));
            }
            return ReturnValue(
                "Página abierta. Con el celular en el mismo wifi, hay que entrar a "
                "http://" +
                address +
                " en el navegador. La dirección también queda en la pantalla al "
                "terminar la conversación.");
        });
}
