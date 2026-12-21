#include "internal.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <limits>
#include <set>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace yabhu {
namespace {

inline constexpr std::size_t MAX_LOB_BYTES = 16ULL * 1024ULL * 1024ULL;

bool is_leap_year(int y) {
    return (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0);
}

int days_in_month(int y, int m) {
    static constexpr int dim[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m < 1 || m > 12) return 0;
    return m == 2 && is_leap_year(y) ? 29 : dim[m - 1];
}

// Howard Hinnant's exact civil-calendar algorithms (days relative to 1970-01-01).
std::int64_t days_from_civil(int y, unsigned m, unsigned d) {
    y -= (m <= 2) ? 1 : 0;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return static_cast<std::int64_t>(era) * 146097 + static_cast<std::int64_t>(doe) - 719468;
}

void civil_from_days(std::int64_t z, int& y, unsigned& m, unsigned& d) {
    z += 719468;
    const std::int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    y = static_cast<int>(yoe) + static_cast<int>(era) * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp + (mp < 10 ? 3 : -9);
    y += (m <= 2) ? 1 : 0;
}

bool parse_digits(const std::string& s, std::size_t pos, std::size_t len, int& out) {
    if (pos + len > s.size()) return false;
    int v = 0;
    for (std::size_t i = 0; i < len; ++i) {
        if (!std::isdigit(static_cast<unsigned char>(s[pos + i]))) return false;
        v = v * 10 + (s[pos + i] - '0');
    }
    out = v;
    return true;
}

std::string trim_ws(const std::string& s) {
    std::size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

std::string format_decimal_string(std::int64_t scaled, std::uint8_t scale, bool strip_trailing_zeros) {
    if (scaled == 0) {
        if (strip_trailing_zeros || scale == 0) return "0";
        return "0." + std::string(scale, '0');
    }
    const bool neg = scaled < 0;
    std::uint64_t mag = neg ? (static_cast<std::uint64_t>(-(scaled + 1)) + 1ULL)
                            : static_cast<std::uint64_t>(scaled);
    std::string digits = std::to_string(mag);
    std::string out = neg ? "-" : "";
    if (scale == 0) {
        out += digits;
        return out;
    }
    if (digits.size() <= scale) {
        out += "0." + std::string(scale - digits.size(), '0') + digits;
    } else {
        const std::size_t split = digits.size() - scale;
        out += digits.substr(0, split) + "." + digits.substr(split);
    }
    if (strip_trailing_zeros) {
        while (!out.empty() && out.back() == '0') out.pop_back();
        if (!out.empty() && out.back() == '.') out.pop_back();
    }
    return out;
}

int hex_nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

class JsonValidator {
public:
    explicit JsonValidator(const std::string& s) : s_(s) {}
    bool valid() {
        skip_ws();
        if (!parse_value(0)) return false;
        skip_ws();
        return pos_ == s_.size();
    }
private:
    const std::string& s_;
    std::size_t pos_{0};
    void skip_ws() {
        while (pos_ < s_.size() && (s_[pos_] == ' ' || s_[pos_] == '\t' || s_[pos_] == '\n' || s_[pos_] == '\r')) ++pos_;
    }
    bool parse_value(int depth) {
        if (depth > 128 || pos_ >= s_.size()) return false;
        const char c = s_[pos_];
        if (c == '{') return parse_object(depth + 1);
        if (c == '[') return parse_array(depth + 1);
        if (c == '"') return parse_string();
        if (c == 't') return match_literal("true");
        if (c == 'f') return match_literal("false");
        if (c == 'n') return match_literal("null");
        if (c == '-' || (c >= '0' && c <= '9')) return parse_number();
        return false;
    }
    bool match_literal(const char* lit) {
        const std::size_t len = std::strlen(lit);
        if (pos_ + len > s_.size() || s_.compare(pos_, len, lit) != 0) return false;
        pos_ += len;
        return true;
    }
    bool parse_string() {
        if (pos_ >= s_.size() || s_[pos_] != '"') return false;
        ++pos_;
        while (pos_ < s_.size()) {
            const unsigned char c = static_cast<unsigned char>(s_[pos_++]);
            if (c == '"') return true;
            if (c < 0x20) return false;
            if (c == '\\') {
                if (pos_ >= s_.size()) return false;
                const char esc = s_[pos_++];
                if (esc == '"' || esc == '\\' || esc == '/' || esc == 'b' ||
                    esc == 'f' || esc == 'n' || esc == 'r' || esc == 't') continue;
                if (esc == 'u') {
                    for (int i = 0; i < 4; ++i) {
                        if (pos_ >= s_.size() || hex_nibble(s_[pos_++]) < 0) return false;
                    }
                    continue;
                }
                return false;
            }
        }
        return false;
    }
    bool parse_number() {
        if (pos_ < s_.size() && s_[pos_] == '-') ++pos_;
        if (pos_ >= s_.size()) return false;
        if (s_[pos_] == '0') {
            ++pos_;
        } else if (s_[pos_] >= '1' && s_[pos_] <= '9') {
            while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9') ++pos_;
        } else return false;
        if (pos_ < s_.size() && s_[pos_] == '.') {
            ++pos_;
            if (pos_ >= s_.size() || s_[pos_] < '0' || s_[pos_] > '9') return false;
            while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9') ++pos_;
        }
        if (pos_ < s_.size() && (s_[pos_] == 'e' || s_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < s_.size() && (s_[pos_] == '+' || s_[pos_] == '-')) ++pos_;
            if (pos_ >= s_.size() || s_[pos_] < '0' || s_[pos_] > '9') return false;
            while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9') ++pos_;
        }
        return true;
    }
    bool parse_array(int depth) {
        ++pos_; // '['
        skip_ws();
        if (pos_ < s_.size() && s_[pos_] == ']') { ++pos_; return true; }
        while (true) {
            skip_ws();
            if (!parse_value(depth)) return false;
            skip_ws();
            if (pos_ >= s_.size()) return false;
            if (s_[pos_] == ']') { ++pos_; return true; }
            if (s_[pos_] != ',') return false;
            ++pos_;
        }
    }
    bool parse_object(int depth) {
        ++pos_; // '{'
        skip_ws();
        if (pos_ < s_.size() && s_[pos_] == '}') { ++pos_; return true; }
        while (true) {
            skip_ws();
            if (!parse_string()) return false;
            skip_ws();
            if (pos_ >= s_.size() || s_[pos_] != ':') return false;
            ++pos_;
            skip_ws();
            if (!parse_value(depth)) return false;
            skip_ws();
            if (pos_ >= s_.size()) return false;
            if (s_[pos_] == '}') { ++pos_; return true; }
            if (s_[pos_] != ',') return false;
            ++pos_;
        }
    }
};

} // namespace

DbError::DbError(const std::string& message, std::size_t position)
    : std::runtime_error(message), position_(position) {}
std::size_t DbError::position() const noexcept { return position_; }

EncryptionConfig EncryptionConfig::plain() { return {EncryptionMode::Plain, {}}; }
EncryptionConfig EncryptionConfig::hardcoded() { return {EncryptionMode::Hardcoded, {}}; }
EncryptionConfig EncryptionConfig::with_password(std::string password) {
    if (password.empty()) throw DbError("Encryption password cannot be empty");
    return {EncryptionMode::Password, std::move(password)};
}

Value Value::null(DataType value_type) { Value v; v.type = value_type; return v; }
Value Value::integer_value(std::int64_t value) {
    Value v; v.type = DataType::Int; v.is_null = false; v.integer = value; return v;
}
Value Value::double_value(double value) {
    if (!std::isfinite(value)) throw DbError("Non-finite numeric result");
    Value v; v.type = DataType::Double; v.is_null = false; v.floating = value == 0.0 ? 0.0 : value; return v;
}
Value Value::string_value(std::string value) {
    Value v; v.type = DataType::VarChar; v.is_null = false; v.text = std::move(value); return v;
}
Value Value::text_value(std::string value) {
    if (value.size() > MAX_LOB_BYTES) throw DbError("TEXT value exceeds 16 MiB limit");
    Value v; v.type = DataType::Text; v.is_null = false; v.text = std::move(value); return v;
}
Value Value::boolean_value(bool value) {
    Value v; v.type = DataType::Boolean; v.is_null = false; v.boolean = value; return v;
}
Value Value::decimal_value(std::int64_t scaled, std::uint8_t scale) {
    if (scale > 18) throw DbError("DECIMAL scale cannot exceed 18");
    Value v; v.type = DataType::Decimal; v.is_null = false; v.integer = scaled; v.scale = scale; return v;
}
Value Value::parse_decimal(const std::string& raw, std::uint8_t precision, std::uint8_t scale) {
    if (precision == 0 || precision > 18 || scale > precision)
        throw DbError("Invalid DECIMAL(precision, scale)");
    const std::string s = trim_ws(raw);
    if (s.empty()) throw DbError("Invalid DECIMAL value: empty string");
    std::size_t i = 0;
    bool neg = false;
    if (s[i] == '-') { neg = true; ++i; }
    else if (s[i] == '+') { ++i; }
    if (i >= s.size()) throw DbError("Invalid DECIMAL value: " + raw);
    std::string int_part, frac_part;
    bool seen_dot = false;
    for (; i < s.size(); ++i) {
        if (s[i] == '.') {
            if (seen_dot) throw DbError("Invalid DECIMAL value: " + raw);
            seen_dot = true;
        } else if (std::isdigit(static_cast<unsigned char>(s[i]))) {
            if (seen_dot) frac_part += s[i];
            else int_part += s[i];
        } else {
            throw DbError("Invalid DECIMAL value: " + raw);
        }
    }
    if (int_part.empty() && frac_part.empty()) throw DbError("Invalid DECIMAL value: " + raw);
    // Strip leading zeros from int_part
    std::size_t nz = 0;
    while (nz < int_part.size() && int_part[nz] == '0') ++nz;
    int_part = int_part.substr(nz);
    // Pad or round frac_part to target scale
    bool round_up = false;
    if (frac_part.size() > scale) {
        round_up = frac_part[scale] >= '5';
        frac_part.resize(scale);
    } else {
        frac_part.append(scale - frac_part.size(), '0');
    }
    std::string combined = int_part + frac_part;
    std::size_t cnz = 0;
    while (cnz < combined.size() && combined[cnz] == '0') ++cnz;
    combined = combined.substr(cnz);
    if (combined.size() > precision) throw DbError("DECIMAL value out of range for precision: " + raw);
    std::uint64_t mag = 0;
    for (char c : combined) mag = mag * 10ULL + static_cast<std::uint64_t>(c - '0');
    if (round_up) ++mag;
    const std::uint64_t limit = (precision == 18) ? 1000000000000000000ULL
                                                  : static_cast<std::uint64_t>(internal::pow10_i64(precision));
    if (mag >= limit) throw DbError("DECIMAL value out of range for precision: " + raw);
    const std::int64_t signed_val = (mag == 0) ? 0 : (neg ? -static_cast<std::int64_t>(mag) : static_cast<std::int64_t>(mag));
    return decimal_value(signed_val, scale);
}

Value Value::date_value(std::int64_t days_since_epoch) {
    Value v; v.type = DataType::Date; v.is_null = false; v.integer = days_since_epoch; return v;
}
Value Value::parse_date(const std::string& raw) {
    const std::string s = trim_ws(raw);
    int y = 0, m = 0, d = 0;
    if (s.size() != 10 || s[4] != '-' || s[7] != '-' ||
        !parse_digits(s, 0, 4, y) || !parse_digits(s, 5, 2, m) || !parse_digits(s, 8, 2, d))
        throw DbError("Invalid DATE format (expected YYYY-MM-DD): " + raw);
    if (y < 1 || y > 9999 || m < 1 || m > 12 || d < 1 || d > days_in_month(y, m))
        throw DbError("Invalid calendar DATE: " + raw);
    return date_value(days_from_civil(y, static_cast<unsigned>(m), static_cast<unsigned>(d)));
}

Value Value::datetime_value(std::int64_t seconds_since_epoch) {
    Value v; v.type = DataType::DateTime; v.is_null = false; v.integer = seconds_since_epoch; return v;
}
Value Value::parse_datetime(const std::string& raw) {
    const std::string s = trim_ws(raw);
    if (s.size() == 10) {
        const auto d = parse_date(s);
        return datetime_value(d.integer * 86400LL);
    }
    int y = 0, m = 0, d = 0, hh = 0, mm = 0, ss = 0;
    if (s.size() != 19 || s[4] != '-' || s[7] != '-' || (s[10] != ' ' && s[10] != 'T') ||
        s[13] != ':' || s[16] != ':' ||
        !parse_digits(s, 0, 4, y) || !parse_digits(s, 5, 2, m) || !parse_digits(s, 8, 2, d) ||
        !parse_digits(s, 11, 2, hh) || !parse_digits(s, 14, 2, mm) || !parse_digits(s, 17, 2, ss))
        throw DbError("Invalid DATETIME format (expected YYYY-MM-DD HH:MM:SS): " + raw);
    if (y < 1 || y > 9999 || m < 1 || m > 12 || d < 1 || d > days_in_month(y, m) ||
        hh < 0 || hh > 23 || mm < 0 || mm > 59 || ss < 0 || ss > 59)
        throw DbError("Invalid calendar DATETIME: " + raw);
    const auto days = days_from_civil(y, static_cast<unsigned>(m), static_cast<unsigned>(d));
    return datetime_value(days * 86400LL + hh * 3600LL + mm * 60LL + ss);
}

Value Value::blob_value(std::string raw_bytes) {
    if (raw_bytes.size() > MAX_LOB_BYTES) throw DbError("BLOB value exceeds 16 MiB limit");
    Value v; v.type = DataType::Blob; v.is_null = false; v.text = std::move(raw_bytes); return v;
}
Value Value::parse_blob_hex(const std::string& raw) {
    std::string s = trim_ws(raw);
    if (s.size() >= 3 && (s[0] == 'X' || s[0] == 'x') && s[1] == '\'' && s.back() == '\'') {
        s = s.substr(2, s.size() - 3);
    }
    if (s.size() % 2 != 0) throw DbError("Invalid BLOB hex literal (must have even number of hex digits)");
    std::string bytes;
    bytes.reserve(s.size() / 2);
    for (std::size_t i = 0; i < s.size(); i += 2) {
        const int hi = hex_nibble(s[i]), lo = hex_nibble(s[i + 1]);
        if (hi < 0 || lo < 0) throw DbError("Invalid hex digit in BLOB literal");
        bytes.push_back(static_cast<char>((hi << 4) | lo));
    }
    return blob_value(std::move(bytes));
}

Value Value::json_value(std::string json_text) {
    if (json_text.size() > MAX_LOB_BYTES) throw DbError("JSON value exceeds 16 MiB limit");
    if (!internal::validate_json(json_text)) throw DbError("Invalid JSON document");
    Value v; v.type = DataType::Json; v.is_null = false; v.text = std::move(json_text); return v;
}

std::string Value::to_string() const {
    if (is_null) return "NULL";
    switch (type) {
        case DataType::Int: return std::to_string(integer);
        case DataType::Double: {
            std::ostringstream out; out << std::setprecision(15) << floating; return out.str();
        }
        case DataType::VarChar:
        case DataType::Text:
        case DataType::Json:
            return text;
        case DataType::Boolean: return boolean ? "TRUE" : "FALSE";
        case DataType::Decimal: return format_decimal_string(integer, scale, false);
        case DataType::Date: {
            int y = 0; unsigned m = 0, d = 0;
            civil_from_days(integer, y, m, d);
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%04d-%02u-%02u", y, m, d);
            return buf;
        }
        case DataType::DateTime: {
            std::int64_t days = integer / 86400LL;
            std::int64_t rem = integer % 86400LL;
            if (rem < 0) { rem += 86400LL; --days; }
            const unsigned hh = static_cast<unsigned>(rem / 3600LL);
            const unsigned mm = static_cast<unsigned>((rem % 3600LL) / 60LL);
            const unsigned ss = static_cast<unsigned>(rem % 60LL);
            int y = 0; unsigned m = 0, d = 0;
            civil_from_days(days, y, m, d);
            char buf[40];
            std::snprintf(buf, sizeof(buf), "%04d-%02u-%02u %02u:%02u:%02u", y, m, d, hh, mm, ss);
            return buf;
        }
        case DataType::Blob: {
            static constexpr char hex[] = "0123456789ABCDEF";
            std::string out;
            out.reserve(text.size() * 2 + 3);
            out += "X'";
            for (unsigned char b : text) {
                out.push_back(hex[b >> 4]);
                out.push_back(hex[b & 0x0Fu]);
            }
            out.push_back('\'');
            return out;
        }
    }
    return "NULL";
}

std::string Value::key() const {
    if (is_null) return "N:";
    switch (type) {
        case DataType::Int: return "I:" + std::to_string(integer);
        case DataType::Double: {
            std::ostringstream out; out << "D:" << std::hexfloat << floating; return out.str();
        }
        case DataType::VarChar:
        case DataType::Text:
            return "S:" + text;
        case DataType::Boolean: return std::string("B:") + (boolean ? "1" : "0");
        case DataType::Decimal: return "M:" + format_decimal_string(integer, scale, true);
        case DataType::Date: return "DT:" + std::to_string(integer);
        case DataType::DateTime: return "TS:" + std::to_string(integer);
        case DataType::Blob: return "X:" + text;
        case DataType::Json: return "J:" + text;
    }
    return "N:";
}

bool operator==(const Value& lhs, const Value& rhs) {
    if (lhs.is_null || rhs.is_null) return lhs.is_null && rhs.is_null;
    if (internal::is_numeric_type(lhs.type) && internal::is_numeric_type(rhs.type)) {
        return internal::compare_numbers(lhs, rhs) == 0;
    }
    if (internal::is_string_type(lhs.type) && internal::is_string_type(rhs.type)) {
        return lhs.text == rhs.text;
    }
    if (lhs.type != rhs.type) return false;
    if (lhs.type == DataType::Boolean) return lhs.boolean == rhs.boolean;
    if (lhs.type == DataType::Date || lhs.type == DataType::DateTime) return lhs.integer == rhs.integer;
    return lhs.text == rhs.text;
}

struct BPlusTree::Node {
    bool leaf{true};
    std::vector<std::string> keys;
    std::vector<std::unique_ptr<Node>> children;
    std::vector<std::vector<std::int64_t>> values;
    Node* next{nullptr};
};
struct BPlusTree::Split {
    bool valid{false};
    std::string key;
    std::unique_ptr<Node> right;
};

BPlusTree::BPlusTree(std::size_t order) : root_(std::make_unique<Node>()), order_(std::max<std::size_t>(4, order)) {}
BPlusTree::~BPlusTree() = default;
BPlusTree::BPlusTree(BPlusTree&&) noexcept = default;
BPlusTree& BPlusTree::operator=(BPlusTree&&) noexcept = default;
BPlusTree::Node* BPlusTree::first_leaf() const {
    Node* node = root_.get();
    while (node && !node->leaf) node = node->children.front().get();
    return node;
}
void BPlusTree::clear() { root_ = std::make_unique<Node>(); size_ = 0; }
std::size_t BPlusTree::size() const { return size_; }

std::vector<std::int64_t> BPlusTree::find(const std::string& key) const {
    Node* node = root_.get();
    while (!node->leaf) {
        auto it = std::upper_bound(node->keys.begin(), node->keys.end(), key);
        node = node->children[static_cast<std::size_t>(it - node->keys.begin())].get();
    }
    auto it = std::lower_bound(node->keys.begin(), node->keys.end(), key);
    if (it == node->keys.end() || *it != key) return {};
    return node->values[static_cast<std::size_t>(it - node->keys.begin())];
}

BPlusTree::Split BPlusTree::insert_recursive(Node* node, const std::string& key, std::int64_t rid) {
    if (node->leaf) {
        auto it = std::lower_bound(node->keys.begin(), node->keys.end(), key);
        auto pos = static_cast<std::size_t>(it - node->keys.begin());
        if (it != node->keys.end() && *it == key) {
            auto& rids = node->values[pos];
            if (std::find(rids.begin(), rids.end(), rid) == rids.end()) { rids.push_back(rid); ++size_; }
        } else {
            node->keys.insert(it, key);
            node->values.insert(node->values.begin() + static_cast<std::ptrdiff_t>(pos),
                                std::vector<std::int64_t>{rid});
            ++size_;
        }
    } else {
        auto it = std::upper_bound(node->keys.begin(), node->keys.end(), key);
        auto pos = static_cast<std::size_t>(it - node->keys.begin());
        auto split = insert_recursive(node->children[pos].get(), key, rid);
        if (split.valid) {
            auto key_it = std::lower_bound(node->keys.begin(), node->keys.end(), split.key);
            auto key_pos = static_cast<std::size_t>(key_it - node->keys.begin());
            node->keys.insert(key_it, split.key);
            node->children.insert(node->children.begin() + static_cast<std::ptrdiff_t>(key_pos + 1),
                                  std::move(split.right));
        }
    }
    Split result;
    if (node->keys.size() < order_) return result;
    auto right = std::make_unique<Node>();
    right->leaf = node->leaf;
    const std::size_t mid = node->keys.size() / 2;
    result.valid = true;
    if (node->leaf) {
        result.key = node->keys[mid];
        right->keys.assign(node->keys.begin() + static_cast<std::ptrdiff_t>(mid), node->keys.end());
        right->values.assign(std::make_move_iterator(node->values.begin() + static_cast<std::ptrdiff_t>(mid)),
                             std::make_move_iterator(node->values.end()));
        node->keys.resize(mid);
        node->values.resize(mid);
        right->next = node->next;
        node->next = right.get();
    } else {
        result.key = node->keys[mid];
        right->keys.assign(node->keys.begin() + static_cast<std::ptrdiff_t>(mid + 1), node->keys.end());
        right->children.assign(std::make_move_iterator(node->children.begin() + static_cast<std::ptrdiff_t>(mid + 1)),
                               std::make_move_iterator(node->children.end()));
        node->keys.resize(mid);
        node->children.resize(mid + 1);
    }
    result.right = std::move(right);
    return result;
}

void BPlusTree::insert(const std::string& key, std::int64_t rid) {
    auto split = insert_recursive(root_.get(), key, rid);
    if (split.valid) {
        auto root = std::make_unique<Node>();
        root->leaf = false;
        root->keys.push_back(split.key);
        root->children.push_back(std::move(root_));
        root->children.push_back(std::move(split.right));
        root_ = std::move(root);
    }
}

void BPlusTree::remove(const std::string& key, std::int64_t rid) {
    Node* node = root_.get();
    while (!node->leaf) {
        auto it = std::upper_bound(node->keys.begin(), node->keys.end(), key);
        node = node->children[static_cast<std::size_t>(it - node->keys.begin())].get();
    }
    auto it = std::lower_bound(node->keys.begin(), node->keys.end(), key);
    if (it == node->keys.end() || *it != key) return;
    auto pos = static_cast<std::size_t>(it - node->keys.begin());
    auto& rids = node->values[pos];
    auto rid_it = std::find(rids.begin(), rids.end(), rid);
    if (rid_it == rids.end()) return;
    rids.erase(rid_it);
    --size_;
    if (rids.empty()) {
        node->keys.erase(it);
        node->values.erase(node->values.begin() + static_cast<std::ptrdiff_t>(pos));
    }
}

std::vector<std::pair<std::string, std::int64_t>> BPlusTree::entries() const {
    std::vector<std::pair<std::string, std::int64_t>> result;
    for (Node* leaf = first_leaf(); leaf; leaf = leaf->next) {
        for (std::size_t i = 0; i < leaf->keys.size(); ++i)
            for (auto rid : leaf->values[i]) result.emplace_back(leaf->keys[i], rid);
    }
    return result;
}

int Table::column_index(const std::string& name) const {
    const auto wanted = internal::lower(name);
    for (std::size_t i = 0; i < columns.size(); ++i)
        if (internal::lower(columns[i].name) == wanted) return static_cast<int>(i);
    return -1;
}

TableHeap::TableHeap(Table& table) : table_(table) {}
std::int64_t TableHeap::insert(std::vector<Value> values) {
    if (table_.next_rid == std::numeric_limits<std::int64_t>::max()) throw DbError("Row identifier exhausted");
    Row row; row.rid = table_.next_rid++; row.values = std::move(values);
    const std::size_t pos = table_.rows.size();
    table_.rows.push_back(std::move(row));
    table_.rid_positions[table_.rows.back().rid] = pos;
    return table_.rows.back().rid;
}
std::optional<Row> TableHeap::get(std::int64_t rid) const {
    auto pos_it = table_.rid_positions.find(rid);
    if (pos_it != table_.rid_positions.end() && pos_it->second < table_.rows.size() && table_.rows[pos_it->second].rid == rid)
        return table_.rows[pos_it->second];
    auto it = std::find_if(table_.rows.begin(), table_.rows.end(), [rid](const Row& row) { return row.rid == rid; });
    if (it == table_.rows.end()) return std::nullopt;
    return *it;
}
bool TableHeap::update(std::int64_t rid, const std::vector<Value>& values) {
    auto pos_it = table_.rid_positions.find(rid);
    if (pos_it != table_.rid_positions.end() && pos_it->second < table_.rows.size() && table_.rows[pos_it->second].rid == rid) {
        table_.rows[pos_it->second].values = values;
        return true;
    }
    for (auto& row : table_.rows) {
        if (row.rid == rid) { row.values = values; return true; }
    }
    return false;
}
bool TableHeap::remove(std::int64_t rid) {
    const auto old = table_.rows.size();
    table_.rows.erase(std::remove_if(table_.rows.begin(), table_.rows.end(), [rid](const Row& row) { return row.rid == rid; }), table_.rows.end());
    if (old == table_.rows.size()) return false;
    table_.rid_positions.clear();
    for (std::size_t i = 0; i < table_.rows.size(); ++i) table_.rid_positions[table_.rows[i].rid] = i;
    return true;
}
std::vector<Row> TableHeap::scan() const { return table_.rows; }

std::uint32_t DiskManager::checksum(const std::uint8_t* data, std::size_t size) {
    std::uint32_t hash = 2166136261u;
    for (std::size_t i = 0; i < size; ++i) { hash ^= data[i]; hash *= 16777619u; }
    return hash;
}

std::vector<std::uint8_t> DiskManager::read_page(const std::filesystem::path& path, std::uint32_t page_id) const {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw DbError("Cannot open page file: " + path.u8string());
    in.seekg(static_cast<std::streamoff>(page_id) * PAGE_SIZE);
    std::vector<std::uint8_t> data(PAGE_SIZE, 0);
    in.read(reinterpret_cast<char*>(data.data()), PAGE_SIZE);
    if (in.gcount() != static_cast<std::streamsize>(PAGE_SIZE)) throw DbError("Incomplete database page");
    return data;
}
void DiskManager::write_page(const std::filesystem::path& path, std::uint32_t page_id,
                             const std::vector<std::uint8_t>& data) const {
    if (data.size() != PAGE_SIZE) throw DbError("A raw page must be exactly 8192 bytes");
    std::filesystem::create_directories(path.parent_path());
    std::fstream file(path, std::ios::binary | std::ios::in | std::ios::out);
    if (!file) { file.open(path, std::ios::binary | std::ios::out); file.close(); file.open(path, std::ios::binary | std::ios::in | std::ios::out); }
    if (!file) throw DbError("Cannot create page file: " + path.u8string());
    file.seekp(static_cast<std::streamoff>(page_id) * PAGE_SIZE);
    file.write(reinterpret_cast<const char*>(data.data()), PAGE_SIZE);
    file.flush();
    if (!file) throw DbError("Failed to write database page");
}

void DiskManager::write_paged_atomic(const std::filesystem::path& path,
                                     const std::vector<std::uint8_t>& payload) const {
    namespace fs = std::filesystem;
    fs::create_directories(path.parent_path());
    const std::size_t count = std::max<std::size_t>(1, (payload.size() + PAGE_SIZE - 64) / (PAGE_SIZE - 64));
    std::vector<std::uint8_t> bytes(count * PAGE_SIZE, 0);
    std::size_t offset = 0;
    for (std::size_t page = 0; page < count; ++page) {
        const std::size_t pos = page * PAGE_SIZE;
        const std::size_t amount = std::min(PAGE_SIZE - 64, payload.size() - offset);
        std::memcpy(bytes.data() + pos, "YDBP", 4);
        const std::uint32_t id = static_cast<std::uint32_t>(page);
        const std::uint32_t size = static_cast<std::uint32_t>(amount);
        const std::uint32_t pages = static_cast<std::uint32_t>(count);
        std::memcpy(bytes.data() + pos + 4, &id, 4);
        std::memcpy(bytes.data() + pos + 8, &size, 4);
        std::memcpy(bytes.data() + pos + 12, &pages, 4);
        if (amount) std::memcpy(bytes.data() + pos + 64, payload.data() + offset, amount);
        const auto sum = checksum(bytes.data() + pos + 64, amount);
        std::memcpy(bytes.data() + pos + 16, &sum, 4);
        offset += amount;
    }
    internal::write_file_atomic(path, bytes);
}

std::vector<std::uint8_t> DiskManager::read_paged(const std::filesystem::path& path) const {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw DbError("Cannot open database file: " + path.u8string());
    in.seekg(0, std::ios::end);
    const auto length = in.tellg();
    in.seekg(0);
    if (length <= 0 || length % static_cast<std::streamoff>(PAGE_SIZE) != 0) throw DbError("Invalid paged database file length");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(length));
    in.read(reinterpret_cast<char*>(bytes.data()), length);
    std::vector<std::uint8_t> payload;
    std::optional<std::uint32_t> expected_pages;
    for (std::size_t pos = 0; pos < bytes.size(); pos += PAGE_SIZE) {
        if (std::memcmp(bytes.data() + pos, "YDBP", 4) != 0 &&
            std::memcmp(bytes.data() + pos, "MDBP", 4) != 0)
            throw DbError("Invalid database page magic");
        std::uint32_t id, size, pages, sum;
        std::memcpy(&id, bytes.data() + pos + 4, 4);
        std::memcpy(&size, bytes.data() + pos + 8, 4);
        std::memcpy(&pages, bytes.data() + pos + 12, 4);
        std::memcpy(&sum, bytes.data() + pos + 16, 4);
        if (id != pos / PAGE_SIZE || size > PAGE_SIZE - 64) throw DbError("Invalid database page header");
        if (expected_pages && *expected_pages != pages) throw DbError("Inconsistent database page count");
        expected_pages = pages;
        const auto actual = checksum(bytes.data() + pos + 64, size);
        if (actual != sum) throw DbError("Database page checksum mismatch");
        payload.insert(payload.end(), bytes.begin() + static_cast<std::ptrdiff_t>(pos + 64),
                       bytes.begin() + static_cast<std::ptrdiff_t>(pos + 64 + size));
    }
    if (!expected_pages || *expected_pages != bytes.size() / PAGE_SIZE) throw DbError("Truncated database file");
    return payload;
}

