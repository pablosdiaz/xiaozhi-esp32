#pragma once

#include <cstdint>

// Decides when the Wi-Fi goes off to save battery and when it comes back. It only looks at the
// time and at what is going on, so it can be tested on the host; RestMode carries out the actions.
class RestPolicy {
public:
    static constexpr int64_t kIdleMs = 15 * 1000;
    static constexpr int64_t kDrainMs = 45 * 1000;    // A Telegram request lasts up to 33 s
    static constexpr int64_t kConnectMs = 20 * 1000;  // Then give up until the next try
    static constexpr int64_t kCheckMs = 40 * 1000;
    static constexpr int64_t kCheckEveryMs = 15 * 60 * 1000;

    struct Input {
        bool enabled = true;
        bool busy = false;            // Talking, ringing, recording, or a page is open
        bool connected = false;       // Wi-Fi
        bool network_in_use = false;  // A background request has not finished yet
        bool wants_checks = false;    // There is something to look for while resting
        bool checked = false;         // ...and it was looked for since this check began
    };

    enum class Action {
        kNone,
        kPauseNetwork,   // Start no more background requests
        kResumeNetwork,  // The rest was cancelled
        kStopWifi,
        kStartWifi,
        kCheck,  // Connected: look for messages once
        kStartChat,
        kReportNoWifi,  // The user pressed the button and there is no Wi-Fi. Also stops it.
    };

    // The button was pressed. Returns false if the device is not resting, so the button does its
    // usual job.
    bool Press() {
        if (state_ == State::kAwake || state_ == State::kDraining) {
            return false;
        }
        pressed_ = true;
        return true;
    }

    bool IsResting() const { return state_ == State::kResting; }

    Action Update(const Input& input, int64_t now) {
        const int64_t elapsed = now - since_;
        switch (state_) {
            case State::kAwake:
                if (!input.enabled || input.busy) {
                    since_ = now;
                } else if (elapsed >= kIdleMs) {
                    return Enter(State::kDraining, now, Action::kPauseNetwork);
                }
                return Action::kNone;
            case State::kDraining:
                if (!input.enabled || input.busy) {
                    return Enter(State::kAwake, now, Action::kResumeNetwork);
                }
                if (!input.network_in_use || elapsed >= kDrainMs) {
                    return Enter(State::kResting, now, Action::kStopWifi);
                }
                return Action::kNone;
            case State::kResting:
                if (pressed_ || (input.wants_checks && !input.busy && elapsed >= kCheckEveryMs)) {
                    pressed_while_connecting_ = false;
                    return Enter(State::kConnecting, now, Action::kStartWifi);
                }
                return Action::kNone;
            case State::kConnecting:
                if (input.connected) {
                    return pressed_ ? StartChat(now) : Enter(State::kChecking, now, Action::kCheck);
                }
                if (pressed_ && !pressed_while_connecting_) {
                    // Whoever presses during a check gets the full time
                    pressed_while_connecting_ = true;
                    since_ = now;
                } else if (elapsed >= kConnectMs) {
                    const bool pressed = pressed_;
                    pressed_ = false;
                    return Enter(State::kResting, now,
                                 pressed ? Action::kReportNoWifi : Action::kStopWifi);
                }
                return Action::kNone;
            case State::kChecking:
                if (pressed_) {
                    return StartChat(now);
                }
                if (input.busy) {
                    return Enter(State::kAwake, now, Action::kResumeNetwork);
                }
                if (input.checked || elapsed >= kCheckMs) {
                    return Enter(State::kDraining, now, Action::kPauseNetwork);
                }
                return Action::kNone;
        }
        return Action::kNone;
    }

private:
    enum class State { kAwake, kDraining, kResting, kConnecting, kChecking };

    State state_ = State::kAwake;
    int64_t since_ = 0;
    bool pressed_ = false;
    bool pressed_while_connecting_ = false;

    Action Enter(State state, int64_t now, Action action) {
        state_ = state;
        since_ = now;
        return action;
    }

    Action StartChat(int64_t now) {
        pressed_ = false;
        return Enter(State::kAwake, now, Action::kStartChat);
    }
};
