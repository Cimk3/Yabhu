#include "crypto.hpp"
#include "internal.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <functional>
#include <iomanip>
#include <limits>
#include <mutex>
#include <set>

namespace yabhu {
namespace {

using internal::AlterAction;
using internal::Database;
using internal::Expr;
using internal::ExprPtr;
using internal::JoinKind;
using internal::Statement;
using internal::StmtType;

std::vector<std::uint8_t> wal_record(const std::vector<std::uint8_t>& payload) {
    if (payload.size() > 1024ULL * 1024ULL * 1024ULL) throw DbError("Database snapshot exceeds 1 GiB limit");
    std::vector<std::uint8_t> record(20 + payload.size());
    std::memcpy(record.data(), "YWAL0001", 8);
    const std::uint64_t size = payload.size();
    const auto checksum = DiskManager::checksum(payload.data(), payload.size());
    std::memcpy(record.data() + 8, &size, 8);
    std::memcpy(record.data() + 16, &checksum, 4);
    std::memcpy(record.data() + 20, payload.data(), payload.size());
    return record;
}

void append_wal(const Database& database, const std::vector<std::uint8_t>& record) {
    const auto path = database.directory / "wal.log";
    const auto old_size = std::filesystem::exists(path) ? std::filesystem::file_size(path) : 0;
    try {
        {
            std::ofstream out(path, std::ios::binary | std::ios::app);
            if (!out) throw DbError("Cannot open write-ahead log");
            out.write(reinterpret_cast<const char*>(record.data()), static_cast<std::streamsize>(record.size()));
            out.flush();
            if (!out) throw DbError("Failed to flush write-ahead log");
        }
        internal::sync_file(path);
    } catch (...) {
        const auto error = std::current_exception();
        try { std::filesystem::resize_file(path, old_size); internal::sync_file(path); }
        catch (...) { throw internal::RecoveryRequired("WAL failure could not be rolled back; close Yabhu and recover before continuing"); }
        std::rethrow_exception(error);
    }
}

std::string commit_database(Database& database, DiskManager& disk, const EncryptionConfig& encryption) {
    const auto plaintext = internal::serialize_database(database);
    const auto payload = crypto::protect_payload(plaintext, encryption);
    const auto record = wal_record(payload);
    append_wal(database, record); // Durable WAL is the commit point.
    try {
        disk.write_paged_atomic(database.directory / "catalog.ydb", payload);
        internal::write_file_atomic(database.directory / "wal.log", record);
        std::error_code ec;
        std::filesystem::remove(database.directory / "catalog.mdb", ec);
    } catch (const std::exception&) {
        return " (committed to WAL; checkpoint deferred, check directory permissions/free space)";
    }
    return {};
}

Database load_database(const std::filesystem::path& root, const std::string& name, const EncryptionConfig& encryption) {
    DiskManager disk;
    internal::validate_identifier(name);
    const auto directory = root / name;
    std::vector<std::uint8_t> raw_payload;
    std::exception_ptr catalog_error;
    const auto primary_catalog = directory / "catalog.ydb";
    const auto legacy_catalog = directory / "catalog.mdb";
    const auto catalog_path = std::filesystem::exists(primary_catalog) ? primary_catalog : legacy_catalog;
    try { raw_payload = disk.read_paged(catalog_path); }
    catch (...) { catalog_error = std::current_exception(); }
    const auto wal = directory / "wal.log";
    if (std::filesystem::exists(wal)) {
        std::ifstream in(wal, std::ios::binary);
        if (!in) throw DbError("Cannot read write-ahead log");
        bool recovered = false;
        std::uintmax_t valid_end = 0;
        const auto length = std::filesystem::file_size(wal);
        while (in) {
            char magic[8];
            if (!in.read(magic, 8)) break;
            std::uint64_t size = 0;
            std::uint32_t checksum = 0;
            if (!in.read(reinterpret_cast<char*>(&size), sizeof(size)) ||
                !in.read(reinterpret_cast<char*>(&checksum), sizeof(checksum))) break;
            if ((std::memcmp(magic, "YWAL0001", 8) != 0 && std::memcmp(magic, "MWAL0001", 8) != 0) ||
                size > 1024ULL * 1024ULL * 1024ULL)
                throw DbError("Invalid write-ahead log record");
            if (size > length - valid_end - 20) break;
            std::vector<std::uint8_t> candidate(static_cast<std::size_t>(size));
            if (!in.read(reinterpret_cast<char*>(candidate.data()), static_cast<std::streamsize>(size))) break;
            if (DiskManager::checksum(candidate.data(), candidate.size()) != checksum)
                throw DbError("Write-ahead log checksum mismatch");
            const auto plain = crypto::unprotect_payload(candidate, encryption);
            internal::deserialize_database(plain, directory);
            raw_payload = std::move(candidate);
            recovered = true;
            valid_end += 20 + size;
        }
        in.close();
        if (valid_end < length) { std::filesystem::resize_file(wal, valid_end); internal::sync_file(wal); }
        if (recovered) {
            catalog_error = nullptr;
            try {
                disk.write_paged_atomic(primary_catalog, raw_payload);
                internal::write_file_atomic(wal, wal_record(raw_payload));
                std::error_code ec;
                std::filesystem::remove(legacy_catalog, ec);
            } catch (const std::exception&) { /* Valid committed WAL remains the recovery source. */ }
        }
    }
    if (catalog_error) std::rethrow_exception(catalog_error);
    const auto plaintext = crypto::unprotect_payload(raw_payload, encryption);
    return internal::deserialize_database(plaintext, directory);
}

Table& table(Database& database, const std::string& name) {
    auto it = database.tables.find(internal::lower(name));
    if (it == database.tables.end()) throw DbError("Table does not exist: " + name);
    return it->second;
}

Value coerce(Value value, const Column& column) {
    if (value.is_null) { value.type = column.type; value.scale = column.decimal_scale; return value; }
    switch (column.type) {
        case DataType::Int:
            if (value.type != DataType::Int) throw DbError("Type mismatch for column " + column.name);
            return value;
        case DataType::Double:
            if (value.type == DataType::Int) return Value::double_value(static_cast<double>(value.integer));
            if (value.type == DataType::Decimal) return Value::double_value(internal::decimal_to_double(value));
            if (value.type != DataType::Double) throw DbError("Type mismatch for column " + column.name);
            return value;
        case DataType::Decimal:
            if (value.type == DataType::Int)
                return Value::parse_decimal(std::to_string(value.integer), column.decimal_precision, column.decimal_scale);
            if (value.type == DataType::Double) {
                std::ostringstream out;
                out << std::fixed << std::setprecision(std::min<int>(18, column.decimal_scale + 2)) << value.floating;
                return Value::parse_decimal(out.str(), column.decimal_precision, column.decimal_scale);
            }
            if (value.type == DataType::Decimal)
                return Value::parse_decimal(value.to_string(), column.decimal_precision, column.decimal_scale);
            if (value.type == DataType::VarChar || value.type == DataType::Text)
                return Value::parse_decimal(value.text, column.decimal_precision, column.decimal_scale);
            throw DbError("Type mismatch for column " + column.name);
        case DataType::VarChar:
            if (value.type != DataType::VarChar && value.type != DataType::Text)
                throw DbError("Type mismatch for column " + column.name);
            if (value.text.size() > column.varchar_length)
                throw DbError("Value exceeds VARCHAR length for column " + column.name);
            return Value::string_value(std::move(value.text));
        case DataType::Text:
            if (value.type != DataType::VarChar && value.type != DataType::Text)
                throw DbError("Type mismatch for column " + column.name);
            return Value::text_value(std::move(value.text));
        case DataType::Boolean:
            if (value.type != DataType::Boolean) throw DbError("Type mismatch for column " + column.name);
            return value;
        case DataType::Date:
            if (value.type == DataType::Date) return value;
            if (value.type == DataType::VarChar || value.type == DataType::Text) return Value::parse_date(value.text);
            throw DbError("Type mismatch for column " + column.name);
        case DataType::DateTime:
            if (value.type == DataType::DateTime) return value;
            if (value.type == DataType::Date) return Value::datetime_value(value.integer * 86400LL);
            if (value.type == DataType::VarChar || value.type == DataType::Text) return Value::parse_datetime(value.text);
            throw DbError("Type mismatch for column " + column.name);
        case DataType::Blob:
            if (value.type != DataType::Blob) throw DbError("Type mismatch for column " + column.name);
            return Value::blob_value(std::move(value.text));
        case DataType::Json:
            if (value.type == DataType::Json) return value;
            if (value.type == DataType::VarChar || value.type == DataType::Text) return Value::json_value(std::move(value.text));
            throw DbError("Type mismatch for column " + column.name);
    }
    throw DbError("Type mismatch for column " + column.name);
}

std::string trim_ascii(const std::string& s) {
    std::size_t start = 0, end = s.size();
    while (start < end && std::isspace(static_cast<unsigned char>(s[start]))) ++start;
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) --end;
    return s.substr(start, end - start);
}

Value convert_value_for_column(const Value& value, const Column& target) {
    if (value.is_null) return Value::null(target.type);
    if (value.type == target.type) return coerce(value, target);
    if (target.type == DataType::VarChar) {
        return coerce(Value::string_value(value.to_string()), target);
    }
    if (target.type == DataType::Text) {
        return Value::text_value(value.to_string());
    }
    if (target.type == DataType::Decimal) {
        if (value.type == DataType::Int || value.type == DataType::Double ||
            value.type == DataType::VarChar || value.type == DataType::Text)
            return coerce(value, target);
        if (value.type == DataType::Boolean)
            return Value::parse_decimal(value.boolean ? "1" : "0", target.decimal_precision, target.decimal_scale);
    }
    if (target.type == DataType::Double) {
        if (value.type == DataType::Int) return Value::double_value(static_cast<double>(value.integer));
        if (value.type == DataType::Decimal) return Value::double_value(internal::decimal_to_double(value));
        if (value.type == DataType::Boolean) return Value::double_value(value.boolean ? 1.0 : 0.0);
        if (value.type == DataType::VarChar || value.type == DataType::Text) {
            const auto trimmed = trim_ascii(value.text);
            if (trimmed.empty()) throw DbError("Cannot convert empty string to DOUBLE for column " + target.name);
            try {
                std::size_t consumed = 0;
                const double parsed = std::stod(trimmed, &consumed);
                if (consumed != trimmed.size() || !std::isfinite(parsed))
                    throw DbError("Cannot convert '" + value.text + "' to DOUBLE for column " + target.name);
                return Value::double_value(parsed);
            } catch (const DbError&) { throw; }
              catch (const std::exception&) { throw DbError("Cannot convert '" + value.text + "' to DOUBLE for column " + target.name); }
        }
    }
    if (target.type == DataType::Int) {
        if (value.type == DataType::Boolean) return Value::integer_value(value.boolean ? 1 : 0);
        if (value.type == DataType::Decimal) {
            const auto d = internal::pow10_i64(value.scale);
            if (value.integer % d != 0)
                throw DbError("Cannot convert non-integral DECIMAL to BIGINT for column " + target.name);
            return Value::integer_value(value.integer / d);
        }
        if (value.type == DataType::Double) {
            if (!std::isfinite(value.floating) || std::trunc(value.floating) != value.floating ||
                value.floating < -9223372036854775808.0 || value.floating >= 9223372036854775808.0)
                throw DbError("Cannot convert non-integral DOUBLE to BIGINT for column " + target.name);
            return Value::integer_value(static_cast<std::int64_t>(value.floating));
        }
        if (value.type == DataType::VarChar || value.type == DataType::Text) {
            const auto trimmed = trim_ascii(value.text);
            if (trimmed.empty()) throw DbError("Cannot convert empty string to BIGINT for column " + target.name);
            try {
                std::size_t consumed = 0;
                const auto parsed = std::stoll(trimmed, &consumed);
                if (consumed != trimmed.size())
                    throw DbError("Cannot convert '" + value.text + "' to BIGINT for column " + target.name);
                return Value::integer_value(parsed);
            } catch (const DbError&) { throw; }
              catch (const std::exception&) { throw DbError("Cannot convert '" + value.text + "' to BIGINT for column " + target.name); }
        }
    }
    if (target.type == DataType::Boolean) {
        if (value.type == DataType::Int) {
            if (value.integer == 0) return Value::boolean_value(false);
            if (value.integer == 1) return Value::boolean_value(true);
            throw DbError("Cannot convert integer " + std::to_string(value.integer) + " to BOOLEAN for column " + target.name);
        }
        if (value.type == DataType::VarChar || value.type == DataType::Text) {
            const auto up = internal::upper(trim_ascii(value.text));
            if (up == "TRUE" || up == "1") return Value::boolean_value(true);
            if (up == "FALSE" || up == "0") return Value::boolean_value(false);
            throw DbError("Cannot convert '" + value.text + "' to BOOLEAN for column " + target.name);
        }
    }
    if (target.type == DataType::Date) {
        if (value.type == DataType::DateTime) {
            std::int64_t days = value.integer / 86400LL;
            if (value.integer % 86400LL < 0) --days;
            return Value::date_value(days);
        }
        if (value.type == DataType::VarChar || value.type == DataType::Text) return Value::parse_date(value.text);
    }
    if (target.type == DataType::DateTime) {
        if (value.type == DataType::Date) return Value::datetime_value(value.integer * 86400LL);
        if (value.type == DataType::VarChar || value.type == DataType::Text) return Value::parse_datetime(value.text);
    }
    if (target.type == DataType::Blob) {
        if (value.type == DataType::VarChar || value.type == DataType::Text) return Value::parse_blob_hex(value.text);
    }
    if (target.type == DataType::Json) {
        if (value.type == DataType::VarChar || value.type == DataType::Text) return Value::json_value(value.text);
    }
    throw DbError("Cannot convert existing values for column " + target.name);
}

void normalize_column(Column& column) {
    internal::validate_identifier(column.name);
    if (column.type < DataType::Int || column.type > DataType::Json)
        throw DbError("Invalid column type");
    if (column.type == DataType::VarChar && (column.varchar_length == 0 || column.varchar_length > 2147483647))
        throw DbError("Invalid VARCHAR length");
    if (column.type == DataType::Decimal &&
        (column.decimal_precision == 0 || column.decimal_precision > 18 || column.decimal_scale > column.decimal_precision))
        throw DbError("Invalid DECIMAL(precision, scale)");
    if (column.primary_key) column.not_null = column.unique = true;
    if (column.auto_increment) {
        if (column.type != DataType::Int)
            throw DbError("AUTO_INCREMENT is only supported on BIGINT/INT columns");
        if (column.default_value && !column.default_value->is_null)
            throw DbError("AUTO_INCREMENT column cannot also have a DEFAULT value");
    }
    if (column.default_value) {
        column.default_value = coerce(*column.default_value, column);
    }
    if (!column.references_table.empty() || !column.references_column.empty()) {
        if (column.references_table.empty() || column.references_column.empty())
            throw DbError("FOREIGN KEY requires both referenced table and column");
        internal::validate_identifier(column.references_table);
        internal::validate_identifier(column.references_column);
    }
}

std::string sql_literal(const Value& value) {
    if (value.is_null) return "NULL";
    switch (value.type) {
        case DataType::Int: return std::to_string(value.integer);
        case DataType::Double:
        case DataType::Decimal:
            return value.to_string();
        case DataType::Boolean: return value.boolean ? "TRUE" : "FALSE";
        case DataType::Blob: return value.to_string();
        case DataType::VarChar:
        case DataType::Text:
        case DataType::Date:
        case DataType::DateTime:
        case DataType::Json: {
            const std::string text = value.to_string();
            std::string escaped = "'";
            for (char c : text) {
                if (c == '\'') escaped += "''";
                else escaped += c;
            }
            escaped += "'";
            return escaped;
        }
    }
    return "NULL";
}

std::string format_create_table(const Table& current) {
    std::ostringstream out;
    out << "CREATE TABLE " << current.name << " (\n";
    for (std::size_t i = 0; i < current.columns.size(); ++i) {
        const auto& c = current.columns[i];
        out << "    " << c.name << " " << internal::format_column_type(c);
        if (c.primary_key) out << " PRIMARY KEY";
        else {
            if (c.not_null) out << " NOT NULL";
            if (c.unique) out << " UNIQUE";
        }
        if (c.auto_increment) out << " AUTO_INCREMENT";
        if (c.default_value) out << " DEFAULT " << sql_literal(*c.default_value);
        if (!c.references_table.empty())
            out << " REFERENCES " << c.references_table << "(" << c.references_column << ")";
        if (i + 1 < current.columns.size()) out << ",";
        out << "\n";
    }
    out << ");";
    return out.str();
}

std::optional<double> number(const Value& value) {
    if (value.is_null) return std::nullopt;
    if (value.type == DataType::Int) return static_cast<double>(value.integer);
    if (value.type == DataType::Double) return value.floating;
    if (value.type == DataType::Decimal) return internal::decimal_to_double(value);
    return std::nullopt;
}

std::optional<int> compare(const Value& lhs, const Value& rhs) {
    if (lhs.is_null || rhs.is_null) return std::nullopt;
    if (internal::is_numeric_type(lhs.type) && internal::is_numeric_type(rhs.type)) {
        return internal::compare_numbers(lhs, rhs);
    }
    auto string_like = [](DataType t) { return t == DataType::VarChar || t == DataType::Text || t == DataType::Json; };
    if (string_like(lhs.type) && string_like(rhs.type)) {
        return lhs.text < rhs.text ? -1 : (lhs.text > rhs.text ? 1 : 0);
    }
    if (lhs.type == DataType::Date && (rhs.type == DataType::VarChar || rhs.type == DataType::Text)) {
        const auto parsed = Value::parse_date(rhs.text);
        return lhs.integer < parsed.integer ? -1 : (lhs.integer > parsed.integer ? 1 : 0);
    }
    if ((lhs.type == DataType::VarChar || lhs.type == DataType::Text) && rhs.type == DataType::Date) {
        const auto parsed = Value::parse_date(lhs.text);
        return parsed.integer < rhs.integer ? -1 : (parsed.integer > rhs.integer ? 1 : 0);
    }
    if (lhs.type == DataType::DateTime && (rhs.type == DataType::VarChar || rhs.type == DataType::Text)) {
        const auto parsed = Value::parse_datetime(rhs.text);
        return lhs.integer < parsed.integer ? -1 : (lhs.integer > parsed.integer ? 1 : 0);
    }
    if ((lhs.type == DataType::VarChar || lhs.type == DataType::Text) && rhs.type == DataType::DateTime) {
        const auto parsed = Value::parse_datetime(lhs.text);
        return parsed.integer < rhs.integer ? -1 : (parsed.integer > rhs.integer ? 1 : 0);
    }
    if (lhs.type == DataType::Date && rhs.type == DataType::DateTime) {
        const auto sec = lhs.integer * 86400LL;
        return sec < rhs.integer ? -1 : (sec > rhs.integer ? 1 : 0);
    }
    if (lhs.type == DataType::DateTime && rhs.type == DataType::Date) {
        const auto sec = rhs.integer * 86400LL;
        return lhs.integer < sec ? -1 : (lhs.integer > sec ? 1 : 0);
    }
    if (lhs.type != rhs.type) throw DbError("Cannot compare values of different types");
    if (lhs.type == DataType::Boolean) return lhs.boolean == rhs.boolean ? 0 : (lhs.boolean ? 1 : -1);
    if (lhs.type == DataType::Date || lhs.type == DataType::DateTime)
        return lhs.integer < rhs.integer ? -1 : (lhs.integer > rhs.integer ? 1 : 0);
    return lhs.text < rhs.text ? -1 : (lhs.text > rhs.text ? 1 : 0);
}

struct DataRow { std::vector<Value> values; std::int64_t rid{0}; };
struct Relation {
    std::vector<std::string> names;
    std::vector<std::string> labels;
    std::vector<DataType> types;
    std::vector<DataRow> rows;
};

std::int64_t checked_add(std::int64_t l, std::int64_t r) {
    const auto hi = std::numeric_limits<std::int64_t>::max(), lo = std::numeric_limits<std::int64_t>::min();
    if ((r > 0 && l > hi - r) || (r < 0 && l < lo - r)) throw DbError("BIGINT overflow");
    return l + r;
}
std::int64_t checked_sub(std::int64_t l, std::int64_t r) {
    const auto hi = std::numeric_limits<std::int64_t>::max(), lo = std::numeric_limits<std::int64_t>::min();
    if ((r > 0 && l < lo + r) || (r < 0 && l > hi + r)) throw DbError("BIGINT overflow");
    return l - r;
}
std::int64_t checked_mul(std::int64_t l, std::int64_t r) {
    const auto hi = std::numeric_limits<std::int64_t>::max(), lo = std::numeric_limits<std::int64_t>::min();
    if (l != 0 && r != 0 && ((l > 0 && (r > 0 ? l > hi / r : r < lo / l)) ||
                            (l < 0 && (r > 0 ? l < lo / r : l < hi / r)))) throw DbError("BIGINT overflow");
    return l * r;
}

Value decimal_add_sub(const Value& lhs, const Value& rhs, bool sub) {
    const std::uint8_t sa = lhs.type == DataType::Decimal ? lhs.scale : 0;
    const std::uint8_t sb = rhs.type == DataType::Decimal ? rhs.scale : 0;
    const std::uint8_t s = std::max(sa, sb);
    const std::int64_t a = checked_mul(lhs.integer, internal::pow10_i64(static_cast<std::uint8_t>(s - sa)));
    const std::int64_t b = checked_mul(rhs.integer, internal::pow10_i64(static_cast<std::uint8_t>(s - sb)));
    return Value::decimal_value(sub ? checked_sub(a, b) : checked_add(a, b), s);
}

Relation base_relation(const Table& table, const std::string& alias,
                       const std::optional<std::vector<std::int64_t>>& rids = std::nullopt) {
    Relation relation;
    const std::string qualifier = internal::lower(alias.empty() ? table.name : alias);
    for (const auto& column : table.columns) {
        relation.names.push_back(qualifier + "." + internal::lower(column.name));
        relation.labels.push_back(column.name);
        relation.types.push_back(column.type);
    }
    auto append = [&](const Row& row) {
        DataRow data; data.values = row.values; data.rid = row.rid; relation.rows.push_back(std::move(data));
    };
    if (rids) {
        for (auto rid : *rids) {
            auto it = table.rid_positions.find(rid);
            if (it != table.rid_positions.end()) append(table.rows.at(it->second));
        }
    } else for (const auto& row : table.rows) append(row);
    return relation;
}

int resolve_column(const Relation& relation, const std::string& name) {
    const auto wanted = internal::lower(name);
    if (wanted.find('.') != std::string::npos) {
        for (std::size_t i = 0; i < relation.names.size(); ++i) if (relation.names[i] == wanted) return static_cast<int>(i);
        throw DbError("Unknown column: " + name);
    }
    int found = -1;
    for (std::size_t i = 0; i < relation.names.size(); ++i) {
        const auto& candidate = relation.names[i];
        const auto short_name = candidate.substr(candidate.find('.') + 1);
        if (candidate == wanted || short_name == wanted) {
            if (found >= 0) throw DbError("Ambiguous column: " + name);
            found = static_cast<int>(i);
        }
    }
    if (found < 0) throw DbError("Unknown column: " + name);
    return found;
}

std::vector<std::size_t> star_columns(const Relation& relation, const std::string& qualifier) {
    std::vector<std::size_t> indices;
    if (qualifier.empty()) {
        for (std::size_t i = 0; i < relation.names.size(); ++i) indices.push_back(i);
        return indices;
    }
    const std::string prefix = internal::lower(qualifier) + ".";
    for (std::size_t i = 0; i < relation.names.size(); ++i) {
        if (relation.names[i].rfind(prefix, 0) == 0) indices.push_back(i);
    }
    if (indices.empty()) throw DbError("Unknown table or alias in '*': " + qualifier);
    return indices;
}

bool contains_aggregate(const ExprPtr& expr) {
    if (!expr) return false;
    if (expr->kind == Expr::Kind::Function) {
        static const std::set<std::string> functions = {"COUNT","SUM","AVG","MIN","MAX"};
        if (functions.count(expr->name)) return true;
    }
    if (contains_aggregate(expr->left) || contains_aggregate(expr->right) || contains_aggregate(expr->third)) return true;
    return std::any_of(expr->args.begin(), expr->args.end(), [](const ExprPtr& arg) { return contains_aggregate(arg); });
}

std::optional<DataType> bind_expr(const ExprPtr& expr, const Relation& relation, bool aggregates) {
    if (!expr) return std::nullopt;
    auto numeric = [](std::optional<DataType> t) { return !t || internal::is_numeric_type(*t); };
    auto boolean = [](std::optional<DataType> t) { return !t || *t == DataType::Boolean; };
    auto string_like = [](std::optional<DataType> t) {
        return !t || *t == DataType::VarChar || *t == DataType::Text || *t == DataType::Json;
    };
    auto temporal = [](std::optional<DataType> t) {
        return t && (*t == DataType::Date || *t == DataType::DateTime);
    };
    auto comparable = [&](std::optional<DataType> a, std::optional<DataType> b) {
        if (!a || !b || *a == *b) return true;
        if (numeric(a) && numeric(b)) return true;
        if (string_like(a) && string_like(b)) return true;
        if (temporal(a) && (temporal(b) || *b == DataType::VarChar || *b == DataType::Text)) return true;
        if (temporal(b) && (*a == DataType::VarChar || *a == DataType::Text)) return true;
        return false;
    };
    if (expr->kind == Expr::Kind::Literal) return expr->literal.is_null ? std::nullopt : std::optional<DataType>(expr->literal.type);
    if (expr->kind == Expr::Kind::Column) return relation.types.at(static_cast<std::size_t>(resolve_column(relation, expr->name)));
    if (expr->kind == Expr::Kind::Star) throw DbError("Unexpected '*' in expression");
    if (expr->kind == Expr::Kind::Default) throw DbError("DEFAULT is only allowed in INSERT VALUES and UPDATE SET");
    if (expr->kind == Expr::Kind::InList) {
        const auto lhs = bind_expr(expr->left, relation, aggregates);
        for (const auto& arg : expr->args) {
            const auto rhs = bind_expr(arg, relation, aggregates);
            if (!comparable(lhs, rhs)) throw DbError("Cannot compare values of different types in IN");
        }
        return DataType::Boolean;
    }
    if (expr->kind == Expr::Kind::Between) {
        const auto lhs = bind_expr(expr->left, relation, aggregates);
        const auto low = bind_expr(expr->right, relation, aggregates);
        const auto high = bind_expr(expr->third, relation, aggregates);
        if (!comparable(lhs, low) || !comparable(lhs, high))
            throw DbError("Cannot compare values of different types in BETWEEN");
        return DataType::Boolean;
    }
    if (expr->kind == Expr::Kind::Function) {
        static const std::set<std::string> supported = {"COUNT", "SUM", "AVG", "MIN", "MAX"};
        if (!supported.count(expr->name)) throw DbError("Unknown function: " + expr->name);
        if (!aggregates) throw DbError("Aggregate function is not allowed in this context");
        if (expr->args.size() != 1) throw DbError(expr->name + " expects one argument");
        if (expr->name == "COUNT" && expr->args[0]->kind == Expr::Kind::Star) {
            if (!expr->args[0]->name.empty()) throw DbError("Qualified '*' is not allowed inside COUNT()");
            return DataType::Int;
        }
        const auto arg = bind_expr(expr->args[0], relation, false);
        if (expr->name == "COUNT") return DataType::Int;
        if (expr->name == "MIN" || expr->name == "MAX") return arg;
        if (!numeric(arg)) throw DbError(expr->name + " requires numeric values");
        return expr->name == "AVG" ? std::optional<DataType>(DataType::Double) : arg;
    }
    const auto left = bind_expr(expr->left, relation, aggregates);
    if (expr->kind == Expr::Kind::Unary) {
        if (expr->op == "IS NULL" || expr->op == "IS NOT NULL") return DataType::Boolean;
        if (expr->op == "NOT") {
            if (!boolean(left)) throw DbError("NOT requires a boolean value");
            return DataType::Boolean;
        }
        if (!numeric(left)) throw DbError("Unary arithmetic requires numeric values");
        return left;
    }
    const auto right = bind_expr(expr->right, relation, aggregates);
    if (expr->op == "AND" || expr->op == "OR") {
        if (!boolean(left) || !boolean(right)) throw DbError("Logical operator requires boolean values");
        return DataType::Boolean;
    }
    if (expr->op == "LIKE") {
        if (!string_like(left) || !string_like(right))
            throw DbError("LIKE requires string values");
        return DataType::Boolean;
    }
    if (expr->op == "+" || expr->op == "-" || expr->op == "*" || expr->op == "/" || expr->op == "%") {
        if (!numeric(left) || !numeric(right)) throw DbError("Arithmetic requires numeric values");
        if (expr->op == "/") return DataType::Double;
        if (left == DataType::Double || right == DataType::Double) return DataType::Double;
        if (left == DataType::Decimal || right == DataType::Decimal)
            return (expr->op == "+" || expr->op == "-") ? DataType::Decimal : DataType::Double;
        return DataType::Int;
    }
    if (!comparable(left, right)) throw DbError("Cannot compare values of different types");
    return DataType::Boolean;
}

void bind_predicate(const ExprPtr& expr, const Relation& relation, bool aggregates = false) {
    const auto type = bind_expr(expr, relation, aggregates);
    if (type && *type != DataType::Boolean) throw DbError("WHERE/HAVING/ON requires a boolean expression");
}

std::string bound_key(const ExprPtr& expr, const Relation& relation) {
    if (!expr) return "";
    if (expr->kind == Expr::Kind::Column) return "C" + std::to_string(resolve_column(relation, expr->name));
    if (expr->kind == Expr::Kind::Literal) return "L" + expr->literal.key();
    std::string result = std::to_string(static_cast<int>(expr->kind)) + (expr->negated ? "!" : "") + expr->op + expr->name;
    auto append = [&](const ExprPtr& arg) { const auto key = bound_key(arg, relation); result += std::to_string(key.size()) + ":" + key; };
    append(expr->left); append(expr->right); append(expr->third);
    for (const auto& arg : expr->args) append(arg);
    return result;
}

bool group_safe(const ExprPtr& expr, const Relation& relation, const std::set<std::string>& groups) {
    if (!expr || expr->kind == Expr::Kind::Literal || groups.count(bound_key(expr, relation))) return true;
    if (expr->kind == Expr::Kind::Function) return true; // bind_expr has validated aggregate arguments.
    if (expr->kind == Expr::Kind::Column || expr->kind == Expr::Kind::Star) return false;
    if (!group_safe(expr->left, relation, groups) || !group_safe(expr->right, relation, groups) || !group_safe(expr->third, relation, groups))
        return false;
    return std::all_of(expr->args.begin(), expr->args.end(), [&](const ExprPtr& arg) { return group_safe(arg, relation, groups); });
}

Value eval(const ExprPtr& expr, const Relation& relation, const DataRow& row,
           const std::vector<const DataRow*>* group = nullptr);

Value eval_function(const ExprPtr& expr, const Relation& relation,
                    const std::vector<const DataRow*>* group) {
    if (!group) throw DbError("Aggregate function is not allowed in this context");
    const auto& function = expr->name;
    static const std::set<std::string> supported = {"COUNT","SUM","AVG","MIN","MAX"};
    if (!supported.count(function)) throw DbError("Unknown function: " + function);
    if (expr->args.size() != 1) throw DbError(function + " expects one argument");
    if (function == "COUNT" && expr->args[0]->kind == Expr::Kind::Star)
        return Value::integer_value(static_cast<std::int64_t>(group->size()));
    std::vector<Value> values;
    for (const auto* item : *group) {
        auto value = eval(expr->args[0], relation, *item);
        if (!value.is_null) values.push_back(std::move(value));
    }
    if (function == "COUNT") return Value::integer_value(static_cast<std::int64_t>(values.size()));
    if (values.empty()) return Value::null(function == "AVG" || function == "SUM" ? DataType::Double : DataType::Int);
    if (function == "MIN" || function == "MAX") {
        Value result = values.front();
        for (const auto& value : values) {
            const int cmp = *compare(value, result);
            if ((function == "MIN" && cmp < 0) || (function == "MAX" && cmp > 0)) result = value;
        }
        return result;
    }
    const bool has_double = std::any_of(values.begin(), values.end(), [](const Value& v) { return v.type == DataType::Double; });
    const bool has_decimal = std::any_of(values.begin(), values.end(), [](const Value& v) { return v.type == DataType::Decimal; });
    double sum = 0;
    std::int64_t integer_sum = 0;
    Value dec_sum = Value::decimal_value(0, 0);
    for (const auto& value : values) {
        if (!number(value)) throw DbError(function + " requires numeric values");
        sum += *number(value);
        if (function == "SUM" && !has_double) {
            if (has_decimal) dec_sum = decimal_add_sub(dec_sum, value, false);
            else integer_sum = checked_add(integer_sum, value.integer);
        }
    }
    if (function == "AVG") return Value::double_value(sum / static_cast<double>(values.size()));
    if (has_double) return Value::double_value(sum);
    if (has_decimal) return dec_sum;
    return Value::integer_value(integer_sum);
}

Value eval(const ExprPtr& expr, const Relation& relation, const DataRow& row,
           const std::vector<const DataRow*>* group) {
    if (!expr) throw DbError("Missing expression");
    switch (expr->kind) {
        case Expr::Kind::Literal: return expr->literal;
        case Expr::Kind::Column: return row.values.at(static_cast<std::size_t>(resolve_column(relation, expr->name)));
        case Expr::Kind::Function: return eval_function(expr, relation, group);
        case Expr::Kind::Star: throw DbError("'*' is only valid as SELECT * or COUNT(*)");
        case Expr::Kind::Default: throw DbError("DEFAULT is only allowed in INSERT VALUES and UPDATE SET");
        case Expr::Kind::InList: {
            const auto lhs = eval(expr->left, relation, row, group);
            if (lhs.is_null) return Value::null(DataType::Boolean);
            bool has_null = false;
            for (const auto& item : expr->args) {
                const auto rhs = eval(item, relation, row, group);
                const auto cmp = compare(lhs, rhs);
                if (!cmp) has_null = true;
                else if (*cmp == 0) return Value::boolean_value(!expr->negated);
            }
            if (has_null) return Value::null(DataType::Boolean);
            return Value::boolean_value(expr->negated);
        }
        case Expr::Kind::Between: {
            const auto lhs = eval(expr->left, relation, row, group);
            const auto low = eval(expr->right, relation, row, group);
            const auto high = eval(expr->third, relation, row, group);
            const auto cmp_low = compare(lhs, low);
            const auto cmp_high = compare(lhs, high);
            std::optional<bool> ge = cmp_low ? std::optional<bool>(*cmp_low >= 0) : std::nullopt;
            std::optional<bool> le = cmp_high ? std::optional<bool>(*cmp_high <= 0) : std::nullopt;
            std::optional<bool> inside;
            if ((ge && !*ge) || (le && !*le)) inside = false;
            else if (ge && le) inside = true;
            if (!inside) return Value::null(DataType::Boolean);
            return Value::boolean_value(expr->negated ? !*inside : *inside);
        }
        case Expr::Kind::Unary: {
            if (expr->op == "IS NULL" || expr->op == "IS NOT NULL") {
                const bool is_null = eval(expr->left, relation, row, group).is_null;
                return Value::boolean_value(expr->op == "IS NULL" ? is_null : !is_null);
            }
            auto value = eval(expr->left, relation, row, group);
            if (expr->op == "NOT") {
                if (value.is_null) return Value::null(DataType::Boolean);
                if (value.type != DataType::Boolean) throw DbError("NOT requires a boolean value");
                return Value::boolean_value(!value.boolean);
            }
            if (expr->op == "+") {
                if (!value.is_null && !number(value)) throw DbError("Unary plus requires a numeric value");
                return value;
            }
            if (value.is_null) return value;
            if (value.type == DataType::Int) return Value::integer_value(checked_sub(0, value.integer));
            if (value.type == DataType::Decimal) return Value::decimal_value(checked_sub(0, value.integer), value.scale);
            if (value.type == DataType::Double) return Value::double_value(-value.floating);
            throw DbError("Unary minus requires a numeric value");
        }
        case Expr::Kind::Binary: break;
    }
    if (expr->op == "AND" || expr->op == "OR") {
        auto left = eval(expr->left, relation, row, group), right = eval(expr->right, relation, row, group);
        auto boolean = [](const Value& value) -> std::optional<bool> {
            if (value.is_null) return std::nullopt;
            if (value.type != DataType::Boolean) throw DbError("Logical operator requires boolean values");
            return value.boolean;
        };
        const auto l = boolean(left), r = boolean(right);
        if (expr->op == "AND") {
            if ((l && !*l) || (r && !*r)) return Value::boolean_value(false);
            if (!l || !r) return Value::null(DataType::Boolean);
            return Value::boolean_value(true);
        }
        if ((l && *l) || (r && *r)) return Value::boolean_value(true);
        if (!l || !r) return Value::null(DataType::Boolean);
        return Value::boolean_value(false);
    }
    auto left = eval(expr->left, relation, row, group), right = eval(expr->right, relation, row, group);
    if (expr->op == "LIKE") {
        if (left.is_null || right.is_null) return Value::null(DataType::Boolean);
        auto string_like = [](DataType t) { return t == DataType::VarChar || t == DataType::Text || t == DataType::Json; };
        if (!string_like(left.type) || !string_like(right.type))
            throw DbError("LIKE requires string values");
        const bool matched = internal::like_match(left.text, right.text);
        return Value::boolean_value(expr->negated ? !matched : matched);
    }
    if (expr->op == "+" || expr->op == "-" || expr->op == "*" || expr->op == "/" || expr->op == "%") {
        if (left.is_null || right.is_null) return Value::null(DataType::Double);
        if (!number(left) || !number(right)) throw DbError("Arithmetic requires numeric values");
        if ((expr->op == "/" || expr->op == "%") && *number(right) == 0) throw DbError("Division by zero");
        if ((left.type == DataType::Decimal || right.type == DataType::Decimal) &&
            left.type != DataType::Double && right.type != DataType::Double &&
            (expr->op == "+" || expr->op == "-")) {
            return decimal_add_sub(left, right, expr->op == "-");
        }
        const bool floating = left.type == DataType::Double || right.type == DataType::Double ||
                              left.type == DataType::Decimal || right.type == DataType::Decimal || expr->op == "/";
        if (floating) {
            const double l = *number(left), r = *number(right);
            if (expr->op == "+") return Value::double_value(l + r);
            if (expr->op == "-") return Value::double_value(l - r);
            if (expr->op == "*") return Value::double_value(l * r);
            if (expr->op == "/") return Value::double_value(l / r);
            return Value::double_value(std::fmod(l, r));
        }
        const auto l = left.integer, r = right.integer;
        if (expr->op == "+") return Value::integer_value(checked_add(l, r));
        if (expr->op == "-") return Value::integer_value(checked_sub(l, r));
        if (expr->op == "*") return Value::integer_value(checked_mul(l, r));
        if (l == std::numeric_limits<std::int64_t>::min() && r == -1) return Value::integer_value(0);
        return Value::integer_value(l % r);
    }
    const auto cmp = compare(left, right);
    if (!cmp) return Value::null(DataType::Boolean);
    if (expr->op == "=") return Value::boolean_value(*cmp == 0);
    if (expr->op == "<>" || expr->op == "!=") return Value::boolean_value(*cmp != 0);
    if (expr->op == "<") return Value::boolean_value(*cmp < 0);
    if (expr->op == "<=") return Value::boolean_value(*cmp <= 0);
    if (expr->op == ">") return Value::boolean_value(*cmp > 0);
    if (expr->op == ">=") return Value::boolean_value(*cmp >= 0);
    throw DbError("Unknown binary operator: " + expr->op);
}

bool predicate(const ExprPtr& expr, const Relation& relation, const DataRow& row,
               const std::vector<const DataRow*>* group = nullptr) {
    if (!expr) return true;
    const auto value = eval(expr, relation, row, group);
    if (value.is_null) return false;
    if (value.type != DataType::Boolean) throw DbError("WHERE/HAVING/ON requires a boolean expression");
    return value.boolean;
}

Relation join(Relation left, const Relation& right, const ExprPtr& on, JoinKind kind) {
    Relation output;
    output.names = left.names;
    output.labels = left.labels;
    for (const auto& name : right.names) {
        if (std::find(output.names.begin(), output.names.end(), name) != output.names.end())
            throw DbError("Duplicate table alias in join: " + name);
        output.names.push_back(name);
    }
    output.labels.insert(output.labels.end(), right.labels.begin(), right.labels.end());
    output.types = left.types;
    output.types.insert(output.types.end(), right.types.begin(), right.types.end());
    if (kind != JoinKind::Cross) bind_predicate(on, output);
    std::vector<bool> right_matched(right.rows.size(), false);
    for (const auto& l : left.rows) {
        bool matched = false;
        for (std::size_t ri = 0; ri < right.rows.size(); ++ri) {
            const auto& r = right.rows[ri];
            DataRow combined;
            combined.values = l.values;
            combined.values.insert(combined.values.end(), r.values.begin(), r.values.end());
            if (kind == JoinKind::Cross || predicate(on, output, combined)) {
                output.rows.push_back(std::move(combined));
                matched = true;
                right_matched[ri] = true;
            }
        }
        if (kind == JoinKind::Left && !matched) {
            DataRow combined = l;
            for (auto type : right.types) combined.values.push_back(Value::null(type));
            output.rows.push_back(std::move(combined));
        }
    }
    if (kind == JoinKind::Right) {
        for (std::size_t ri = 0; ri < right.rows.size(); ++ri) {
            if (right_matched[ri]) continue;
            DataRow combined;
            for (auto type : left.types) combined.values.push_back(Value::null(type));
            combined.values.insert(combined.values.end(), right.rows[ri].values.begin(), right.rows[ri].values.end());
            output.rows.push_back(std::move(combined));
        }
    }
    return output;
}

std::string expression_label(const ExprPtr& expr) {
    if (!expr) return "expression";
    if (expr->kind == Expr::Kind::Column || expr->kind == Expr::Kind::Function) return expr->name;
    if (expr->kind == Expr::Kind::Star) return expr->name.empty() ? "*" : expr->name + ".*";
    return "expression";
}

std::string tuple_key(const std::vector<Value>& values) {
    std::string key;
    for (const auto& v : values) {
        const auto part = v.key();
        key += std::to_string(part.size()) + ":" + part;
    }
    return key;
}

QueryResult select(Database* database, const Statement& stmt) {
    Relation relation;
    if (stmt.table.empty()) {
        if (!stmt.joins.empty()) throw DbError("JOIN requires a FROM table");
        if (!stmt.group_by.empty()) throw DbError("GROUP BY requires a FROM table");
        relation.rows.push_back(DataRow{});
    } else {
        auto& from = table(*database, stmt.table);
        std::optional<std::vector<std::int64_t>> candidate_rids;
        if (stmt.joins.empty() && stmt.where && stmt.where->kind == Expr::Kind::Binary && stmt.where->op == "=") {
            ExprPtr col_expr, lit_expr;
            if (stmt.where->left->kind == Expr::Kind::Column && stmt.where->right->kind == Expr::Kind::Literal) {
                col_expr = stmt.where->left; lit_expr = stmt.where->right;
            } else if (stmt.where->right->kind == Expr::Kind::Column && stmt.where->left->kind == Expr::Kind::Literal) {
                col_expr = stmt.where->right; lit_expr = stmt.where->left;
            }
            if (col_expr && lit_expr && !lit_expr->literal.is_null) {
                std::string col_name = col_expr->name;
                const auto dot = col_name.find('.');
                bool qualifier_ok = true;
                if (dot != std::string::npos) {
                    const auto q = internal::lower(col_name.substr(0, dot));
                    const auto expected_q = internal::lower(stmt.alias.empty() ? from.name : stmt.alias);
                    qualifier_ok = (q == expected_q);
                    col_name = col_name.substr(dot + 1);
                }
                const auto column = qualifier_ok ? from.column_index(col_name) : -1;
                if (column >= 0) {
                    const auto& col_def = from.columns[static_cast<std::size_t>(column)];
                    for (const auto& [name, index] : from.indexes) {
                        (void)name;
                        if (from.column_index(index.column) == column &&
                            (lit_expr->literal.type == col_def.type ||
                             (internal::is_string_type(lit_expr->literal.type) && internal::is_string_type(col_def.type)))) {
                            candidate_rids = index.tree.find(lit_expr->literal.key());
                            break;
                        }
                    }
                }
            }
        }
        relation = base_relation(from, stmt.alias, candidate_rids);
        for (const auto& join_def : stmt.joins) {
            auto& right_table = table(*database, join_def.table);
            relation = join(std::move(relation), base_relation(right_table, join_def.alias), join_def.on, join_def.kind);
        }
    }

    bind_predicate(stmt.where, relation);
    bool aggregate = !stmt.group_by.empty() || contains_aggregate(stmt.having);
    for (const auto& item : stmt.items) aggregate = aggregate || contains_aggregate(item.expr);
    for (const auto& order : stmt.order_by) aggregate = aggregate || contains_aggregate(order.expr);
    if (stmt.having && !aggregate) throw DbError("HAVING requires grouping or aggregation");
    std::set<std::string> group_keys;
    for (const auto& expr : stmt.group_by) { bind_expr(expr, relation, false); group_keys.insert(bound_key(expr, relation)); }
    std::map<std::string, ExprPtr> aliases;
    for (const auto& item : stmt.items) {
        if (!item.alias.empty() && !aliases.emplace(internal::lower(item.alias), item.expr).second)
            throw DbError("Duplicate output alias: " + item.alias);
        if (item.expr->kind == Expr::Kind::Star) {
            if (stmt.table.empty()) throw DbError("SELECT * requires a FROM table");
            const auto cols = star_columns(relation, item.expr->name);
            if (aggregate) {
                for (std::size_t c : cols)
                    if (!group_keys.count("C" + std::to_string(c))) throw DbError("SELECT * contains ungrouped columns");
            }
        } else {
            bind_expr(item.expr, relation, true);
            if (aggregate && !group_safe(item.expr, relation, group_keys))
                throw DbError("Selected expression must appear in GROUP BY or an aggregate");
        }
    }
    bind_predicate(stmt.having, relation, true);
    if (aggregate && !group_safe(stmt.having, relation, group_keys)) throw DbError("HAVING contains ungrouped columns");
    for (const auto& order : stmt.order_by) {
        auto expr = order.expr;
        if (expr->kind == Expr::Kind::Column && aliases.count(internal::lower(expr->name))) expr = aliases.at(internal::lower(expr->name));
        bind_expr(expr, relation, true);
        if (aggregate && !group_safe(expr, relation, group_keys)) throw DbError("ORDER BY contains ungrouped columns");
    }
    Relation filtered; filtered.names = relation.names; filtered.labels = relation.labels; filtered.types = relation.types;
    for (const auto& row : relation.rows) if (predicate(stmt.where, relation, row)) filtered.rows.push_back(row);
    relation = std::move(filtered);

    struct OutputRow { std::vector<Value> values; std::vector<Value> order; };
    std::vector<OutputRow> output;
    QueryResult result;
    for (const auto& item : stmt.items) {
        if (item.expr->kind == Expr::Kind::Star) {
            for (std::size_t c : star_columns(relation, item.expr->name)) result.columns.push_back(relation.labels[c]);
        } else result.columns.push_back(item.alias.empty() ? expression_label(item.expr) : item.alias);
    }
    auto project = [&](const DataRow& row, const std::vector<const DataRow*>* group) {
        OutputRow out;
        for (const auto& item : stmt.items) {
            if (item.expr->kind == Expr::Kind::Star) {
                for (std::size_t c : star_columns(relation, item.expr->name)) out.values.push_back(row.values[c]);
            } else out.values.push_back(eval(item.expr, relation, row, group));
        }
        for (const auto& order : stmt.order_by) {
            if (order.expr->kind == Expr::Kind::Column) {
                int alias_index = -1;
                std::size_t slot = 0;
                for (const auto& item : stmt.items) {
                    if (!item.alias.empty() && internal::lower(item.alias) == internal::lower(order.expr->name)) alias_index = static_cast<int>(slot);
                    slot += item.expr->kind == Expr::Kind::Star ? star_columns(relation, item.expr->name).size() : 1;
                }
                if (alias_index >= 0) out.order.push_back(out.values.at(static_cast<std::size_t>(alias_index)));
                else out.order.push_back(eval(order.expr, relation, row, group));
            } else out.order.push_back(eval(order.expr, relation, row, group));
        }
        output.push_back(std::move(out));
    };

    if (!aggregate) {
        for (const auto& row : relation.rows) project(row, nullptr);
    } else {
        std::map<std::string, std::vector<const DataRow*>> groups;
        std::vector<std::string> group_order;
        if (stmt.group_by.empty()) {
            std::vector<const DataRow*> rows;
            for (const auto& row : relation.rows) rows.push_back(&row);
            groups[""] = std::move(rows); group_order.push_back("");
        } else {
            for (const auto& row : relation.rows) {
                std::string key;
                for (const auto& expr : stmt.group_by) {
                    const auto part = eval(expr, relation, row).key();
                    key += std::to_string(part.size()) + ":" + part;
                }
                if (!groups.count(key)) group_order.push_back(key);
                groups[key].push_back(&row);
            }
        }
        for (const auto& key : group_order) {
            auto& group = groups[key];
            if (group.empty()) {
                DataRow empty; empty.values.resize(relation.names.size());
                if (predicate(stmt.having, relation, empty, &group)) project(empty, &group);
            } else if (predicate(stmt.having, relation, *group.front(), &group)) project(*group.front(), &group);
        }
    }

    if (stmt.flag) { // DISTINCT
        std::set<std::string> seen;
        std::vector<OutputRow> unique_rows;
        for (auto& row : output) {
            if (seen.insert(tuple_key(row.values)).second) unique_rows.push_back(std::move(row));
        }
        output = std::move(unique_rows);
    }

    if (!stmt.order_by.empty()) {
        std::stable_sort(output.begin(), output.end(), [&](const OutputRow& lhs, const OutputRow& rhs) {
            for (std::size_t i = 0; i < stmt.order_by.size(); ++i) {
                if (lhs.order[i].is_null != rhs.order[i].is_null)
                    return stmt.order_by[i].descending ? !lhs.order[i].is_null : lhs.order[i].is_null;
                const auto cmp = compare(lhs.order[i], rhs.order[i]);
                if (!cmp) continue;
                if (*cmp != 0) return stmt.order_by[i].descending ? *cmp > 0 : *cmp < 0;
            }
            return false;
        });
    }
    const std::size_t begin = std::min<std::size_t>(static_cast<std::size_t>(stmt.offset), output.size());
    const std::size_t end = stmt.limit < 0 ? output.size() : std::min(output.size(), begin + static_cast<std::size_t>(stmt.limit));
    for (std::size_t i = begin; i < end; ++i) result.rows.push_back(std::move(output[i].values));
    return result;
}

void validate_constraints(Database& database) {
    for (const auto& [table_key, current] : database.tables) {
        (void)table_key;
        if (std::count_if(current.columns.begin(), current.columns.end(), [](const Column& c) { return c.primary_key; }) > 1)
            throw DbError("Only one single-column PRIMARY KEY is supported");
        if (std::count_if(current.columns.begin(), current.columns.end(), [](const Column& c) { return c.auto_increment; }) > 1)
            throw DbError("Only one AUTO_INCREMENT column is supported per table");
        for (std::size_t c = 0; c < current.columns.size(); ++c) {
            const auto& column = current.columns[c];
            if (!column.references_table.empty()) {
                const auto& parent = table(database, column.references_table);
                const int target = parent.column_index(column.references_column);
                if (target < 0) throw DbError("Referenced column does not exist: " + column.references_column);
                const auto& parent_column = parent.columns[static_cast<std::size_t>(target)];
                if (parent_column.type != column.type) throw DbError("FOREIGN KEY column types must match");
                bool unique = parent_column.primary_key || parent_column.unique;
                for (const auto& [key, index] : parent.indexes) {
                    (void)key;
                    unique = unique || (index.unique && parent.column_index(index.column) == target);
                }
                if (!unique) throw DbError("FOREIGN KEY must reference a PRIMARY KEY or UNIQUE column");
            }
            std::set<std::string> unique_values;
            for (const auto& row : current.rows) {
                const auto& value = row.values.at(c);
                if ((column.not_null || column.primary_key) && value.is_null)
                    throw DbError("NOT NULL constraint violated: " + current.name + "." + column.name);
                if ((column.unique || column.primary_key) && !value.is_null && !unique_values.insert(value.key()).second)
                    throw DbError("UNIQUE constraint violated: " + current.name + "." + column.name);
                if (!column.references_table.empty() && !value.is_null) {
                    auto referenced = database.tables.find(internal::lower(column.references_table));
                    if (referenced == database.tables.end()) throw DbError("Referenced table does not exist: " + column.references_table);
                    const int ref_col = referenced->second.column_index(column.references_column);
                    if (ref_col < 0) throw DbError("Referenced column does not exist: " + column.references_column);
                    bool found = false;
                    for (const auto& ref_row : referenced->second.rows)
                        if (compare(value, ref_row.values.at(static_cast<std::size_t>(ref_col))) == std::optional<int>(0)) { found = true; break; }
                    if (!found) throw DbError("FOREIGN KEY constraint violated: " + current.name + "." + column.name);
                }
            }
        }
        for (const auto& [index_key, index] : current.indexes) {
            (void)index_key;
            if (!index.unique) continue;
            const int column = current.column_index(index.column);
            if (column < 0) throw DbError("Index refers to a missing column: " + index.name);
            std::set<std::string> values;
            for (const auto& row : current.rows) {
                const auto& value = row.values.at(static_cast<std::size_t>(column));
                if (!value.is_null && !values.insert(value.key()).second)
                    throw DbError("UNIQUE index constraint violated: " + index.name);
            }
        }
    }
}

void create_index(Table& current, const std::string& name, const std::string& column, bool unique, bool owned = false) {
    internal::validate_identifier(name);
    const auto key = internal::lower(name);
    if (current.indexes.count(key)) throw DbError("Index already exists: " + name);
    if (current.column_index(column) < 0) throw DbError("Unknown index column: " + column);
    current.indexes.emplace(key, Index{name, column, unique, BPlusTree{}, owned});
}

void apply_table_alter(Database& database, const std::string& old_name, const std::string& target_name,
                       const std::vector<ColumnSpec>& raw_specs) {
    auto old_it = database.tables.find(internal::lower(old_name));
    if (old_it == database.tables.end()) throw DbError("Table does not exist: " + old_name);
    const std::string new_name = target_name.empty() ? old_it->second.name : target_name;
    internal::validate_identifier(new_name);
    const auto old_key = internal::lower(old_it->second.name);
    const auto new_key = internal::lower(new_name);
    if (new_key != old_key && database.tables.count(new_key))
        throw DbError("Table already exists: " + new_name);
    if (raw_specs.empty()) throw DbError("A table must contain at least one column");

    Table old_table = std::move(old_it->second);
    database.tables.erase(old_it);

    Table updated;
    updated.name = new_name;
    updated.next_rid = old_table.next_rid;
    updated.next_auto_inc = old_table.next_auto_inc;

    std::set<std::string> new_col_names;
    std::set<int> used_old_indices;
    std::vector<int> source_indices;
    std::map<std::string, std::string> renamed_columns;

    for (const auto& raw : raw_specs) {
        Column col = raw.column;
        normalize_column(col);
        if (!new_col_names.insert(internal::lower(col.name)).second)
            throw DbError("Duplicate column: " + col.name);
        int old_idx = -1;
        if (!raw.original_name.empty()) {
            old_idx = old_table.column_index(raw.original_name);
            if (old_idx < 0) throw DbError("Column does not exist: " + raw.original_name);
            if (!used_old_indices.insert(old_idx).second)
                throw DbError("Column referenced more than once in ALTER TABLE: " + raw.original_name);
            renamed_columns[internal::lower(old_table.columns[static_cast<std::size_t>(old_idx)].name)] = col.name;
        }
        updated.columns.push_back(std::move(col));
        source_indices.push_back(old_idx);
    }

    updated.rows.reserve(old_table.rows.size());
    for (const auto& old_row : old_table.rows) {
        Row row;
        row.rid = old_row.rid;
        row.values.reserve(updated.columns.size());
        for (std::size_t c = 0; c < updated.columns.size(); ++c) {
            const auto& col = updated.columns[c];
            if (source_indices[c] >= 0) {
                Value converted = convert_value_for_column(old_row.values.at(static_cast<std::size_t>(source_indices[c])), col);
                if (col.auto_increment && !converted.is_null && converted.type == DataType::Int) {
                    if (converted.integer >= updated.next_auto_inc &&
                        converted.integer < std::numeric_limits<std::int64_t>::max()) {
                        updated.next_auto_inc = converted.integer + 1;
                    }
                }
                row.values.push_back(std::move(converted));
            } else {
                if (col.auto_increment) {
                    if (updated.next_auto_inc == std::numeric_limits<std::int64_t>::max())
                        throw DbError("AUTO_INCREMENT sequence exhausted");
                    row.values.push_back(Value::integer_value(updated.next_auto_inc++));
                } else if (col.default_value) {
                    row.values.push_back(*col.default_value);
                } else {
                    row.values.push_back(Value::null(col.type));
                }
            }
        }
        updated.rows.push_back(std::move(row));
    }

    for (auto& [idx_key, index] : old_table.indexes) {
        if (index.constraint_owned) continue;
        auto ren = renamed_columns.find(internal::lower(index.column));
        if (ren == renamed_columns.end()) continue;
        index.column = ren->second;
        updated.indexes.emplace(idx_key, std::move(index));
    }

    for (const auto& column : updated.columns) {
        if (column.primary_key || column.unique) {
            const std::string index_name = column.primary_key
                ? "pk_" + internal::lower(updated.name)
                : "uq_" + internal::lower(updated.name) + "_" + internal::lower(column.name);
            create_index(updated, index_name, column.name, true, true);
        }
    }

    database.tables.emplace(new_key, std::move(updated));

    for (auto& [tbl_key, tbl] : database.tables) {
        (void)tbl_key;
        for (auto& col : tbl.columns) {
            if (!col.references_table.empty() && internal::lower(col.references_table) == old_key) {
                col.references_table = new_name;
                auto ren = renamed_columns.find(internal::lower(col.references_column));
                if (ren != renamed_columns.end()) col.references_column = ren->second;
            }
        }
    }
}

std::vector<ColumnSpec> existing_specs(const Table& current) {
    std::vector<ColumnSpec> specs;
    specs.reserve(current.columns.size());
    for (const auto& c : current.columns) specs.push_back({c.name, c});
    return specs;
}

Value allocate_auto_inc(Table& current) {
    if (current.next_auto_inc == std::numeric_limits<std::int64_t>::max())
        throw DbError("AUTO_INCREMENT sequence exhausted");
    return Value::integer_value(current.next_auto_inc++);
}

void observe_auto_inc(Table& current, const Column& col, const Value& value) {
    if (col.auto_increment && !value.is_null && value.type == DataType::Int) {
        if (value.integer >= current.next_auto_inc &&
            value.integer < std::numeric_limits<std::int64_t>::max()) {
            current.next_auto_inc = value.integer + 1;
        }
    }
}

} // namespace

