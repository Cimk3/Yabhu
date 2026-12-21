#include "crypto.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

// Default hardcoded key for EncryptionMode::Hardcoded.
// Can be overridden at compile time via -DYABHU_HARDCODED_KEY="your-key".
#ifndef YABHU_HARDCODED_KEY
#define YABHU_HARDCODED_KEY "yabhu-default-hardcoded-key-v1"
#endif

namespace yabhu::crypto {
namespace {

inline constexpr std::uint32_t DEFAULT_PBKDF2_ITERATIONS = 100000;
inline constexpr std::size_t ENVELOPE_HEADER_SIZE = 44; // 8 magic + 1 mode + 3 rsv + 4 iter + 16 salt + 12 nonce
inline constexpr std::size_t ENVELOPE_OVERHEAD = ENVELOPE_HEADER_SIZE + 16; // + 16 GCM tag

inline std::uint32_t load_be32(const std::uint8_t* p) {
    return (static_cast<std::uint32_t>(p[0]) << 24) |
           (static_cast<std::uint32_t>(p[1]) << 16) |
           (static_cast<std::uint32_t>(p[2]) << 8) |
           static_cast<std::uint32_t>(p[3]);
}
inline void store_be32(std::uint8_t* p, std::uint32_t v) {
    p[0] = static_cast<std::uint8_t>(v >> 24);
    p[1] = static_cast<std::uint8_t>(v >> 16);
    p[2] = static_cast<std::uint8_t>(v >> 8);
    p[3] = static_cast<std::uint8_t>(v);
}
inline void store_be64(std::uint8_t* p, std::uint64_t v) {
    for (int i = 7; i >= 0; --i) { p[i] = static_cast<std::uint8_t>(v & 0xFFu); v >>= 8; }
}
inline std::uint32_t rotr32(std::uint32_t x, unsigned n) { return (x >> n) | (x << (32 - n)); }

// ==================== SHA-256 (FIPS 180-4) ====================
struct Sha256Ctx {
    std::uint32_t state[8]{
        0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
        0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u
    };
    std::uint64_t bitlen{0};
    std::uint8_t buf[64]{};
    std::size_t buflen{0};

    void compress(const std::uint8_t block[64]) {
        static constexpr std::uint32_t k[64] = {
            0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
            0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
            0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
            0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
            0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
            0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
            0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
            0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
        };
        std::uint32_t w[64];
        for (int i = 0; i < 16; ++i) w[i] = load_be32(block + i * 4);
        for (int i = 16; i < 64; ++i) {
            const std::uint32_t s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const std::uint32_t s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        std::uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
        std::uint32_t e = state[4], f = state[5], g = state[6], h = state[7];
        for (int i = 0; i < 64; ++i) {
            const std::uint32_t S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
            const std::uint32_t ch = (e & f) ^ ((~e) & g);
            const std::uint32_t t1 = h + S1 + ch + k[i] + w[i];
            const std::uint32_t S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
            const std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const std::uint32_t t2 = S0 + maj;
            h = g; g = f; f = e; e = d + t1;
            d = c; c = b; b = a; a = t1 + t2;
        }
        state[0] += a; state[1] += b; state[2] += c; state[3] += d;
        state[4] += e; state[5] += f; state[6] += g; state[7] += h;
    }

    void update(const std::uint8_t* data, std::size_t len) {
        bitlen += static_cast<std::uint64_t>(len) * 8;
        std::size_t i = 0;
        if (buflen > 0) {
            const std::size_t take = std::min(64 - buflen, len);
            std::memcpy(buf + buflen, data, take);
            buflen += take;
            i += take;
            if (buflen == 64) { compress(buf); buflen = 0; }
        }
        while (i + 64 <= len) { compress(data + i); i += 64; }
        if (i < len) { std::memcpy(buf, data + i, len - i); buflen = len - i; }
    }

    std::array<std::uint8_t, 32> finish() {
        buf[buflen++] = 0x80;
        if (buflen > 56) {
            std::memset(buf + buflen, 0, 64 - buflen);
            compress(buf);
            buflen = 0;
        }
        std::memset(buf + buflen, 0, 56 - buflen);
        store_be64(buf + 56, bitlen);
        compress(buf);
        std::array<std::uint8_t, 32> digest{};
        for (int i = 0; i < 8; ++i) store_be32(digest.data() + i * 4, state[i]);
        return digest;
    }
};

// ==================== AES-256 (FIPS 197) ====================
constexpr std::uint8_t SBOX[256] = {
    0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,
    0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
    0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,
    0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
    0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,
    0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
    0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,
    0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
    0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,
    0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
    0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,
    0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
    0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,
    0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
    0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,
    0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16
};

inline std::uint8_t xtime(std::uint8_t x) {
    return static_cast<std::uint8_t>((x << 1) ^ ((x & 0x80u) ? 0x1bu : 0x00u));
}

struct Aes256 {
    std::uint8_t rk[240]{}; // 15 round keys * 16 bytes

