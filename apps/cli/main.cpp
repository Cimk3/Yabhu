#include "yabhu/yabhu.hpp"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

namespace {

bool is_wide_codepoint(std::uint32_t cp) {
    return (cp >= 0x1100 && cp <= 0x115F) ||
           (cp >= 0x2E80 && cp <= 0xA4CF && cp != 0x303F) ||
           (cp >= 0xAC00 && cp <= 0xD7A3) ||
           (cp >= 0xF900 && cp <= 0xFAFF) ||
           (cp >= 0xFE10 && cp <= 0xFE19) ||
           (cp >= 0xFE30 && cp <= 0xFE6F) ||
           (cp >= 0xFF00 && cp <= 0xFF60) ||
           (cp >= 0xFFE0 && cp <= 0xFFE6) ||
           (cp >= 0x20000 && cp <= 0x2FFFD) ||
           (cp >= 0x30000 && cp <= 0x3FFFD);
}

std::size_t display_width(const std::string& text) {
    std::size_t width = 0;
    std::size_t i = 0;
    while (i < text.size()) {
        const auto c = static_cast<unsigned char>(text[i]);
        std::uint32_t cp = c;
        if (c < 0x80) { ++i; }
        else if ((c & 0xE0) == 0xC0 && i + 1 < text.size()) {
            cp = ((c & 0x1Fu) << 6) | (static_cast<unsigned char>(text[i + 1]) & 0x3Fu);
            i += 2;
        } else if ((c & 0xF0) == 0xE0 && i + 2 < text.size()) {
            cp = ((c & 0x0Fu) << 12) | ((static_cast<unsigned char>(text[i + 1]) & 0x3Fu) << 6) |
                 (static_cast<unsigned char>(text[i + 2]) & 0x3Fu);
            i += 3;
        } else if ((c & 0xF8) == 0xF0 && i + 3 < text.size()) {
            cp = ((c & 0x07u) << 18) | ((static_cast<unsigned char>(text[i + 1]) & 0x3Fu) << 12) |
                 ((static_cast<unsigned char>(text[i + 2]) & 0x3Fu) << 6) |
                 (static_cast<unsigned char>(text[i + 3]) & 0x3Fu);
            i += 4;
        } else { ++i; }
        if (cp == '\n' || cp == '\r') width += 2;
        else width += is_wide_codepoint(cp) ? 2 : 1;
    }
    return width;
}

std::string sanitize_cell(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    for (char c : text) {
        if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else out += c;
    }
    return out;
}

std::string pad_cell(const std::string& text, std::size_t target_width) {
    const std::string safe = sanitize_cell(text);
    const std::size_t w = display_width(safe);
    return w < target_width ? safe + std::string(target_width - w, ' ') : safe;
}

std::string csv_cell(const std::string& value) {
    if (value.find_first_of(",\"\r\n") == std::string::npos) return value;
    std::string escaped = "\"";
    for (char c : value) { if (c == '\"') escaped += "\"\""; else escaped += c; }
    return escaped + "\"";
}

std::string json_string(const std::string& value) {
    std::ostringstream out; out << '"';
    for (unsigned char c : value) {
        switch (c) {
            case '"': out << "\\\""; break; case '\\': out << "\\\\"; break;
            case '\n': out << "\\n"; break; case '\r': out << "\\r"; break; case '\t': out << "\\t"; break;
            default: if (c < 32) out << "\\u" << std::hex << std::setw(4) << std::setfill('0') << static_cast<int>(c); else out << c;
        }
    }
    out << '"'; return out.str();
}

void print_result(const yabhu::QueryResult& result, const std::string& format, bool timer) {
    if (format == "json") {
        std::cout << "[";
        for (std::size_t r = 0; r < result.rows.size(); ++r) {
            if (r) std::cout << ","; std::cout << "{";
            for (std::size_t c = 0; c < result.columns.size(); ++c) {
                if (c) std::cout << ",";
                const auto& value = result.rows[r][c];
                std::cout << json_string(result.columns[c]) << ":";
                if (value.is_null) std::cout << "null";
                else if (value.type == yabhu::DataType::Json) std::cout << value.text;
                else if (value.type == yabhu::DataType::Boolean) std::cout << (value.boolean ? "true" : "false");
                else if (value.type == yabhu::DataType::Double) std::cout << std::setprecision(std::numeric_limits<double>::max_digits10) << value.floating;
                else if (value.type == yabhu::DataType::Int) std::cout << value.integer;
                else if (value.type == yabhu::DataType::Decimal) std::cout << value.to_string();
                else std::cout << json_string(value.to_string());
            }
            std::cout << "}";
        }
        std::cout << "]\n";
    } else if (format == "csv") {
        for (std::size_t c = 0; c < result.columns.size(); ++c) { if (c) std::cout << ","; std::cout << csv_cell(result.columns[c]); }
        if (!result.columns.empty()) std::cout << "\n";
        for (const auto& row : result.rows) {
            for (std::size_t c = 0; c < row.size(); ++c) { if (c) std::cout << ","; std::cout << csv_cell(row[c].to_string()); }
            std::cout << "\n";
        }
    } else {
        std::vector<std::size_t> widths;
        for (const auto& column : result.columns) widths.push_back(display_width(sanitize_cell(column)));
        for (const auto& row : result.rows)
            for (std::size_t c = 0; c < row.size(); ++c)
                widths[c] = std::max(widths[c], display_width(sanitize_cell(row[c].to_string())));
        auto line = [&] { if (widths.empty()) return; std::cout << "+"; for (auto width : widths) std::cout << std::string(width + 2, '-') << "+"; std::cout << "\n"; };
        if (!widths.empty()) {
            line(); std::cout << "|";
            for (std::size_t c = 0; c < widths.size(); ++c) std::cout << " " << pad_cell(result.columns[c], widths[c]) << " |";
            std::cout << "\n"; line();
            for (const auto& row : result.rows) {
                std::cout << "|";
                for (std::size_t c = 0; c < widths.size(); ++c) std::cout << " " << pad_cell(row[c].to_string(), widths[c]) << " |";
                std::cout << "\n";
            }
            line(); std::cout << result.rows.size() << " row(s)\n";
        }
    }
    if (!result.message.empty() && format == "table") std::cout << result.message << "\n";
    if (format != "table" && result.message.find("committed to WAL") != std::string::npos) std::cerr << result.message << "\n";
    if (timer) std::cout << "Time: " << std::fixed << std::setprecision(3) << result.elapsed_ms << " ms\n";
}

yabhu::EncryptionConfig build_encryption(const std::string& mode, const std::string& key, const std::string& key_env) {
    std::string secret = key;
    if (!key_env.empty()) {
        const char* val = std::getenv(key_env.c_str());
        if (!val || !*val) throw yabhu::DbError("Environment variable is not set or empty: " + key_env);
        secret = val;
    }
    if (mode == "plain") return yabhu::EncryptionConfig::plain();
    if (mode == "hardcoded") return yabhu::EncryptionConfig::hardcoded();
    if (mode == "password") {
        if (secret.empty()) throw yabhu::DbError("Mode 'password' requires --key or --key-env");
        return yabhu::EncryptionConfig::with_password(secret);
    }
    throw yabhu::DbError("Invalid encryption mode (expected plain, hardcoded, or password): " + mode);
}

void help() {
    std::cout << "Yabhu CLI 1.1.0\n"
              << "  yabhu_cli --data DIR [--database DB] [--execute SQL | --file FILE] [--format table|csv|json]\n"
              << "            [--encrypt plain|hardcoded|password] [--key SECRET | --key-env VAR]\n"
              << "            [--rekey plain|hardcoded|password] [--new-key SECRET]\n"
              << "Meta commands: .help .databases .use DB .tables .schema TABLE .ddl TABLE .indexes TABLE\n"
              << "               .rekey plain|hardcoded|password [KEY] .timer on|off .exit\n";
}
} // namespace