struct Engine::Impl {
    Impl(std::filesystem::path root, EncryptionConfig enc)
        : root(std::move(root)), encryption(std::move(enc)) {}
    ~Impl() {
        if (!encryption.password.empty())
            crypto::secure_zero(encryption.password.data(), encryption.password.size());
    }
    std::filesystem::path root;
    EncryptionConfig encryption;
    std::shared_ptr<void> directory_lock;
    mutable std::recursive_mutex mutex;
    std::map<std::string, std::uint64_t> revisions;
    std::map<std::string, const void*> transactions;
    std::map<std::string, std::size_t> users;
    bool recovery_required{false};
};

Engine::Engine(std::filesystem::path data_root, EncryptionConfig encryption)
    : impl_(std::make_unique<Impl>(std::filesystem::absolute(data_root), std::move(encryption))) {
    if (impl_->encryption.mode == EncryptionMode::Password && impl_->encryption.password.empty())
        throw DbError("Password encryption requires a non-empty password");
    std::filesystem::create_directories(impl_->root);
    impl_->root = std::filesystem::canonical(impl_->root);
    impl_->directory_lock = internal::lock_directory(impl_->root);
}
Engine::~Engine() = default;
const std::filesystem::path& Engine::data_root() const { return impl_->root; }

EncryptionConfig Engine::encryption() const {
    std::lock_guard<std::recursive_mutex> lock(impl_->mutex);
    return impl_->encryption;
}