BufferPool::BufferPool(DiskManager& disk, std::filesystem::path path, std::size_t capacity)
    : disk_(disk), path_(std::move(path)), capacity_(std::max<std::size_t>(1, capacity)) {}
BufferPool::Frame& BufferPool::load(std::uint32_t page_id) {
    auto it = frames_.find(page_id);
    if (it == frames_.end()) { evict_if_needed(); Frame frame; frame.page_id = page_id; frame.data = disk_.read_page(path_, page_id); it = frames_.emplace(page_id, std::move(frame)).first; }
    it->second.tick = ++tick_;
    return it->second;
}
void BufferPool::evict_if_needed() {
    if (frames_.size() < capacity_) return;
    auto candidate = frames_.end();
    for (auto it = frames_.begin(); it != frames_.end(); ++it)
        if (it->second.pins == 0 && (candidate == frames_.end() || it->second.tick < candidate->second.tick)) candidate = it;
    if (candidate == frames_.end()) throw DbError("All buffer pool pages are pinned");
    if (candidate->second.dirty) disk_.write_page(path_, candidate->first, candidate->second.data);
    frames_.erase(candidate);
}
std::vector<std::uint8_t> BufferPool::read(std::uint32_t page_id) { return load(page_id).data; }
void BufferPool::write(std::uint32_t page_id, const std::vector<std::uint8_t>& data) {
    if (data.size() != PAGE_SIZE) throw DbError("A raw page must be exactly 8192 bytes");
    auto& frame = load(page_id); frame.data = data; frame.dirty = true; frame.tick = ++tick_;
}
void BufferPool::pin(std::uint32_t page_id) { ++load(page_id).pins; }
void BufferPool::unpin(std::uint32_t page_id) {
    auto it = frames_.find(page_id); if (it == frames_.end() || it->second.pins <= 0) throw DbError("Page is not pinned"); --it->second.pins;
}
void BufferPool::flush() { for (auto& [id, frame] : frames_) if (frame.dirty) { disk_.write_page(path_, id, frame.data); frame.dirty = false; } }
std::size_t BufferPool::size() const { return frames_.size(); }

