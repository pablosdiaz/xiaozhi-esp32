#include "ir_remote.h"

#include <driver/rmt_encoder.h>
#include <driver/rmt_tx.h>
#include <esp_attr.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <nvs.h>

#include <expected>
#include <memory>

#include "application.h"
#include "assets/lang_config.h"
#include "custom_lcd_display.h"
#include "mcp_server.h"
#include "telegram_text.h"

#define TAG "IrRemote"

using telegram_text::NormalizeName;
using telegram_text::Trim;

namespace {
constexpr const char* kNamespace = "ir";
constexpr int kMaxButtons = 48;
constexpr uint32_t kResolutionHz = 1000 * 1000;  // 1 tick = 1 us
constexpr size_t kMaxSymbols = 512;
// Two parts of a long signal can be this far apart
constexpr uint32_t kEndOfSignalNs = 30 * 1000 * 1000;
constexpr uint32_t kGlitchNs = 2000;
constexpr uint32_t kCarrierHz = 38000;
constexpr int kRepeatGapMs = 60;
constexpr uint64_t kTickUs = 200 * 1000;
constexpr int kLearningTicks = 30 * 5;

std::string SlotKey(int slot) { return "b" + std::to_string(slot); }

bool IRAM_ATTR OnReceived(rmt_channel_handle_t, const rmt_rx_done_event_data_t* event,
                          void* context) {
    static_cast<std::atomic<int>*>(context)->store(static_cast<int>(event->num_symbols));
    return false;
}

std::vector<uint16_t> Flatten(const rmt_symbol_word_t* symbols, size_t count) {
    std::vector<uint16_t> times;
    for (size_t i = 0; i < count; ++i) {
        if (symbols[i].duration0 == 0)
            break;
        times.push_back(symbols[i].duration0);
        if (symbols[i].duration1 == 0)
            break;
        times.push_back(symbols[i].duration1);
    }
    return times;
}
}  // namespace

void IrRemote::Initialize(const Pins& pins, CustomLcdDisplay* display,
                          std::function<void(bool)> ground_emitter) {
    pins_ = pins;
    display_ = display;
    ground_emitter_ = std::move(ground_emitter);

    esp_timer_create_args_t args = {
        .callback =
            [](void* arg) {
                auto self = static_cast<IrRemote*>(arg);
                Application::GetInstance().Schedule([self]() { self->Tick(); });
            },
        .arg = this,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "ir_learn",
        .skip_unhandled_events = true,
    };
    ESP_ERROR_CHECK(esp_timer_create(&args, &timer_));
    Load();
    RegisterTools();
}

void IrRemote::Load() {
    nvs_handle_t handle;
    if (nvs_open(kNamespace, NVS_READONLY, &handle) != ESP_OK) {
        return;  // Nothing learned yet
    }
    for (int slot = 0; slot < kMaxButtons; ++slot) {
        size_t size = 0;
        const std::string key = SlotKey(slot);
        if (nvs_get_blob(handle, key.c_str(), nullptr, &size) != ESP_OK) {
            continue;
        }
        std::string data(size, '\0');
        if (nvs_get_blob(handle, key.c_str(), data.data(), &size) == ESP_OK) {
            if (auto button = ir_code::Unpack(data)) {
                buttons_.push_back({slot, std::move(*button)});
            }
        }
    }
    nvs_close(handle);
    ESP_LOGI(TAG, "%u buttons", static_cast<unsigned>(buttons_.size()));
}

bool IrRemote::Save(const IrButton& button) {
    const std::string data = ir_code::Pack(button);
    const auto existing = Find(button.device, button.button);
    int slot = 0;
    if (existing != buttons_.end()) {
        slot = existing->slot;
    } else {
        while (std::any_of(buttons_.begin(), buttons_.end(),
                           [slot](const Stored& stored) { return stored.slot == slot; })) {
            ++slot;
        }
    }
    nvs_handle_t handle;
    if (data.empty() || slot >= kMaxButtons ||
        nvs_open(kNamespace, NVS_READWRITE, &handle) != ESP_OK) {
        return false;
    }
    const bool saved =
        nvs_set_blob(handle, SlotKey(slot).c_str(), data.data(), data.size()) == ESP_OK &&
        nvs_commit(handle) == ESP_OK;
    nvs_close(handle);
    if (saved) {
        if (existing != buttons_.end()) {
            existing->button = button;
        } else {
            buttons_.push_back({slot, button});
        }
    }
    return saved;
}

