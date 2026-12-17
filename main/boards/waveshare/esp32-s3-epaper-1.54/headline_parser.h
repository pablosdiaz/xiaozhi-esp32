#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Picks the first headlines (<h2>) out of a newspaper front page while it downloads, so the page
// never has to fit in memory. Free of ESP-IDF so it can be tested on the host.
class HeadlineParser {
public:
    explicit HeadlineParser(size_t limit) : limit_(limit) {}

    bool done() const { return headlines_.size() >= limit_; }
    const std::vector<std::string>& headlines() const { return headlines_; }

    void Feed(std::string_view html) {
        for (char c : html) {
            if (done()) {
                return;
            }
            if (!skip_until_.empty()) {
                tail_ += Lower(c);
                if (tail_.size() > skip_until_.size()) {
                    tail_.erase(0, 1);
                }
                if (tail_ == skip_until_) {
                    skip_until_.clear();
                    tail_.clear();
                    in_tag_ = true;
                    tag_ = "/";
                }
            } else if (in_tag_) {
                if (c == '>') {
                    in_tag_ = false;
                    EndTag();
                } else if (tag_.size() < kMaxTagBytes) {
                    tag_ += Lower(c);
                }
            } else if (c == '<') {
                in_tag_ = true;
                tag_.clear();
            } else if (in_headline_ && text_.size() < kMaxTextBytes) {
                text_ += c;
            }
        }
    }

private:
    static constexpr size_t kMaxTagBytes = 12;
    static constexpr size_t kMaxTextBytes = 600;
    // Section names such as "Deportes" also use <h2>
    static constexpr size_t kMinCharacters = 25;

    const size_t limit_;
    std::vector<std::string> headlines_;
    bool in_tag_ = false;
    bool in_headline_ = false;
    std::string tag_;
    std::string text_;
    std::string skip_until_;
    std::string tail_;

    static char Lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }

    void EndTag() {
        const std::string name = tag_.substr(0, tag_.find_first_of(" \t\r\n/", 1));
        if (name == "script" || name == "style") {
            skip_until_ = "</" + name;
        } else if (name == "h2") {
            in_headline_ = true;
            text_.clear();
        } else if (name == "/h2") {
            if (in_headline_) {
                AddHeadline(Clean(text_));
            }
            in_headline_ = false;
        } else if (name == "br" && in_headline_) {
            text_ += ' ';
        }
    }

    void AddHeadline(std::string text) {
        const auto characters = std::count_if(text.begin(), text.end(), [](char c) {
            return (static_cast<uint8_t>(c) & 0xC0) != 0x80;
        });
        if (static_cast<size_t>(characters) < kMinCharacters ||
            std::find(headlines_.begin(), headlines_.end(), text) != headlines_.end()) {
            return;
        }
        headlines_.push_back(std::move(text));
    }

    static void AppendUtf8(std::string& text, uint32_t code) {
        if (code < 0x80) {
            text += static_cast<char>(code);
        } else if (code < 0x800) {
            text += static_cast<char>(0xC0 | code >> 6);
            text += static_cast<char>(0x80 | (code & 0x3F));
        } else if (code < 0x10000) {
            text += static_cast<char>(0xE0 | code >> 12);
            text += static_cast<char>(0x80 | (code >> 6 & 0x3F));
            text += static_cast<char>(0x80 | (code & 0x3F));
        } else if (code < 0x110000) {
            text += static_cast<char>(0xF0 | code >> 18);
            text += static_cast<char>(0x80 | (code >> 12 & 0x3F));
            text += static_cast<char>(0x80 | (code >> 6 & 0x3F));
            text += static_cast<char>(0x80 | (code & 0x3F));
        }
    }

    // Returns 0 when the entity is unknown.
    static uint32_t EntityCode(const std::string& name) {
        if (name.size() > 1 && name[0] == '#') {
            const bool hex = name[1] == 'x' || name[1] == 'X';
            return std::strtoul(name.c_str() + (hex ? 2 : 1), nullptr, hex ? 16 : 10);
        }
        static constexpr std::pair<const char*, uint32_t> entities[] = {
            {"amp", '&'},      {"lt", '<'},       {"gt", '>'},       {"quot", '"'},
            {"apos", '\''},    {"nbsp", ' '},     {"aacute", 0xE1},  {"eacute", 0xE9},
            {"iacute", 0xED},  {"oacute", 0xF3},  {"uacute", 0xFA},  {"uuml", 0xFC},
            {"ntilde", 0xF1},  {"Aacute", 0xC1},  {"Eacute", 0xC9},  {"Iacute", 0xCD},
            {"Oacute", 0xD3},  {"Uacute", 0xDA},  {"Ntilde", 0xD1},  {"iexcl", 0xA1},
            {"iquest", 0xBF},  {"deg", 0xB0},     {"ordm", 0xBA},    {"laquo", 0xAB},
            {"raquo", 0xBB},   {"ndash", 0x2013}, {"mdash", 0x2014}, {"lsquo", 0x2018},
            {"rsquo", 0x2019}, {"ldquo", 0x201C}, {"rdquo", 0x201D}, {"hellip", 0x2026},
        };
        for (const auto& [entity, code] : entities) {
            if (name == entity) {
                return code;
            }
        }
        return 0;
    }

    // Decodes entities and collapses white space.
    static std::string Clean(const std::string& raw) {
        std::string decoded;
        for (size_t i = 0; i < raw.size(); ++i) {
            if (raw[i] == '&') {
                const auto end = raw.find(';', i);
                if (end != std::string::npos && end - i <= 10) {
                    const uint32_t code = EntityCode(raw.substr(i + 1, end - i - 1));
                    if (code != 0) {
                        AppendUtf8(decoded, code);
                        i = end;
                        continue;
                    }
                }
            }
            decoded += raw[i];
        }
        std::string text;
        for (char c : decoded) {
            if (static_cast<uint8_t>(c) <= ' ') {
                if (!text.empty() && text.back() != ' ') {
                    text += ' ';
                }
            } else {
                text += c;
            }
        }
        if (!text.empty() && text.back() == ' ') {
            text.pop_back();
        }
        return text;
    }
};