void Engine::set_encryption(EncryptionConfig encryption) {
    std::lock_guard<std::recursive_mutex> lock(impl_->mutex);
    if (encryption.mode == EncryptionMode::Password && encryption.password.empty())
        throw DbError("Password encryption requires a non-empty password");
    if (!impl_->encryption.password.empty())
        crypto::secure_zero(impl_->encryption.password.data(), impl_->encryption.password.size());
    impl_->encryption = std::move(encryption);
}

EncryptionMode Engine::database_encryption(const std::string& name) const {
    std::lock_guard<std::recursive_mutex> lock(impl_->mutex);
    internal::validate_identifier(name);
    const auto directory = impl_->root / name;
    DiskManager disk;
    const auto primary = directory / "catalog.ydb";
    const auto legacy = directory / "catalog.mdb";
    if (std::filesystem::exists(primary)) return crypto::envelope_mode(disk.read_paged(primary));
    if (std::filesystem::exists(legacy)) return crypto::envelope_mode(disk.read_paged(legacy));
    const auto wal = directory / "wal.log";
    if (std::filesystem::exists(wal)) {
        std::ifstream in(wal, std::ios::binary);
        if (in) {
            char hdr[20];
            if (in.read(hdr, 20)) {
                std::uint64_t size = 0;
                std::memcpy(&size, hdr + 8, 8);
                if (size >= 60) {
                    std::vector<std::uint8_t> head(60);
                    if (in.read(reinterpret_cast<char*>(head.data()), 60))
                        return crypto::envelope_mode(head);
                }
            }
        }
    }
    return EncryptionMode::Plain;
}