bool IrRemote::Erase(int slot) {
    nvs_handle_t handle;
    if (nvs_open(kNamespace, NVS_READWRITE, &handle) != ESP_OK) {
        return false;
    }
    const bool erased =
        nvs_erase_key(handle, SlotKey(slot).c_str()) == ESP_OK && nvs_commit(handle) == ESP_OK;
    nvs_close(handle);
    return erased;
}

std::vector<IrRemote::Stored>::iterator IrRemote::Find(const std::string& device,
                                                       const std::string& button) {
    return std::find_if(buttons_.begin(), buttons_.end(), [&](const Stored& stored) {
        return NormalizeName(stored.button.device) == NormalizeName(device) &&
               NormalizeName(stored.button.button) == NormalizeName(button);
    });
}

std::string IrRemote::Describe() const {
    if (buttons_.empty()) {
        return "Todavía no aprendió ningún botón.";
    }
    std::string text = "Botones aprendidos:";
    for (size_t i = 0; i < buttons_.size(); ++i) {
        const std::string device = NormalizeName(buttons_[i].button.device);
        auto same = [&device](const Stored& stored) {
            return NormalizeName(stored.button.device) == device;
        };
        if (std::any_of(buttons_.begin(), buttons_.begin() + i, same)) {
            continue;  // Listed with the first button of this device
        }
        text += "\n- " + buttons_[i].button.device + ": ";
        bool first = true;
        for (const auto& stored : buttons_) {
            if (same(stored)) {
                text += (first ? "" : ", ") + stored.button.button;
                first = false;
            }
        }
    }
    return text;
}

bool IrRemote::StartLearning(const std::string& device, const std::string& button) {
    StopListening();
    learning_device_ = device;
    learning_button_ = button;
    beep_pending_ = false;
    if (!Listen()) {
        StopListening();
        return false;
    }
    remaining_ticks_ = kLearningTicks;
    esp_timer_stop(timer_);
    esp_timer_start_periodic(timer_, kTickUs);
    return true;
}