std::vector<std::string> split_sql_statements(const std::string& script) {
    std::vector<std::string> result;
    std::string current;
    bool quoted = false, line_comment = false, block_comment = false;
    bool has_code = false;
    for (std::size_t i = 0; i < script.size(); ++i) {
        char c = script[i], next = i + 1 < script.size() ? script[i + 1] : '\0';
        if (line_comment) { current += c; if (c == '\n') line_comment = false; continue; }
        if (block_comment) { current += c; if (c == '*' && next == '/') { current += next; ++i; block_comment = false; } continue; }
        if (!quoted && c == '-' && next == '-') { current += c; current += next; ++i; line_comment = true; continue; }
        if (!quoted && c == '/' && next == '*') { current += c; current += next; ++i; block_comment = true; continue; }
        if (!std::isspace(static_cast<unsigned char>(c)) && c != ';') has_code = true;
        current += c;
        if (c == '\'') {
            if (quoted && next == '\'') { current += next; ++i; }
            else quoted = !quoted;
        } else if (c == ';' && !quoted) {
            if (has_code) result.push_back(current);
            current.clear();
            has_code = false;
        }
    }
    if (has_code || quoted || block_comment) result.push_back(current);
    return result;
}

std::size_t sql_complete_prefix(const std::string& script) {
    bool quoted = false, line_comment = false, block_comment = false;
    std::size_t end = 0;
    for (std::size_t i = 0; i < script.size(); ++i) {
        const char c = script[i], next = i + 1 < script.size() ? script[i + 1] : '\0';
        if (line_comment) { if (c == '\n') line_comment = false; continue; }
        if (block_comment) { if (c == '*' && next == '/') { ++i; block_comment = false; } continue; }
        if (!quoted && c == '-' && next == '-') { ++i; line_comment = true; continue; }
        if (!quoted && c == '/' && next == '*') { ++i; block_comment = true; continue; }
        if (c == '\'') { if (quoted && next == '\'') ++i; else quoted = !quoted; }
        else if (!quoted && c == ';') end = i + 1;
    }
    return end;
}

