#pragma once

#include "yabhu/yabhu.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace yabhu::crypto {

void secure_zero(void* ptr, std::size_t size);
void random_bytes(std::uint8_t* out, std::size_t size);

std::array<std::uint8_t, 32> sha256(const std::uint8_t* data, std::size_t size);
std::array<std::uint8_t, 32> hmac_sha256(const std::uint8_t* key, std::size_t key_len,
                                         const std::uint8_t* data, std::size_t data_len);
std::array<std::uint8_t, 32> pbkdf2_hmac_sha256(const std::string& password,
                                                const std::uint8_t* salt, std::size_t salt_len,
                                                std::uint32_t iterations);

struct GcmCiphertext {
    std::vector<std::uint8_t> ciphertext;
    std::array<std::uint8_t, 16> tag{};
};

GcmCiphertext aes256_gcm_encrypt(const std::array<std::uint8_t, 32>& key,
                                 const std::uint8_t* iv, std::size_t iv_len,
                                 const std::uint8_t* aad, std::size_t aad_len,
                                 const std::uint8_t* plaintext, std::size_t plaintext_len);

std::vector<std::uint8_t> aes256_gcm_decrypt(const std::array<std::uint8_t, 32>& key,
                                             const std::uint8_t* iv, std::size_t iv_len,
                                             const std::uint8_t* aad, std::size_t aad_len,
                                             const std::uint8_t* ciphertext, std::size_t ciphertext_len,
                                             const std::array<std::uint8_t, 16>& tag);

bool is_encrypted_envelope(const std::vector<std::uint8_t>& bytes);
EncryptionMode envelope_mode(const std::vector<std::uint8_t>& bytes);

std::vector<std::uint8_t> protect_payload(const std::vector<std::uint8_t>& plaintext,
                                          const EncryptionConfig& config);
std::vector<std::uint8_t> unprotect_payload(const std::vector<std::uint8_t>& raw,
                                            const EncryptionConfig& config);

} // namespace yabhu::crypto
