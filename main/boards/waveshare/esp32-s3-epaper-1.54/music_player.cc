#include "music_player.h"

#include <driver/sdmmc_host.h>
#include <esp_ae_rate_cvt.h>
#include <esp_audio_dec_default.h>
#include <esp_audio_simple_dec.h>
#include <esp_audio_simple_dec_default.h>
#include <esp_log.h>
#include <esp_random.h>
#include <esp_vfs_fat.h>
#include <dirent.h>
#include <freertos/task.h>
#include <sdmmc_cmd.h>
#include <sys/stat.h>

#include <cstdio>
#include <cstring>
#include <memory>

#include "application.h"
#include "assets/lang_config.h"
#include "board.h"
#include "custom_lcd_display.h"
#include "mcp_server.h"
#include "music_library.h"

#define TAG "MusicPlayer"

namespace {
constexpr const char* kMountPoint = "/sdcard";
constexpr int kMaxDepth = 4;
constexpr size_t kReadBytes = 4096;
constexpr size_t kMaxPendingBytes = 64 * 1024;   // A file that never yields sound is skipped
constexpr size_t kMaxFrameBytes = 1152 * 2 * 2;  // One MP3 frame, stereo, 16 bits
constexpr uint64_t kTickUs = 500 * 1000;
constexpr int64_t kMinWaitUs = 3LL * 1000 * 1000;   // Let the assistant start answering
constexpr int64_t kMaxWaitUs = 25LL * 1000 * 1000;  // ...and do not wait forever for it
constexpr int64_t kCloseWaitUs = 15LL * 1000 * 1000;

std::string SongsText(size_t count) {
    return std::to_string(count) + (count == 1 ? " canción" : " canciones");
}
}  // namespace

void MusicPlayer::Initialize(const Pins& pins, CustomLcdDisplay* display,
                             std::function<bool()> interrupted,
                             std::function<void()> restore_notice) {
    pins_ = pins;
    display_ = display;
    interrupted_ = std::move(interrupted);
    restore_notice_ = std::move(restore_notice);
    esp_audio_dec_register_default();
    esp_audio_simple_dec_register_default();

    const esp_timer_create_args_t args = {
        .callback =
            [](void* arg) {
                auto self = static_cast<MusicPlayer*>(arg);
                Application::GetInstance().Schedule([self]() { self->Tick(); });
            },
        .arg = this,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "music",
        .skip_unhandled_events = true,
    };
    ESP_ERROR_CHECK(esp_timer_create(&args, &timer_));
    Mount();  // Without a card the tools explain what is missing
    RegisterTools();
}

bool MusicPlayer::Mount() {
    if (card_ != nullptr) {
        if (sdmmc_get_status(card_) == ESP_OK) {
            return true;
        }
        // The card was taken out: let it be mounted again
        esp_vfs_fat_sdcard_unmount(kMountPoint, card_);
        card_ = nullptr;
    }
    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.flags =
        (host.flags & ~(SDMMC_HOST_FLAG_4BIT | SDMMC_HOST_FLAG_8BIT)) | SDMMC_HOST_FLAG_1BIT;
    host.max_freq_khz = SDMMC_FREQ_HIGHSPEED;
    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    slot.width = 1;
    slot.clk = pins_.clk;
    slot.cmd = pins_.cmd;
    slot.d0 = pins_.d0;
    slot.d1 = GPIO_NUM_NC;
    slot.d2 = GPIO_NUM_NC;
    slot.d3 = GPIO_NUM_NC;
    slot.cd = SDMMC_SLOT_NO_CD;
    slot.wp = SDMMC_SLOT_NO_WP;
    slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
    esp_vfs_fat_sdmmc_mount_config_t mount = {};
    mount.format_if_mount_failed = false;  // Never erase the user's card
    mount.max_files = 4;
    mount.allocation_unit_size = 16 * 1024;
    const esp_err_t error = esp_vfs_fat_sdmmc_mount(kMountPoint, &host, &slot, &mount, &card_);
    if (error != ESP_OK) {
        ESP_LOGW(TAG, "No card: %s", esp_err_to_name(error));
        card_ = nullptr;
        return false;
    }
    return true;
}

