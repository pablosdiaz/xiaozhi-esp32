#pragma once

#include <esp_http_server.h>
#include <esp_timer.h>

#include <expected>
#include <functional>
#include <string>

class CustomLcdDisplay;

// Uses an Android phone by voice through the app in `android/`: opens apps, reads the screen and
// reads the messages waiting in the notifications. It cannot tap, type or send anything.
//
// The phone and this device share a random key, created when the user links them from a page that
// the device serves on the local network for a few minutes. See phone_crypto.h.
class PhoneLink {
public:
    // `on_setup_closed` restores whatever the setup address replaced on the screen.
    void Initialize(CustomLcdDisplay* display, std::function<void()> on_setup_closed);
    bool IsSetupOpen() const { return server_ != nullptr; }

private:
    using Answer = std::expected<std::string, std::string>;

    CustomLcdDisplay* display_ = nullptr;
    std::function<void()> on_setup_closed_;
    httpd_handle_t server_ = nullptr;
    esp_timer_handle_t close_timer_ = nullptr;

    // Setup in progress. Touched only by the HTTP server task while it runs.
    std::string pending_key_;
    std::string pending_host_;

    void RegisterTools();
    static Answer Ask(const std::string& request);
    static Answer AskHost(const std::string& host, const std::string& key,
                          const std::string& request, bool& reached);

    bool OpenSetup(std::string& address);
    void CloseSetup();
    std::string HandleLink(const std::string& host);
    std::string HandleTest(const std::string& host);
    std::string LinkPage(const std::string& notice) const;
    static std::string PeerHost(httpd_req_t* request);
    static esp_err_t Reply(httpd_req_t* request, const std::string& content);
};
