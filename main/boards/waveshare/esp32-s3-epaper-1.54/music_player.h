#pragma once

#include <driver/gpio.h>
#include <esp_timer.h>
#include <sdmmc_cmd.h>
#include <freertos/FreeRTOS.h>

#include <atomic>
#include <functional>
#include <string>
#include <vector>

class CustomLcdDisplay;

// Plays the MP3 songs of the micro SD card when the user asks ("poné música", "poné Soda
// Stereo"). The music stops as soon as a conversation starts or a button is pressed, and can go
// on later from the same song or the next one.
class MusicPlayer {
public:
    struct Pins {
        gpio_num_t clk;
        gpio_num_t cmd;
        gpio_num_t d0;
    };
    // `interrupted` says when something else needs the speaker (the alarm). `restore_notice` puts
    // back the notice that the music covered on the clock.
    void Initialize(const Pins& pins, CustomLcdDisplay* display, std::function<bool()> interrupted,
                    std::function<void()> restore_notice);
    // Stops the music if it is playing. Returns true if it was.
    bool Stop();
    bool IsBusy() const { return playing_ || pending_; }

private:
    Pins pins_ = {};
    CustomLcdDisplay* display_ = nullptr;
    std::function<bool()> interrupted_;
    std::function<void()> restore_notice_;
    sdmmc_card_t* card_ = nullptr;
    std::vector<std::string> songs_;  // Paths below the mount point

    // On the main task
    std::vector<size_t> queue_;
    size_t position_ = 0;
    esp_timer_handle_t timer_ = nullptr;
    int64_t requested_at_us_ = 0;
    bool spoke_ = false;
    bool closing_ = false;

    std::atomic<bool> pending_ = false;
    std::atomic<bool> playing_ = false;
    std::atomic<bool> stop_ = false;
    // Read by the playback task, written on the main task only while it is not running
    std::vector<size_t> task_queue_;
    size_t task_from_ = 0;
    std::atomic<int> stopped_at_ = 0;      // The song that was playing when it stopped
    std::atomic<bool> completed_ = false;  // All the songs of the queue sounded

    bool Mount();
    std::string Scan();
    void RegisterTools();
    std::string StartQueue(size_t from);
    void Tick();
    void StartTask();
    void PlayTask();
    // Plays one file. Returns false if the playback was interrupted.
    bool PlayFile(const std::string& path, uint32_t generation);
};