// Fills `songs_`. Returns an error for the assistant, or "".
std::string MusicPlayer::Scan() {
    if (playing_) {
        return "";  // The list is in use; it was read when the music started
    }
    if (!Mount()) {
        return "No se puede leer la tarjeta de memoria. Fijate que esté bien puesta, con las "
               "canciones en MP3, y que esté formateada en FAT32.";
    }
    songs_.clear();
    struct Folder {
        std::string path;
        int depth;
    };
    std::vector<Folder> pending = {{"", 0}};
    while (!pending.empty() && songs_.size() < music_library::kMaxSongs) {
        const Folder folder = pending.back();
        pending.pop_back();
        const std::string full =
            std::string(kMountPoint) + (folder.path.empty() ? "" : "/") + folder.path;
        DIR* dir = opendir(full.c_str());
        if (dir == nullptr)
            continue;
        while (auto entry = readdir(dir)) {
            const std::string name = entry->d_name;
            if (name.empty() || name[0] == '.')
                continue;
            const std::string path = folder.path.empty() ? name : folder.path + "/" + name;
            if (entry->d_type == DT_DIR) {
                if (folder.depth + 1 < kMaxDepth && name != "System Volume Information") {
                    pending.push_back({path, folder.depth + 1});
                }
            } else if (music_library::IsSong(name) && songs_.size() < music_library::kMaxSongs) {
                songs_.push_back(path);
            }
        }
        closedir(dir);
    }
    std::sort(songs_.begin(), songs_.end());
    ESP_LOGI(TAG, "%u songs", static_cast<unsigned>(songs_.size()));
    if (songs_.empty()) {
        return "La tarjeta no tiene canciones en MP3.";
    }
    return "";
}

void MusicPlayer::RegisterTools() {
    auto& server = McpServer::GetInstance();

    server.AddTool(
        "self.music.play",
        "Pone música de la tarjeta de memoria del asistente. Usala cuando el usuario diga 'poné "
        "música', 'poné Soda Stereo' o 'poné folklore'.\n"
        "`query`: el artista, la carpeta o la canción que pidió; vacío para cualquier música. "
        "`shuffle`: true para mezclarlas, como cuando pide 'cualquier música' o 'en aleatorio'.\n"
        "La música empieza cuando termina la conversación. Decí en una frase qué va a sonar y que "
        "para pararla apriete el botón o te hable. Cuando el usuario te habla, la música ya se "
        "cortó: si pide pararla, decile que ya está parada; para seguir usá `self.music.resume`.",
        PropertyList({Property("query", kPropertyTypeString, std::string("")),
                      Property("shuffle", kPropertyTypeBoolean, false)}),
        [this](const PropertyList& properties) -> ToolResult {
            if (const std::string error = Scan(); !error.empty()) {
                return std::unexpected(error);
            }
            const std::string query = telegram_text::Trim(properties["query"].value<std::string>());
            std::vector<size_t> found = music_library::Find(songs_, query);
            if (found.empty()) {
                std::vector<size_t> all(songs_.size());
                for (size_t i = 0; i < all.size(); ++i)
                    all[i] = i;
                return std::unexpected("No hay canciones que coincidan con '" + query +
                                       "'. En la tarjeta hay " +
                                       music_library::Describe(songs_, all, 0));
            }
            if (query.empty() || properties["shuffle"].value<bool>()) {
                music_library::Shuffle(found, esp_random());
            }
            queue_ = std::move(found);
            return ReturnValue(StartQueue(0));
        });

    server.AddTool(
        "self.music.resume",
        "Sigue con la música que se cortó. `next`: true para pasar a la canción siguiente, como "
        "cuando dice 'la que sigue' o 'pasala'; false para seguir con la misma desde el principio.",
        PropertyList({Property("next", kPropertyTypeBoolean, false)}),
        [this](const PropertyList& properties) -> ToolResult {
            if (queue_.empty()) {
                return std::unexpected(
                    std::string("No hay música para seguir. Hay que pedirla con 'poné música'."));
            }
            size_t from = stopped_at_;
            if (completed_) {
                from = queue_.size();
            } else if (properties["next"].value<bool>()) {
                ++from;
            }
            if (from >= queue_.size()) {
                return std::unexpected(std::string(
                    "Ya sonaron todas las canciones que pidió. Puede pedir otras con 'poné "
                    "música'."));
            }
            return ReturnValue(StartQueue(from));
        });

    server.AddTool(
        "self.music.list",
        "Dice qué música hay en la tarjeta de memoria: las carpetas y algunas canciones. `query`: "
        "para buscar un artista o una canción; vacío para todo.",
        PropertyList({Property("query", kPropertyTypeString, std::string(""))}),
        [this](const PropertyList& properties) -> ToolResult {
            if (const std::string error = Scan(); !error.empty()) {
                return std::unexpected(error);
            }
            const std::string query = telegram_text::Trim(properties["query"].value<std::string>());
            const auto found = music_library::Find(songs_, query);
            if (found.empty()) {
                return ReturnValue("No hay canciones que coincidan con '" + query + "'.");
            }
            return ReturnValue("Hay " + music_library::Describe(songs_, found, 8));
        });
}

