#include "test.hpp"
#include "crypto.hpp"
#include "yabhu/yabhu.hpp"

#include <cstring>
#include <filesystem>
#include <iostream>

namespace testfw {
std::vector<Case>& cases() { static std::vector<Case> all; return all; }
void register_case(const std::string& name, std::function<void()> fn) { cases().push_back({name, std::move(fn)}); }
void expect(bool condition, const char* expression, const char* file, int line) {
    if (!condition) throw yabhu::DbError(std::string(file) + ":" + std::to_string(line) + " expectation failed: " + expression);
}
}

namespace {
std::vector<std::uint8_t> from_hex(const std::string& hex) {
    std::vector<std::uint8_t> out;
    for (std::size_t i = 0; i < hex.size(); i += 2) {
        out.push_back(static_cast<std::uint8_t>(std::stoul(hex.substr(i, 2), nullptr, 16)));
    }
    return out;
}
std::string to_hex(const std::uint8_t* data, std::size_t size) {
    static constexpr char d[] = "0123456789abcdef";
    std::string out;
    out.reserve(size * 2);
    for (std::size_t i = 0; i < size; ++i) { out.push_back(d[data[i] >> 4]); out.push_back(d[data[i] & 0x0Fu]); }
    return out;
}
} // namespace

TEST_CASE(crypto_nist_and_rfc_vectors) {
    using namespace yabhu::crypto;
    // FIPS 180-4 SHA-256("abc")
    const auto h = sha256(reinterpret_cast<const std::uint8_t*>("abc"), 3);
    EXPECT(to_hex(h.data(), h.size()) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

    // PBKDF2-HMAC-SHA256 RFC 7914 / standard vector: password="password", salt="salt", c=1
    const auto dk1 = pbkdf2_hmac_sha256("password", reinterpret_cast<const std::uint8_t*>("salt"), 4, 1);
    EXPECT(to_hex(dk1.data(), dk1.size()) == "120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b");
    const auto dk2 = pbkdf2_hmac_sha256("password", reinterpret_cast<const std::uint8_t*>("salt"), 4, 2);
    EXPECT(to_hex(dk2.data(), dk2.size()) == "ae4d0c95af6b46d32d0adff928f06dd02a303f8ef3c251dfd6e2d85a95474c43");

    // NIST SP 800-38D AES-256-GCM Test Case 13 (all-zero key, 96-bit zero IV, empty plaintext/AAD)
    std::array<std::uint8_t, 32> zero_key{};
    std::array<std::uint8_t, 12> zero_iv{};
    const auto tc13 = aes256_gcm_encrypt(zero_key, zero_iv.data(), 12, nullptr, 0, nullptr, 0);
    EXPECT(to_hex(tc13.tag.data(), 16) == "530f8afbc74536b9a963b4f1c4cb738b");

    // NIST SP 800-38D AES-256-GCM Test Case 16 (key, 96-bit IV, 20-byte AAD, 60-byte plaintext)
    const auto k16_vec = from_hex("feffe9928665731c6d6a8f9467308308feffe9928665731c6d6a8f9467308308");
    std::array<std::uint8_t, 32> k16{};
    std::memcpy(k16.data(), k16_vec.data(), 32);
    const auto iv16 = from_hex("cafebabefacedbaddecaf888");
    const auto aad16 = from_hex("feedfacedeadbeeffeedfacedeadbeefabaddad2");
    const auto pt16 = from_hex("d9313225f88406e5a55909c5aff5269a86a7a9531534f7da2e4c303d8a318a721c3c0c95956809532fcf0e2449a6b525b16aedf5aa0de657ba637b39");
    const auto enc16 = aes256_gcm_encrypt(k16, iv16.data(), iv16.size(), aad16.data(), aad16.size(), pt16.data(), pt16.size());
    EXPECT(to_hex(enc16.ciphertext.data(), enc16.ciphertext.size()) ==
           "522dc1f099567d07f47f37a32a84427d643a8cdcbfe5c0c97598a2bd2555d1aa8cb08e48590dbb3da7b08b1056828838c5f61e6393ba7a0abcc9f662");
    EXPECT(to_hex(enc16.tag.data(), 16) == "76fc6ece0f4e1768cddf8853bb2d551b");
    const auto dec16 = aes256_gcm_decrypt(k16, iv16.data(), iv16.size(), aad16.data(), aad16.size(),
                                          enc16.ciphertext.data(), enc16.ciphertext.size(), enc16.tag);
    EXPECT(dec16 == pt16);

    // Tamper detection on envelope
    std::vector<std::uint8_t> sample = {'s', 'e', 'c', 'r', 'e', 't'};
    auto wrapped = protect_payload(sample, yabhu::EncryptionConfig::hardcoded());
    EXPECT(is_encrypted_envelope(wrapped));
    EXPECT(unprotect_payload(wrapped, yabhu::EncryptionConfig::hardcoded()) == sample);
    auto tampered_hdr = wrapped; tampered_hdr[16] ^= 0x01;
    bool hdr_rejected = false;
    try { (void)unprotect_payload(tampered_hdr, yabhu::EncryptionConfig::hardcoded()); } catch (const yabhu::DbError&) { hdr_rejected = true; }
    EXPECT(hdr_rejected);
    auto tampered_ct = wrapped; tampered_ct.back() ^= 0x80;
    bool ct_rejected = false;
    try { (void)unprotect_payload(tampered_ct, yabhu::EncryptionConfig::hardcoded()); } catch (const yabhu::DbError&) { ct_rejected = true; }
    EXPECT(ct_rejected);
}

TEST_CASE(extended_value_types) {
    using namespace yabhu;
    EXPECT(Value::parse_decimal("12.345", 10, 2).to_string() == "12.35");
    EXPECT(Value::parse_decimal("-0.05", 10, 2).to_string() == "-0.05");
    EXPECT(Value::parse_date("2024-02-29").to_string() == "2024-02-29");
    bool bad_leap = false;
    try { (void)Value::parse_date("2023-02-29"); } catch (const DbError&) { bad_leap = true; }
    EXPECT(bad_leap);
    EXPECT(Value::parse_datetime("2026-12-21 14:30:05").to_string() == "2026-12-21 14:30:05");
    EXPECT(Value::parse_blob_hex("X'48656c6c6f'").to_string() == "X'48656C6C6F'");
    EXPECT(Value::json_value("{\"ok\":true,\"n\":[1,2]}").to_string() == "{\"ok\":true,\"n\":[1,2]}");
    bool bad_json = false;
    try { (void)Value::json_value("{bad}"); } catch (const DbError&) { bad_json = true; }
    EXPECT(bad_json);
}

TEST_CASE(value_and_btree) {
    using namespace yabhu;
    EXPECT(Value::integer_value(42).to_string() == "42");
    EXPECT(Value::null().to_string() == "NULL");
    EXPECT(Value::string_value("a'b").to_string() == "a'b");
    BPlusTree tree(4);
    for (int i = 50; i >= 1; --i) tree.insert(Value::integer_value(i).key(), i);
    for (int i = 1; i <= 50; ++i) EXPECT(tree.find(Value::integer_value(i).key()).size() == 1);
    EXPECT(tree.entries().size() == 50);
    for (int i = 1; i <= 50; i += 2) tree.remove(Value::integer_value(i).key(), i);
    EXPECT(tree.find(Value::integer_value(1).key()).empty());
    EXPECT(tree.find(Value::integer_value(2).key()).size() == 1);
}

TEST_CASE(table_heap_rid_positions) {
    using namespace yabhu;
    Table t;
    t.name = "items";
    Column c; c.name = "id"; c.type = DataType::Int;
    t.columns.push_back(c);
    TableHeap heap(t);
    const auto r1 = heap.insert({Value::integer_value(10)});
    const auto r2 = heap.insert({Value::integer_value(20)});
    EXPECT(t.rid_positions.at(r1) == 0 && t.rid_positions.at(r2) == 1);
    EXPECT(heap.remove(r1));
    EXPECT(t.rid_positions.size() == 1 && t.rid_positions.at(r2) == 0);
    EXPECT(heap.get(r2).has_value() && heap.get(r2)->values[0].integer == 20);
}

TEST_CASE(page_storage_and_buffer_pool) {
    using namespace yabhu;
    const auto dir = std::filesystem::temp_directory_path() / "yabhu_page_storage_test";
    std::filesystem::remove_all(dir); std::filesystem::create_directories(dir);
    DiskManager disk;
    std::vector<std::uint8_t> payload(20000);
    for (std::size_t i = 0; i < payload.size(); ++i) payload[i] = static_cast<std::uint8_t>(i % 251);
    disk.write_paged_atomic(dir / "data.ydb", payload);
    EXPECT(disk.read_paged(dir / "data.ydb") == payload);
    std::vector<std::uint8_t> page(PAGE_SIZE, 7);
    disk.write_page(dir / "raw.pages", 0, page);
    disk.write_page(dir / "raw.pages", 1, page);
    BufferPool pool(disk, dir / "raw.pages", 1);
    pool.pin(0); pool.write(0, std::vector<std::uint8_t>(PAGE_SIZE, 9)); pool.unpin(0);
    EXPECT(pool.read(1)[0] == 7); EXPECT(pool.read(0)[0] == 9); pool.flush();
    std::filesystem::remove_all(dir);
}

TEST_CASE(sql_script_splitting) {
    auto statements = yabhu::split_sql_statements("INSERT INTO t VALUES ('a;b'); -- x;\nSELECT 1;");
    EXPECT(statements.size() == 2);
}

int main() {
    testfw::run_engine_tests();
    int failed = 0;
    for (const auto& test : testfw::cases()) {
        try { test.fn(); std::cout << "[PASS] " << test.name << "\n"; }
        catch (const std::exception& error) { ++failed; std::cerr << "[FAIL] " << test.name << ": " << error.what() << "\n"; }
    }
    std::cout << testfw::cases().size() - failed << "/" << testfw::cases().size() << " tests passed\n";
    return failed ? 1 : 0;
}