std::vector<std::string> Engine::list_databases() const {
    std::lock_guard<std::recursive_mutex> lock(impl_->mutex);
    std::vector<std::string> names;
    for (const auto& entry : std::filesystem::directory_iterator(impl_->root)) {
        if (entry.is_directory() &&
            (std::filesystem::exists(entry.path() / "catalog.ydb") ||
             std::filesystem::exists(entry.path() / "catalog.mdb") ||
             std::filesystem::exists(entry.path() / "wal.log"))) {
            names.push_back(entry.path().filename().string());
        }
    }
    std::sort(names.begin(), names.end());
    return names;
}

void Engine::create_database(const std::string& name) {
    std::lock_guard<std::recursive_mutex> lock(impl_->mutex);
    if (impl_->recovery_required) throw DbError("Engine requires recovery; close and reopen Yabhu");
    internal::validate_identifier(name);
    const auto directory = impl_->root / name;
    if (std::filesystem::exists(directory)) throw DbError("Database directory already exists: " + name);
    Database database; database.name = name; database.directory = directory;
    DiskManager disk;
    const auto payload = crypto::protect_payload(internal::serialize_database(database), impl_->encryption);
    disk.write_paged_atomic(directory / "catalog.ydb", payload);
    std::ofstream(directory / "wal.log", std::ios::binary).close();
    internal::sync_file(directory / "wal.log");
}

