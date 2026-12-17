#pragma once

#include <cstdint>
#include <string>
#include <string_view>

// Text helpers for TelegramMessenger, kept free of ESP-IDF so they can be tested on the host.
namespace telegram_text {

inline int HexValue(char c) {
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

inline std::string Trim(std::string_view text) {
    const auto start = text.find_first_not_of(" \t\r\n");
    if (start == std::string_view::npos)
        return "";
    return std::string(text.substr(start, text.find_last_not_of(" \t\r\n") - start + 1));
}

// Value of a field in an application/x-www-form-urlencoded body.
inline std::string FormField(std::string_view body, std::string_view name) {
    while (!body.empty()) {
        const auto end = body.find('&');
        const auto pair = body.substr(0, end);
        body = end == std::string_view::npos ? std::string_view() : body.substr(end + 1);
        const auto equals = pair.find('=');
        if (equals == std::string_view::npos || pair.substr(0, equals) != name)
            continue;
        const auto value = pair.substr(equals + 1);
        std::string text;
        for (size_t i = 0; i < value.size(); ++i) {
            if (value[i] == '+') {
                text += ' ';
            } else if (value[i] == '%' && i + 2 < value.size() && HexValue(value[i + 1]) >= 0 &&
                       HexValue(value[i + 2]) >= 0) {
                text += static_cast<char>(HexValue(value[i + 1]) * 16 + HexValue(value[i + 2]));
                i += 2;
            } else {
                text += value[i];
            }
        }
        return Trim(text);
    }
    return "";
}

// "<digits>:<35 characters>". It becomes part of a URL, so nothing else may get through.
inline bool IsValidToken(std::string_view token) {
    const auto colon = token.find(':');
    if (colon == std::string_view::npos || colon < 5 || colon > 20)
        return false;
    for (char c : token.substr(0, colon)) {
        if (c < '0' || c > '9')
            return false;
    }
    const auto secret = token.substr(colon + 1);
    if (secret.size() < 30 || secret.size() > 60)
        return false;
    for (char c : secret) {
        const bool valid = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
                           (c >= 'A' && c <= 'Z') || c == '_' || c == '-';
        if (!valid)
            return false;
    }
    return true;
}

inline std::string EscapeHtml(std::string_view text) {
    std::string result;
    for (char c : text) {
        switch (c) {
            case '&':
                result += "&amp;";
                break;
            case '<':
                result += "&lt;";
                break;
            case '>':
                result += "&gt;";
                break;
            case '"':
                result += "&quot;";
                break;
            case '\'':
                result += "&#39;";
                break;
            default:
                result += c;
        }
    }
    return result;
}

// Lower case without Spanish accents, because speech recognition varies.
inline std::string NormalizeName(std::string_view name) {
    std::string result;
    const std::string text = Trim(name);
    for (size_t i = 0; i < text.size(); ++i) {
        const uint8_t c = text[i];
        if (c == 0xC3 && i + 1 < text.size()) {
            const uint8_t next = static_cast<uint8_t>(text[++i]) | 0x20;  // Also lower case
            switch (next) {
                case 0xA1:
                    result += 'a';
                    break;
                case 0xA9:
                    result += 'e';
                    break;
                case 0xAD:
                    result += 'i';
                    break;
                case 0xB3:
                    result += 'o';
                    break;
                case 0xBA:
                case 0xBC:
                    result += 'u';
                    break;
                case 0xB1:
                    result += 'n';
                    break;
                default:
                    result += static_cast<char>(c);
                    result += static_cast<char>(next);
            }
        } else {
            result += c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : static_cast<char>(c);
        }
    }
    return result;
}

// "Pablo" matches a contact saved as "Pablo" or "Pablo Díaz".
inline bool IsSamePerson(std::string_view spoken, std::string_view contact) {
    const auto a = NormalizeName(spoken);
    const auto b = NormalizeName(contact);
    return !a.empty() && (a == b || b.starts_with(a + " "));
}

}  // namespace telegram_text
