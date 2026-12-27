#pragma once

#include <psa/crypto.h>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// Protects the traffic between this device and the phone app on the local network. Everyone on the
// same Wi-Fi can reach the phone, so requests and answers are encrypted and authenticated with
// AES-128-GCM and a key shared when both are linked. A sealed message is iv + ciphertext + tag.
// Only depends on PSA Crypto, so it can be tested on the host.
namespace phone_crypto {

constexpr size_t kKeyBytes = 16;
constexpr size_t kIvBytes = 12;
constexpr size_t kTagBytes = 16;

using Key = std::array<uint8_t, kKeyBytes>;
using Iv = std::array<uint8_t, kIvBytes>;

inline std::string ToHex(const uint8_t* data, size_t size) {
    constexpr const char* digits = "0123456789abcdef";
    std::string text;
    for (size_t i = 0; i < size; ++i) {
        text += digits[data[i] >> 4];
        text += digits[data[i] & 15];
    }
    return text;
}

// Exactly 32 lower case hexadecimal digits.
inline bool IsHex128(std::string_view text) {
    if (text.size() != 32)
        return false;
    for (char c : text) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
            return false;
    }
    return true;
}

inline std::optional<Key> ParseKey(std::string_view text) {
    if (!IsHex128(text))
        return std::nullopt;
    auto value = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
    Key key;
    for (size_t i = 0; i < key.size(); ++i) {
        key[i] = static_cast<uint8_t>(value(text[2 * i]) * 16 + value(text[2 * i + 1]));
    }
    return key;
}

inline const uint8_t* Bytes(std::string_view text) {
    return reinterpret_cast<const uint8_t*>(text.data());
}

inline psa_key_id_t Import(const Key& key, psa_key_usage_t usage) {
    psa_key_id_t id = PSA_KEY_ID_NULL;
    if (psa_crypto_init() != PSA_SUCCESS)
        return id;
    psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&attributes, PSA_KEY_TYPE_AES);
    psa_set_key_bits(&attributes, 8 * kKeyBytes);
    psa_set_key_usage_flags(&attributes, usage);
    psa_set_key_algorithm(&attributes, PSA_ALG_GCM);
    if (psa_import_key(&attributes, key.data(), key.size(), &id) != PSA_SUCCESS)
        id = PSA_KEY_ID_NULL;
    psa_reset_key_attributes(&attributes);
    return id;
}

// `context` is authenticated but not sent: both sides must agree on it. `iv` must never repeat.
inline std::optional<std::string> Seal(const Key& key, const Iv& iv, std::string_view context,
                                       std::string_view text) {
    const psa_key_id_t id = Import(key, PSA_KEY_USAGE_ENCRYPT);
    std::string sealed(iv.begin(), iv.end());
    sealed.resize(kIvBytes + text.size() + kTagBytes);
    size_t size = 0;
    const auto status = psa_aead_encrypt(id, PSA_ALG_GCM, iv.data(), iv.size(), Bytes(context),
                                         context.size(), Bytes(text), text.size(),
                                         reinterpret_cast<uint8_t*>(sealed.data()) + kIvBytes,
                                         sealed.size() - kIvBytes, &size);
    psa_destroy_key(id);
    if (status != PSA_SUCCESS || size != sealed.size() - kIvBytes)
        return std::nullopt;
    return sealed;
}

inline std::optional<std::string> Open(const Key& key, std::string_view context,
                                       std::string_view sealed) {
    if (sealed.size() < kIvBytes + kTagBytes)
        return std::nullopt;
    const psa_key_id_t id = Import(key, PSA_KEY_USAGE_DECRYPT);
    std::string text(sealed.size() - kIvBytes, '\0');  // Some drivers need room for the tag
    size_t size = 0;
    const auto status =
        psa_aead_decrypt(id, PSA_ALG_GCM, Bytes(sealed), kIvBytes, Bytes(context), context.size(),
                         Bytes(sealed) + kIvBytes, sealed.size() - kIvBytes,
                         reinterpret_cast<uint8_t*>(text.data()), text.size(), &size);
    psa_destroy_key(id);
    if (status != PSA_SUCCESS)
        return std::nullopt;
    text.resize(size);
    return text;
}

}  // namespace phone_crypto
