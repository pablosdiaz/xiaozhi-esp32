#pragma once

#include <esp_timer.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// Records a voice message with the microphone while the device is idle. It starts with a beep and
// ends when the user stops talking, presses the button or reaches the time limit.
// Everything runs on the main task except Finish().
class VoiceRecorder {
public:
    enum class Result { kRecorded, kCancelled, kNoSpeech };
    // `ogg` is empty unless the result is kRecorded.
    using FinishedCallback = std::function<void(Result result, std::string ogg, int seconds)>;

    // `may_start` delays the recording, `on_change` tells that state() changed.
    void Initialize(std::function<bool()> may_start, std::function<void()> on_change,
                    FinishedCallback on_finished);
    // Closes the current conversation, if any, and starts recording.
    void Request();
    // Safe from any task, e.g. a button callback. Returns false when nothing was recording.
    bool Finish(bool keep);
    bool IsRecording() const { return recording_; }
    bool IsBusy() const { return requested_ || recording_; }

private:
    std::function<bool()> may_start_;
    std::function<void()> on_change_;
    FinishedCallback on_finished_;
    esp_timer_handle_t timer_ = nullptr;

    bool requested_ = false;
    std::atomic<bool> recording_ = false;
    bool answered_ = false;  // The assistant spoke after the request
    int waited_ticks_ = 0;
    int idle_ticks_ = 0;
    std::vector<std::vector<uint8_t>> packets_;
    size_t received_ = 0;
    size_t last_voice_packet_ = 0;  // 0 = nobody spoke yet

    void Tick();
    void Begin();
    void End(Result result);
};
