#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// A button learned from a remote control. The signal is kept as it was received, mark and space
// times in microseconds, so it works with any infrared protocol. Free of ESP-IDF so it can be
// tested on the host.
struct IrButton {
    std::string device;
    std::string button;
    std::vector<uint16_t> times;  // Starts with a mark; odd length, ends with a mark
};

namespace ir_code {

// Shorter signals are noise, or the "still pressed" frame of some remotes.
constexpr size_t kMinTimes = 15;
constexpr size_t kMaxTimes = 1023;
constexpr size_t kMaxNameBytes = 40;
// Infrared receivers stretch the marks at the expense of the spaces.
constexpr int kMarkExcessUs = 40;
constexpr size_t kMaxClusters = 16;

// Remotes use a handful of different durations. Replacing each one with the average of its group
// removes the noise of the reception and lets two times fit in a byte.
// Returns false if the signal does not look like a remote control.
inline bool Clean(std::vector<uint16_t>& times) {
    if (times.size() % 2 == 0 && !times.empty()) {
        times.pop_back();  // The silence after the last mark
    }
    if (times.size() < kMinTimes || times.size() > kMaxTimes) {
        return false;
    }
    for (size_t i = 0; i < times.size(); ++i) {
        const int corrected = i % 2 == 0 ? times[i] - kMarkExcessUs : times[i] + kMarkExcessUs;
        times[i] = static_cast<uint16_t>(std::clamp(corrected, 50, 32000));
    }
    std::vector<uint16_t> sorted = times;
    std::sort(sorted.begin(), sorted.end());
    std::vector<uint16_t> centers;
    for (size_t start = 0; start < sorted.size();) {
        const int limit = sorted[start] + std::max(160, sorted[start] / 5);
        uint32_t sum = 0;
        size_t end = start;
        while (end < sorted.size() && sorted[end] <= limit) {
            sum += sorted[end++];
        }
        centers.push_back(static_cast<uint16_t>(sum / (end - start)));
        start = end;
    }
    if (centers.size() > kMaxClusters) {
        return false;
    }
    for (auto& time : times) {
        time = *std::min_element(centers.begin(), centers.end(), [time](uint16_t a, uint16_t b) {
            return std::abs(a - time) < std::abs(b - time);
        });
    }
    return true;
}

// Layout: version, device, button (length + text), group count, groups (u16), time count (u16),
// and one group number per time, two in each byte.
inline std::string Pack(const IrButton& button) {
    std::vector<uint16_t> groups = button.times;
    std::sort(groups.begin(), groups.end());
    groups.erase(std::unique(groups.begin(), groups.end()), groups.end());
    if (groups.empty() || groups.size() > kMaxClusters || button.times.size() > kMaxTimes ||
        button.device.size() > kMaxNameBytes || button.button.size() > kMaxNameBytes) {
        return "";
    }
    std::string out = "\x01";
    auto number = [&out](size_t value) {
        out += static_cast<char>(value);
        out += static_cast<char>(value >> 8);
    };
    for (const auto* text : {&button.device, &button.button}) {
        out += static_cast<char>(text->size());
        out += *text;
    }
    out += static_cast<char>(groups.size());
    for (uint16_t group : groups) {
        number(group);
    }
    number(button.times.size());
    for (size_t i = 0; i < button.times.size(); ++i) {
        const auto index = static_cast<uint8_t>(
            std::lower_bound(groups.begin(), groups.end(), button.times[i]) - groups.begin());
        if (i % 2 == 0) {
            out += static_cast<char>(index);
        } else {
            out.back() = static_cast<char>(static_cast<uint8_t>(out.back()) | index << 4);
        }
    }
    return out;
}

inline std::optional<IrButton> Unpack(std::string_view data) {
    size_t position = 0;
    bool valid = true;
    auto byte = [&]() -> size_t {
        if (position >= data.size()) {
            valid = false;
            return 0;
        }
        return static_cast<uint8_t>(data[position++]);
    };
    auto number = [&]() {
        const size_t low = byte();
        return low | byte() << 8;
    };
    auto text = [&]() {
        const size_t size = byte();
        if (size > kMaxNameBytes || size > data.size() - position) {
            valid = false;
            return std::string();
        }
        position += size;
        return std::string(data.substr(position - size, size));
    };
    IrButton button;
    if (byte() != 1) {
        return std::nullopt;
    }
    button.device = text();
    button.button = text();
    std::vector<uint16_t> groups(std::min(byte(), kMaxClusters));
    for (auto& group : groups) {
        group = static_cast<uint16_t>(number());
    }
    const size_t count = number();
    if (!valid || count > kMaxTimes || (count + 1) / 2 != data.size() - position) {
        return std::nullopt;
    }
    for (size_t i = 0; i < count; ++i) {
        const auto pair = static_cast<uint8_t>(data[position + i / 2]);
        const size_t index = i % 2 == 0 ? pair & 0x0F : pair >> 4;
        if (index >= groups.size()) {
            return std::nullopt;
        }
        button.times.push_back(groups[index]);
    }
    return button;
}

}  // namespace ir_code
