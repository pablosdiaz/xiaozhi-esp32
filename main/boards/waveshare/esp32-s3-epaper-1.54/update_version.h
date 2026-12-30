#pragma once

#include <optional>
#include <string>
#include <string_view>

// Pieces of the Wi-Fi update that do not need the device, so they can be tested on the host.
namespace update_version {

// The release publishes `version.txt` with the build number, e.g. "16\n".
inline std::optional<int> Parse(std::string_view text) {
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' ')) {
        text.remove_suffix(1);
    }
    if (text.empty() || text.size() > 9) {
        return std::nullopt;
    }
    int value = 0;
    for (char c : text) {
        if (c < '0' || c > '9') {
            return std::nullopt;
        }
        value = value * 10 + (c - '0');
    }
    return value > 0 ? std::optional<int>(value) : std::nullopt;
}

// GitHub answers a download with a redirect to its file storage. Only encrypted addresses are
// followed, so nobody on the network can hand the device another program.
inline bool IsSafeRedirect(std::string_view location) {
    return location.starts_with("https://") && location.size() > 8 &&
           location.find_first_of(" \r\n") == std::string_view::npos;
}

inline std::string ReleaseUrl(std::string_view repository, int version, std::string_view file) {
    return "https://github.com/" + std::string(repository) + "/releases/download/asistente-" +
           std::to_string(version) + "/" + std::string(file);
}

inline std::string LatestUrl(std::string_view repository, std::string_view file) {
    return "https://github.com/" + std::string(repository) + "/releases/latest/download/" +
           std::string(file);
}

}  // namespace update_version
