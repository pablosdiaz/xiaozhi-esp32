#include "voice_recorder.h"

#include <esp_log.h>

#include <algorithm>
#include <utility>

#include "application.h"
#include "assets/lang_config.h"
#include "ogg_opus_writer.h"

#define TAG "VoiceRecorder"

namespace {
constexpr size_t kPacketsPerSecond = 1000 / OPUS_FRAME_DURATION_MS;
// The beep that tells the user to talk is picked up by the microphone
constexpr size_t kBeepPackets = 600 / OPUS_FRAME_DURATION_MS;
constexpr size_t kMaxPackets = 60 * 1000 / OPUS_FRAME_DURATION_MS;
// Generous, because older people make long pauses
constexpr size_t kSilencePackets = 4 * 1000 / OPUS_FRAME_DURATION_MS;
constexpr size_t kTailPackets = 600 / OPUS_FRAME_DURATION_MS;
constexpr size_t kNoSpeechPackets = 10 * 1000 / OPUS_FRAME_DURATION_MS;
constexpr uint64_t kTickUs = 500 * 1000;
constexpr int kMaxWaitTicks = 120;
constexpr int kAnswerTicks = 10;
constexpr int kIdleTicks = 2;
}  // namespace

void VoiceRecorder::Initialize(std::function<bool()> may_start, std::function<void()> on_change,
                               FinishedCallback on_finished) {
    may_start_ = std::move(may_start);
    on_change_ = std::move(on_change);
    on_finished_ = std::move(on_finished);
    esp_timer_create_args_t args = {
        .callback =
            [](void* arg) {
                auto self = static_cast<VoiceRecorder*>(arg);
                Application::GetInstance().Schedule([self]() { self->Tick(); });
            },
        .arg = this,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "voice_recorder",
        .skip_unhandled_events = true,
    };
    ESP_ERROR_CHECK(esp_timer_create(&args, &timer_));
}

void VoiceRecorder::Request() {
    if (IsBusy()) {
        return;
    }
    requested_ = true;
    answered_ = false;
    waited_ticks_ = 0;
    idle_ticks_ = 0;
    esp_timer_start_periodic(timer_, kTickUs);
}

bool VoiceRecorder::Finish(bool keep) {
    if (!recording_) {
        return false;
    }
    Application::GetInstance().Schedule([this, keep]() {
        if (recording_) {
            // A press without a word is a change of mind
            End(!keep                     ? Result::kCancelled
                : last_voice_packet_ == 0 ? Result::kNoSpeech
                                          : Result::kRecorded);
        }
    });
    return true;
}

void VoiceRecorder::Tick() {
    auto& app = Application::GetInstance();
    if (recording_) {
        if (!app.IsCapturingAudio()) {
            End(Result::kCancelled);  // Something more urgent took the device
        } else if (received_ >= kMaxPackets) {
            End(last_voice_packet_ == 0 ? Result::kNoSpeech : Result::kRecorded);
        } else if (last_voice_packet_ != 0 && received_ - last_voice_packet_ >= kSilencePackets) {
            // The user stopped talking: leave out most of the silence
            packets_.resize(
                std::min(packets_.size(), last_voice_packet_ - kBeepPackets + kTailPackets));
            End(Result::kRecorded);
        } else if (last_voice_packet_ == 0 && received_ >= kNoSpeechPackets) {
            End(Result::kNoSpeech);
        }
        return;
    }
    if (!requested_) {
        esp_timer_stop(timer_);
        return;
    }
    if (++waited_ticks_ > kMaxWaitTicks) {
        requested_ = false;
        on_finished_(Result::kCancelled, "", 0);
        return;
    }
    const auto state = app.GetDeviceState();
    if (state == kDeviceStateSpeaking) {
        answered_ = true;
    } else if (state == kDeviceStateListening && (answered_ || waited_ticks_ > kAnswerTicks)) {
        // The assistant already answered, or it is not going to. The microphone is needed here.
        app.ToggleChatState();
    }
    idle_ticks_ = state == kDeviceStateIdle && may_start_() ? idle_ticks_ + 1 : 0;
    if (idle_ticks_ > kIdleTicks) {
        Begin();
    }
}

void VoiceRecorder::Begin() {
    auto& app = Application::GetInstance();
    packets_.clear();
    received_ = 0;
    last_voice_packet_ = 0;
    const bool started = app.StartAudioCapture([this](std::vector<uint8_t>&& payload) {
        if (++received_ <= kBeepPackets) {
            return;
        }
        if (Application::GetInstance().IsVoiceDetected()) {
            last_voice_packet_ = received_;
        }
        if (packets_.size() < kMaxPackets) {
            packets_.push_back(std::move(payload));
        }
    });
    if (!started) {
        idle_ticks_ = 0;
        return;
    }
    ESP_LOGI(TAG, "Recording");
    requested_ = false;
    recording_ = true;
    on_change_();
    app.PlaySound(Lang::Sounds::OGG_POPUP);
}

void VoiceRecorder::End(Result result) {
    Application::GetInstance().StopAudioCapture();
    recording_ = false;
    esp_timer_stop(timer_);
    std::string ogg;
    const int seconds = std::max<int>(1, packets_.size() / kPacketsPerSecond);
    if (result == Result::kRecorded) {
        ogg = ogg_opus::Write(packets_, OPUS_FRAME_DURATION_MS);
    }
    packets_ = {};
    ESP_LOGI(TAG, "Recorded %d s, %u bytes", seconds, static_cast<unsigned>(ogg.size()));
    on_finished_(result, std::move(ogg), seconds);
}