// Waits for the assistant to answer, then for the conversation to close.
std::string MusicPlayer::StartQueue(size_t from) {
    Stop();
    position_ = from;
    pending_ = true;
    requested_at_us_ = esp_timer_get_time();
    spoke_ = false;
    closing_ = false;
    esp_timer_stop(timer_);
    esp_timer_start_periodic(timer_, kTickUs);
    const size_t left = queue_.size() - from;
    std::string text =
        "Al terminar de hablar va a sonar '" + music_library::Title(songs_[queue_[from]]) + "'";
    if (left > 1) {
        text += " y después " + SongsText(left - 1) + " más";
    }
    return text + ".";
}

void MusicPlayer::Tick() {
    auto& app = Application::GetInstance();
    const auto state = app.GetDeviceState();
    if (!pending_) {
        esp_timer_stop(timer_);
        return;
    }
    const int64_t waited = esp_timer_get_time() - requested_at_us_;
    spoke_ = spoke_ || state == kDeviceStateSpeaking;
    const bool answered = spoke_ && state != kDeviceStateSpeaking;
    if (waited < kMinWaitUs || (!answered && waited < kMaxWaitUs)) {
        return;
    }
    if (state != kDeviceStateIdle) {
        if (waited > kMaxWaitUs + kCloseWaitUs) {
            esp_timer_stop(timer_);
            pending_ = false;  // Someone kept talking: the user can ask again
        } else if (!closing_ && (state == kDeviceStateListening || state == kDeviceStateSpeaking)) {
            closing_ = true;
            app.ToggleChatState();
        }
        return;
    }
    esp_timer_stop(timer_);
    StartTask();
}

void MusicPlayer::StartTask() {
    task_queue_ = queue_;
    task_from_ = position_;
    stopped_at_ = static_cast<int>(position_);
    completed_ = false;
    stop_ = false;
    playing_ = true;
    pending_ = false;
    if (xTaskCreate(
            [](void* arg) {
                static_cast<MusicPlayer*>(arg)->PlayTask();
                vTaskDelete(nullptr);
            },
            "music", 10240, this, 3, nullptr) != pdPASS) {
        playing_ = false;
        Application::GetInstance().Alert("Error", "No se pudo poner la música", "cancel",
                                         Lang::Sounds::OGG_EXCLAMATION);
    }
}

bool MusicPlayer::Stop() {
    const bool was = playing_ || pending_;
    pending_ = false;
    if (timer_ != nullptr)
        esp_timer_stop(timer_);
    if (playing_) {
        stop_ = true;
        // The task stops within one frame
        for (int i = 0; i < 100 && playing_; ++i)
            vTaskDelay(pdMS_TO_TICKS(10));
    }
    return was;
}

void MusicPlayer::PlayTask() {
    auto& app = Application::GetInstance();
    auto& board = Board::GetInstance();
    board.SetPowerSaveLevel(PowerSaveLevel::PERFORMANCE);
    const uint32_t generation = app.GetAudioService().PlaybackGeneration();
    size_t index = task_from_;
    for (; index < task_queue_.size(); ++index) {
        stopped_at_ = static_cast<int>(index);
        const std::string& path = songs_[task_queue_[index]];
        app.Schedule([this, title = music_library::Title(path)]() {
            display_->SetClockNotice("Música", title);
        });
        if (!PlayFile(std::string(kMountPoint) + "/" + path, generation)) {
            break;
        }
    }
    completed_ = index >= task_queue_.size();
    board.SetPowerSaveLevel(PowerSaveLevel::LOW_POWER);
    app.Schedule([this]() {
        display_->SetClockNotice("", "");
        if (restore_notice_)
            restore_notice_();
    });
    playing_ = false;
}