namespace internal {
namespace {
std::vector<std::uint32_t> decode_utf8(const std::string& text) {
    std::vector<std::uint32_t> cps;
    std::size_t i = 0;
    while (i < text.size()) {
        const auto c = static_cast<unsigned char>(text[i]);
        if (c < 0x80) {
            cps.push_back(c); ++i;
        } else if ((c & 0xE0) == 0xC0 && i + 1 < text.size()) {
            cps.push_back(((c & 0x1Fu) << 6) | (static_cast<unsigned char>(text[i + 1]) & 0x3Fu));
            i += 2;
        } else if ((c & 0xF0) == 0xE0 && i + 2 < text.size()) {
            cps.push_back(((c & 0x0Fu) << 12) | ((static_cast<unsigned char>(text[i + 1]) & 0x3Fu) << 6) |
                          (static_cast<unsigned char>(text[i + 2]) & 0x3Fu));
            i += 3;
        } else if ((c & 0xF8) == 0xF0 && i + 3 < text.size()) {
            cps.push_back(((c & 0x07u) << 18) | ((static_cast<unsigned char>(text[i + 1]) & 0x3Fu) << 12) |
                          ((static_cast<unsigned char>(text[i + 2]) & 0x3Fu) << 6) |
                          (static_cast<unsigned char>(text[i + 3]) & 0x3Fu));
            i += 4;
        } else {
            cps.push_back(c); ++i;
        }
    }
    return cps;
}

int compare_decimal_parts(std::int64_t a, std::uint8_t sa, std::int64_t b, std::uint8_t sb) {
    const std::int64_t da = pow10_i64(sa), db = pow10_i64(sb);
    std::int64_t qa = a / da, ra = a % da;
    std::int64_t qb = b / db, rb = b % db;
    // Normalize remainder to [0, d) so floor division makes ordering trivial.
    if (ra < 0) { ra += da; --qa; }
    if (rb < 0) { rb += db; --qb; }
    if (qa != qb) return qa < qb ? -1 : 1;
    if (sa == sb) return ra < rb ? -1 : (ra > rb ? 1 : 0);
    if (sa < sb) {
        const std::int64_t scaled_ra = ra * pow10_i64(static_cast<std::uint8_t>(sb - sa));
        return scaled_ra < rb ? -1 : (scaled_ra > rb ? 1 : 0);
    }
    const std::int64_t scaled_rb = rb * pow10_i64(static_cast<std::uint8_t>(sa - sb));
    return ra < scaled_rb ? -1 : (ra > scaled_rb ? 1 : 0);
}
} // namespace

bool is_numeric_type(DataType type) {
    return type == DataType::Int || type == DataType::Double || type == DataType::Decimal;
}

bool is_string_type(DataType type) {
    return type == DataType::VarChar || type == DataType::Text;
}

std::int64_t pow10_i64(std::uint8_t exp) {
    static constexpr std::int64_t table[19] = {
        1LL, 10LL, 100LL, 1000LL, 10000LL, 100000LL, 1000000LL, 10000000LL, 100000000LL, 1000000000LL,
        10000000000LL, 100000000000LL, 1000000000000LL, 10000000000000LL, 100000000000000LL,
        1000000000000000LL, 10000000000000000LL, 100000000000000000LL, 1000000000000000000LL
    };
    if (exp > 18) throw DbError("Decimal scale out of range");
    return table[exp];
}

double decimal_to_double(const Value& value) {
    return static_cast<double>(value.integer) / static_cast<double>(pow10_i64(value.scale));
}

bool validate_json(const std::string& text) {
    return JsonValidator(text).valid();
}

bool like_match(const std::string& text, const std::string& pattern) {
    const auto s = decode_utf8(text);
    const auto p = decode_utf8(pattern);
    std::size_t si = 0, pi = 0, star_pi = std::string::npos, star_si = 0;
    while (si < s.size()) {
        if (pi < p.size() && (p[pi] == '_' || p[pi] == s[si])) {
            ++si; ++pi;
        } else if (pi < p.size() && p[pi] == '%') {
            star_pi = pi++;
            star_si = si;
        } else if (star_pi != std::string::npos) {
            pi = star_pi + 1;
            si = ++star_si;
        } else {
            return false;
        }
    }
    while (pi < p.size() && p[pi] == '%') ++pi;
    return pi == p.size();
}

bool contains_icase(const std::string& haystack, const std::string& needle) {
    if (needle.empty()) return true;
    const auto h = lower(haystack);
    const auto n = lower(needle);
    return h.find(n) != std::string::npos;
}

int compare_numbers(const Value& lhs, const Value& rhs) {
    if (lhs.type == DataType::Int && rhs.type == DataType::Int)
        return lhs.integer < rhs.integer ? -1 : lhs.integer > rhs.integer ? 1 : 0;
    if (lhs.type == DataType::Double && rhs.type == DataType::Double)
        return lhs.floating < rhs.floating ? -1 : lhs.floating > rhs.floating ? 1 : 0;
    if (lhs.type == DataType::Decimal && rhs.type == DataType::Decimal)
        return compare_decimal_parts(lhs.integer, lhs.scale, rhs.integer, rhs.scale);
    if (lhs.type == DataType::Decimal && rhs.type == DataType::Int)
        return compare_decimal_parts(lhs.integer, lhs.scale, rhs.integer, 0);
    if (lhs.type == DataType::Int && rhs.type == DataType::Decimal)
        return compare_decimal_parts(lhs.integer, 0, rhs.integer, rhs.scale);
    if (lhs.type == DataType::Decimal || rhs.type == DataType::Decimal) {
        const double l = lhs.type == DataType::Decimal ? decimal_to_double(lhs) : lhs.floating;
        const double r = rhs.type == DataType::Decimal ? decimal_to_double(rhs) : rhs.floating;
        return l < r ? -1 : (l > r ? 1 : 0);
    }
    const bool int_left = lhs.type == DataType::Int;
    const auto integer = int_left ? lhs.integer : rhs.integer;
    const auto floating = int_left ? rhs.floating : lhs.floating;
    int result;
    if (floating >= 9223372036854775808.0) result = -1;
    else if (floating < -9223372036854775808.0) result = 1;
    else {
        const auto truncated = static_cast<std::int64_t>(floating);
        result = integer < truncated ? -1 : integer > truncated ? 1 :
                 (floating > static_cast<double>(truncated) ? -1 : floating < static_cast<double>(truncated) ? 1 : 0);
    }
    return int_left ? result : -result;
}

void sync_file(const std::filesystem::path& path) {
#ifdef _WIN32
    HANDLE handle = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) throw DbError("Cannot open file for durable flush");
    const bool ok = FlushFileBuffers(handle) != 0;
    CloseHandle(handle);
#else
    const int handle = ::open(path.c_str(), O_RDWR);
    if (handle < 0) throw DbError("Cannot open file for durable flush");
    const bool ok = ::fsync(handle) == 0;
    ::close(handle);
#endif
    if (!ok) throw DbError("Durable file flush failed");
}

