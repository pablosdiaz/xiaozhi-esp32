#pragma once

#include <driver/gpio.h>
#include <driver/rmt_rx.h>
#include <esp_timer.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "ir_code.h"

class CustomLcdDisplay;

// Learns the buttons of any infrared remote control and repeats them when the user asks.
// Needs a receiver and an emitter module on the expansion header, see the README.
class IrRemote {
public:
    struct Pins {
        gpio_num_t emitter;
        gpio_num_t receiver;
    };
    // `ground_emitter` connects (true) and releases the emitter's ground around each transmission.
    void Initialize(const Pins& pins, CustomLcdDisplay* display,
                    std::function<void(bool)> ground_emitter);

private:
    struct Stored {
        int slot;
        IrButton button;
    };

    Pins pins_ = {};
    CustomLcdDisplay* display_ = nullptr;
    std::function<void(bool)> ground_emitter_;
    std::vector<Stored> buttons_;

    // Learning, on the main task except `received_`
    esp_timer_handle_t timer_ = nullptr;
    rmt_channel_handle_t receiver_ = nullptr;
    rmt_symbol_word_t* symbols_ = nullptr;
    std::atomic<int> received_ = 0;
    std::string learning_device_;
    std::string learning_button_;
    int remaining_ticks_ = 0;
    bool beep_pending_ = false;
    bool learned_ = false;

    std::atomic<bool> sending_ = false;

    void RegisterTools();
    void Load();
    bool Save(const IrButton& button);
    bool Erase(int slot);
    std::vector<Stored>::iterator Find(const std::string& device, const std::string& button);
    std::string Describe() const;

    bool StartLearning(const std::string& device, const std::string& button);
    bool Listen();
    void StopListening();
    void Tick();
    void FinishLearning(bool learned);

    bool Send(const std::vector<uint16_t>& times, int repetitions);
    void Transmit(const std::vector<uint16_t>& times, int repetitions);
};
