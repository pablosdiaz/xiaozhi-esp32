#pragma once

#include <algorithm>
#include <cstdint>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "telegram_text.h"

// The songs on the memory card: which files count, how they are named aloud and which ones match
// what the user asked for. Free of ESP-IDF so it can be tested on the host.
namespace music_library {

constexpr size_t kMaxSongs = 3000;

inline bool IsSong(std::string_view name) {
    if (name.empty() || name.front() == '.') {
        return false;  // Hidden files, like the ones macOS leaves on cards
    }
    const auto dot = name.rfind('.');
    if (dot == std::string_view::npos) {
        return false;
    }
    std::string extension(name.substr(dot + 1));
    for (auto& c : extension) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return extension == "mp3";
}

// "Musica/Folklore/03 - Zamba_de_mi_esperanza.mp3" -> "Zamba de mi esperanza"
inline std::string Title(std::string_view path) {
    auto slash = path.rfind('/');
    std::string_view name = slash == std::string_view::npos ? path : path.substr(slash + 1);
    name = name.substr(0, name.rfind('.'));
    std::string title(name);
    std::replace(title.begin(), title.end(), '_', ' ');
    size_t start = 0;
    while (start < title.size() && std::isdigit(static_cast<unsigned char>(title[start]))) {
        ++start;
    }
    if (start > 0 && start < title.size()) {
        size_t after = start;
        while (after < title.size() && (title[after] == ' ' || title[after] == '-' ||
                                        title[after] == '.' || title[after] == ')')) {
            ++after;
        }
        if (after > start && after < title.size()) {
            title = title.substr(after);
        }
    }
    return telegram_text::Trim(title);
}

// The folder a song is in, or "" for the top of the card.
inline std::string Folder(std::string_view path) {
    auto slash = path.rfind('/');
    return slash == std::string_view::npos ? "" : std::string(path.substr(0, slash));
}

// Songs whose folder or name contains every word asked for, ignoring case and accents.
inline std::vector<size_t> Find(const std::vector<std::string>& songs, std::string_view query) {
    std::vector<std::string> words;
    std::string normalized = telegram_text::NormalizeName(std::string(query));
    size_t start = 0;
    while (start < normalized.size()) {
        size_t end = normalized.find(' ', start);
        if (end == std::string::npos)
            end = normalized.size();
        if (end > start)
            words.push_back(normalized.substr(start, end - start));
        start = end + 1;
    }
    std::vector<size_t> found;
    for (size_t i = 0; i < songs.size(); ++i) {
        std::string haystack = songs[i];
        std::replace(haystack.begin(), haystack.end(), '_', ' ');
        std::replace(haystack.begin(), haystack.end(), '/', ' ');
        std::replace(haystack.begin(), haystack.end(), '-', ' ');
        haystack = telegram_text::NormalizeName(haystack);
        if (std::all_of(words.begin(), words.end(), [&](const std::string& word) {
                return haystack.find(word) != std::string::npos;
            })) {
            found.push_back(i);
        }
    }
    return found;
}

inline void Shuffle(std::vector<size_t>& order, uint32_t seed) {
    std::minstd_rand random(seed);  // Small: std::mt19937 needs 2.5 KB of stack
    std::shuffle(order.begin(), order.end(), random);
}

// What is on the card, for the assistant: folders with how many songs, and some titles.
inline std::string Describe(const std::vector<std::string>& songs, const std::vector<size_t>& shown,
                            size_t max_titles) {
    std::vector<std::pair<std::string, int>> folders;
    for (size_t index : shown) {
        const std::string folder = Folder(songs[index]);
        auto it = std::find_if(folders.begin(), folders.end(),
                               [&](const auto& entry) { return entry.first == folder; });
        if (it == folders.end()) {
            folders.push_back({folder, 1});
        } else {
            ++it->second;
        }
    }
    std::string text =
        std::to_string(shown.size()) + (shown.size() == 1 ? " canción" : " canciones");
    if (!folders.empty() && !(folders.size() == 1 && folders[0].first.empty())) {
        text += " en carpetas:";
        for (size_t i = 0; i < folders.size() && i < 12; ++i) {
            text += (i == 0 ? " " : ", ") +
                    (folders[i].first.empty() ? std::string("sueltas") : folders[i].first) + " (" +
                    std::to_string(folders[i].second) + ")";
        }
        if (folders.size() > 12)
            text += " y más";
    }
    text += ".";
    if (!shown.empty() && max_titles > 0) {
        text += " Por ejemplo:";
        for (size_t i = 0; i < shown.size() && i < max_titles; ++i) {
            text += (i == 0 ? " " : ", ") + Title(songs[shown[i]]);
        }
        text += ".";
    }
    return text;
}

}  // namespace music_library