std::shared_ptr<void> lock_directory(const std::filesystem::path& path) {
#ifdef _WIN32
    HANDLE handle = CreateFileW((path / ".yabhu.lock").c_str(), GENERIC_READ | GENERIC_WRITE, 0,
                                nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) throw DbError("Data directory is already in use or cannot be locked");
    return std::shared_ptr<void>(handle, [](void* h) { CloseHandle(h); });
#else
    const int handle = ::open((path / ".yabhu.lock").c_str(), O_CREAT | O_RDWR, 0600);
    if (handle < 0) throw DbError("Cannot open data directory lock");
    if (::flock(handle, LOCK_EX | LOCK_NB) != 0) { ::close(handle); throw DbError("Data directory is already in use"); }
    return std::shared_ptr<void>(new int(handle), [](void* p) { const int h = *static_cast<int*>(p); ::close(h); delete static_cast<int*>(p); });
#endif
}

void write_file_atomic(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) {
    auto temp = path; temp += ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) throw DbError("Cannot create temporary database file");
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        out.flush();
        if (!out) throw DbError("Failed to flush database file");
    }
    sync_file(temp);
#ifdef _WIN32
    if (!MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        throw DbError("Failed to replace database file atomically");
#else
    std::filesystem::rename(temp, path);
    const int directory = ::open(path.parent_path().c_str(), O_RDONLY | O_DIRECTORY);
    if (directory >= 0) { ::fsync(directory); ::close(directory); }
#endif
}