// Waits for one signal. The result arrives in `received_`.
bool IrRemote::Listen() {
    if (symbols_ == nullptr) {
        symbols_ = static_cast<rmt_symbol_word_t*>(heap_caps_calloc(
            kMaxSymbols, sizeof(rmt_symbol_word_t), MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
        if (symbols_ == nullptr) {
            return false;
        }
    }
    if (receiver_ == nullptr) {
        // Air conditioners send hundreds of pulses: they only fit with DMA
        rmt_rx_channel_config_t config = {};
        config.gpio_num = pins_.receiver;
        config.clk_src = RMT_CLK_SRC_DEFAULT;
        config.resolution_hz = kResolutionHz;
        config.mem_block_symbols = kMaxSymbols;
        config.flags.invert_in = true;  // The module's output is low while it sees light
        config.flags.with_dma = true;
        if (rmt_new_rx_channel(&config, &receiver_) != ESP_OK) {
            receiver_ = nullptr;
            return false;
        }
        gpio_pullup_en(pins_.receiver);  // Keeps the line quiet with no module connected
        rmt_rx_event_callbacks_t callbacks = {};
        callbacks.on_recv_done = OnReceived;
        if (rmt_rx_register_event_callbacks(receiver_, &callbacks, &received_) != ESP_OK ||
            rmt_enable(receiver_) != ESP_OK) {
            return false;
        }
    }
    received_ = 0;
    rmt_receive_config_t receive = {};
    receive.signal_range_min_ns = kGlitchNs;
    receive.signal_range_max_ns = kEndOfSignalNs;
    return rmt_receive(receiver_, symbols_, kMaxSymbols * sizeof(rmt_symbol_word_t), &receive) ==
           ESP_OK;
}

void IrRemote::StopListening() {
    if (receiver_ != nullptr) {
        rmt_disable(receiver_);
        rmt_del_channel(receiver_);
        receiver_ = nullptr;
    }
    heap_caps_free(symbols_);
    symbols_ = nullptr;
    received_ = 0;
}

void IrRemote::Tick() {
    if (receiver_ != nullptr) {
        const int count = received_;
        if (count > 0) {
            IrButton button{learning_device_, learning_button_, Flatten(symbols_, count)};
            if (ir_code::Clean(button.times)) {
                ESP_LOGI(TAG, "Signal with %u times", static_cast<unsigned>(button.times.size()));
                FinishLearning(Save(button));
            } else if (!Listen()) {  // Noise: keep waiting
                FinishLearning(false);
            }
        } else if (--remaining_ticks_ <= 0) {
            FinishLearning(false);
        }
        return;
    }
    if (!beep_pending_) {
        esp_timer_stop(timer_);
        return;
    }
    // The result must not cut what the assistant is saying
    auto& app = Application::GetInstance();
    const auto state = app.GetDeviceState();
    if (state == kDeviceStateIdle || state == kDeviceStateListening) {
        beep_pending_ = false;
        app.PlaySound(learned_ ? Lang::Sounds::OGG_SUCCESS : Lang::Sounds::OGG_EXCLAMATION);
    }
}

void IrRemote::FinishLearning(bool learned) {
    StopListening();
    learned_ = learned;
    beep_pending_ = true;
    display_->ShowNotification(learned ? "Aprendido" : "No aprendido", 8000);
}

bool IrRemote::Send(const std::vector<uint16_t>& times, int repetitions) {
    if (sending_.exchange(true)) {
        return false;
    }
    struct Job {
        IrRemote* self;
        std::vector<uint16_t> times;
        int repetitions;
    };
    auto job = new Job{this, times, repetitions};
    if (xTaskCreate(
            [](void* arg) {
                {
                    std::unique_ptr<Job> job(static_cast<Job*>(arg));
                    job->self->Transmit(job->times, job->repetitions);
                    job->self->sending_ = false;
                }
                vTaskDelete(nullptr);
            },
            "ir_send", 4096, job, 5, nullptr) != pdPASS) {
        delete job;
        sending_ = false;
        return false;
    }
    return true;
}

void IrRemote::Transmit(const std::vector<uint16_t>& times, int repetitions) {
    std::vector<rmt_symbol_word_t> symbols((times.size() + 1) / 2);
    for (size_t i = 0; i < symbols.size(); ++i) {
        symbols[i].level0 = 1;
        symbols[i].duration0 = times[2 * i];
        symbols[i].level1 = 0;
        symbols[i].duration1 = 2 * i + 1 < times.size() ? times[2 * i + 1] : 1000;
    }

    rmt_tx_channel_config_t config = {};
    config.gpio_num = pins_.emitter;
    config.clk_src = RMT_CLK_SRC_DEFAULT;
    config.resolution_hz = kResolutionHz;
    config.mem_block_symbols = 48;
    config.trans_queue_depth = 1;
    rmt_channel_handle_t channel = nullptr;
    rmt_encoder_handle_t encoder = nullptr;
    rmt_copy_encoder_config_t encoder_config = {};
    rmt_carrier_config_t carrier = {};
    carrier.frequency_hz = kCarrierHz;
    carrier.duty_cycle = 0.33f;

    esp_err_t error = rmt_new_tx_channel(&config, &channel);
    if (error == ESP_OK)
        error = rmt_new_copy_encoder(&encoder_config, &encoder);
    if (error == ESP_OK)
        error = rmt_apply_carrier(channel, &carrier);
    if (error == ESP_OK)
        error = rmt_enable(channel);
    if (error == ESP_OK) {
        // The emitter module has no resistor: the pin has to limit its current
        gpio_set_drive_capability(pins_.emitter, GPIO_DRIVE_CAP_2);
        ground_emitter_(true);
        rmt_transmit_config_t transmit = {};
        for (int i = 0; i < repetitions && error == ESP_OK; ++i) {
            if (i > 0) {
                vTaskDelay(pdMS_TO_TICKS(kRepeatGapMs));
            }
            error = rmt_transmit(channel, encoder, symbols.data(),
                                 symbols.size() * sizeof(rmt_symbol_word_t), &transmit);
            if (error == ESP_OK)
                error = rmt_tx_wait_all_done(channel, 2000);
        }
        ground_emitter_(false);
        rmt_disable(channel);
    }
    if (encoder != nullptr)
        rmt_del_encoder(encoder);
    if (channel != nullptr)
        rmt_del_channel(channel);
    if (error != ESP_OK) {
        ESP_LOGE(TAG, "Could not send: %s", esp_err_to_name(error));
    }
}

void IrRemote::RegisterTools() {
    auto& server = McpServer::GetInstance();

    server.AddTool(
        "self.ir.learn",
        "Aprende un botón de un control remoto infrarrojo. Usala cuando el usuario diga 'aprendé "
        "el control de la tele' o 'aprendé el botón de subir volumen'.\n"
        "`device`: el aparato, por ejemplo 'tele'. `button`: lo que hace ese botón, por ejemplo "
        "'encender y apagar'. Si falta alguno de los dos, preguntalo antes. Aprende un botón por "
        "vez y reemplaza el que tenga el mismo nombre.\n"
        "Después decí solo: 'Apuntá el control al aparato y apretá el botón una vez'. Cuando suene "
        "un tono, quedó aprendido; preguntá qué otro botón quiere enseñar. No digas que ya lo "
        "aprendió sin comprobarlo con `self.ir.list`.",
        PropertyList(
            {Property("device", kPropertyTypeString), Property("button", kPropertyTypeString)}),
        [this](const PropertyList& properties) -> ToolResult {
            const std::string device = Trim(properties["device"].value<std::string>());
            const std::string button = Trim(properties["button"].value<std::string>());
            if (device.empty() || button.empty()) {
                return std::unexpected(std::string("Falta el nombre del aparato o del botón."));
            }
            if (device.size() > ir_code::kMaxNameBytes || button.size() > ir_code::kMaxNameBytes) {
                return std::unexpected(std::string("Ese nombre es demasiado largo."));
            }
            if (buttons_.size() >= kMaxButtons && Find(device, button) == buttons_.end()) {
                return std::unexpected(
                    std::string("No hay más lugar. Hay que olvidar algún botón antes."));
            }
            if (!StartLearning(device, button)) {
                return std::unexpected(std::string("No se pudo encender el receptor infrarrojo."));
            }
            return ReturnValue(std::string("Esperando durante 30 segundos que aprieten el botón."));
        });

    server.AddTool(
        "self.ir.send",
        "Usa el aparato como control remoto: manda la señal de un botón aprendido. Usala cuando el "
        "usuario pida manejar la tele, el aire, la aspiradora u otro aparato, por ejemplo 'prendé "
        "la tele' o 'subí tres veces el volumen de la tele'. El volumen del propio asistente no se "
        "maneja con esta herramienta.\n"
        "`device` y `button`: los nombres tal como se aprendieron; si no estás seguro, consultá "
        "antes `self.ir.list` y elegí el que haga lo que pide. `times`: cuántas veces apretarlo.\n"
        "La señal no tiene respuesta: decí que la mandaste, no que el aparato la recibió.",
        PropertyList({Property("device", kPropertyTypeString),
                      Property("button", kPropertyTypeString),
                      Property("times", kPropertyTypeInteger, 1, 1, 20)}),
        [this](const PropertyList& properties) -> ToolResult {
            const auto stored = Find(properties["device"].value<std::string>(),
                                     properties["button"].value<std::string>());
            if (stored == buttons_.end()) {
                return std::unexpected("Ese botón no está aprendido. " + Describe());
            }
            if (!Send(stored->button.times, properties["times"].value<int>())) {
                return std::unexpected(
                    std::string("Todavía está mandando la señal anterior. Probá de nuevo."));
            }
            return ReturnValue("Señal enviada: " + stored->button.device + ", " +
                               stored->button.button + ".");
        });

    server.AddTool("self.ir.list",
                   "Lista los aparatos y los botones de control remoto que ya aprendió.",
                   PropertyList(), [this](const PropertyList&) -> ToolResult {
                       if (receiver_ != nullptr) {
                           return ReturnValue("Sigue esperando que aprieten el botón '" +
                                              learning_button_ + "'. " + Describe());
                       }
                       return ReturnValue(Describe());
                   });

    server.AddTool(
        "self.ir.forget",
        "Olvida un botón aprendido, o todos los de un aparato si `button` queda vacío. Usala solo "
        "cuando el usuario lo pida y, si son todos, pedile confirmación antes.",
        PropertyList({Property("device", kPropertyTypeString),
                      Property("button", kPropertyTypeString, std::string(""))}),
        [this](const PropertyList& properties) -> ToolResult {
            const auto device = NormalizeName(properties["device"].value<std::string>());
            const auto button = NormalizeName(properties["button"].value<std::string>());
            int erased = 0;
            for (auto it = buttons_.begin(); it != buttons_.end();) {
                if (NormalizeName(it->button.device) == device &&
                    (button.empty() || NormalizeName(it->button.button) == button) &&
                    Erase(it->slot)) {
                    it = buttons_.erase(it);
                    ++erased;
                } else {
                    ++it;
                }
            }
            if (erased == 0) {
                return std::unexpected("No se olvidó nada. " + Describe());
            }
            return ReturnValue("Botones olvidados: " + std::to_string(erased) + ".");
        });
}