bool MusicPlayer::PlayFile(const std::string& path, uint32_t generation) {
    auto& app = Application::GetInstance();
    auto codec = Board::GetInstance().GetAudioCodec();
    const int out_rate = codec->output_sample_rate();
    const int out_channels = codec->output_channels();

    std::unique_ptr<FILE, int (*)(FILE*)> file(fopen(path.c_str(), "rb"), fclose);
    if (!file) {
        ESP_LOGW(TAG, "Cannot open %s", path.c_str());
        return Mount();  // A missing card ends the music; a bad file is skipped
    }
    esp_audio_simple_dec_cfg_t config = {};
    config.dec_type = ESP_AUDIO_SIMPLE_DEC_TYPE_MP3;
    esp_audio_simple_dec_handle_t decoder = nullptr;
    if (esp_audio_simple_dec_open(&config, &decoder) != ESP_AUDIO_ERR_OK) {
        ESP_LOGE(TAG, "No MP3 decoder");
        return false;
    }
    esp_ae_rate_cvt_handle_t resampler = nullptr;
    uint32_t resampler_rate = 0;

    std::vector<uint8_t> input;
    std::vector<uint8_t> frame(kMaxFrameBytes);
    std::vector<int16_t> pcm;
    bool end_of_file = false;
    bool keep_playing = true;
    bool hungry = true;  // The decoder took nothing last time: it needs more data
    while (keep_playing) {
        if (stop_ || app.GetDeviceState() != kDeviceStateIdle || (interrupted_ && interrupted_())) {
            keep_playing = false;
            break;
        }
        if (!end_of_file && (input.size() < kReadBytes || hungry)) {
            if (input.size() > kMaxPendingBytes) {
                ESP_LOGW(TAG, "Not an MP3: %s", path.c_str());
                break;
            }
            const size_t old = input.size();
            input.resize(old + kReadBytes);
            const size_t read = fread(input.data() + old, 1, kReadBytes, file.get());
            input.resize(old + read);
            end_of_file = read == 0;
        }
        if (input.empty())
            break;

        esp_audio_simple_dec_raw_t raw = {};
        raw.buffer = input.data();
        raw.len = input.size();
        raw.eos = end_of_file;
        esp_audio_simple_dec_out_t out = {};
        out.buffer = frame.data();
        out.len = frame.size();
        const auto result = esp_audio_simple_dec_process(decoder, &raw, &out);
        if (result == ESP_AUDIO_ERR_BUFF_NOT_ENOUGH) {
            frame.resize(out.needed_size);
            continue;
        }
        if (result == ESP_AUDIO_ERR_DATA_LACK || result == ESP_AUDIO_ERR_CONTINUE) {
            if (end_of_file)
                break;
            hungry = true;
            continue;
        }
        if (result != ESP_AUDIO_ERR_OK) {
            ESP_LOGW(TAG, "Cannot decode %s: %d", path.c_str(), result);
            break;  // Damaged file: go on with the next one
        }
        input.erase(input.begin(), input.begin() + std::min<size_t>(raw.consumed, input.size()));
        hungry = raw.consumed == 0 && out.decoded_size == 0;
        if (out.decoded_size == 0) {
            if (hungry && end_of_file)
                break;
            continue;
        }

        esp_audio_simple_dec_info_t info = {};
        esp_audio_simple_dec_get_info(decoder, &info);
        if (info.channel == 0 || info.sample_rate == 0 || info.bits_per_sample != 16) {
            continue;
        }
        // Match the speaker's channels
        const auto* samples = reinterpret_cast<const int16_t*>(frame.data());
        const size_t frames = out.decoded_size / (2 * info.channel);
        pcm.resize(frames * out_channels);
        for (size_t i = 0; i < frames; ++i) {
            if (out_channels == 1) {
                int sum = 0;
                for (int c = 0; c < info.channel; ++c)
                    sum += samples[i * info.channel + c];
                pcm[i] = static_cast<int16_t>(sum / info.channel);
            } else {
                for (int c = 0; c < out_channels; ++c) {
                    pcm[i * out_channels + c] =
                        samples[i * info.channel + std::min<int>(c, info.channel - 1)];
                }
            }
        }
        // ...and its sample rate
        if (static_cast<int>(info.sample_rate) != out_rate) {
            if (resampler == nullptr || resampler_rate != info.sample_rate) {
                if (resampler != nullptr)
                    esp_ae_rate_cvt_close(resampler);
                esp_ae_rate_cvt_cfg_t cvt = {};
                cvt.src_rate = info.sample_rate;
                cvt.dest_rate = static_cast<uint32_t>(out_rate);
                cvt.channel = static_cast<uint8_t>(out_channels);
                cvt.bits_per_sample = ESP_AUDIO_BIT16;
                cvt.complexity = 2;
                cvt.perf_type = ESP_AE_RATE_CVT_PERF_TYPE_SPEED;
                resampler = nullptr;
                esp_ae_rate_cvt_open(&cvt, &resampler);
                if (resampler == nullptr) {
                    ESP_LOGE(TAG, "No resampler for %u Hz",
                             static_cast<unsigned>(info.sample_rate));
                    break;
                }
                resampler_rate = info.sample_rate;
            }
            uint32_t out_frames = 0;
            esp_ae_rate_cvt_get_max_out_sample_num(resampler, frames, &out_frames);
            std::vector<int16_t> resampled(out_frames * out_channels);
            uint32_t actual = out_frames;
            esp_ae_rate_cvt_process(resampler, (esp_ae_sample_t)pcm.data(), frames,
                                    (esp_ae_sample_t)resampled.data(), &actual);
            resampled.resize(actual * out_channels);
            pcm = std::move(resampled);
        }
        if (pcm.empty())
            continue;
        if (!app.GetAudioService().PushPcmToPlaybackQueue(std::move(pcm), generation)) {
            keep_playing = false;  // A conversation or another sound took the speaker
        }
        pcm = {};
    }
    if (resampler != nullptr)
        esp_ae_rate_cvt_close(resampler);
    esp_audio_simple_dec_close(decoder);
    return keep_playing;
}
