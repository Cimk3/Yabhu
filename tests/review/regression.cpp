#include "yabhu/yabhu.hpp"
#include <chrono>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>

using namespace yabhu;
namespace fs = std::filesystem;
void expect(bool ok, const std::string& message) { if (!ok) throw std::runtime_error(message); }
template<class F> void rejected(F fn) {
    bool failed = false;
    try { fn(); } catch (const DbError&) { failed = true; }
    expect(failed, "expected DbError");
}
void seed(Session& s) {
    s.execute("CREATE DATABASE test"); s.execute("USE test");
    s.execute("CREATE TABLE t (id BIGINT PRIMARY KEY, n DOUBLE)");
    s.execute("INSERT INTO t VALUES (1, 1.0), (2, 2.0)");
}
int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const auto root = fs::u8path(argv[1]) / std::to_string(std::chrono::high_resolution_clock::now().time_since_epoch().count());
    int total = 0, failed = 0;
    auto test = [&](const std::string& name, const std::function<void(Engine&, Session&, const fs::path&)>& fn) {
        ++total;
        try {
            const auto data = root / name;
            Engine engine(data); Session s(engine); seed(s); fn(engine, s, data);
            std::cout << "[PASS] " << name << "\n";
        } catch (const std::exception& e) { ++failed; std::cout << "[FAIL] " << name << ": " << e.what() << "\n"; }
    };
    test("index_numeric_equivalence", [](auto&, auto& s, auto&) {
        expect(s.execute("SELECT id FROM t WHERE id = 1.0").rows.size() == 1, "integer index mixed comparison");
        s.execute("CREATE INDEX idx_n ON t(n)");
        expect(s.execute("SELECT id FROM t WHERE n = 1").rows.size() == 1, "double index mixed comparison");
        expect(s.execute("SELECT id FROM t WHERE id = 1.5").rows.empty(), "fraction must not truncate");
        s.execute("INSERT INTO t VALUES (3, -0.0)");
        expect(s.execute("SELECT id FROM t WHERE n = 0.0").rows.size() == 1, "negative zero key");
        expect(s.execute("SELECT id FROM t WHERE t.id = 1").rows.size() == 1, "qualified column index lookup");
        expect(s.execute("SELECT id FROM t WHERE 2 = id").rows.size() == 1, "swapped operand index lookup");
    });
    test("bigint_precision_and_overflow", [](auto&, auto& s, auto&) {
        s.execute("CREATE TABLE b (id BIGINT)");
        s.execute("INSERT INTO b VALUES (9007199254740992), (9007199254740993), (9223372036854775807), (-9223372036854775808)");
        expect(s.execute("SELECT id FROM b WHERE id = 9007199254740992").rows.size() == 1, "int precision");
        expect(s.execute("SELECT id FROM b WHERE id = 9007199254740992.0").rows.size() == 1, "mixed precision");
        expect(s.execute("SELECT id FROM b WHERE id = 9223372036854775808.0").rows.empty(), "max int vs double");
        expect(s.execute("SELECT id FROM b WHERE id = -9223372036854775808.0").rows.size() == 1, "min int vs double");
        rejected([&] { s.execute("SELECT id + 1 FROM b"); });
        rejected([&] { s.execute("SELECT id - 1 FROM b"); });
        rejected([&] { s.execute("SELECT id * 2 FROM b"); });
        rejected([&] { s.execute("SELECT -id FROM b"); });
        rejected([&] { s.execute("SELECT SUM(id) FROM b"); });
        expect(!s.execute("SELECT AVG(id) FROM b").rows[0][0].is_null, "AVG avoids integer accumulator overflow");
        expect(s.execute("SELECT (-9223372036854775808) % (-1)").rows[0][0].integer == 0, "INT64_MIN modulo -1 safe");
    });
    test("grouping_keys_and_binding", [](auto&, auto& s, auto&) {
        s.execute("CREATE TABLE g (a VARCHAR(30), b VARCHAR(30))");
        s.execute("INSERT INTO g VALUES ('a|S:b', 'c'), ('a', 'b|S:c')");
        const auto r = s.execute("SELECT a, b, COUNT(*) FROM g GROUP BY a, b");
        expect(r.rows.size() == 2 && r.rows[0][2].integer == 1, "group collision");
        rejected([&] { s.execute("SELECT id, COUNT(*) FROM t"); });
        rejected([&] { s.execute("SELECT n, COUNT(*) FROM t GROUP BY id"); });
        rejected([&] { s.execute("SELECT SUM(COUNT(id)) FROM t"); });
        expect(s.execute("SELECT id + 1, COUNT(*) FROM t GROUP BY t.id ORDER BY id").rows.size() == 2, "bound qualified group columns");
    });
    test("ordering_nulls_and_expanded_alias", [](auto&, auto& s, auto&) {
        auto r = s.execute("SELECT *, -id AS rev FROM t ORDER BY rev");
        expect(r.rows[0][0].integer == 2, "star alias output slot");
        s.execute("CREATE TABLE z (n INT)"); s.execute("INSERT INTO z VALUES (2), (NULL), (1)");
        r = s.execute("SELECT n FROM z ORDER BY n");
        expect(r.rows[0][0].is_null && r.rows[1][0].integer == 1 && r.rows[2][0].integer == 2, "NULL ascending");
        r = s.execute("SELECT n FROM z ORDER BY n DESC");
        expect(r.rows[0][0].integer == 2 && r.rows[2][0].is_null, "NULL descending");
    });
    test("parser_and_empty_table_errors", [](auto&, auto& s, auto&) {
        expect(s.execute("SELECT id FROM t WHERE NOT id = 1").rows[0][0].integer == 2, "NOT precedence");
        expect(s.execute("SELECT id FROM t WHERE NOT NOT id = 1").rows[0][0].integer == 1, "repeated NOT");
        rejected([&] { s.execute("SELECT id FROM t LIMIT 1.9"); });
        rejected([&] { s.execute("SELECT id FROM t LIMIT 999999999999999999999"); });
        s.execute("CREATE TABLE e (id INT)");
        rejected([&] { s.execute("SELECT missing FROM e"); });
        rejected([&] { s.execute("SELECT id FROM e WHERE 1"); });
        rejected([&] { s.execute("SELECT SUM('x') FROM e"); });
        rejected([&] { s.execute("UPDATE e SET missing = 1"); });
        rejected([&] { s.execute("DELETE FROM e WHERE missing = 1"); });
        expect(split_sql_statements("-- comment;\n/* only */").empty(), "comment-only script");
        expect(sql_complete_prefix("SELECT 'a;b' FROM e -- ;\n") == 0, "comment semicolon");
    });
    test("custom_constraint_index_persistence", [](auto& engine, auto& s, auto&) {
        s.execute("CREATE TABLE u (code INT)"); s.execute("CREATE UNIQUE INDEX uq_custom ON u(code)");
        s.execute("INSERT INTO u VALUES (1)");
        Session second(engine); second.execute("USE test");
        rejected([&] { second.execute("INSERT INTO u VALUES (1)"); });
        second.execute("DROP INDEX uq_custom ON u");
        second.execute("INSERT INTO u VALUES (1)");
        s.execute("CREATE INDEX pk_custom ON t(n)");
        Session third(engine); third.execute("USE test");
        expect(third.execute("SHOW INDEXES FROM t").rows.size() == 2, "custom prefix retained");
        rejected([&] { third.execute("DROP INDEX pk_t ON t"); });
    });
    test("foreign_key_schema_and_dependencies", [](auto&, auto& s, auto&) {
        rejected([&] { s.execute("CREATE TABLE orphan (id INT REFERENCES missing(id))"); });
        s.execute("CREATE TABLE p (id INT, code INT UNIQUE)");
        rejected([&] { s.execute("CREATE TABLE child_bad (id INT REFERENCES p(id))"); });
        rejected([&] { s.execute("CREATE TABLE child_type (id DOUBLE REFERENCES p(code))"); });
        s.execute("CREATE TABLE child (id INT REFERENCES p(code))");
        rejected([&] { s.execute("DROP TABLE p"); });
        s.execute("INSERT INTO p VALUES (1, 10)"); s.execute("INSERT INTO child VALUES (10)");
        rejected([&] { s.execute("DELETE FROM p"); });
        expect(s.execute("SELECT COUNT(*) FROM p").rows[0][0].integer == 1, "failed delete rolled back");
    });
    test("partial_wal_recover_write_reopen", [](auto& engine, auto& s, const auto& data) {
        { std::ofstream out(data / "test/wal.log", std::ios::binary | std::ios::app); out << "YWAL0001xxx"; }
        Session second(engine); second.execute("USE test"); second.execute("INSERT INTO t VALUES (3, 3.0)");
        Session third(engine); third.execute("USE test");
        expect(third.execute("SELECT COUNT(*) FROM t").rows[0][0].integer == 3, "write after WAL recovery");
        expect(s.execute("SELECT COUNT(*) FROM t").rows[0][0].integer == 3, "other session refreshed");
    });
    test("checkpoint_failure_has_committed_status", [](auto& engine, auto& s, const auto& data) {
        const auto obstruction = data / "test/catalog.ydb.tmp"; fs::create_directory(obstruction);
        const auto r = s.execute("INSERT INTO t VALUES (3, 3.0)");
        expect(r.message.find("committed to WAL") != std::string::npos, "checkpoint warning");
        expect(s.execute("SELECT COUNT(*) FROM t").rows[0][0].integer == 3, "committed memory state");
        Session while_blocked(engine); while_blocked.execute("USE test");
        expect(while_blocked.execute("SELECT COUNT(*) FROM t").rows[0][0].integer == 3, "WAL opens despite blocked checkpoint");
        fs::remove(obstruction);
        Session reopened(engine); reopened.execute("USE test");
        expect(reopened.execute("SELECT COUNT(*) FROM t").rows[0][0].integer == 3, "committed disk state");
        fs::create_directory(obstruction); s.execute("BEGIN"); s.execute("INSERT INTO t VALUES (4, 4.0)");
        expect(s.execute("COMMIT").message.find("committed to WAL") != std::string::npos, "explicit commit warning");
        expect(!s.in_transaction(), "committed transaction ends"); fs::remove(obstruction);
    });
    test("corrupt_or_missing_catalog_recovers", [](auto& engine, auto&, const auto& data) {
        const auto catalog = data / "test/catalog.ydb";
        { std::fstream f(catalog, std::ios::in | std::ios::out | std::ios::binary); f.seekp(64); f.put('!'); }
        Session second(engine); second.execute("USE test");
        expect(second.execute("SELECT COUNT(*) FROM t").rows[0][0].integer == 2, "corrupt catalog recovery");
        fs::remove(catalog);
        expect(engine.list_databases().size() == 1, "WAL-only database visible");
        Session third(engine); third.execute("USE test");
        expect(third.execute("SELECT COUNT(*) FROM t").rows[0][0].integer == 2, "missing catalog recovery");
    });
    test("wal_write_failure_rolls_back_statement", [](auto&, auto& s, const auto& data) {
        const auto wal = data / "test/wal.log", backup = data / "test/wal.backup";
        fs::rename(wal, backup); fs::create_directory(wal);
        bool failed = false;
        try { s.execute("INSERT INTO t VALUES (3, 3.0)"); } catch (const std::exception&) { failed = true; }
        expect(failed, "WAL append obstruction rejected");
        fs::remove(wal); fs::rename(backup, wal);
        expect(s.execute("SELECT COUNT(*) FROM t").rows[0][0].integer == 2, "uncommitted write restored");
        s.execute("INSERT INTO t VALUES (3, 3.0)");
        expect(s.execute("SELECT COUNT(*) FROM t").rows[0][0].integer == 3, "write after obstruction removed");
    });
    test("wal_compaction_failure_preserves_commit", [](auto& engine, auto& s, const auto& data) {
        const auto obstruction = data / "test/wal.log.tmp"; fs::create_directory(obstruction);
        expect(s.execute("INSERT INTO t VALUES (3, 3.0)").message.find("committed to WAL") != std::string::npos, "compaction warning");
        Session second(engine); second.execute("USE test");
        expect(second.execute("SELECT COUNT(*) FROM t").rows[0][0].integer == 3, "commit readable while compaction blocked");
        fs::remove(obstruction);
        Session third(engine); third.execute("USE test");
        expect(third.execute("SELECT COUNT(*) FROM t").rows[0][0].integer == 3, "compaction resumes");
    });
    test("wal_is_bounded_and_corruption_rejected", [](auto& engine, auto& s, const auto& data) {
        const auto wal = data / "test/wal.log";
        const auto size = fs::file_size(wal);
        for (int i = 0; i < 20; ++i) s.execute("UPDATE t SET n = n + 1.0");
        expect(fs::file_size(wal) == size, "WAL compaction retains one current snapshot");
        { std::fstream f(wal, std::ios::in | std::ios::out | std::ios::binary); f.seekp(20); f.put('!'); }
        Session second(engine); rejected([&] { second.execute("USE test"); });
    });
    test("sessions_and_process_exclusion", [](auto& engine, auto& s, const auto& data) {
        rejected([&] { Engine duplicate(data); });
        Session second(engine); second.execute("USE test");
        s.execute("INSERT INTO t VALUES (3, 3.0)"); second.execute("INSERT INTO t VALUES (4, 4.0)");
        expect(s.execute("SELECT COUNT(*) FROM t").rows[0][0].integer == 4, "sequential session writes retained");
        s.execute("BEGIN"); s.execute("INSERT INTO t VALUES (5, 5.0)");
        rejected([&] { second.execute("SELECT * FROM t"); });
        s.execute("ROLLBACK");
        expect(second.execute("SELECT COUNT(*) FROM t").rows[0][0].integer == 4, "transaction isolation");
        { Session temporary(engine); temporary.execute("USE test"); temporary.execute("BEGIN"); temporary.execute("DELETE FROM t"); }
        expect(second.execute("SELECT COUNT(*) FROM t").rows[0][0].integer == 4, "destructor rolls back and releases ownership");
        rejected([&] { engine.drop_database("test"); });
    });
    test("typed_browser_filters_sort_and_paging", [](auto&, auto& s, auto&) {
        for (int i = 3; i <= 125; ++i) s.insert_row("t", {Value::integer_value(i), i == 125 ? Value::null(DataType::Double) : Value::double_value(i)});
        TableQuery query; query.limit = 50; query.offset = 50;
        auto page = s.browse_table("t", query); expect(page.total_rows == 125 && page.rows.size() == 50 && page.rows[0].values[0].integer == 51, "RID pagination");
        query.offset = 10000; page = s.browse_table("t", query); expect(page.offset == 100 && page.rows.size() == 25, "clamp last page");
        query.offset = 0; query.filters = {{"id", FilterOp::GreaterEqual, Value::integer_value(120)}, {"n", FilterOp::IsNotNull, {}}}; query.order_column = "n"; query.descending = true;
        page = s.browse_table("t", query); expect(page.total_rows == 5 && page.rows[0].values[0].integer == 124, "AND filters and sorting");
        query.filters = {{"n", FilterOp::IsNull, {}}}; expect(s.browse_table("t", query).rows[0].values[0].integer == 125, "NULL predicate");
        query.filters = {{"id", FilterOp::Equal, Value::double_value(1.0)}}; expect(s.browse_table("t", query).total_rows == 1, "mixed numeric filter");
        query.filters = {{"id", FilterOp::Equal, Value::string_value("1")}}; rejected([&] { s.browse_table("t", query); });
        query.filters.clear(); query.order_column = "missing"; rejected([&] { s.browse_table("t", query); });
    });
    test("typed_crud_duplicate_rows_and_stale_guards", [](auto& engine, auto& s, auto&) {
        Column c; c.name = "text"; c.type = DataType::VarChar; c.varchar_length = 60;
        s.create_table("duplicates", {c});
        s.insert_row("duplicates", {Value::string_value("引号'和\n换行")}); s.insert_row("duplicates", {Value::string_value("引号'和\n换行")});
        auto page = s.browse_table("duplicates"); const auto old = page.rows[1];
        s.update_row("duplicates", old, {Value::string_value("")});
        page = s.browse_table("duplicates"); expect(page.rows[0].values[0].text == "引号'和\n换行" && page.rows[1].values[0].text.empty(), "only selected duplicate changes");
        rejected([&] { s.update_row("duplicates", old, {Value::string_value("stale")}); });
        rejected([&] { s.delete_rows("duplicates", {page.rows[0], old}); }); expect(s.browse_table("duplicates").total_rows == 2, "stale batch is atomic");
        s.delete_rows("duplicates", {page.rows[0]}); s.update_row("duplicates", page.rows[1], {Value::null(DataType::VarChar)});
        Session reopened(engine); reopened.execute("USE test"); page = reopened.browse_table("duplicates"); expect(page.total_rows == 1 && page.rows[0].values[0].is_null, "NULL differs from empty and persists");
    });
    test("typed_writes_share_constraints_and_transaction", [](auto&, auto& s, auto&) {
        auto rows = s.browse_table("t").rows;
        s.execute("BEGIN"); s.update_row("t", rows[0], {Value::integer_value(1), Value::double_value(9)});
        s.insert_row("t", {Value::integer_value(3), Value::double_value(3)});
        rejected([&] { s.insert_row("t", {Value::integer_value(1), Value::double_value(4)}); });
        expect(s.browse_table("t").total_rows == 3 && s.in_transaction(), "failed typed write preserves transaction");
        rejected([&] { s.clear_database(); }); s.execute("ROLLBACK");
        expect(s.browse_table("t").total_rows == 2 && s.browse_table("t").rows[0].values[1].floating == 1.0, "typed rollback");
        Column fk; fk.name = "parent"; fk.references_table = "t"; fk.references_column = "id";
        s.create_table("child", {fk}); s.insert_row("child", {Value::integer_value(2)});
        rows = s.browse_table("t").rows; rejected([&] { s.delete_rows("t", rows); });
        expect(s.browse_table("t").total_rows == 2, "FK batch deletion rollback");
        const auto indexes = s.indexes("t"); expect(indexes.size() == 1 && indexes[0].constraint_owned, "constraint metadata");
    });
    test("typed_schema_and_clear_selection", [](auto& engine, auto& s, auto&) {
        Column c; c.name = "key"; c.primary_key = true; s.create_table("created", {c});
        expect(s.describe("created")[0].not_null && s.describe("created")[0].unique, "primary key implies constraints");
        rejected([&] { s.create_table("invalid name", {c}); }); rejected([&] { s.create_table("empty", {}); });
        s.clear_database(); expect(s.current_database().empty(), "selection cleared"); rejected([&] { s.browse_table("t"); });
        engine.drop_database("test"); expect(engine.list_databases().empty(), "clear allows selected database deletion");
    });
    test("alter_table_fk_index_and_type_conversion", [](auto& engine, auto& s, auto&) {
        s.execute("CREATE TABLE dept (id BIGINT PRIMARY KEY, name VARCHAR(40) NOT NULL)");
        s.execute("CREATE TABLE emp (id BIGINT PRIMARY KEY, dept_id BIGINT REFERENCES dept(id), score VARCHAR(20))");
        s.execute("CREATE INDEX idx_emp_score ON emp(score)");
        s.execute("INSERT INTO dept VALUES (1, 'R&D')");
        s.execute("INSERT INTO emp VALUES (10, 1, '88.5'), (11, 1, '92')");
        // Rename referenced table and column -> FK updates seamlessly
        s.execute("ALTER TABLE dept RENAME COLUMN id TO dept_code");
        s.execute("ALTER TABLE dept RENAME TO departments");
        expect(s.describe("emp")[1].references_table == "departments" && s.describe("emp")[1].references_column == "dept_code", "FK tracks renamed parent table/column");
        // Convert VARCHAR score -> DOUBLE
        s.execute("ALTER TABLE emp MODIFY COLUMN score DOUBLE NOT NULL");
        expect(s.execute("SELECT score FROM emp WHERE id = 10").rows[0][0].floating == 88.5, "VARCHAR to DOUBLE conversion");
        // Failing conversion rolls back atomically
        s.execute("ALTER TABLE emp ADD COLUMN note VARCHAR(20) DEFAULT 'abc'");
        rejected([&] { s.execute("ALTER TABLE emp MODIFY COLUMN note BIGINT"); });
        expect(s.describe("emp")[3].type == DataType::VarChar, "failed ALTER rolls back");
        // Cannot drop column referenced by FK
        rejected([&] { s.execute("ALTER TABLE departments DROP COLUMN dept_code"); });
        // Drop column removes its user index cleanly
        s.execute("ALTER TABLE emp DROP COLUMN score");
        expect(s.indexes("emp").size() == 1, "index on dropped column removed");
        // Persist across reopen
        Session reopened(engine); reopened.execute("USE test");
        expect(reopened.execute("SELECT note FROM emp WHERE id = 10").rows[0][0].text == "abc", "ALTER TABLE persists");
    });
    test("default_and_auto_increment_persistence", [](auto& engine, auto& s, auto&) {
        s.execute("CREATE TABLE notes (id BIGINT PRIMARY KEY AUTO_INCREMENT, title VARCHAR(50) DEFAULT 'Untitled', active BOOLEAN DEFAULT TRUE)");
        s.execute("INSERT INTO notes (title) VALUES ('First'), ('Second')");
        s.execute("INSERT INTO notes VALUES (DEFAULT, DEFAULT, DEFAULT)");
        s.execute("INSERT INTO notes VALUES (10, 'Jump', FALSE)");
        s.execute("INSERT INTO notes (title) VALUES ('AfterJump')");
        auto r = s.execute("SELECT id, title, active FROM notes ORDER BY id");
        expect(r.rows.size() == 5 && r.rows[0][0].integer == 1 && r.rows[2][0].integer == 3 && r.rows[2][1].text == "Untitled" && r.rows[4][0].integer == 11, "auto_increment and default values");
        s.execute("UPDATE notes SET title = DEFAULT WHERE id = 1");
        expect(s.execute("SELECT title FROM notes WHERE id = 1").rows[0][0].text == "Untitled", "UPDATE SET DEFAULT");
        Session reopened(engine); reopened.execute("USE test");
        reopened.execute("INSERT INTO notes (title) VALUES ('PersistedNext')");
        expect(reopened.execute("SELECT MAX(id) FROM notes").rows[0][0].integer == 12, "next_auto_inc persists across reopen");
    });
    test("sql_extensions_like_in_between_distinct_joins", [](auto&, auto& s, auto&) {
        expect(s.execute("SELECT 1 + 2 AS three, 10 % 4 rem").rows[0][1].integer == 2, "no-FROM SELECT and modulo");
        s.execute("CREATE TABLE people (id INT PRIMARY KEY, name VARCHAR(40), age INT)");
        s.execute("INSERT INTO people VALUES (1, '张三', 20), (2, '张三丰', 30), (3, '李四', 20), (4, NULL, NULL)");
        expect(s.execute("SELECT name FROM people WHERE name LIKE '张_'").rows.size() == 1, "UTF-8 single-char wildcard");
        expect(s.execute("SELECT name FROM people WHERE name LIKE '张%'").rows.size() == 2, "percent wildcard");
        expect(s.execute("SELECT name FROM people WHERE name NOT LIKE '张%'").rows.size() == 1, "NOT LIKE excludes NULL");
        expect(s.execute("SELECT id FROM people WHERE age IN (20, 30)").rows.size() == 3, "IN list");
        expect(s.execute("SELECT id FROM people WHERE age NOT IN (20, NULL)").rows.empty(), "NOT IN with NULL yields NULL");
        expect(s.execute("SELECT id FROM people WHERE age BETWEEN 20 AND 30").rows.size() == 3, "BETWEEN");
        expect(s.execute("SELECT DISTINCT age FROM people ORDER BY age").rows.size() == 3, "DISTINCT keeps one NULL + 20 + 30");
        s.execute("CREATE TABLE tags (pid INT, label VARCHAR(20))");
        s.execute("INSERT INTO tags VALUES (1, 'vip'), (99, 'orphan')");
        expect(s.execute("SELECT p.name, tg.label FROM people p RIGHT JOIN tags tg ON p.id = tg.pid").rows.size() == 2, "RIGHT JOIN");
        expect(s.execute("SELECT p.* FROM people p WHERE p.id = 1").columns.size() == 3, "qualified star");
        s.execute("DROP TABLE IF EXISTS nonexistent_tbl");
        s.execute("CREATE INDEX IF NOT EXISTS idx_p_age ON people(age)");
        s.execute("CREATE INDEX IF NOT EXISTS idx_p_age ON people(age)");
        s.execute("DROP INDEX IF EXISTS idx_missing ON people");
    });
    test("fuzzy_filter_export_and_bulk_insert", [](auto&, auto& s, auto&) {
        s.execute("CREATE TABLE books (id BIGINT PRIMARY KEY AUTO_INCREMENT, title VARCHAR(60))");
        s.insert_rows("books", {
            {Value::null(DataType::Int), Value::string_value("Database Internals")},
            {Value::null(DataType::Int), Value::string_value("深入理解数据库")},
            {Value::null(DataType::Int), Value::string_value("Modern C++")}
        });
        TableQuery q; q.filters = {{"title", FilterOp::Contains, Value::string_value("data")}};
        expect(s.browse_table("books", q).total_rows == 1, "case-insensitive ASCII contains");
        q.filters = {{"title", FilterOp::Contains, Value::string_value("数据库")}};
        expect(s.browse_table("books", q).total_rows == 1, "UTF-8 Chinese contains");
        q.filters = {{"title", FilterOp::NotContains, Value::string_value("C++")}};
        expect(s.browse_table("books", q).total_rows == 2, "NotContains");
        const auto exported = s.export_table("books");
        expect(exported.rows.size() == 3 && exported.columns.size() == 2, "export_table returns all rows");
    });
    test("extended_types_decimal_date_datetime_blob_json_text", [](auto& engine, auto& s, auto&) {
        s.execute(
            "CREATE TABLE records ("
            "id BIGINT PRIMARY KEY AUTO_INCREMENT, "
            "price DECIMAL(10, 2) DEFAULT 0.00, "
            "born DATE, "
            "ts DATETIME, "
            "bio TEXT, "
            "bin BLOB, "
            "doc JSON)");
        s.execute(
            "INSERT INTO records (price, born, ts, bio, bin, doc) VALUES "
            "(19.99, '2024-02-29', '2026-12-21 08:30:00', 'long text content', X'CAFEBABE', '{\"a\":1,\"ok\":true}'), "
            "(0.01, '2025-01-01', '2026-12-21 18:00:00', 'another row', X'', '[1,2]')");
        expect(s.execute("SELECT SUM(price) FROM records").rows[0][0].to_string() == "20.00", "exact DECIMAL sum");
        expect(s.execute("SELECT id FROM records WHERE born BETWEEN '2024-01-01' AND '2024-12-31'").rows.size() == 1, "DATE between");
        expect(s.execute("SELECT id FROM records WHERE ts > '2026-12-21 12:00:00'").rows.size() == 1, "DATETIME comparison");
        expect(s.execute("SELECT id FROM records WHERE bio LIKE '%content'").rows.size() == 1, "TEXT LIKE");
        expect(s.execute("SELECT bin FROM records WHERE id = 1").rows[0][0].to_string() == "X'CAFEBABE'", "BLOB hex");
        rejected([&] { s.execute("INSERT INTO records (born) VALUES ('2023-02-29')"); });
        rejected([&] { s.execute("INSERT INTO records (doc) VALUES ('not-json')"); });
        s.execute("ALTER TABLE records MODIFY COLUMN price VARCHAR(20)");
        expect(s.execute("SELECT price FROM records WHERE id = 1").rows[0][0].text == "19.99", "DECIMAL to VARCHAR alter");
        s.execute("ALTER TABLE records MODIFY COLUMN price DECIMAL(10, 2)");
        Session reopened(engine); reopened.execute("USE test");
        expect(reopened.execute("SELECT SUM(price) FROM records").rows[0][0].to_string() == "20.00", "new types persist across reopen");
    });
    test("encryption_plain_hardcoded_password_rekey_and_tamper", [](auto& engine, auto& s, const auto& data) {
        s.execute("CREATE TABLE secrets (id INT PRIMARY KEY, body TEXT)");
        s.execute("INSERT INTO secrets VALUES (1, 'TOP_SECRET_VALUE_999')");
        expect(engine.database_encryption("test") == EncryptionMode::Plain, "starts plain");
        s.rekey(EncryptionConfig::hardcoded());
        expect(engine.database_encryption("test") == EncryptionMode::Hardcoded, "rekeyed to hardcoded");
        {
            std::ifstream f(data / "test/catalog.ydb", std::ios::binary);
            std::string raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
            expect(raw.find("TOP_SECRET_VALUE_999") == std::string::npos, "hardcoded ciphertext hides plaintext");
        }
        s.rekey(EncryptionConfig::with_password("p@ssw0rd!"));
        expect(engine.database_encryption("test") == EncryptionMode::Password, "rekeyed to password");
        {
            std::ifstream f(data / "test/wal.log", std::ios::binary);
            std::string raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
            expect(raw.find("TOP_SECRET_VALUE_999") == std::string::npos, "WAL also encrypted");
        }
        s.execute("INSERT INTO secrets VALUES (2, 'SECOND_SECRET')");
        Session second(engine); second.execute("USE test");
        expect(second.execute("SELECT COUNT(*) FROM secrets").rows[0][0].integer == 2, "encrypted write/read succeeds");
        s.rekey(EncryptionConfig::plain());
        expect(engine.database_encryption("test") == EncryptionMode::Plain, "rekeyed back to plain");
    });
    std::cout << total - failed << "/" << total << " review groups passed\nData: " << root.u8string() << "\n";
    return failed ? 1 : 0;
}