void Engine::drop_database(const std::string& name) {
    std::lock_guard<std::recursive_mutex> lock(impl_->mutex);
    if (impl_->recovery_required) throw DbError("Engine requires recovery; close and reopen Yabhu");
    internal::validate_identifier(name);
    if (impl_->users[internal::lower(name)] != 0) throw DbError("Cannot drop a database selected by a session");
    const auto directory = impl_->root / name;
    if (!std::filesystem::exists(directory / "catalog.ydb") &&
        !std::filesystem::exists(directory / "catalog.mdb") &&
        !std::filesystem::exists(directory / "wal.log"))
        throw DbError("Database does not exist: " + name);
    std::filesystem::remove_all(directory);
}

struct Session::Impl {
    explicit Impl(Engine& engine) : engine(engine) {}
    ~Impl() {
        std::lock_guard<std::recursive_mutex> lock(engine.impl_->mutex);
        if (has_database) {
            const auto key = internal::lower(database.name);
            --engine.impl_->users[key];
            if (transaction) engine.impl_->transactions.erase(key);
        }
    }
    Engine& engine;
    Database database;
    bool has_database{false};
    bool transaction{false};
    std::vector<std::uint8_t> transaction_before;
    DiskManager disk;
    std::uint64_t revision{0};

    void require_database() { if (!has_database) throw DbError("No database selected; execute USE <database> first"); }
    void use(const std::string& name) {
        internal::validate_identifier(name);
        const auto key = internal::lower(name);
        check_owner(key);
        auto loaded = load_database(engine.data_root(), name, engine.impl_->encryption);
        validate_constraints(loaded);
        if (has_database) --engine.impl_->users[internal::lower(database.name)];
        database = std::move(loaded); has_database = true;
        ++engine.impl_->users[key]; revision = engine.impl_->revisions[key];
    }
    void check_owner(const std::string& key) {
        const auto it = engine.impl_->transactions.find(key);
        if (it != engine.impl_->transactions.end() && it->second != this) throw DbError("Database is busy with another session's transaction");
    }
    void refresh() {
        if (!has_database) return;
        const auto key = internal::lower(database.name);
        check_owner(key);
        if (!transaction && revision != engine.impl_->revisions[key]) {
            database = load_database(engine.data_root(), database.name, engine.impl_->encryption);
            revision = engine.impl_->revisions[key];
        }
    }
    void committed() { revision = ++engine.impl_->revisions[internal::lower(database.name)]; }
    std::string commit() {
        try { return commit_database(database, disk, engine.impl_->encryption); }
        catch (const internal::RecoveryRequired&) { engine.impl_->recovery_required = true; throw; }
    }
    bool modifies(const Statement& stmt) const {
        return stmt.type == StmtType::CreateTable || stmt.type == StmtType::DropTable ||
               stmt.type == StmtType::AlterTable || stmt.type == StmtType::TruncateTable ||
               stmt.type == StmtType::CreateIndex || stmt.type == StmtType::DropIndex ||
               stmt.type == StmtType::Insert || stmt.type == StmtType::Update || stmt.type == StmtType::Delete;
    }
    QueryResult dispatch(const Statement& stmt) {
        QueryResult result;
        switch (stmt.type) {
            case StmtType::CreateDatabase: {
                if (stmt.if_exists) {
                    const auto existing = engine.list_databases();
                    for (const auto& db : existing) {
                        if (internal::lower(db) == internal::lower(stmt.name)) {
                            result.message = "Database already exists";
                            return result;
                        }
                    }
                }
                engine.create_database(stmt.name);
                result.message = "Database created";
                return result;
            }
            case StmtType::DropDatabase: {
                if (stmt.if_exists) {
                    bool found = false;
                    for (const auto& db : engine.list_databases())
                        if (internal::lower(db) == internal::lower(stmt.name)) found = true;
                    if (!found) { result.message = "Database does not exist"; return result; }
                }
                if (has_database && internal::lower(database.name) == internal::lower(stmt.name))
                    throw DbError("Cannot drop the currently selected database");
                engine.drop_database(stmt.name);
                result.message = "Database dropped";
                return result;
            }
            case StmtType::Use: use(stmt.name); result.message = "Using database " + database.name; return result;
            case StmtType::ShowDatabases:
                result.columns = {"Database"};
                for (const auto& name : engine.list_databases()) result.rows.push_back({Value::string_value(name)});
                return result;
            case StmtType::ShowTables:
                require_database();
                result.columns = {"Table"};
                for (const auto& [name, item] : database.tables) { (void)name; result.rows.push_back({Value::string_value(item.name)}); }
                return result;
            case StmtType::Describe: return describe(stmt.table);
            case StmtType::ShowCreateTable: {
                require_database();
                const auto& current = table(database, stmt.table);
                result.columns = {"Table", "Create Table"};
                result.rows.push_back({Value::string_value(current.name), Value::string_value(format_create_table(current))});
                return result;
            }
            case StmtType::ShowIndexes: {
                require_database(); auto& current = table(database, stmt.table); result.columns = {"Index", "Column", "Unique"};
                for (const auto& [name, index] : current.indexes) { (void)name; result.rows.push_back({Value::string_value(index.name), Value::string_value(index.column), Value::boolean_value(index.unique)}); }
                return result;
            }
            case StmtType::CreateTable: {
                require_database();
                if (database.tables.count(internal::lower(stmt.table))) {
                    if (stmt.if_exists) { result.message = "Table already exists"; return result; }
                    throw DbError("Table already exists: " + stmt.table);
                }
                Table current; current.name = stmt.table; current.columns = stmt.columns;
                std::set<std::string> names;
                for (auto& column : current.columns) {
                    normalize_column(column);
                    if (!names.insert(internal::lower(column.name)).second) throw DbError("Duplicate column: " + column.name);
                }
                database.tables.emplace(internal::lower(current.name), std::move(current));
                auto& inserted = table(database, stmt.table);
                for (const auto& column : inserted.columns) if (column.primary_key || column.unique) {
                    const std::string index_name = column.primary_key
                        ? "pk_" + internal::lower(inserted.name)
                        : "uq_" + internal::lower(inserted.name) + "_" + internal::lower(column.name);
                    create_index(inserted, index_name, column.name, true, true);
                }
                result.message = "Table created"; return result;
            }
            case StmtType::DropTable: {
                require_database();
                if (!database.tables.erase(internal::lower(stmt.table))) {
                    if (stmt.if_exists) { result.message = "Table does not exist"; return result; }
                    throw DbError("Table does not exist: " + stmt.table);
                }
                result.message = "Table dropped"; return result;
            }
            case StmtType::AlterTable: return alter(stmt);
            case StmtType::TruncateTable: {
                require_database();
                auto& current = table(database, stmt.table);
                result.affected_rows = current.rows.size();
                current.rows.clear();
                current.rid_positions.clear();
                current.next_auto_inc = 1;
                result.message = "Table truncated";
                return result;
            }
            case StmtType::CreateIndex: {
                require_database();
                auto& current = table(database, stmt.table);
                if (stmt.if_exists && current.indexes.count(internal::lower(stmt.name))) {
                    result.message = "Index already exists"; return result;
                }
                create_index(current, stmt.name, stmt.extra, stmt.flag);
                result.message = "Index created"; return result;
            }
            case StmtType::DropIndex: {
                require_database();
                if (!stmt.table.empty()) {
                    auto& current = table(database, stmt.table);
                    auto it = current.indexes.find(internal::lower(stmt.name));
                    if (it == current.indexes.end()) {
                        if (stmt.if_exists) { result.message = "Index does not exist"; return result; }
                        throw DbError("Index does not exist: " + stmt.name);
                    }
                    if (it->second.constraint_owned) throw DbError("Constraint-owned indexes cannot be dropped directly");
                    current.indexes.erase(it);
                } else {
                    bool found = false;
                    for (auto& [name, current] : database.tables) {
                        (void)name;
                        auto it = current.indexes.find(internal::lower(stmt.name));
                        if (it != current.indexes.end()) {
                            if (it->second.constraint_owned) throw DbError("Constraint-owned indexes cannot be dropped directly");
                            current.indexes.erase(it); found = true; break;
                        }
                    }
                    if (!found) {
                        if (stmt.if_exists) { result.message = "Index does not exist"; return result; }
                        throw DbError("Index does not exist: " + stmt.name);
                    }
                }
                result.message = "Index dropped"; return result;
            }
            case StmtType::Insert: return insert(stmt);
            case StmtType::Update: return update(stmt);
            case StmtType::Delete: return remove(stmt);
            case StmtType::Select:
                if (!stmt.table.empty()) require_database();
                return select(stmt.table.empty() ? nullptr : &database, stmt);
            default: throw DbError("Statement is not dispatched here");
        }
    }
    QueryResult alter(const Statement& stmt) {
        require_database();
        auto& current = table(database, stmt.table);
        auto specs = existing_specs(current);
        std::string new_name = current.name;
        auto find_spec = [&](const std::string& col_name) -> std::size_t {
            for (std::size_t i = 0; i < specs.size(); ++i)
                if (internal::lower(specs[i].column.name) == internal::lower(col_name)) return i;
            throw DbError("Column does not exist: " + col_name);
        };
        switch (stmt.alter_action) {
            case AlterAction::AddColumn: specs.push_back({"", stmt.alter_column}); break;
            case AlterAction::DropColumn: {
                const auto idx = find_spec(stmt.name);
                specs.erase(specs.begin() + static_cast<std::ptrdiff_t>(idx));
                break;
            }
            case AlterAction::RenameColumn: specs[find_spec(stmt.name)].column.name = stmt.extra; break;
            case AlterAction::ModifyColumn: specs[find_spec(stmt.alter_column.name)].column = stmt.alter_column; break;
            case AlterAction::ChangeColumn: specs[find_spec(stmt.name)].column = stmt.alter_column; break;
            case AlterAction::AlterSetDefault: specs[find_spec(stmt.name)].column.default_value = stmt.alter_column.default_value; break;
            case AlterAction::AlterDropDefault: specs[find_spec(stmt.name)].column.default_value.reset(); break;
            case AlterAction::AlterSetNotNull: specs[find_spec(stmt.name)].column.not_null = true; break;
            case AlterAction::AlterDropNotNull: {
                const auto idx = find_spec(stmt.name);
                if (specs[idx].column.primary_key) throw DbError("Cannot drop NOT NULL on a PRIMARY KEY column");
                specs[idx].column.not_null = false;
                break;
            }
            case AlterAction::AlterType: {
                const auto idx = find_spec(stmt.name);
                specs[idx].column.type = stmt.alter_column.type;
                specs[idx].column.varchar_length = stmt.alter_column.varchar_length;
                specs[idx].column.decimal_precision = stmt.alter_column.decimal_precision;
                specs[idx].column.decimal_scale = stmt.alter_column.decimal_scale;
                break;
            }
            case AlterAction::RenameTable: new_name = stmt.extra; break;
        }
        apply_table_alter(database, stmt.table, new_name, specs);
        QueryResult result; result.message = "Table altered"; return result;
    }
    QueryResult describe(const std::string& table_name) {
        require_database(); const auto& current = table(database, table_name); QueryResult result;
        result.columns = {"Field", "Type", "Null", "Key", "Default", "Extra", "References"};
        for (const auto& column : current.columns) {
            const std::string key = column.primary_key ? "PRI" : (column.unique ? "UNI" : "");
            const Value def_val = column.default_value ? Value::string_value(column.default_value->to_string()) : Value::null(DataType::VarChar);
            const std::string extra = column.auto_increment ? "AUTO_INCREMENT" : "";
            const std::string reference = column.references_table.empty() ? "" : column.references_table + "." + column.references_column;
            result.rows.push_back({
                Value::string_value(column.name),
                Value::string_value(internal::format_column_type(column)),
                Value::string_value(column.not_null ? "NO" : "YES"),
                Value::string_value(key),
                def_val,
                Value::string_value(extra),
                Value::string_value(reference)
            });
        }
        return result;
    }
    QueryResult insert(const Statement& stmt) {
        require_database(); auto& current = table(database, stmt.table); TableHeap heap(current); Relation empty; DataRow no_row;
        std::vector<int> mapping;
        if (stmt.column_names.empty()) for (std::size_t i = 0; i < current.columns.size(); ++i) mapping.push_back(static_cast<int>(i));
        else for (const auto& name : stmt.column_names) { const int index = current.column_index(name); if (index < 0) throw DbError("Unknown insert column: " + name); mapping.push_back(index); }
        auto distinct_mapping = mapping;
        std::sort(distinct_mapping.begin(), distinct_mapping.end());
        if (std::adjacent_find(distinct_mapping.begin(), distinct_mapping.end()) != distinct_mapping.end())
            throw DbError("A column may appear only once in the INSERT column list");
        std::vector<bool> supplied(current.columns.size(), false);
        for (int idx : mapping) supplied[static_cast<std::size_t>(idx)] = true;
        for (const auto& expressions : stmt.values) {
            if (expressions.size() != mapping.size()) throw DbError("INSERT column/value count mismatch");
            std::vector<Value> values;
            values.reserve(current.columns.size());
            for (std::size_t c = 0; c < current.columns.size(); ++c) {
                const auto& col = current.columns[c];
                if (!supplied[c]) {
                    if (col.auto_increment) values.push_back(allocate_auto_inc(current));
                    else if (col.default_value) values.push_back(*col.default_value);
                    else values.push_back(Value::null(col.type));
                } else {
                    values.push_back(Value::null(col.type));
                }
            }
            for (std::size_t i = 0; i < expressions.size(); ++i) {
                const auto c = static_cast<std::size_t>(mapping[i]);
                const auto& col = current.columns[c];
                if (expressions[i]->kind == Expr::Kind::Default) {
                    if (col.auto_increment) values[c] = allocate_auto_inc(current);
                    else if (col.default_value) values[c] = *col.default_value;
                    else values[c] = Value::null(col.type);
                } else {
                    Value v = coerce(eval(expressions[i], empty, no_row), col);
                    if (v.is_null && col.auto_increment) v = allocate_auto_inc(current);
                    else observe_auto_inc(current, col, v);
                    values[c] = std::move(v);
                }
            }
            heap.insert(std::move(values));
        }
        QueryResult result; result.affected_rows = stmt.values.size(); result.message = std::to_string(result.affected_rows) + " row(s) inserted"; return result;
    }
    QueryResult update(const Statement& stmt) {
        require_database(); auto& current = table(database, stmt.table); auto relation = base_relation(current, "");
        bind_predicate(stmt.where, relation);
        std::set<std::string> assigned;
        for (const auto& [name, expression] : stmt.assignments) {
            if (current.column_index(name) < 0) throw DbError("Unknown update column: " + name);
            if (!assigned.insert(internal::lower(name)).second) throw DbError("Duplicate UPDATE assignment: " + name);
            if (expression->kind != Expr::Kind::Default) bind_expr(expression, relation, false);
        }
        QueryResult result;
        for (std::size_t r = 0; r < current.rows.size(); ++r) {
            if (!predicate(stmt.where, relation, relation.rows[r])) continue;
            auto values = current.rows[r].values;
            for (const auto& [name, expression] : stmt.assignments) {
                const int c = current.column_index(name); if (c < 0) throw DbError("Unknown update column: " + name);
                const auto& col = current.columns[static_cast<std::size_t>(c)];
                if (expression->kind == Expr::Kind::Default) {
                    values[static_cast<std::size_t>(c)] = col.default_value ? *col.default_value : Value::null(col.type);
                } else {
                    values[static_cast<std::size_t>(c)] = coerce(eval(expression, relation, relation.rows[r]), col);
                    observe_auto_inc(current, col, values[static_cast<std::size_t>(c)]);
                }
            }
            current.rows[r].values = std::move(values); ++result.affected_rows;
        }
        result.message = std::to_string(result.affected_rows) + " row(s) updated"; return result;
    }
    QueryResult remove(const Statement& stmt) {
        require_database(); auto& current = table(database, stmt.table); auto relation = base_relation(current, "");
        bind_predicate(stmt.where, relation);
        std::vector<std::int64_t> remove_rids;
        for (std::size_t r = 0; r < current.rows.size(); ++r) if (predicate(stmt.where, relation, relation.rows[r])) remove_rids.push_back(current.rows[r].rid);
        TableHeap heap(current); for (auto rid : remove_rids) heap.remove(rid);
        QueryResult result; result.affected_rows = remove_rids.size(); result.message = std::to_string(result.affected_rows) + " row(s) deleted"; return result;
    }
    QueryResult execute(const std::string& sql) {
        std::lock_guard<std::recursive_mutex> lock(engine.impl_->mutex);
        if (engine.impl_->recovery_required) throw DbError("Engine requires recovery; close and reopen Yabhu");
        const auto start = std::chrono::steady_clock::now();
        auto stmt = internal::parse_statement(sql);
        refresh();
        if (stmt.type == StmtType::Begin) {
            require_database(); if (transaction) throw DbError("A transaction is already active");
            transaction_before = internal::serialize_database(database); transaction = true;
            engine.impl_->transactions[internal::lower(database.name)] = this;
            QueryResult result; result.message = "Transaction started"; return result;
        }
        if (stmt.type == StmtType::Commit) {
            if (!transaction) throw DbError("No active transaction");
            const auto warning = commit();
            committed(); transaction = false; transaction_before.clear();
            engine.impl_->transactions.erase(internal::lower(database.name));
            QueryResult result; result.message = "Transaction committed" + warning; return result;
        }
        if (stmt.type == StmtType::Rollback) {
            if (!transaction) throw DbError("No active transaction");
            database = internal::deserialize_database(transaction_before, database.directory); transaction = false; transaction_before.clear();
            engine.impl_->transactions.erase(internal::lower(database.name));
            QueryResult result; result.message = "Transaction rolled back"; return result;
        }
        if (transaction && (stmt.type == StmtType::CreateDatabase || stmt.type == StmtType::DropDatabase || stmt.type == StmtType::Use))
            throw DbError("USE and database-level DDL are not allowed inside a transaction");
        const bool write = modifies(stmt);
        if (write) return mutate([&] { return dispatch(stmt); });
        auto result = dispatch(stmt);
        result.elapsed_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        return result;
    }
    QueryResult mutate(const std::function<QueryResult()>& action) {
        std::lock_guard<std::recursive_mutex> lock(engine.impl_->mutex);
        if (engine.impl_->recovery_required) throw DbError("Engine requires recovery; close and reopen Yabhu");
        const auto start = std::chrono::steady_clock::now();
        refresh(); require_database();
        const auto before = internal::serialize_database(database);
        try {
            auto result = action();
            validate_constraints(database); internal::rebuild_indexes(database);
            if (!transaction) { result.message += commit(); committed(); }
            result.elapsed_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            return result;
        } catch (...) {
            database = internal::deserialize_database(before, database.directory);
            throw;
        }
    }
};

