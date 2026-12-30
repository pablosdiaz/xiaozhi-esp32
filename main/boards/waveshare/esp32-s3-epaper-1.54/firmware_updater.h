#pragma once

#include <esp_timer.h>

#include <atomic>
#include <cstdint>
#include <expected>
#include <string>

// Installs over Wi-Fi the newest build that GitHub Actions published as a release, when the user
// asks for it ("actualizate"). The settings in NVS are kept. The automatic update of the XiaoZhi
// server is not used: it would bring back the official firmware without these features.
class FirmwareUpdater {
public:
    void Initialize();
    // An update is about to start or is running: the Wi-Fi must stay on.
    bool IsBusy() const { return busy_; }

private:
    std::atomic<bool> busy_ = false;
    esp_timer_handle_t timer_ = nullptr;
    int pending_version_ = 0;
    int64_t requested_at_us_ = 0;
    bool spoke_ = false;
    bool closing_ = false;

    void Tick();
    void Install(int version);
    static std::expected<std::string, std::string> Resolve(const std::string& url,
                                                           std::string* body, size_t max_body);
};
