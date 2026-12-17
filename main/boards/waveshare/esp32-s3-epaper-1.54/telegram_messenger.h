#pragma once

#include <esp_http_server.h>
#include <esp_timer.h>

#include <expected>
#include <functional>
#include <string>

#include "cjson_utils.h"

class CustomLcdDisplay;

// Sends dictated messages to one Telegram contact through the user's own bot.
//
// The bot token is a secret and this repository and its builds are public, so it is never
// compiled in: the user types it in a page that the device serves on the local network for a few
// minutes, and it is stored only in NVS. Bots cannot write to a phone number, so the contact has
// to open the bot once; a one-time code links that chat to this device.
class TelegramMessenger {
public:
    void Initialize(CustomLcdDisplay* display);

private:
    enum class ApiError { kNoNetwork, kUnconfirmed, kUnauthorized, kRejected };
    using ApiResult = std::expected<CJsonUniquePtr, ApiError>;

    CustomLcdDisplay* display_ = nullptr;
    httpd_handle_t server_ = nullptr;
    esp_timer_handle_t close_timer_ = nullptr;

    // Setup in progress. Touched only by the HTTP server task while it runs.
    std::string pending_name_;
    std::string pending_token_;
    std::string pending_bot_;
    std::string pending_code_;

    void RegisterTools();
    static ApiResult Call(const std::string& token, const char* method, cJSON* parameters);
    static ApiResult SendText(const std::string& token, const std::string& chat,
                              const std::string& text);
    static bool RunInTask(std::function<void()> work);

    bool OpenSetup(std::string& address);
    void CloseSetup();
    std::string HandleSave(const std::string& body);
    std::string HandleVerify();
    std::string LinkPage(const std::string& notice) const;
    static esp_err_t Reply(httpd_req_t* request, const std::string& content);
};