Session::Session(Engine& engine) : impl_(std::make_unique<Impl>(engine)) {}
Session::~Session() = default;
QueryResult Session::execute(const std::string& sql) {
    const auto start = std::chrono::steady_clock::now();
    auto result = impl_->execute(sql);
    result.elapsed_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return result;
}
std::vector<QueryResult> Session::execute_script(const std::string& script, bool stop_on_error) {
    std::vector<QueryResult> results;
    for (const auto& statement : split_sql_statements(script)) {
        try { results.push_back(execute(statement)); }
        catch (...) { if (stop_on_error) throw; }
    }
    return results;
}
std::string Session::current_database() const {
    std::lock_guard<std::recursive_mutex> lock(impl_->engine.impl_->mutex);
    return impl_->has_database ? impl_->database.name : "";
}
bool Session::in_transaction() const {
    std::lock_guard<std::recursive_mutex> lock(impl_->engine.impl_->mutex);
    return impl_->transaction;
}
std::vector<std::string> Session::tables() {
    std::lock_guard<std::recursive_mutex> lock(impl_->engine.impl_->mutex);
    impl_->refresh();
    impl_->require_database(); std::vector<std::string> names;
    for (const auto& [name, item] : impl_->database.tables) { (void)name; names.push_back(item.name); } return names;
}
std::vector<Column> Session::describe(const std::string& table_name) {
    std::lock_guard<std::recursive_mutex> lock(impl_->engine.impl_->mutex);
    impl_->refresh(); impl_->require_database(); return table(impl_->database, table_name).columns;
}
std::string Session::show_create_table(const std::string& table_name) {
    std::lock_guard<std::recursive_mutex> lock(impl_->engine.impl_->mutex);
    impl_->refresh(); impl_->require_database(); return format_create_table(table(impl_->database, table_name));
}

