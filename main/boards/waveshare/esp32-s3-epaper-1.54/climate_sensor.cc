#include "climate_sensor.h"

#include <esp_log.h>
#include <esp_rom_sys.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <expected>
#include <string>

#include "application.h"
#include "custom_lcd_display.h"
#include "mcp_server.h"
#include "settings.h"

#define TAG "ClimateSensor"

using namespace climate_math;

namespace {
constexpr uint8_t kAddress = 0x70;
constexpr uint16_t kWakeUp = 0x3517;
constexpr uint16_t kMeasureTemperatureFirst = 0x7866;
constexpr uint16_t kSleep = 0xB098;
constexpr int kTimeoutMs = 50;
constexpr int kMaxFailures = 3;
constexpr uint64_t kPeriodUs = 60ULL * 1000 * 1000;
// Self-heating used by Waveshare's own example for this board, in tenths of °C.
constexpr int kDefaultOffset = 40;
constexpr int kMinOffset = -50;
constexpr int kMaxOffset = 150;
constexpr const char* kReadError = "No se pudo leer el sensor de temperatura y humedad.";
}  // namespace

void ClimateSensor::Initialize(i2c_master_bus_handle_t bus, CustomLcdDisplay* display) {
    display_ = display;
    i2c_device_config_t config = {};
    config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    config.device_address = kAddress;
    config.scl_speed_hz = 400 * 1000;
    if (i2c_master_bus_add_device(bus, &config, &device_) != ESP_OK) {
        ESP_LOGE(TAG, "Could not add the sensor to the I2C bus");
        device_ = nullptr;
        return;
    }
    RegisterTools();

    esp_timer_create_args_t args = {
        .callback =
            [](void* arg) {
                auto self = static_cast<ClimateSensor*>(arg);
                if (!self->update_pending_.exchange(true)) {
                    Application::GetInstance().Schedule([self]() {
                        self->update_pending_ = false;
                        self->Update();
                    });
                }
            },
        .arg = this,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "climate",
        .skip_unhandled_events = true,
    };
    ESP_ERROR_CHECK(esp_timer_create(&args, &timer_));
    ESP_ERROR_CHECK(esp_timer_start_periodic(timer_, kPeriodUs));
    // The first reading runs as soon as the main loop starts.
    Application::GetInstance().Schedule([this]() { Update(); });
}

bool ClimateSensor::Send(uint16_t command) {
    const uint8_t data[] = {static_cast<uint8_t>(command >> 8), static_cast<uint8_t>(command)};
    return i2c_master_transmit(device_, data, sizeof(data), kTimeoutMs) == ESP_OK;
}

// Uncorrected reading. Takes about 20 ms.
std::optional<Climate> ClimateSensor::Measure() {
    if (!Send(kWakeUp)) {
        return std::nullopt;
    }
    esp_rom_delay_us(300);  // Wake-up time: 240 us max
    std::optional<Climate> climate;
    if (Send(kMeasureTemperatureFirst)) {
        vTaskDelay(pdMS_TO_TICKS(20) + 1);  // Measurement: 12.1 ms max
        uint8_t frame[6];
        if (i2c_master_receive(device_, frame, sizeof(frame), kTimeoutMs) == ESP_OK) {
            climate = Decode(frame);
        }
    }
    Send(kSleep);
    return climate;
}

std::optional<Climate> ClimateSensor::Read() {
    const auto measured = Measure();
    if (!measured) {
        return std::nullopt;
    }
    Settings settings("climate");
    return RemoveSelfHeating(*measured, settings.GetInt("offset", kDefaultOffset) / 10.0f);
}

void ClimateSensor::Update() {
    const auto climate = Read();
    if (!climate) {
        ESP_LOGW(TAG, "Reading failed");
        if (++failures_ >= kMaxFailures && shown_) {
            shown_ = false;
            display_->SetClockClimate("");  // Better nothing than an old value
        }
        return;
    }
    failures_ = 0;
    // Margins above 0.5 keep a value sitting on the edge from flickering.
    shown_temperature_ = shown_ ? Steady(shown_temperature_, climate->temperature, 0.7f)
                                : static_cast<int>(std::lround(climate->temperature));
    shown_humidity_ = shown_ ? Steady(shown_humidity_, climate->humidity, 1.5f)
                             : static_cast<int>(std::lround(climate->humidity));
    shown_ = true;
    display_->SetClockClimate(std::to_string(shown_temperature_) + " °C   " +
                              std::to_string(shown_humidity_) + " %");
}

void ClimateSensor::RegisterTools() {
    auto& server = McpServer::GetInstance();

    server.AddTool(
        "self.climate.get",
        "Mide ahora la temperatura y la humedad del ambiente donde está el aparato. Usala cuando "
        "el usuario pregunte qué temperatura o humedad hay acá, en la casa o en la habitación, o "
        "si hace frío o calor. No es el pronóstico ni el clima de afuera.",
        PropertyList(), [this](const PropertyList&) -> ToolResult {
            const auto climate = Read();
            if (!climate) {
                return std::unexpected(std::string(kReadError));
            }
            return ReturnValue("Temperatura: " + Decimal(climate->temperature) + " °C. Humedad: " +
                               std::to_string(std::lround(climate->humidity)) + " %.");
        });

    server.AddTool(
        "self.climate.calibrate",
        "Corrige el termómetro del aparato. Usala solo si el usuario dice qué temperatura marca "
        "otro termómetro en el mismo lugar. `temperature` es esa temperatura real en °C.",
        PropertyList({Property("temperature", kPropertyTypeInteger, -10, 50)}),
        [this](const PropertyList& properties) -> ToolResult {
            const auto measured = Measure();
            if (!measured) {
                return std::unexpected(std::string(kReadError));
            }
            const int offset = static_cast<int>(
                std::lround((measured->temperature - properties["temperature"].value<int>()) * 10));
            if (offset < kMinOffset || offset > kMaxOffset) {
                return std::unexpected(std::string(
                    "Esa temperatura está demasiado lejos de lo que mide el sensor. No se cambió "
                    "nada."));
            }
            {
                Settings settings("climate", true);
                settings.SetInt("offset", offset);
            }
            shown_ = false;
            Update();
            return ReturnValue(std::string("Termómetro corregido."));
        });
}
