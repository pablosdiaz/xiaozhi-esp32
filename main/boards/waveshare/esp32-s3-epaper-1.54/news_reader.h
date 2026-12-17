#pragma once

#include <cstdint>
#include <expected>
#include <string>

// Reads the main headlines of a few newspapers from their front pages when the user asks.
class NewsReader {
public:
    void Initialize();

private:
    struct Source {
        const char* id;
        const char* name;
        const char* url;
        std::string cached;
        int64_t cached_at_us = 0;
    };
    Source sources_[2] = {
        {"infobae", "Infobae", "https://www.infobae.com/"},
        {"lagaceta", "La Gaceta de Tucumán", "https://www.lagaceta.com.ar/"},
    };

    static std::expected<std::string, std::string> Download(const Source& source);
};