void Session::clear_database() {
    std::lock_guard<std::recursive_mutex> lock(impl_->engine.impl_->mutex);
    if (impl_->transaction) throw DbError("Commit or rollback the transaction before disconnecting");
    if (impl_->has_database) --impl_->engine.impl_->users[internal::lower(impl_->database.name)];
    impl_->database = Database{}; impl_->has_database = false; impl_->revision = 0;
}

std::vector<IndexInfo> Session::indexes(const std::string& name) {
    std::lock_guard<std::recursive_mutex> lock(impl_->engine.impl_->mutex);
    impl_->refresh(); impl_->require_database();
    std::vector<IndexInfo> result;
    for (const auto& [key, index] : table(impl_->database, name).indexes) {
        (void)key; result.push_back({index.name, index.column, index.unique, index.constraint_owned});
    }
    return result;
}

QueryResult Session::export_table(const std::string& name) {
    std::lock_guard<std::recursive_mutex> lock(impl_->engine.impl_->mutex);
    impl_->refresh(); impl_->require_database();
    const auto& current = table(impl_->database, name);
    QueryResult result;
    for (const auto& c : current.columns) result.columns.push_back(c.name);
    result.rows.reserve(current.rows.size());
    for (const auto& r : current.rows) result.rows.push_back(r.values);
    return result;
}

