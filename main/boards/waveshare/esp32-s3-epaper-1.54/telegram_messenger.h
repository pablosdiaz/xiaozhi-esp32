#pragma once

#include <esp_http_server.h>
#include <esp_timer.h>

#include <atomic>
#include <cstdint>
#include <deque>
#include <expected>
#include <functional>
#include <memory>
#include <string>

#include "cjson_utils.h"
#include "http.h"
#include "voice_recorder.h"

class CustomLcdDisplay;

// Exchanges messages with one Telegram contact through the user's own bot: sends what the user
// dictates and has the assistant read aloud what the contact writes.
//
// The bot token is a secret and this repository and its builds are public, so it is never
// compiled in: the user types it in a page that the device serves on the local network for a few
// minutes, and it is stored only in NVS. Bots cannot write to a phone number, so the contact has
// to open the bot once; a one-time code links that chat to this device.
class TelegramMessenger {
public:
    // `may_speak` tells whether an incoming message may start a conversation right now.
    void Initialize(CustomLcdDisplay* display, std::function<bool()> may_speak);
    // Safe from any task. Sends or discards the voice message being recorded; false if none is.
    bool FinishRecording(bool send) { return recorder_.Finish(send); }
    bool IsRecording() const { return recorder_.IsRecording(); }
    // Main task only. Shows this messenger's notice again after another feature used its place.
    void RefreshNotice() { UpdateNotice(); }

    // For the battery saving mode, which turns off the Wi-Fi between checks.
    enum class Polling { kContinuous, kQuick, kPaused };  // kQuick does not wait for messages
    void SetPolling(Polling mode) { polling_mode_ = mode; }
    bool IsPolling() const { return polling_; }
    uint32_t poll_count() const { return poll_count_; }  // Successful requests so far
    // Main task only. Something is being announced, recorded, sent or configured.
    bool IsBusy() const {
        return announce_pending_ || recorder_.IsBusy() || sending_voice_ || setup_open_;
    }
    bool IsConfigured() const { return configured_; }
    // Main task only. Frees the connection kept for the messages of one conversation.
    void CloseSendConnection() { send_http_.reset(); }

private:
    enum class ApiError { kNoNetwork, kUnconfirmed, kUnauthorized, kRejected };
    using ApiResult = std::expected<CJsonUniquePtr, ApiError>;

    CustomLcdDisplay* display_ = nullptr;
    httpd_handle_t server_ = nullptr;
    esp_timer_handle_t close_timer_ = nullptr;
    esp_timer_handle_t announce_timer_ = nullptr;
    esp_timer_handle_t result_timer_ = nullptr;
    std::function<bool()> may_speak_;
    VoiceRecorder recorder_;
    std::string voice_status_;  // Progress of an outgoing voice message, for the screen
    std::atomic<bool> setup_open_ = false;
    bool sending_voice_ = false;
    std::atomic<Polling> polling_mode_ = Polling::kContinuous;
    std::atomic<bool> polling_ = false;
    std::atomic<bool> configured_ = false;
    std::atomic<uint32_t> poll_count_ = 0;
    std::string setup_address_;

    // Used by one worker task at a time while the main task waits for it.
    std::unique_ptr<Http> send_http_;
    int64_t send_http_used_us_ = 0;

    struct Message {
        std::string text;
        std::string voice;  // Telegram file id of a voice message; `text` is empty then
    };

    // Main task only.
    std::deque<Message> unread_;
    std::string last_read_;
    std::string last_voice_;
    bool announce_pending_ = false;
    bool reading_requested_ = false;  // The assistant was already asked to read the unread texts
    bool play_requested_ = false;     // The user asked for a voice message in a conversation
    bool play_answered_ = false;      // The assistant spoke after that request
    int play_waited_seconds_ = 0;
    int play_attempts_ = 0;
    bool notified_ = false;
    int quiet_seconds_ = 0;

    // Setup in progress. Touched only by the HTTP server task while it runs.
    std::string pending_name_;
    std::string pending_token_;
    std::string pending_bot_;
    std::string pending_code_;

    void RegisterTools();
    static ApiResult Call(const std::string& token, const char* method, cJSON* parameters);
    static ApiResult Call(Http& http, int timeout_ms, const std::string& token, const char* method,
                          cJSON* parameters);
    static ApiResult Post(Http& http, int timeout_ms, const std::string& token, const char* method,
                          const char* content_type, std::string body);
    static ApiResult SendText(const std::string& token, const std::string& chat,
                              const std::string& text);

    ApiResult SendDictated(const std::string& token, const std::string& chat,
                           const std::string& text);
    static ApiResult SendVoice(const std::string& ogg, int seconds);
    void OnRecorded(VoiceRecorder::Result result, std::string ogg, int seconds);
    void ShowVoiceResult(const char* status, bool success);

    void ReceiveLoop();
    void OnMessage(Message message);
    void StartAnnouncing();
    void Announce();
    bool PlayVoice(const std::string& file_id);
    size_t CountVoices() const;
    std::string TakeUnreadTexts();
    void UpdateNotice();

    bool OpenSetup(std::string& address);
    void CloseSetup();
    std::string HandleSave(const std::string& body);
    std::string HandleVerify();
    std::string LinkPage(const std::string& notice) const;
    static esp_err_t Reply(httpd_req_t* request, const std::string& content);
};
