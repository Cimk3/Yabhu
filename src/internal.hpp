#pragma once

#include "yabhu/yabhu.hpp"

#include <cctype>
#include <sstream>

namespace yabhu::internal {
class RecoveryRequired : public DbError { public: using DbError::DbError; };

inline std::string upper(std::string value) {
    for (char& c : value) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return value;
}
inline std::string lower(std::string value) {
    for (char& c : value) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return value;
}

struct Database {
    std::string name;
    std::map<std::string, Table> tables;
    std::filesystem::path directory;
};

enum class StmtType {
    CreateDatabase, DropDatabase, Use, ShowDatabases, ShowTables, Describe, ShowIndexes, ShowCreateTable,
    CreateTable, DropTable, AlterTable, TruncateTable, CreateIndex, DropIndex,
    Insert, Update, Delete, Select,
    Begin, Commit, Rollback
};

enum class AlterAction {
    AddColumn,
    DropColumn,
    RenameColumn,
    ModifyColumn,
    ChangeColumn,
    AlterSetDefault,
    AlterDropDefault,
    AlterSetNotNull,
    AlterDropNotNull,
    AlterType,
    RenameTable
};

enum class JoinKind { Inner, Left, Right, Cross };

struct Expr {
    enum class Kind { Literal, Column, Binary, Unary, Function, Star, InList, Between, Default } kind{Kind::Literal};
    Value literal;
    std::string name;
    std::string op;
    bool negated{false};
    std::shared_ptr<Expr> left;
    std::shared_ptr<Expr> right;
    std::shared_ptr<Expr> third;
    std::vector<std::shared_ptr<Expr>> args;
};
using ExprPtr = std::shared_ptr<Expr>;

struct SelectItem { ExprPtr expr; std::string alias; };
struct JoinDef { JoinKind kind{JoinKind::Inner}; std::string table; std::string alias; ExprPtr on; };
struct OrderDef { ExprPtr expr; bool descending{false}; };

struct Statement {
    StmtType type{StmtType::Select};
    std::string name;
    std::string table;
    std::string alias;
    std::string extra;
    bool flag{false};      // UNIQUE (CreateIndex) or DISTINCT (Select)
    bool if_exists{false}; // IF EXISTS / IF NOT EXISTS
    AlterAction alter_action{AlterAction::AddColumn};
    Column alter_column;
    ExprPtr alter_expr;
    std::vector<Column> columns;
    std::vector<std::string> column_names;
    std::vector<std::vector<ExprPtr>> values;
    std::vector<std::pair<std::string, ExprPtr>> assignments;
    std::vector<SelectItem> items;
    std::vector<JoinDef> joins;
    ExprPtr where;
    ExprPtr having;
    std::vector<ExprPtr> group_by;
    std::vector<OrderDef> order_by;
    int limit{-1};
    int offset{0};
};

Statement parse_statement(const std::string& sql);
void rebuild_indexes(Database& database);
std::vector<std::uint8_t> serialize_database(const Database& database);
Database deserialize_database(const std::vector<std::uint8_t>& data,
                              const std::filesystem::path& directory);
void validate_identifier(const std::string& name);
std::string data_type_name(DataType type);
std::string format_column_type(const Column& column);
bool is_numeric_type(DataType type);
bool is_string_type(DataType type);
std::int64_t pow10_i64(std::uint8_t exp);
double decimal_to_double(const Value& value);
int compare_numbers(const Value& lhs, const Value& rhs);
bool validate_json(const std::string& text);
bool like_match(const std::string& text, const std::string& pattern);
bool contains_icase(const std::string& haystack, const std::string& needle);
void sync_file(const std::filesystem::path& path);
std::shared_ptr<void> lock_directory(const std::filesystem::path& path);
void write_file_atomic(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes);

} // namespace yabhu::internal