void validate_identifier(const std::string& name) {
    if (name.empty() || !(std::isalpha(static_cast<unsigned char>(name.front())) || name.front() == '_'))
        throw DbError("Invalid identifier: " + name);
    for (char c : name) if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_')) throw DbError("Invalid identifier: " + name);
}

std::string data_type_name(DataType type) {
    switch (type) {
        case DataType::Int: return "BIGINT";
        case DataType::Double: return "DOUBLE";
        case DataType::VarChar: return "VARCHAR";
        case DataType::Boolean: return "BOOLEAN";
        case DataType::Text: return "TEXT";
        case DataType::Decimal: return "DECIMAL";
        case DataType::Date: return "DATE";
        case DataType::DateTime: return "DATETIME";
        case DataType::Blob: return "BLOB";
        case DataType::Json: return "JSON";
    }
    return "UNKNOWN";
}

std::string format_column_type(const Column& column) {
    if (column.type == DataType::VarChar)
        return "VARCHAR(" + std::to_string(column.varchar_length) + ")";
    if (column.type == DataType::Decimal)
        return "DECIMAL(" + std::to_string(column.decimal_precision) + "," + std::to_string(column.decimal_scale) + ")";
    return data_type_name(column.type);
}

} // namespace internal
} // namespace yabhu