    explicit Aes256(const std::array<std::uint8_t, 32>& key) {
        std::memcpy(rk, key.data(), 32);
        std::uint8_t rcon = 0x01;
        for (int i = 32; i < 240; i += 4) {
            std::uint8_t t[4] = {rk[i - 4], rk[i - 3], rk[i - 2], rk[i - 1]};
            if (i % 32 == 0) {
                const std::uint8_t tmp = t[0];
                t[0] = static_cast<std::uint8_t>(SBOX[t[1]] ^ rcon);
                t[1] = SBOX[t[2]];
                t[2] = SBOX[t[3]];
                t[3] = SBOX[tmp];
                rcon = xtime(rcon);
            } else if (i % 32 == 16) {
                for (int j = 0; j < 4; ++j) t[j] = SBOX[t[j]];
            }
            for (int j = 0; j < 4; ++j) rk[i + j] = static_cast<std::uint8_t>(rk[i - 32 + j] ^ t[j]);
        }
    }

    ~Aes256() { secure_zero(rk, sizeof(rk)); }

    void encrypt_block(const std::uint8_t in[16], std::uint8_t out[16]) const {
        std::uint8_t s[16];
        for (int i = 0; i < 16; ++i) s[i] = static_cast<std::uint8_t>(in[i] ^ rk[i]);
        for (int round = 1; round <= 14; ++round) {
            for (int i = 0; i < 16; ++i) s[i] = SBOX[s[i]];
            // ShiftRows
            std::uint8_t t;
            t = s[1]; s[1] = s[5]; s[5] = s[9]; s[9] = s[13]; s[13] = t;
            std::swap(s[2], s[10]); std::swap(s[6], s[14]);
            t = s[15]; s[15] = s[11]; s[11] = s[7]; s[7] = s[3]; s[3] = t;
            if (round < 14) {
                // MixColumns
                for (int c = 0; c < 4; ++c) {
                    const int b = c * 4;
                    const std::uint8_t a0 = s[b], a1 = s[b + 1], a2 = s[b + 2], a3 = s[b + 3];
                    const std::uint8_t xo = static_cast<std::uint8_t>(a0 ^ a1 ^ a2 ^ a3);
                    s[b]     = static_cast<std::uint8_t>(a0 ^ xo ^ xtime(static_cast<std::uint8_t>(a0 ^ a1)));
                    s[b + 1] = static_cast<std::uint8_t>(a1 ^ xo ^ xtime(static_cast<std::uint8_t>(a1 ^ a2)));
                    s[b + 2] = static_cast<std::uint8_t>(a2 ^ xo ^ xtime(static_cast<std::uint8_t>(a2 ^ a3)));
                    s[b + 3] = static_cast<std::uint8_t>(a3 ^ xo ^ xtime(static_cast<std::uint8_t>(a3 ^ a0)));
                }
            }
            const std::uint8_t* rkey = rk + round * 16;
            for (int i = 0; i < 16; ++i) s[i] = static_cast<std::uint8_t>(s[i] ^ rkey[i]);
        }
        std::memcpy(out, s, 16);
    }
};

// ==================== GHASH (NIST SP 800-38D) ====================
void gf128_mul(std::uint8_t x[16], const std::uint8_t y[16]) {
    std::uint8_t z[16]{};
    std::uint8_t v[16];
    std::memcpy(v, y, 16);
    for (int i = 0; i < 16; ++i) {
        for (int bit = 7; bit >= 0; --bit) {
            if ((x[i] >> bit) & 1u) {
                for (int k = 0; k < 16; ++k) z[k] ^= v[k];
            }
            const bool lsb = (v[15] & 1u) != 0;
            for (int k = 15; k > 0; --k) v[k] = static_cast<std::uint8_t>((v[k] >> 1) | ((v[k - 1] & 1u) << 7));
            v[0] >>= 1;
            if (lsb) v[0] ^= 0xe1u;
        }
    }
    std::memcpy(x, z, 16);
}

void ghash_update(std::uint8_t acc[16], const std::uint8_t h[16], const std::uint8_t* data, std::size_t len) {
    std::size_t off = 0;
    while (off + 16 <= len) {
        for (int i = 0; i < 16; ++i) acc[i] ^= data[off + i];
        gf128_mul(acc, h);
        off += 16;
    }
    if (off < len) {
        for (std::size_t i = 0; i < len - off; ++i) acc[i] ^= data[off + i];
        gf128_mul(acc, h);
    }
}

void inc32(std::uint8_t block[16]) {
    const std::uint32_t ctr = load_be32(block + 12) + 1u;
    store_be32(block + 12, ctr);
}

void compute_j0(const std::uint8_t h[16], const std::uint8_t* iv, std::size_t iv_len, std::uint8_t j0[16]) {
    std::memset(j0, 0, 16);
    if (iv_len == 12) {
        std::memcpy(j0, iv, 12);
        j0[15] = 1;
    } else {
        ghash_update(j0, h, iv, iv_len);
        std::uint8_t len_block[16]{};
        store_be64(len_block + 8, static_cast<std::uint64_t>(iv_len) * 8);
        ghash_update(j0, h, len_block, 16);
    }
}

void gctr(const Aes256& aes, const std::uint8_t icb[16], const std::uint8_t* in, std::uint8_t* out, std::size_t len) {
    std::uint8_t cb[16];
    std::memcpy(cb, icb, 16);
    std::uint8_t ks[16];
    std::size_t off = 0;
    while (off < len) {
        aes.encrypt_block(cb, ks);
        inc32(cb);
        const std::size_t chunk = std::min<std::size_t>(16, len - off);
        for (std::size_t i = 0; i < chunk; ++i) out[off + i] = static_cast<std::uint8_t>(in[off + i] ^ ks[i]);
        off += chunk;
    }
    secure_zero(ks, sizeof(ks));
}

std::array<std::uint8_t, 32> hardcoded_key_bytes() {
    const std::string raw = YABHU_HARDCODED_KEY;
    static constexpr char domain[] = "yabhu-hardcoded-aes256-gcm-key";
    return hmac_sha256(reinterpret_cast<const std::uint8_t*>(domain), sizeof(domain) - 1,
                       reinterpret_cast<const std::uint8_t*>(raw.data()), raw.size());
}

} // namespace

void secure_zero(void* ptr, std::size_t size) {
    volatile std::uint8_t* p = static_cast<volatile std::uint8_t*>(ptr);
    for (std::size_t i = 0; i < size; ++i) p[i] = 0;
}

void random_bytes(std::uint8_t* out, std::size_t size) {
    if (size == 0) return;
#ifdef _WIN32
    if (BCryptGenRandom(nullptr, out, static_cast<ULONG>(size), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0)
        throw DbError("Failed to generate cryptographically secure random bytes");
#else
    std::ifstream in("/dev/urandom", std::ios::binary);
    if (!in || !in.read(reinterpret_cast<char*>(out), static_cast<std::streamsize>(size)))
        throw DbError("Failed to generate cryptographically secure random bytes");
#endif
}

std::array<std::uint8_t, 32> sha256(const std::uint8_t* data, std::size_t size) {
    Sha256Ctx ctx;
    if (size > 0) ctx.update(data, size);
    return ctx.finish();
}

std::array<std::uint8_t, 32> hmac_sha256(const std::uint8_t* key, std::size_t key_len,
                                         const std::uint8_t* data, std::size_t data_len) {
    std::uint8_t k_block[64]{};
    if (key_len > 64) {
        const auto hashed = sha256(key, key_len);
        std::memcpy(k_block, hashed.data(), 32);
    } else if (key_len > 0) {
        std::memcpy(k_block, key, key_len);
    }
    std::uint8_t i_pad[64], o_pad[64];
    for (int i = 0; i < 64; ++i) {
        i_pad[i] = static_cast<std::uint8_t>(k_block[i] ^ 0x36u);
        o_pad[i] = static_cast<std::uint8_t>(k_block[i] ^ 0x5cu);
    }
    Sha256Ctx inner;
    inner.update(i_pad, 64);
    if (data_len > 0) inner.update(data, data_len);
    const auto inner_hash = inner.finish();

    Sha256Ctx outer;
    outer.update(o_pad, 64);
    outer.update(inner_hash.data(), 32);
    const auto result = outer.finish();
    secure_zero(k_block, sizeof(k_block));
    secure_zero(i_pad, sizeof(i_pad));
    secure_zero(o_pad, sizeof(o_pad));
    return result;
}

std::array<std::uint8_t, 32> pbkdf2_hmac_sha256(const std::string& password,
                                                const std::uint8_t* salt, std::size_t salt_len,
                                                std::uint32_t iterations) {
    if (iterations == 0) throw DbError("PBKDF2 iteration count must be positive");
    std::vector<std::uint8_t> block(salt_len + 4);
    if (salt_len > 0) std::memcpy(block.data(), salt, salt_len);
    store_be32(block.data() + salt_len, 1u);
    auto u = hmac_sha256(reinterpret_cast<const std::uint8_t*>(password.data()), password.size(),
                         block.data(), block.size());
    auto t = u;
    for (std::uint32_t i = 1; i < iterations; ++i) {
        u = hmac_sha256(reinterpret_cast<const std::uint8_t*>(password.data()), password.size(),
                        u.data(), u.size());
        for (std::size_t j = 0; j < 32; ++j) t[j] ^= u[j];
    }
    secure_zero(u.data(), u.size());
    return t;
}

GcmCiphertext aes256_gcm_encrypt(const std::array<std::uint8_t, 32>& key,
                                 const std::uint8_t* iv, std::size_t iv_len,
                                 const std::uint8_t* aad, std::size_t aad_len,
                                 const std::uint8_t* plaintext, std::size_t plaintext_len) {
    if (iv_len == 0) throw DbError("AES-GCM IV cannot be empty");
    Aes256 aes(key);
    std::uint8_t zero[16]{};
    std::uint8_t h[16]{};
    aes.encrypt_block(zero, h);

    std::uint8_t j0[16];
    compute_j0(h, iv, iv_len, j0);

    std::uint8_t icb[16];
    std::memcpy(icb, j0, 16);
    inc32(icb);

    GcmCiphertext out;
    out.ciphertext.resize(plaintext_len);
    if (plaintext_len > 0) gctr(aes, icb, plaintext, out.ciphertext.data(), plaintext_len);

    std::uint8_t s[16]{};
    if (aad_len > 0) ghash_update(s, h, aad, aad_len);
    if (plaintext_len > 0) ghash_update(s, h, out.ciphertext.data(), plaintext_len);
    std::uint8_t lengths[16]{};
    store_be64(lengths, static_cast<std::uint64_t>(aad_len) * 8);
    store_be64(lengths + 8, static_cast<std::uint64_t>(plaintext_len) * 8);
    ghash_update(s, h, lengths, 16);

    gctr(aes, j0, s, out.tag.data(), 16);
    secure_zero(h, sizeof(h));
    secure_zero(j0, sizeof(j0));
    secure_zero(s, sizeof(s));
    return out;
}

std::vector<std::uint8_t> aes256_gcm_decrypt(const std::array<std::uint8_t, 32>& key,
                                             const std::uint8_t* iv, std::size_t iv_len,
                                             const std::uint8_t* aad, std::size_t aad_len,
                                             const std::uint8_t* ciphertext, std::size_t ciphertext_len,
                                             const std::array<std::uint8_t, 16>& tag) {
    if (iv_len == 0) throw DbError("AES-GCM IV cannot be empty");
    Aes256 aes(key);
    std::uint8_t zero[16]{};
    std::uint8_t h[16]{};
    aes.encrypt_block(zero, h);

    std::uint8_t j0[16];
    compute_j0(h, iv, iv_len, j0);

    std::uint8_t s[16]{};
    if (aad_len > 0) ghash_update(s, h, aad, aad_len);
    if (ciphertext_len > 0) ghash_update(s, h, ciphertext, ciphertext_len);
    std::uint8_t lengths[16]{};
    store_be64(lengths, static_cast<std::uint64_t>(aad_len) * 8);
    store_be64(lengths + 8, static_cast<std::uint64_t>(ciphertext_len) * 8);
    ghash_update(s, h, lengths, 16);

    std::uint8_t expected[16]{};
    gctr(aes, j0, s, expected, 16);

    std::uint8_t diff = 0;
    for (int i = 0; i < 16; ++i) diff |= static_cast<std::uint8_t>(expected[i] ^ tag[i]);
    if (diff != 0) {
        secure_zero(h, sizeof(h));
        secure_zero(j0, sizeof(j0));
        secure_zero(s, sizeof(s));
        secure_zero(expected, sizeof(expected));
        throw DbError("Decryption failed: invalid key/password or tampered data");
    }

    std::uint8_t icb[16];
    std::memcpy(icb, j0, 16);
    inc32(icb);
    std::vector<std::uint8_t> plaintext(ciphertext_len);
    if (ciphertext_len > 0) gctr(aes, icb, ciphertext, plaintext.data(), ciphertext_len);
    secure_zero(h, sizeof(h));
    secure_zero(j0, sizeof(j0));
    secure_zero(s, sizeof(s));
    secure_zero(expected, sizeof(expected));
    return plaintext;
}

bool is_encrypted_envelope(const std::vector<std::uint8_t>& bytes) {
    return bytes.size() >= ENVELOPE_OVERHEAD && std::memcmp(bytes.data(), "YENC0001", 8) == 0;
}

EncryptionMode envelope_mode(const std::vector<std::uint8_t>& bytes) {
    if (!is_encrypted_envelope(bytes)) return EncryptionMode::Plain;
    const auto mode = bytes[8];
    if (mode == static_cast<std::uint8_t>(EncryptionMode::Hardcoded)) return EncryptionMode::Hardcoded;
    if (mode == static_cast<std::uint8_t>(EncryptionMode::Password)) return EncryptionMode::Password;
    throw DbError("Unsupported encryption mode in database file");
}

std::vector<std::uint8_t> protect_payload(const std::vector<std::uint8_t>& plaintext,
                                          const EncryptionConfig& config) {
    if (config.mode == EncryptionMode::Plain) return plaintext;
    if (config.mode == EncryptionMode::Password && config.password.empty())
        throw DbError("Password encryption requires a non-empty password");

    std::uint8_t header[ENVELOPE_HEADER_SIZE]{};
    std::memcpy(header, "YENC0001", 8);
    header[8] = static_cast<std::uint8_t>(config.mode);
    const std::uint32_t iterations = config.mode == EncryptionMode::Password ? DEFAULT_PBKDF2_ITERATIONS : 0u;
    std::memcpy(header + 12, &iterations, 4);
    random_bytes(header + 16, 16); // salt
    random_bytes(header + 32, 12); // nonce

    std::array<std::uint8_t, 32> key{};
    if (config.mode == EncryptionMode::Hardcoded) {
        auto base = hardcoded_key_bytes();
        key = hmac_sha256(base.data(), base.size(), header + 16, 16);
        secure_zero(base.data(), base.size());
    } else {
        key = pbkdf2_hmac_sha256(config.password, header + 16, 16, iterations);
    }

    auto enc = aes256_gcm_encrypt(key, header + 32, 12, header, ENVELOPE_HEADER_SIZE,
                                  plaintext.data(), plaintext.size());
    secure_zero(key.data(), key.size());

    std::vector<std::uint8_t> result;
    result.reserve(ENVELOPE_OVERHEAD + enc.ciphertext.size());
    result.insert(result.end(), header, header + ENVELOPE_HEADER_SIZE);
    result.insert(result.end(), enc.tag.begin(), enc.tag.end());
    result.insert(result.end(), enc.ciphertext.begin(), enc.ciphertext.end());
    return result;
}

std::vector<std::uint8_t> unprotect_payload(const std::vector<std::uint8_t>& raw,
                                            const EncryptionConfig& config) {
    if (!is_encrypted_envelope(raw)) {
        if (raw.size() >= 8 && std::memcmp(raw.data(), "YENC", 4) == 0)
            throw DbError("Corrupt or unsupported encrypted database envelope");
        return raw; // Plaintext snapshot (readable regardless of target mode, e.g. for upgrade/rekey).
    }
    const auto mode = envelope_mode(raw);
    std::uint32_t iterations = 0;
    std::memcpy(&iterations, raw.data() + 12, 4);
    const std::uint8_t* salt = raw.data() + 16;
    const std::uint8_t* nonce = raw.data() + 32;
    std::array<std::uint8_t, 16> tag{};
    std::memcpy(tag.data(), raw.data() + ENVELOPE_HEADER_SIZE, 16);
    const std::uint8_t* ciphertext = raw.data() + ENVELOPE_OVERHEAD;
    const std::size_t ciphertext_len = raw.size() - ENVELOPE_OVERHEAD;

    std::array<std::uint8_t, 32> key{};
    if (mode == EncryptionMode::Hardcoded) {
        if (config.mode != EncryptionMode::Hardcoded)
            throw DbError("Database is encrypted with hardcoded key; open using hardcoded encryption mode");
        auto base = hardcoded_key_bytes();
        key = hmac_sha256(base.data(), base.size(), salt, 16);
        secure_zero(base.data(), base.size());
    } else {
        if (config.mode != EncryptionMode::Password || config.password.empty())
            throw DbError("Database is password-encrypted; provide the password to unlock");
        if (iterations < 1000 || iterations > 10000000)
            throw DbError("Invalid PBKDF2 iteration count in encrypted database");
        key = pbkdf2_hmac_sha256(config.password, salt, 16, iterations);
    }

    auto plaintext = aes256_gcm_decrypt(key, nonce, 12, raw.data(), ENVELOPE_HEADER_SIZE,
                                        ciphertext, ciphertext_len, tag);
    secure_zero(key.data(), key.size());
    return plaintext;
}

} // namespace yabhu::crypto
