#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Wraps the Opus packets of the microphone (16 kHz mono) in an Ogg file, the only format that
// Telegram shows as a voice message. Free of ESP-IDF so it can be tested on the host.
namespace ogg_opus {

namespace detail {

inline void AppendLittleEndian(std::string& out, uint64_t value, int bytes) {
    for (int i = 0; i < bytes; ++i) {
        out += static_cast<char>(value >> (8 * i));
    }
}

inline uint32_t Crc(std::string_view data) {
    uint32_t crc = 0;
    for (char c : data) {
        crc ^= static_cast<uint32_t>(static_cast<uint8_t>(c)) << 24;
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc & 0x80000000u) ? (crc << 1) ^ 0x04C11DB7u : crc << 1;
        }
    }
    return crc;
}

// `segments` is the lacing table of the complete packets in `body`.
inline void AppendPage(std::string& out, uint8_t flags, uint64_t granule, uint32_t sequence,
                       const std::string& segments, const std::string& body) {
    std::string page = "OggS";
    page += '\0';
    page += static_cast<char>(flags);
    AppendLittleEndian(page, granule, 8);
    AppendLittleEndian(page, 1, 4);  // Stream serial number
    AppendLittleEndian(page, sequence, 4);
    AppendLittleEndian(page, 0, 4);  // CRC, filled in below
    page += static_cast<char>(segments.size());
    page += segments;
    page += body;
    const uint32_t crc = Crc(page);
    for (int i = 0; i < 4; ++i) {
        page[22 + i] = static_cast<char>(crc >> (8 * i));
    }
    out += page;
}

inline std::string Lacing(size_t size) {
    return std::string(size / 255, static_cast<char>(255)) + static_cast<char>(size % 255);
}

}  // namespace detail

// With DTX the encoder returns nothing for silence. Ogg needs a packet for every frame, so this
// makes one that only says "empty frames", with the same layout as a previous packet.
inline std::vector<uint8_t> SilentPacket(const std::vector<uint8_t>& previous) {
    if (previous.empty()) {
        return {0x18};  // One 60 ms SILK frame
    }
    if ((previous[0] & 0x03) == 3 && previous.size() > 1) {
        return {previous[0], static_cast<uint8_t>(previous[1] & 0x3F)};
    }
    return {previous[0]};
}

inline std::string Write(const std::vector<std::vector<uint8_t>>& packets, int frame_duration_ms) {
    constexpr uint8_t kFirstPage = 0x02;
    constexpr uint8_t kLastPage = 0x04;
    constexpr int kPreSkip = 312;
    std::string out;

    std::string head = "OpusHead";
    head += '\x01';  // Version
    head += '\x01';  // Channels
    detail::AppendLittleEndian(head, kPreSkip, 2);
    detail::AppendLittleEndian(head, 16000, 4);
    detail::AppendLittleEndian(head, 0, 3);  // Gain and channel mapping
    detail::AppendPage(out, kFirstPage, 0, 0, detail::Lacing(head.size()), head);

    const std::string vendor = "XiaoZhi";
    std::string tags = "OpusTags";
    detail::AppendLittleEndian(tags, vendor.size(), 4);
    tags += vendor;
    detail::AppendLittleEndian(tags, 0, 4);
    detail::AppendPage(out, 0, 0, 1, detail::Lacing(tags.size()), tags);

    constexpr size_t kPacketsPerPage = 16;
    uint32_t sequence = 2;
    uint64_t granule = 0;  // Always counted at 48 kHz
    std::vector<uint8_t> previous;
    for (size_t start = 0; start < packets.size(); start += kPacketsPerPage) {
        const size_t end = std::min(start + kPacketsPerPage, packets.size());
        std::string segments, body;
        for (size_t i = start; i < end; ++i) {
            const auto packet = packets[i].empty() ? SilentPacket(previous) : packets[i];
            if (!packets[i].empty()) {
                previous = packets[i];
            }
            segments += detail::Lacing(packet.size());
            body.append(packet.begin(), packet.end());
            granule += 48 * frame_duration_ms;
        }
        detail::AppendPage(out, end == packets.size() ? kLastPage : 0, granule, sequence++,
                           segments, body);
    }
    return out;
}

}  // namespace ogg_opus