int main(int argc, char** argv) {
    try {
#ifdef _WIN32
        int wide_count = 0;
        auto* wide_args = CommandLineToArgvW(GetCommandLineW(), &wide_count);
        if (!wide_args) throw yabhu::DbError("Cannot read command line");
        std::vector<std::string> utf8_args;
        for (int i = 0; i < wide_count; ++i) {
            const int size = WideCharToMultiByte(CP_UTF8, 0, wide_args[i], -1, nullptr, 0, nullptr, nullptr);
            std::string value(static_cast<std::size_t>(size), '\0');
            WideCharToMultiByte(CP_UTF8, 0, wide_args[i], -1, value.data(), size, nullptr, nullptr);
            value.pop_back(); utf8_args.push_back(std::move(value));
        }
        LocalFree(wide_args);
        std::vector<char*> argv_utf8;
        for (auto& value : utf8_args) argv_utf8.push_back(value.data());
        argc = wide_count; argv = argv_utf8.data();
        SetConsoleCP(CP_UTF8); SetConsoleOutputCP(CP_UTF8);
#endif
        std::string data = "./data", database, execute, file, format = "table";
        std::string encrypt_mode = "plain", key, key_env, rekey_mode, new_key;
        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            auto value = [&](const std::string& name) -> std::string {
                if (++i >= argc) throw yabhu::DbError("Missing value for " + name); return argv[i];
            };
            if (arg == "--data") data = value(arg);
            else if (arg == "--database") database = value(arg);
            else if (arg == "--execute" || arg == "-e") execute = value(arg);
            else if (arg == "--file" || arg == "-f") file = value(arg);
            else if (arg == "--format") format = value(arg);
            else if (arg == "--encrypt") encrypt_mode = value(arg);
            else if (arg == "--key") key = value(arg);
            else if (arg == "--key-env") key_env = value(arg);
            else if (arg == "--rekey") rekey_mode = value(arg);
            else if (arg == "--new-key") new_key = value(arg);
            else if (arg == "--help" || arg == "-h") { help(); return 0; }
            else throw yabhu::DbError("Unknown option: " + arg);
        }
        if (format != "table" && format != "csv" && format != "json") throw yabhu::DbError("Invalid output format");
        if (!execute.empty() && !file.empty()) throw yabhu::DbError("Use either --execute or --file, not both");
        const auto enc_cfg = build_encryption(encrypt_mode, key, key_env);
        yabhu::Engine engine(std::filesystem::u8path(data), enc_cfg);
        yabhu::Session session(engine);
        if (!database.empty()) session.execute("USE " + database);
        if (!rekey_mode.empty()) {
            const auto next_cfg = build_encryption(rekey_mode, new_key, "");
            print_result(session.rekey(next_cfg), format, false);
            if (execute.empty() && file.empty()) return 0;
        }
        if (!file.empty()) {
            std::ifstream input(std::filesystem::u8path(file));
            if (!input) throw yabhu::DbError("Cannot open SQL file: " + file);
            execute.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
        }
        if (!execute.empty() || !file.empty()) {
            for (const auto& statement : yabhu::split_sql_statements(execute)) print_result(session.execute(statement), format, false);
            return 0;
        }
        std::cout << "Yabhu 1.1.0 — type .help for help\n";
        bool timer = false;
        std::string line, sql;
        while (std::cout << (sql.empty() ? "yabhu> " : "    -> ") && std::getline(std::cin, line)) {
            try {
            if (sql.empty() && !line.empty() && line.front() == '.') {
                std::istringstream command(line); std::string name; command >> name;
                if (name == ".exit" || name == ".quit") break;
                if (name == ".help") { help(); continue; }
                if (name == ".timer") { std::string mode; command >> mode; timer = mode == "on"; std::cout << "Timer " << (timer ? "on" : "off") << "\n"; continue; }
                if (name == ".databases") { print_result(session.execute("SHOW DATABASES"), format, timer); continue; }
                if (name == ".tables") { print_result(session.execute("SHOW TABLES"), format, timer); continue; }
                if (name == ".rekey") {
                    std::string mode, pw; command >> mode;
                    std::getline(command >> std::ws, pw);
                    print_result(session.rekey(build_encryption(mode, pw, "")), format, timer);
                    continue;
                }
                std::string object; command >> object;
                if (name == ".use" && !object.empty()) { print_result(session.execute("USE " + object), format, timer); continue; }
                if (name == ".schema" && !object.empty()) { print_result(session.execute("DESCRIBE " + object), format, timer); continue; }
                if (name == ".ddl" && !object.empty()) { print_result(session.execute("SHOW CREATE TABLE " + object), format, timer); continue; }
                if (name == ".indexes" && !object.empty()) { print_result(session.execute("SHOW INDEXES FROM " + object), format, timer); continue; }
                std::cout << "Unknown or incomplete meta command\n"; continue;
            }
            sql += line + "\n";
            const auto prefix = yabhu::sql_complete_prefix(sql);
            if (!prefix) continue;
            const auto batch = sql.substr(0, prefix); sql.erase(0, prefix);
            for (const auto& statement : yabhu::split_sql_statements(batch)) print_result(session.execute(statement), format, timer);
            if (yabhu::split_sql_statements(sql).empty()) sql.clear();
            } catch (const std::exception& error) { std::cerr << "Error: " << error.what() << "\n"; }
        }
        if (!yabhu::split_sql_statements(sql).empty()) { std::cerr << "Error: Incomplete SQL at end of input; finish statements with ';'\n"; return 1; }
        return 0;
    } catch (const yabhu::DbError& error) {
        std::cerr << "Error at " << error.position() << ": " << error.what() << "\n"; return 1;
    } catch (const std::exception& error) {
        std::cerr << "Fatal error: " << error.what() << "\n"; return 2;
    }
}