QueryResult Session::rekey(const EncryptionConfig& encryption) {
    std::lock_guard<std::recursive_mutex> lock(impl_->engine.impl_->mutex);
    if (impl_->engine.impl_->recovery_required) throw DbError("Engine requires recovery; close and reopen Yabhu");
    if (impl_->transaction) throw DbError("Commit or rollback the transaction before changing encryption");
    if (encryption.mode == EncryptionMode::Password && encryption.password.empty())
        throw DbError("Password encryption requires a non-empty password");
    impl_->refresh();
    impl_->require_database();
    const auto start = std::chrono::steady_clock::now();
    const auto previous = impl_->engine.impl_->encryption;
    try {
        impl_->engine.set_encryption(encryption);
        const auto warning = impl_->commit();
        impl_->committed();
        QueryResult result;
        result.message = "Encryption updated" + warning;
        result.elapsed_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        return result;
    } catch (...) {
        impl_->engine.set_encryption(previous);
        throw;
    }
}

TablePage Session::browse_table(const std::string& name, const TableQuery& query) {
    std::lock_guard<std::recursive_mutex> lock(impl_->engine.impl_->mutex);
    impl_->refresh(); impl_->require_database();
    if (query.limit == 0 || query.limit > 1000) throw DbError("Page size must be between 1 and 1000");
    const auto& current = table(impl_->database, name);
    auto column = [&](const std::string& field) {
        const int c = current.column_index(field);
        if (c < 0) throw DbError("Unknown column: " + field);
        return static_cast<std::size_t>(c);
    };
    auto filter_compatible = [](DataType col, DataType val) {
        if (col == val) return true;
        if (internal::is_numeric_type(col) && internal::is_numeric_type(val)) return true;
        auto str = [](DataType t) { return t == DataType::VarChar || t == DataType::Text || t == DataType::Json; };
        if (str(col) && str(val)) return true;
        if ((col == DataType::Date || col == DataType::DateTime) &&
            (val == DataType::Date || val == DataType::DateTime || val == DataType::VarChar || val == DataType::Text))
            return true;
        return false;
    };
    std::vector<std::size_t> filter_columns;
    for (const auto& filter : query.filters) {
        const auto c = column(filter.column); filter_columns.push_back(c);
        if (filter.op < FilterOp::Equal || filter.op > FilterOp::NotContains) throw DbError("Unknown filter operation");
        if (filter.op != FilterOp::IsNull && filter.op != FilterOp::IsNotNull &&
            filter.op != FilterOp::Contains && filter.op != FilterOp::NotContains && !filter.value.is_null) {
            if (!filter_compatible(current.columns[c].type, filter.value.type))
                throw DbError("Filter type mismatch");
        }
    }
    std::optional<std::size_t> sort;
    if (!query.order_column.empty()) sort = column(query.order_column);
    std::vector<const Row*> matching;
    for (const auto& row : current.rows) {
        bool matches = true;
        for (std::size_t f = 0; f < query.filters.size(); ++f) {
            const auto& filter = query.filters[f]; const auto& value = row.values[filter_columns[f]];
            bool ok;
            if (filter.op == FilterOp::IsNull) ok = value.is_null;
            else if (filter.op == FilterOp::IsNotNull) ok = !value.is_null;
            else if (filter.op == FilterOp::Contains || filter.op == FilterOp::NotContains) {
                if (value.is_null || filter.value.is_null) ok = false;
                else {
                    const std::string needle = (filter.value.type == DataType::VarChar || filter.value.type == DataType::Text)
                                                   ? filter.value.text : filter.value.to_string();
                    const std::string hay = (value.type == DataType::VarChar || value.type == DataType::Text)
                                                ? value.text : value.to_string();
                    const bool found = internal::contains_icase(hay, needle);
                    ok = filter.op == FilterOp::Contains ? found : !found;
                }
            } else {
                const auto cmp = compare(value, filter.value);
                ok = cmp && (filter.op == FilterOp::Equal ? *cmp == 0 : filter.op == FilterOp::NotEqual ? *cmp != 0 :
                    filter.op == FilterOp::Less ? *cmp < 0 : filter.op == FilterOp::LessEqual ? *cmp <= 0 :
                    filter.op == FilterOp::Greater ? *cmp > 0 : *cmp >= 0);
            }
            if (!ok) { matches = false; break; }
        }
        if (matches) matching.push_back(&row);
    }
    std::sort(matching.begin(), matching.end(), [&](const Row* l, const Row* r) {
        if (sort) {
            const auto& a = l->values[*sort]; const auto& b = r->values[*sort];
            if (a.is_null != b.is_null) return query.descending ? !a.is_null : a.is_null;
            const auto cmp = compare(a, b);
            if (cmp && *cmp != 0) return query.descending ? *cmp > 0 : *cmp < 0;
        }
        return l->rid < r->rid;
    });
    TablePage page; page.columns = current.columns; page.total_rows = matching.size();
    page.offset = matching.empty() ? 0 : std::min(query.offset, (matching.size() - 1) / query.limit * query.limit);
    const auto end = page.offset + std::min(query.limit, matching.size() - page.offset);
    for (auto i = page.offset; i < end; ++i) page.rows.push_back(*matching[i]);
    return page;
}

QueryResult Session::create_table(const std::string& name, const std::vector<Column>& columns) {
    return impl_->mutate([&] {
        internal::validate_identifier(name);
        if (columns.empty()) throw DbError("A table must contain at least one column");
        Statement stmt; stmt.type = StmtType::CreateTable; stmt.table = name; stmt.columns = columns;
        for (auto& column : stmt.columns) normalize_column(column);
        return impl_->dispatch(stmt);
    });
}

QueryResult Session::alter_table(const std::string& name, const std::string& new_name, const std::vector<ColumnSpec>& specs) {
    return impl_->mutate([&] {
        apply_table_alter(impl_->database, name, new_name, specs);
        QueryResult result; result.message = "Table altered"; return result;
    });
}

QueryResult Session::rename_table(const std::string& old_name, const std::string& new_name) {
    return impl_->mutate([&] {
        const auto& current = table(impl_->database, old_name);
        apply_table_alter(impl_->database, old_name, new_name, existing_specs(current));
        QueryResult result; result.message = "Table renamed"; return result;
    });
}

QueryResult Session::truncate_table(const std::string& name) {
    return impl_->mutate([&] {
        Statement stmt; stmt.type = StmtType::TruncateTable; stmt.table = name;
        return impl_->dispatch(stmt);
    });
}

namespace {
std::vector<Value> checked_values_for_insert(Table& current, const std::vector<Value>& values) {
    if (values.size() != current.columns.size()) throw DbError("Column/value count mismatch");
    std::vector<Value> result;
    result.reserve(values.size());
    for (std::size_t c = 0; c < values.size(); ++c) {
        const auto& col = current.columns[c];
        Value v = coerce(values[c], col);
        if (v.is_null && col.auto_increment) v = allocate_auto_inc(current);
        else observe_auto_inc(current, col, v);
        result.push_back(std::move(v));
    }
    return result;
}
std::vector<Value> checked_values_for_update(Table& current, const std::vector<Value>& values) {
    if (values.size() != current.columns.size()) throw DbError("Column/value count mismatch");
    std::vector<Value> result;
    result.reserve(values.size());
    for (std::size_t c = 0; c < values.size(); ++c) {
        Value v = coerce(values[c], current.columns[c]);
        observe_auto_inc(current, current.columns[c], v);
        result.push_back(std::move(v));
    }
    return result;
}
std::size_t checked_row(const Table& current, const Row& expected) {
    const auto it = current.rid_positions.find(expected.rid);
    if (it == current.rid_positions.end()) throw DbError("Record changed or deleted; refresh before editing");
    const auto& values = current.rows[it->second].values;
    if (values.size() != expected.values.size()) throw DbError("Record schema changed; refresh before editing");
    for (std::size_t c = 0; c < values.size(); ++c)
        if (values[c].type != expected.values[c].type || values[c].key() != expected.values[c].key())
            throw DbError("Record changed or deleted; refresh before editing");
    return it->second;
}
} // namespace

QueryResult Session::insert_row(const std::string& name, const std::vector<Value>& values) {
    return impl_->mutate([&] {
        auto& current = table(impl_->database, name);
        TableHeap(current).insert(checked_values_for_insert(current, values));
        QueryResult result; result.affected_rows = 1; result.message = "1 row(s) inserted"; return result;
    });
}

QueryResult Session::insert_rows(const std::string& name, const std::vector<std::vector<Value>>& rows) {
    return impl_->mutate([&] {
        auto& current = table(impl_->database, name);
        TableHeap heap(current);
        for (const auto& row : rows) heap.insert(checked_values_for_insert(current, row));
        QueryResult result; result.affected_rows = rows.size();
        result.message = std::to_string(rows.size()) + " row(s) inserted"; return result;
    });
}

QueryResult Session::update_row(const std::string& name, const Row& expected, const std::vector<Value>& values) {
    return impl_->mutate([&] {
        auto& current = table(impl_->database, name);
        const auto position = checked_row(current, expected);
        current.rows[position].values = checked_values_for_update(current, values);
        QueryResult result; result.affected_rows = 1; result.message = "1 row(s) updated"; return result;
    });
}

QueryResult Session::delete_rows(const std::string& name, const std::vector<Row>& expected) {
    return impl_->mutate([&] {
        auto& current = table(impl_->database, name); std::set<std::int64_t> rids;
        for (const auto& row : expected) { checked_row(current, row); if (!rids.insert(row.rid).second) throw DbError("Duplicate selected row"); }
        current.rows.erase(std::remove_if(current.rows.begin(), current.rows.end(), [&](const Row& row) { return rids.count(row.rid) != 0; }), current.rows.end());
        QueryResult result; result.affected_rows = rids.size(); result.message = std::to_string(rids.size()) + " row(s) deleted"; return result;
    });
}

} // namespace yabhu
